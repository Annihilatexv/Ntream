#include <ntream/share_save.hpp>
#include <ntream/cloud.hpp>
#include <ntream/download.hpp>
#include <ntream/cloud_auth.hpp>
#include <ntream/share_link.hpp>
#include <nlohmann/json.hpp>
#include <sys/select.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <ctime>
#include <limits>
#include <memory>
#include <set>
#include <thread>
#include <curl/curl.h>
#ifdef NTREAM_SWITCH
#include <switch.h>
#endif

namespace ntream {
namespace {
using Json = nlohmann::json;
constexpr std::size_t responseLimit = 2 * 1024 * 1024;
constexpr const char* shareApi = "https://drive-h.quark.cn/1/clouddrive/share/sharepage";
constexpr const char* taskApi = "https://drive-pc.quark.cn/1/clouddrive/task";
constexpr const char* userAgent =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) quark-cloud-drive/2.5.20 Chrome/100.0.5496.160 "
    "Electron/18.3.5.4-b478491100 Safari/537.36 Channel/pckk_other_ch";

bool asciiId(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-';
}

std::string encode(const std::string& value) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size());
    for (unsigned char c : value) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
            out += static_cast<char>(c);
        else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

bool number(const Json& value, std::uint64_t& out) {
    if (value.is_number_unsigned()) { out = value.get<std::uint64_t>(); return true; }
    if (!value.is_number_integer()) return false;
    const auto n = value.get<std::int64_t>();
    if (n < 0) return false;
    out = static_cast<std::uint64_t>(n);
    return true;
}

bool statusCode(const Json& doc, const char* key, std::uint64_t& out) {
    const auto it = doc.find(key);
    if (it == doc.end()) return false;
    if (number(*it, out)) return true;
    if (it->is_string()) {
        const auto text = it->get<std::string>();
        if (text.empty() || text.size() > 10 ||
            !std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; }))
            return false;
        out = std::stoull(text);
        return true;
    }
    return false;
}

bool boundedText(const Json& doc, const char* key, std::string& out, std::size_t max) {
    const auto it = doc.find(key);
    if (it == doc.end() || !it->is_string()) return false;
    const auto value = it->get<std::string>();
    if (value.empty() || value.size() > max) return false;
    for (unsigned char c : value) if (c < 32 || c == 127) return false;
    out = value;
    return true;
}

bool validToken(const std::string& value) {
    if (value.empty() || value.size() > 1024) return false;
    for (unsigned char c : value) if (c < 33 || c > 126) return false;
    return true;
}

bool validFileName(const std::string& value) {
    if (value.empty() || value.size() > 512 || value == "." || value == "..") return false;
    for (unsigned char c : value) if (c < 32 || c == 127) return false;
    return true;
}

struct Envelope {
    std::uint64_t status = 0, code = 0;
    bool authRejected = false;
    bool hasData = false;
    std::string error;
    Json data, metadata;
    bool ok() const { return error.empty(); }
};

Envelope parseEnvelope(const std::string& body) {
    Envelope out;
    if (body.empty() || body.size() > responseLimit) {
        out.error = "夸克转存响应无效或超限";
        return out;
    }
    try {
        const auto doc = Json::parse(body, nullptr, false);
        if (!doc.is_object()) { out.error = "夸克转存响应不是对象"; return out; }
        const bool hasStatus = statusCode(doc, "status", out.status);
        const bool hasCode = statusCode(doc, "code", out.code);
        if (!hasStatus && !hasCode) { out.error = "夸克转存响应状态缺失"; return out; }
        if (out.status == 401 || out.status == 403 || out.code == 401 || out.code == 403) {
            out.authRejected = true;
            out.error = "夸克拒绝了此分享请求，请检查分享权限或提取码";
            return out;
        }
        if ((hasStatus && out.status != 200) || (hasCode && out.code != 0)) {
            out.error = "夸克转存服务拒绝 (status " + std::to_string(out.status) +
                ", code " + std::to_string(out.code) + ")";
            return out;
        }
        const auto data = doc.find("data");
        if (data == doc.end()) { out.error = "夸克转存响应缺少数据"; return out; }
        out.data = *data;
        const auto metadata=doc.find("metadata");
        if(metadata!=doc.end() && metadata->is_object()) out.metadata=*metadata;
        out.hasData = true;
        return out;
    } catch (...) {
        out.error = "夸克转存响应解析失败";
        return out;
    }
}

struct Buffer { std::string data; bool exceeded = false; };
std::size_t receive(char* p, std::size_t size, std::size_t count, void* opaque) {
    auto& b = *static_cast<Buffer*>(opaque);
    if (size && count > std::numeric_limits<std::size_t>::max() / size) return 0;
    const auto bytes = size * count;
    if (bytes > responseLimit - b.data.size()) { b.exceeded = true; return 0; }
    try { b.data.append(p, bytes); } catch (...) { return 0; }
    return bytes;
}
int progress(void* p, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return static_cast<const std::atomic<bool>*>(p)->load(std::memory_order_relaxed) ? 1 : 0;
}

bool requestJson(const std::string& session, const std::string& url, bool post,
                 const std::string& body, const std::atomic<bool>* cancel,
                 std::string& out, long& http, bool& authRejected) {
    out.clear();
    authRejected = false;
    http = 0;
    if (!validQuarkSession(session)) return false;
    if (cancel && cancel->load()) return false;
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> h(curl_easy_init(), curl_easy_cleanup);
    if (!h) return false;
    curl_slist* raw = curl_slist_append(nullptr, "Content-Type: application/json;charset=UTF-8");
    if (!raw) return false;
    for (const char* header : {"Accept: application/json, text/plain, */*",
                               "Accept-Language: zh-CN,zh;q=0.9,en;q=0.8",
                               "Origin: https://pan.quark.cn",
                               "Referer: https://pan.quark.cn/"}) {
        auto* next = curl_slist_append(raw, header);
        if (!next) { curl_slist_free_all(raw); return false; }
        raw = next;
    }
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(raw, curl_slist_free_all);
    Buffer b;
    CURLcode setup = CURLE_OK;
    auto option = [&](CURLoption k, auto v) { if (setup == CURLE_OK) setup = curl_easy_setopt(h.get(), k, v); };
    option(CURLOPT_URL, url.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
    option(CURLOPT_PROTOCOLS_STR, "https");
#else
    option(CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
#endif
    option(CURLOPT_HTTPHEADER, headers.get());
    if (post) {
        option(CURLOPT_POST, 1L);
        option(CURLOPT_POSTFIELDS, body.c_str());
        option(CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
    }
    option(CURLOPT_COOKIEFILE, "");
    std::size_t start = 0;
    while (start < session.size()) {
        const auto end = session.find('\n', start);
        option(CURLOPT_COOKIELIST, session.substr(start, end - start).c_str());
        start = end + 1;
    }
    option(CURLOPT_SSL_VERIFYPEER, 1L);
    option(CURLOPT_SSL_VERIFYHOST, 2L);
    option(CURLOPT_FOLLOWLOCATION, 0L);
    option(CURLOPT_CONNECTTIMEOUT, 10L);
    option(CURLOPT_TIMEOUT, 20L);
    option(CURLOPT_NOSIGNAL, 1L);
    option(CURLOPT_ACCEPT_ENCODING, "");
    option(CURLOPT_USERAGENT, userAgent);
    option(CURLOPT_WRITEFUNCTION, &receive);
    option(CURLOPT_WRITEDATA, &b);
    if (cancel) {
        option(CURLOPT_NOPROGRESS, 0L);
        option(CURLOPT_XFERINFOFUNCTION, &progress);
        option(CURLOPT_XFERINFODATA, const_cast<std::atomic<bool>*>(cancel));
    }
    const auto rc = setup == CURLE_OK ? curl_easy_perform(h.get()) : setup;
    curl_easy_getinfo(h.get(), CURLINFO_RESPONSE_CODE, &http);
    if (cancel && cancel->load()) return false;
    if (rc != CURLE_OK) return false;
    if (http == 401 || http == 403) { authRejected = true; return false; }
    if (http != 200) return false;
    out = std::move(b.data);
    return !b.exceeded;
}

void sleepPoll(const std::atomic<bool>* cancel) {
    for (int i = 0; i < 10 && (!cancel || !cancel->load()); ++i) {
#ifdef NTREAM_SWITCH
        svcSleepThread(50000000);
#else
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
#endif
    }
}
} // namespace

QuarkShareRef parseQuarkShareUrl(const std::string& url) {
    QuarkShareRef out;
    const auto valid = quarkShareLink(url);
    if (valid.empty()) return out;
    const std::string prefix = QuarkShareCallback;
    const auto idEnd = valid.find_first_of("?#", prefix.size());
    auto id = valid.substr(prefix.size(), idEnd == std::string::npos ? idEnd : idEnd - prefix.size());
    if (!id.empty() && id.back() == '/') id.pop_back();
    if (!validCloudId(id)) return out;
    out.pwdId = std::move(id);
    const auto at = valid.find("pwd=", prefix.size());
    if (at != std::string::npos) {
        auto end = valid.find_first_of("&#", at + 4);
        if (end == std::string::npos) end = valid.size();
        const auto code = valid.substr(at + 4, end - (at + 4));
        if (code.empty() || code.size() > 16 ||
            !std::all_of(code.begin(), code.end(), asciiId)) return {};
        out.passcode = code;
    }
    return out;
}

std::string quarkShareTokenUrl() {
    return std::string(shareApi) + "/token?pr=ucpro&fr=pc";
}

std::string quarkShareDetailUrl(const std::string& pwdId, const std::string& stoken, unsigned page,const std::string& parent) {
    if (!validCloudId(pwdId) || !validCloudId(parent) || !validToken(stoken) || !page || page > 10) return {};
    return std::string(shareApi) + "/detail?pr=ucpro&fr=pc&ver=2&pwd_id=" + pwdId +
        "&stoken=" + encode(stoken) + "&pdir_fid=" + encode(parent) + "&force=0&_page=" + std::to_string(page) +
        "&_size=50&_fetch_total=1";
}

std::string quarkShareSaveUrl() {
    return std::string(shareApi) + "/save?pr=ucpro&fr=pc";
}

std::string quarkTaskUrl(const std::string& taskId, unsigned retryIndex) {
    if (!validCloudId(taskId)) return {};
    return std::string(taskApi) + "?pr=ucpro&fr=pc&task_id=" + encode(taskId) +
        "&retry_index=" + std::to_string(retryIndex);
}

std::string quarkShareTokenBody(const std::string& pwdId, const std::string& passcode) {
    if (!validCloudId(pwdId) || passcode.size() > 16 ||
        !std::all_of(passcode.begin(), passcode.end(), asciiId)) return {};
    return Json{{"pwd_id", pwdId}, {"passcode", passcode},
                {"support_visit_limit_private_share", true}}.dump();
}

std::string quarkShareSaveBody(const std::string& pwdId, const std::string& stoken,
                               const std::string& toPdirFid,
                               const std::vector<std::string>& fids,
                               const std::vector<std::string>& fidTokens,const std::string& parent) {
    if (!validCloudId(pwdId) || !validCloudId(parent) || !validToken(stoken) ||
        (toPdirFid != "0" && !validCloudId(toPdirFid)) || fids.size() > 100 ||
        fidTokens.size() > 100) return {};
    Json body = {{"pwd_id", pwdId}, {"stoken", stoken}, {"pdir_fid", parent},
                 {"to_pdir_fid", toPdirFid}, {"fid_list", fids},
                 {"pdir_save_all", fids.empty()}, {"scene", "link"}};
    if (!fidTokens.empty()) body["fid_token_list"] = fidTokens;
    return body.dump();
}

std::string parseQuarkShareToken(const std::string& body, bool& authRejected) {
    authRejected = false;
    const auto env = parseEnvelope(body);
    authRejected = env.authRejected;
    if (!env.ok() || !env.hasData || !env.data.is_object()) return {};
    std::string stoken;
    if (!boundedText(env.data, "stoken", stoken, 1024)) return {};
    return stoken;
}

QuarkShareDetail parseQuarkShareDetail(const std::string& body) {
    QuarkShareDetail out;
    const auto env = parseEnvelope(body);
    if (!env.ok()) { out.error = env.error; out.authRejected = env.authRejected; return out; }
    if (!env.hasData || !env.data.is_object()) { out.error = "夸克分享详情格式无效"; return out; }
    const Json* listNode = nullptr;
    if (env.data.contains("list") && env.data["list"].is_array()) listNode = &env.data["list"];
    else if (env.data.contains("files") && env.data["files"].is_array()) listNode = &env.data["files"];
    if (!listNode || listNode->size() > 200) { out.error = "夸克分享文件列表无效"; return out; }
    std::set<std::string> seen;
    for (const auto& item : *listNode) {
        QuarkShareEntry e;
        if (!item.is_object() || !boundedText(item, "fid", e.fid, 128) || !validCloudId(e.fid) ||
            !seen.insert(e.fid).second ||
            (!boundedText(item, "file_name", e.name, 512) &&
             !boundedText(item, "name", e.name, 512)) || !validFileName(e.name))
            { out.error = "夸克分享条目无效"; return out; }
        const auto dir = item.find("dir");
        if (dir != item.end() && dir->is_boolean()) e.directory = dir->get<bool>();
        else if (dir != item.end() && number(*dir, e.bytes) && e.bytes <= 1) {
            e.directory = e.bytes == 1;
            e.bytes = 0;
        } else {
            std::string category;
            if (boundedText(item, "obj_category", category, 32) ||
                boundedText(item, "file_type", category, 32)) {
                if (category == "folder") e.directory = true;
                else if (category != "file") { out.error = "夸克分享条目类型未知"; return out; }
            }
        }
        const auto size = item.find("size");
        if (size != item.end() && !e.directory && !number(*size, e.bytes))
            { out.error = "夸克分享条目大小无效"; return out; }
        if (size == item.end()) {
            const auto fileSize = item.find("file_size");
            if (fileSize != item.end() && !e.directory && !number(*fileSize, e.bytes))
                { out.error = "夸克分享条目大小无效"; return out; }
        }
        boundedText(item, "share_fid_token", e.shareFidToken, 1024);
        out.entries.push_back(std::move(e));
    }
    const auto direct = env.data.find("total");
    if (direct != env.data.end() && number(*direct, out.total)) return out;
    const auto meta = env.data.find("metadata");
    if (meta != env.data.end() && meta->is_object()) {
        const auto total = meta->find("_total");
        if (total != meta->end() && number(*total, out.total)) return out;
    }
    if(env.metadata.is_object()) {
        const auto total=env.metadata.find("_total");
        if(total!=env.metadata.end() && number(*total,out.total)) return out;
    }
    out.total = 0;
    return out;
}

QuarkSaveResult parseQuarkSaveSubmit(const std::string& body) {
    QuarkSaveResult out;
    const auto env = parseEnvelope(body);
    if (!env.ok()) { out.error = env.error; out.authRejected = env.authRejected; return out; }
    if (!env.hasData || !env.data.is_object() ||
        !boundedText(env.data, "task_id", out.taskId, 128) || !validCloudId(out.taskId)) {
        out.error = "转存响应缺少有效任务号";
        return out;
    }
    return out;
}

bool parseQuarkTaskStatus(const std::string& body, QuarkSaveResult& result) {
    const auto env = parseEnvelope(body);
    if (!env.ok()) {
        result.error = env.error;
        result.authRejected = env.authRejected;
        return false;
    }
    if (!env.hasData || !env.data.is_object()) {
        result.error = "转存任务状态格式无效";
        return false;
    }
    std::uint64_t status = 0;
    if (!statusCode(env.data, "status", status)) {
        result.error = "转存任务状态缺失";
        return false;
    }
    if (status == 2) {
        const auto saveAs = env.data.find("save_as");
        if (saveAs != env.data.end() && saveAs->is_object()) {
            std::uint64_t count = 0;
            const auto sum = saveAs->find("save_as_sum_num");
            if (sum != saveAs->end() && number(*sum, count) && count <= 100000) result.savedCount = count;
            std::string folder;
            if (boundedText(*saveAs, "to_pdir_name", folder, 256)) {
                std::string clean;
                for (unsigned char c : folder) if (c >= 32 && c != 127) clean += static_cast<char>(c);
                if (!clean.empty() && clean.size() <= 256) result.folderName = std::move(clean);
            }
        }
        return true;
    }
    if (status == 0 || status == 1) return false;
    result.error = "转存任务失败 (status " + std::to_string(status) + ")";
    return false;
}

QuarkSaveResult saveQuarkShare(const std::string& session, const std::string& shareUrl,
                               const std::string& toPdirFid, const std::atomic<bool>* cancel) {
    QuarkSaveResult out;
    const auto ref = parseQuarkShareUrl(shareUrl);
    if (ref.pwdId.empty()) { out.error = "不是有效的夸克分享链接或缺少提取码"; return out; }
    if (!validQuarkSession(session)) { out.error = "夸克未登录或会话无效，请先扫码登录"; return out; }
    if (toPdirFid != "0" && !validCloudId(toPdirFid)) { out.error = "转存目标目录无效"; return out; }
    if (cancel && cancel->load()) { out.error = "转存已取消"; return out; }

    std::string body;
    long http = 0;
    bool auth = false;
    const auto tokenBody = quarkShareTokenBody(ref.pwdId, ref.passcode);
    if (tokenBody.empty() || !requestJson(session, quarkShareTokenUrl(), true, tokenBody,
                                          cancel, body, http, auth)) {
        out.authRejected = auth;
        out.error = auth ? "获取分享令牌被拒绝 (HTTP " + std::to_string(http) + ")，请检查分享权限或提取码" :
            cancel && cancel->load() ? "转存已取消" : "无法获取分享令牌 (HTTP " + std::to_string(http) + ")";
        return out;
    }
    const auto stoken = parseQuarkShareToken(body, auth);
    if (stoken.empty()) {
        out.authRejected = auth;
        out.error = auth ? "验证分享链接被拒绝 (HTTP " + std::to_string(http) + ")，请检查分享权限或提取码" : "分享链接无效、提取码错误或已失效";
        return out;
    }
    const auto detailUrl = quarkShareDetailUrl(ref.pwdId, stoken, 1);
    if (detailUrl.empty() || !requestJson(session, detailUrl, false, {}, cancel, body, http, auth)) {
        out.authRejected = auth;
        out.error = auth ? "读取分享文件列表被拒绝 (HTTP " + std::to_string(http) + ")，请检查分享权限或提取码" :
            cancel && cancel->load() ? "转存已取消" : "无法读取分享文件列表 (HTTP " + std::to_string(http) + ")";
        return out;
    }
    const auto detail = parseQuarkShareDetail(body);
    if (!detail.ok()) { out.error = detail.error; out.authRejected = detail.authRejected; return out; }
    out.toPdirFid = toPdirFid;
    for (const auto& entry : detail.entries) out.entryNames.push_back(entry.name);
    out.detailCount = detail.total ? static_cast<std::size_t>(std::min<std::uint64_t>(detail.total, 200))
                                   : detail.entries.size();
    if (detail.entries.empty() && detail.total != 0) {
        out.error = "分享文件列表为空或超出支持范围";
        return out;
    }

    std::vector<std::string> fids, fidTokens;
    for (const auto& entry : detail.entries) {
        if (fids.size() >= 100) break;
        fids.push_back(entry.fid);
        if (!entry.shareFidToken.empty() && validToken(entry.shareFidToken))
            fidTokens.push_back(entry.shareFidToken);
    }
    auto submit = quarkShareSaveBody(ref.pwdId, stoken, toPdirFid, {}, {});
    if (submit.empty() || !requestJson(session, quarkShareSaveUrl(), true, submit,
                                       cancel, body, http, auth)) {
        out.authRejected = auth;
        out.error = auth ? "提交转存被拒绝 (HTTP " + std::to_string(http) + ")，请检查分享权限或提取码" :
            cancel && cancel->load() ? "转存已取消" : "提交转存失败 (HTTP " + std::to_string(http) + ")";
        return out;
    }
    auto task = parseQuarkSaveSubmit(body);
    // Fallback for services requiring explicit fid / share_fid_token lists.
    if (!task.ok() && !task.authRejected && !fids.empty() && fidTokens.size() == fids.size()) {
        const auto explicitBody = quarkShareSaveBody(ref.pwdId, stoken, toPdirFid, fids, fidTokens);
        if (!explicitBody.empty() && requestJson(session, quarkShareSaveUrl(), true, explicitBody,
                                                 cancel, body, http, auth))
            task = parseQuarkSaveSubmit(body);
    }
    if (!task.ok()) { out.error = task.error; out.authRejected = task.authRejected; return out; }
    out.taskId = task.taskId;

    for (unsigned retry = 0; retry < 60; ++retry) {
        if (cancel && cancel->load()) { out.error = "转存已取消"; return out; }
        sleepPoll(cancel);
        if (cancel && cancel->load()) { out.error = "转存已取消"; return out; }
        const auto pollUrl = quarkTaskUrl(out.taskId, retry);
        if (pollUrl.empty() || !requestJson(session, pollUrl, false, {}, cancel, body, http, auth)) {
            out.authRejected = auth;
            out.error = auth ? "查询转存进度被拒绝 (HTTP " + std::to_string(http) + ")，请检查分享权限或提取码" :
                "转存状态查询失败 (HTTP " + std::to_string(http) + ")";
            return out;
        }
        QuarkSaveResult statusResult;
        if (parseQuarkTaskStatus(body, statusResult)) {
            out.savedCount = statusResult.savedCount;
            out.folderName = statusResult.folderName;
            return out;
        }
        if (!statusResult.error.empty()) {
            out.error = statusResult.error;
            out.authRejected = statusResult.authRejected;
            return out;
        }
    }
    out.error = "转存任务仍在进行，请稍后在「我的网盘」查看";
    return out;
}

namespace {
// Fetch only direct children of `sourceFid` ("0" for root) into a mutable tree.
bool appendQuarkShareFolder(QuarkShareTree& tree, const std::string& sourceFid,
                            std::size_t parentIndex, const std::string& session,
                            const std::atomic<bool>* cancel, std::string& error) {
    std::string body;
    long http=0;
    bool auth=false;
    std::size_t count=0;
    std::vector<QuarkShareNode> additions;
    for(unsigned page=1;page<=10;++page) {
        const auto endpoint=quarkShareDetailUrl(tree.pwdId,tree.token,page,sourceFid);
        if(endpoint.empty() || !requestJson(session,endpoint,false,{},cancel,body,http,auth)) {
            error="读取分享子目录失败 (HTTP "+std::to_string(http)+")"; return false;
        }
        auto listing=parseQuarkShareDetail(body);
        if(!listing.ok()){ error=listing.error.empty()?"分享目录解析失败":listing.error; return false; }
        count+=listing.entries.size();
        for(auto& entry:listing.entries) {
            const bool isDir=entry.directory;
            QuarkShareNode node{std::move(entry),parentIndex,false};
            if(!isDir) node.expanded=true;
            additions.push_back(std::move(node));
        }
        if(listing.total ? count>=listing.total : listing.entries.size()<50) {
            for(auto& n:additions) tree.nodes.push_back(std::move(n));
            return true;
        }
        if(listing.entries.empty()){ error="分享目录列表不完整"; return false; }
    }
    error="分享目录分页超出支持范围";
    return false;
}
} // namespace

QuarkShareTree previewQuarkShare(const std::string& session,const std::string& url,
                                const std::atomic<bool>* cancel) {
    QuarkShareTree tree;
    const auto ref=parseQuarkShareUrl(url);
    tree.pwdId=ref.pwdId;
    std::string body;
    long http=0;
    bool auth=false;
    if(!validQuarkSession(session) || tree.pwdId.empty() ||
       !requestJson(session,quarkShareTokenUrl(),true,quarkShareTokenBody(ref.pwdId,ref.passcode),
                    cancel,body,http,auth)) {
        tree.error="无法读取分享，请检查登录和分享权限";return tree;
    }
    tree.token=parseQuarkShareToken(body,auth);
    if(tree.token.empty()){tree.error="分享已失效或提取码不正确";return tree;}
    // Only list the root level; subfolders are fetched on demand. Large DLC
    // folders (200+ entries) never blow a global tree cap and transferring a
    // folder submits its own fid/share_fid_token directly.
    std::string error;
    if(!appendQuarkShareFolder(tree,"0",QuarkShareRoot,session,cancel,error)) tree.error=error;
    return tree;
}

bool loadQuarkShareFolder(QuarkShareTree& tree, std::size_t folderIndex,
                          const std::string& session, std::string& error, const std::atomic<bool>* cancel) {
    if(folderIndex>=tree.nodes.size() || tree.nodes[folderIndex].entry.directory==false) return false;
    if(tree.nodes[folderIndex].expanded) return true;
    if(!validQuarkSession(session) || !validToken(tree.token)) { error="夸克会话无效，请重新登录"; return false; }
    if(!appendQuarkShareFolder(tree,tree.nodes[folderIndex].entry.fid,folderIndex,session,cancel,error)) return false;
    tree.nodes[folderIndex].expanded=true;
    return true;
}

std::string editQuarkFiles(const std::string& session,const std::string& operation,
    const std::vector<std::string>& ids,const std::string& value,const std::atomic<bool>* cancel){
    if(ids.empty() || std::any_of(ids.begin(),ids.end(),[](const auto& id){return !validCloudId(id)||id=="0";}))
        return "文件标识无效";
    Json payload;
    if(operation=="rename"){
        if(ids.size()!=1 || !validFileName(value) || value=="." || value==".." ||
           value.find_first_of("/\\")!=std::string::npos) return "新名称无效";
        payload={{"fid",ids.front()},{"file_name",value}};
    } else if(operation=="move" || operation=="delete"){
        payload={{"action_type",1},{"filelist",ids},{"exclude_fids",Json::array()}};
        if(operation=="move"){
            if(!validCloudId(value))return "目标目录无效";
            payload["to_pdir_fid"]=value;
        }
    } else return "未知操作";
    std::string body;long http=0;bool auth=false;
    if(!requestJson(session,"https://drive-pc.quark.cn/1/clouddrive/file/"+operation+"?pr=ucpro&fr=pc",
        true,payload.dump(),cancel,body,http,auth))return "夸克请求失败";
    auto envelope=parseEnvelope(body);
    return envelope.error;
}

QuarkSaveResult saveSelectedQuarkShare(const std::string& session,const QuarkShareTree& tree,
    const std::vector<bool>& selected,const std::string& destination,const std::atomic<bool>* cancel) {
    QuarkSaveResult out;
    out.toPdirFid=destination;
    if(!tree.error.empty() || selected.size()!=tree.nodes.size() || !validCloudId(tree.pwdId) ||
       !validQuarkSession(session) || !validCloudId(destination) || !validToken(tree.token)) {
        out.error="分享选择或目标目录无效";return out;
    }
    const bool entireShare=!selected.empty() && std::all_of(selected.begin(),selected.end(),[](bool picked){return picked;});
    std::vector<bool> any=selected, all=selected, hasChildren(selected.size(),false);
    for(std::size_t i=tree.nodes.size();i-->0;) {
        const auto parent=tree.nodes[i].parent;
        if(parent==QuarkShareRoot)continue;
        if(parent>=i){out.error="分享目录关系无效";return out;}
        if(!hasChildren[parent]) {any[parent]=false;all[parent]=true;hasChildren[parent]=true;}
        any[parent]=any[parent]||any[i];
        all[parent]=all[parent]&&all[i];
    }
    std::string body;
    long http=0;
    bool auth=false;
    auto save=[&](auto&& self,std::size_t parent,const std::string& target)->bool {
        if(cancel && cancel->load()){out.error="转存已取消";return false;}
        std::vector<std::size_t> children;
        std::set<std::string> names;
        for(std::size_t i=0;i<tree.nodes.size();++i) {
            if(!any[i] || tree.nodes[i].parent!=parent)continue;
            const auto& entry=tree.nodes[i].entry;
            if(!validFileName(entry.name) || entry.name.find_first_of("/\\")!=std::string::npos ||
               !names.insert(entry.name).second || (all[i] && !entireShare && !validToken(entry.shareFidToken))){
                out.error="所选条目名称重复或缺少转存授权";return false;
            }
            children.push_back(i);
        }
        if(children.empty()) {out.error="请至少选择一项";return false;}
        for(unsigned page=1;page<=CloudMaxPage;++page) {
            const auto existing=listQuarkFolder(session,target,page,cancel);
            if(!existing.ok()){out.error="无法检查目标目录，请重试";return false;}
            for(const auto& entry:existing.entries) if(names.count(entry.name)) {
                out.error="目标已有同名文件或文件夹，请更改保存目录";
                if(parent==QuarkShareRoot){
                    std::string lookupError;
                    auto candidates=collectQuarkDownloads(session,target,{names.begin(),names.end()},cancel,lookupError);
                    std::vector<std::string> paths(tree.nodes.size());
                    for(std::size_t n=0;n<tree.nodes.size();++n){
                        const auto& node=tree.nodes[n];
                        paths[n]=(node.parent==QuarkShareRoot?"":paths[node.parent]+"/")+node.entry.name;
                    }
                    std::vector<CloudEntry> matches;
                    std::set<std::size_t> found;
                    for(auto& file:candidates){
                        const auto path=(file.relativeDirectory.empty()?"":file.relativeDirectory+"/")+file.name;
                        for(std::size_t n=0;n<paths.size();++n){
                            if(!selected[n]) continue;
                            const auto& node=tree.nodes[n];
                            if((!node.entry.directory && paths[n]==path && node.entry.bytes==file.bytes) ||
                               (node.entry.directory && !node.expanded && path.rfind(paths[n]+"/",0)==0)){
                                matches.push_back(file);found.insert(n);break;
                            }
                        }
                    }
                    bool complete=!matches.empty();
                    for(std::size_t n=0;n<paths.size();++n)
                        if(selected[n] && (!tree.nodes[n].entry.directory || !tree.nodes[n].expanded) && !found.count(n))complete=false;
                    if(complete)out.existingFiles=std::move(matches);
                }
                return false;
            }
            if(!existing.hasNext)break;
            if(page==CloudMaxPage){out.error="目标目录太大，无法检查同名项";return false;}
        }
        std::vector<std::string> ids,tokens;
        const auto source=parent==QuarkShareRoot?"0":tree.nodes[parent].entry.fid;
        for(const auto i:children) {
            const auto& entry=tree.nodes[i].entry;
            if(parent==QuarkShareRoot)out.entryNames.push_back(entry.name);
            if(all[i]) {
                ids.push_back(entry.fid);
                tokens.push_back(entry.shareFidToken);
                continue;
            }
            const auto create=Json{{"pdir_fid",target},{"file_name",entry.name},
                {"dir_path",""},{"dir_init_lock",false}}.dump();
            constexpr auto endpoint="https://drive-pc.quark.cn/1/clouddrive/file?pr=ucpro&fr=pc";
            if(!requestJson(session,endpoint,true,create,cancel,body,http,auth)) {
                out.error="创建分享父目录失败";return false;
            }
            const auto envelope=parseEnvelope(body);
            std::string created;
            if(!envelope.ok() || !envelope.hasData ||
               !boundedText(envelope.data,"fid",created,128) || !validCloudId(created) ||
               created==target || created=="0"){
                out.error="夸克未确认新建的父目录";return false;
            }
            if(!self(self,i,created))return false;
        }
        const bool saveAll=entireShare && parent==QuarkShareRoot;
        if(saveAll) { ids.clear();tokens.clear(); }
        const auto submissions=saveAll?std::size_t(1):ids.size();
        for(std::size_t start=0;start<submissions;start+=100) {
            const auto end=std::min(ids.size(),start+100);
            const std::vector<std::string> batchIds(ids.begin()+start,ids.begin()+end);
            const std::vector<std::string> batchTokens(tokens.begin()+start,tokens.begin()+end);
            const auto payload=quarkShareSaveBody(tree.pwdId,tree.token,target,batchIds,batchTokens,source);
            if(payload.empty() || !requestJson(session,quarkShareSaveUrl(),true,payload,cancel,body,http,auth)){
                out.error="提交所选条目失败";return false;
            }
            const auto task=parseQuarkSaveSubmit(body);
            if(!task.ok()){out.error=task.error;return false;}
            bool done=false;
            for(unsigned retry=0;retry<60;++retry) {
                sleepPoll(cancel);
                if((cancel && cancel->load()) ||
                   !requestJson(session,quarkTaskUrl(task.taskId,retry),false,{},cancel,body,http,auth)){
                    out.error="无法确认所选条目已转存";return false;
                }
                QuarkSaveResult result;
                if(parseQuarkTaskStatus(body,result)){done=true;out.savedCount+=saveAll?children.size():batchIds.size();break;}
                if(!result.error.empty()){out.error=result.error;return false;}
            }
            if(!done){out.error="转存仍在进行，请在我的网盘查看";return false;}
        }
        return true;
    };
    if(!save(save,QuarkShareRoot,destination) && out.savedCount)
        out.error+="，部分条目已保存，请在我的网盘查看";
    return out;
}

std::vector<CloudEntry> collectQuarkDownloads(const std::string& session,const std::string& parent,
    const std::vector<std::string>& names,const std::atomic<bool>* cancel,std::string& error) {
    std::vector<CloudEntry> files;
    std::set<std::string> visited;
    auto walk=[&](auto&& self,const std::string& id,const std::string& prefix,unsigned depth)->bool {
        if(depth>8 || !visited.insert(id).second) return false;
        std::set<std::string> found;
        for(unsigned page=1;page<=CloudMaxPage;++page) {
            if(cancel && cancel->load())return false;
            auto result=listQuarkFolder(session,id,page,cancel);
            if(!result.ok()){error=result.error;return false;}
            for(auto& entry:result.entries) {
                if(depth==0 && std::find(names.begin(),names.end(),entry.name)==names.end())continue;
                if(!found.insert(entry.name).second || !validDownloadName(entry.name))return false;
                if(entry.directory) {
                    if(!self(self,entry.id,prefix.empty()?entry.name:prefix+"/"+entry.name,depth+1))
                        return false;
                } else {
                    if(files.size()>=32)return false;
                    entry.relativeDirectory=prefix;
                    files.push_back(std::move(entry));
                }
            }
            if(!result.hasNext) return depth!=0 || found.size()==names.size();
        }
        return false;
    };
    if(names.empty() || !walk(walk,parent,"",0)) {
        if(error.empty())error="无法完整读取下载文件夹，或超过 32 个文件";
        return {};
    }
    return files;
}

bool isInstallableCloudName(const std::string& name) {
    static constexpr const char* suffixes[] = {".nsp", ".nsz", ".xci", ".xcz", ".nro"};
    std::string lower = name;
    for (char& c : lower) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    for (const char* suffix : suffixes) {
        const auto len = std::char_traits<char>::length(suffix);
        if (lower.size() > len && lower.compare(lower.size() - len, len, suffix) == 0) return true;
    }
    return false;
}

std::vector<CloudEntry> collectQuarkInstallables(const std::string& session,
                                                 const std::string& toPdirFid,
                                                 const std::vector<std::string>& names,
                                                 const std::atomic<bool>* cancel,
                                                 std::string* error) {
    std::vector<CloudEntry> out;
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return out;
    };
    if (!validQuarkSession(session)) return fail("夸克未登录或会话无效，请先扫码登录");
    if (toPdirFid != "0" && !validCloudId(toPdirFid)) return fail("转存目标目录无效");
    if (cancel && cancel->load()) return fail("已取消");

    std::vector<CloudEntry> rootEntries;
    for (unsigned page = 1; page <= 5; ++page) {
        if (cancel && cancel->load()) return fail("已取消");
        const auto listing = listQuarkFolder(session, toPdirFid, page, cancel);
        if (!listing.ok()) return fail(listing.error.empty() ? "读取转存目录失败" : listing.error);
        for (const auto& e : listing.entries) rootEntries.push_back(e);
        if (!listing.hasNext) break;
    }
    const std::set<std::string> wanted(names.begin(), names.end());
    std::vector<CloudEntry> roots;
    for (const auto& e : rootEntries) if (wanted.empty() || wanted.count(e.name)) roots.push_back(e);
    if (!wanted.empty() && roots.empty())
        return fail("未在目标目录找到刚转存的文件，请到「我的网盘」手动选择安装");

    std::set<std::string> seenFiles, seenDirs;
    std::vector<std::pair<std::string, unsigned>> queue;
    for (const auto& e : roots) {
        if (e.directory) {
            if (validCloudId(e.id) && seenDirs.insert(e.id).second) queue.emplace_back(e.id, 1);
        } else if (isInstallableCloudName(e.name) && validCloudId(e.id) && seenFiles.insert(e.id).second) {
            out.push_back(e);
        }
    }
    while (!queue.empty() && out.size() < 32) {
        if (cancel && cancel->load()) return fail("已取消");
        const auto item = queue.front();
        queue.erase(queue.begin());
        if (item.second > 4) continue;
        const auto listing = listQuarkFolder(session, item.first, 1, cancel);
        if (!listing.ok()) {
            if (error) *error = "展开文件夹失败：" + listing.error;
            break;
        }
        for (const auto& e : listing.entries) {
            if (e.directory) {
                if (validCloudId(e.id) && seenDirs.insert(e.id).second && queue.size() < 128)
                    queue.emplace_back(e.id, item.second + 1);
            } else if (isInstallableCloudName(e.name) && validCloudId(e.id) && seenFiles.insert(e.id).second) {
                if (out.size() < 32) out.push_back(e);
            }
        }
    }
    return out;
}
}
