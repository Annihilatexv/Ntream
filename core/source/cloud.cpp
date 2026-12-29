#include <ntream/cloud.hpp>
#include <ntream/cloud_auth.hpp>
#include <ntream/download.hpp>
#include <ctime>
#include <memory>
#include <nlohmann/json.hpp>
#include <sys/select.h>
#include <curl/curl.h>
#include <algorithm>
#include <limits>
#include <set>

namespace ntream {
namespace {
using Json = nlohmann::json;
constexpr std::size_t responseLimit = 2 * 1024 * 1024;
CloudPage failed(const char* error, bool auth = false) {
    CloudPage page; page.error = error; page.authRejected = auth; return page;
}
bool asciiId(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '-';
}
bool number(const Json& value, std::uint64_t& out) {
    if (value.is_number_unsigned()) { out = value.get<std::uint64_t>(); return true; }
    if (!value.is_number_integer()) return false;
    const auto n = value.get<std::int64_t>();
    if (n < 0) return false;
    out = static_cast<std::uint64_t>(n); return true;
}
bool stringField(const Json& value, const char* key, std::string& out) {
    const auto it = value.find(key);
    if (it == value.end() || !it->is_string()) return false;
    out = it->get<std::string>(); return true;
}
bool validName(const std::string& name) {
    if (name.empty() || name.size() > 512 || name == "." || name == "..") return false;
    for (unsigned char c : name) if (c < 32 || c == 127) return false;
    return true;
}
struct Buffer { std::string data; bool exceeded = false; };
std::size_t receive(char* p, std::size_t size, std::size_t count, void* opaque) {
    auto& b = *static_cast<Buffer*>(opaque);
    if (size && count > std::numeric_limits<std::size_t>::max()/size) return 0;
    const auto bytes = size*count;
    if (bytes > responseLimit-b.data.size()) { b.exceeded = true; return 0; }
    try { b.data.append(p,bytes); } catch (...) { return 0; }
    return bytes;
}
int progress(void* p, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return static_cast<const std::atomic<bool>*>(p)->load(std::memory_order_relaxed) ? 1 : 0;
}
}
bool validCloudCookie(const std::string& cookie) {
    if (cookie.empty() || cookie.size() > 8192) return false;
    for (unsigned char c : cookie) if (c < 32 || c > 126) return false;
    std::size_t begin = 0;
    unsigned pairs = 0;
    while (begin < cookie.size()) {
        const auto end = cookie.find(';', begin);
        const auto stop = end == std::string::npos ? cookie.size() : end;
        while (begin < stop && cookie[begin]==' ') ++begin;
        if (begin == stop) return false;
        const auto eq = cookie.find('=',begin);
        if (eq == std::string::npos || eq >= stop || eq == begin) return false;
        for (auto i=begin; i<eq; ++i) {
            const auto c = cookie[i];
            if (!asciiId(c) && c!='.' && c!='~' && c!='%' && c!='+') return false;
        }
        ++pairs;
        if (end == std::string::npos) break;
        begin = end+1;
    }
    return pairs > 0;
}
bool validCloudId(const std::string& id) {
    return !id.empty() && id.size() <= 128 && std::all_of(id.begin(),id.end(),asciiId);
}
// Endpoint/field layout observed in switch-cloud-quark (Piz, MIT, pinned commit
// 992ca330c2d99729abedbfeef9f672c40e8d14fa). No browser impersonation or TLS downgrade.
std::string quarkListUrl(const std::string& id, unsigned page,int sort) {
    static const char* order[]={"file_name%3Aasc","file_name%3Adesc","size%3Adesc","size%3Aasc"};
    if(sort<0 || sort>3)return {};
    if (!validCloudId(id) || !page || page > CloudMaxPage) return {};
    return "https://drive-pc.quark.cn/1/clouddrive/file/sort?pr=ucpro&fr=pc&uc_param_str=&pdir_fid="+id+
        "&_page="+std::to_string(page)+"&_size="+std::to_string(CloudPageSize)+
        "&_fetch_total=1&_fetch_sub_dirs=0&_sort=file_type%3Aasc%2C"+order[sort];
}
CloudPage parseQuarkPage(const std::string& body, unsigned page) {
    if (!page || page > CloudMaxPage || body.size() > responseLimit) return failed("Invalid directory response");
    try {
        const auto doc = Json::parse(body,nullptr,false);
        if (!doc.is_object()) return failed("Invalid directory JSON");
        const auto status = doc.find("status"), code = doc.find("code");
        std::uint64_t s=0,c=0;
        if (status==doc.end() || code==doc.end() || !number(*status,s) || !number(*code,c))
            return failed("Unrecognized service response");
        if (s==401 || s==403 || c==401 || c==403) return failed("Account authorization rejected",true);
        if (s!=200 || c!=0) return failed("Service refused directory request");
        const auto data=doc.find("data");
        if (data==doc.end() || !data->is_object()) return failed("Directory data missing");
        const auto list=data->find("list");
        if (list==data->end() || !list->is_array() || list->size()>CloudPageSize)
            return failed("Invalid directory list");
        CloudPage out;
        std::set<std::string> ids;
        for (const auto& item:*list) {
            CloudEntry e;
            if (!item.is_object() || !stringField(item,"fid",e.id) || !validCloudId(e.id) ||
                (!stringField(item,"file_name",e.name) && !stringField(item,"name",e.name)) ||
                !validName(e.name) || !ids.insert(e.id).second)
                return failed("Invalid directory entry");
            const auto dir=item.find("dir");
            if (dir!=item.end() && dir->is_boolean()) e.directory=dir->get<bool>();
            else {
                std::uint64_t n=0;
                if (dir!=item.end() && number(*dir,n) && n<=1) e.directory=n==1;
                else {
                    std::string category;
                    if (!stringField(item,"obj_category",category) && !stringField(item,"file_type",category))
                        return failed("Unknown file type");
                    if (category=="folder") e.directory=true;
                    else if (category!="file") return failed("Unknown file type");
                }
            }
            auto size=item.find("size");
            if (size==item.end()) size=item.find("file_size");
            if (size!=item.end() && !number(*size,e.bytes)) return failed("Invalid file size");
            if (size==item.end() && !e.directory) return failed("File size missing");
            for(const char* field:{"updated_at","modified_at"}){
                std::uint64_t stamp=0;
                if(!item.contains(field)||!number(item[field],stamp))continue;
                if(stamp>=100000000000ULL)stamp/=1000;
                if(stamp>=946684800 && stamp<4102444800ULL){e.modified=stamp;break;}
            }
            out.entries.push_back(std::move(e));
        }
        out.hasNext = list->size()==CloudPageSize;
        const auto total=data->find("total");
        std::uint64_t count=0;
        if (total!=data->end() && number(*total,count) && count>0)
            out.hasNext = !list->empty() && static_cast<std::uint64_t>(page)*CloudPageSize<count;
        if (page==CloudMaxPage) out.hasNext=false;
        return out;
    } catch (...) { return failed("Invalid directory response"); }
}
static CloudPage readCloud(const std::string& session,const std::string& url,
                           const std::atomic<bool>* cancel,std::string& body){
    if (url.empty() || !validQuarkSession(session)) return failed("Invalid session or directory");
    if (cancel && cancel->load()) return failed("Request cancelled");
    CURL* h=curl_easy_init();
    if (!h) return failed("HTTP allocation failed");
    Buffer b;
    CURLcode setup=CURLE_OK;
    auto option=[&](CURLoption k,auto v){if(setup==CURLE_OK) setup=curl_easy_setopt(h,k,v);};
    option(CURLOPT_URL,url.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
    option(CURLOPT_PROTOCOLS_STR,"https");
#else
    option(CURLOPT_PROTOCOLS,static_cast<long>(CURLPROTO_HTTPS));
#endif
    option(CURLOPT_COOKIEFILE,"");
    std::size_t start=0;
    while(start<session.size()){
        const auto end=session.find('\n',start);
        const auto line=session.substr(start,end-start);
        option(CURLOPT_COOKIELIST,line.c_str());
        start=end+1;
    }
    option(CURLOPT_SSL_VERIFYPEER,1L);option(CURLOPT_SSL_VERIFYHOST,2L);
    option(CURLOPT_FOLLOWLOCATION,0L);option(CURLOPT_CONNECTTIMEOUT,10L);option(CURLOPT_TIMEOUT,20L);
    option(CURLOPT_NOSIGNAL,1L);option(CURLOPT_ACCEPT_ENCODING,"");
    option(CURLOPT_USERAGENT,"Ntream/0.4.13");
    option(CURLOPT_WRITEFUNCTION,&receive);option(CURLOPT_WRITEDATA,&b);
    if(cancel){option(CURLOPT_NOPROGRESS,0L);option(CURLOPT_XFERINFOFUNCTION,&progress);
        option(CURLOPT_XFERINFODATA,const_cast<std::atomic<bool>*>(cancel));}
    const auto result=setup==CURLE_OK?curl_easy_perform(h):setup;
    long status=0;curl_easy_getinfo(h,CURLINFO_RESPONSE_CODE,&status);
    curl_easy_cleanup(h);
    if (cancel && cancel->load()) return failed("Request cancelled");
    if (result!=CURLE_OK) return failed(b.exceeded?"Directory response too large":"HTTPS directory request failed");
    if (status==401 || status==403) return failed("Account authorization rejected",true);
    if (status!=200) return failed("Directory HTTP request rejected");
    body=std::move(b.data);return {};
}
void ensureSizeOrder(CloudPage& page,int sort){
    if(sort!=2 && sort!=3)return;
    const auto before=[sort](const CloudEntry& a,const CloudEntry& b){
        if(a.directory!=b.directory)return a.directory;
        return !a.directory && (sort==2?a.bytes>b.bytes:a.bytes<b.bytes);
    };
    if(!std::is_sorted(page.entries.begin(),page.entries.end(),before)){
        std::stable_sort(page.entries.begin(),page.entries.end(),before);
        page.localSizeSort=true;
    }
}
CloudPage listQuarkFolder(const std::string& session,const std::string& id,unsigned page,
                          const std::atomic<bool>* cancel,int sort){
    std::string body;
    auto response=readCloud(session,quarkListUrl(id,page,sort),cancel,body);
    if(!response.ok())return response;
    auto result=parseQuarkPage(body,page);
    ensureSizeOrder(result,sort);
    return result;
}
CloudProfile loadCloudProfile(const std::string& session,const std::atomic<bool>* cancel){
    std::string info,capacity;
    readCloud(session,"https://pan.quark.cn/1/clouddrive/member?pr=ucpro&fr=pc",cancel,capacity);
    readCloud(session,"https://pan.quark.cn/account/info?fr=pc&platform=pc",cancel,info);
    return parseCloudProfile(info,capacity);
}
CloudProfile parseCloudProfile(const std::string& info,const std::string& capacity){
    CloudProfile out;
    for(const auto* body:{&info,&capacity}){
        const auto root=Json::parse(*body,nullptr,false);
        if(!root.is_object()||!root.contains("data")||!root["data"].is_object())continue;
        const auto& d=root["data"];
        std::string value;
        if(stringField(d,"nickname",value)&&validName(value))out.name=value;
        for(auto key:{"avatar_url","avatar","iconUrl","icon_url","avatarUrl"}){
            if(!stringField(d,key,value)||value.size()>1024||value.find_first_of("@\\\r\n ")!=value.npos)continue;
            if(value.rfind("https://",0)!=0)continue;
            auto host=value.substr(8,value.find('/',8)-8);
            for(std::string suffix:{".quark.cn",".uc.cn",".ucweb.com",".alicdn.com"})
                if(host.size()>suffix.size() && host.compare(host.size()-suffix.size(),suffix.size(),suffix)==0)out.avatar=value;
        }
        std::uint64_t total=0,used=0;
        if(d.contains("total_capacity")&&d.contains("use_capacity")&&number(d["total_capacity"],total)&&
            number(d["use_capacity"],used)&&total&&used<=total){out.total=total;out.used=used;}
    }
    return out;
}
// Recognize only the observed numeric service code and a strictly bounded
// numeric size-limit message. Do not surface raw server messages or URLs.
static std::string downloadLimitHint(const Json& doc) {
    const auto code=doc.find("code");
    if(code==doc.end()||!code->is_number_integer()||*code!=23018)return {};
    for(const char* key:{"message","msg"}){
        const auto msg=doc.find(key);
        if(msg==doc.end()||!msg->is_string())continue;
        const auto text=msg->get<std::string>();
        const std::string prefix="download file size limit[";
        if(text.size()<=prefix.size()+1||text.size()>prefix.size()+13||
           text.compare(0,prefix.size(),prefix)!=0||text.back()!=']')continue;
        const auto digits=text.substr(prefix.size(),text.size()-prefix.size()-1);
        if(digits.empty()||digits.size()>12||
           !std::all_of(digits.begin(),digits.end(),[](char c){return c>='0'&&c<='9';}))continue;
        const auto n=std::stoull(digits);
        if(n==0)continue;
        if(n%(1024ULL*1024)==0)return "夸克下载大小限制："+std::to_string(n/(1024ULL*1024))+" MiB (23018)";
        return "夸克下载大小限制："+std::to_string(n)+" B (23018)";
    }
    return "夸克下载通道受限 (23018)，可能超出文件大小限制";
}
std::string quarkDownloadHttpError(long http,const std::string& body) {
    std::string out="授权 HTTP "+std::to_string(http);
    if(body.size()>responseLimit)return out+" / 响应超限";
    try {
        const auto doc=Json::parse(body,nullptr,false);
        if(!doc.is_object())return out+" / 非 JSON";
        const auto hint=downloadLimitHint(doc);
        if(!hint.empty())return hint+" / HTTP "+std::to_string(http);
        for(const char* key:{"status","code"}){
            const auto it=doc.find(key);
            if(it!=doc.end()&&it->is_number_integer()){
                const std::string n=it->dump();
                if(n.size()<=12)out+=" / "+std::string(key)+" "+n;
            }
        }
    }catch(...){}
    return out;
}
CloudDownloadGrant parseQuarkDownload(const std::string& body,const std::string& id,std::uint64_t expectedBytes) {
    if(!validCloudId(id)||body.size()>responseLimit)return {{},"Invalid download authorization response"};
    try {
        const auto doc=Json::parse(body,nullptr,false);
        if(!doc.is_object())return {{},"Invalid download authorization JSON"};
        const auto status=doc.find("status"),code=doc.find("code");
        std::uint64_t s=0,c=0;
        if(status==doc.end()||code==doc.end()||!number(*status,s)||!number(*code,c))
            return {{},"Unrecognized download authorization response"};
        if(s!=200||c!=0){
            const auto hint=downloadLimitHint(doc);
            return {{},hint.empty()?"Download authorization refused (status "+std::to_string(s)+", code "+std::to_string(c)+")":hint};
        }
        const auto data=doc.find("data");
        if(data==doc.end())return {{},"Download authorization missing"};
        const Json* item=&*data;
        if(data->is_array()){
            if(data->size()!=1)return {{},"Ambiguous download authorization"};
            item=&(*data)[0];
        }
        if(!item->is_object())return {{},"Invalid download authorization item"};
        auto fid=item->find("fid");
        if(fid!=item->end()&&(!fid->is_string()||fid->get<std::string>()!=id))
            return {{},"Download authorization file differs"};
        auto size=item->find("size");
        if(size!=item->end()){
            std::uint64_t n=0;
            if(!number(*size,n)||n!=expectedBytes)return {{},"Cloud file size changed; refresh and add again"};
        }
        std::string url;
        if(!stringField(*item,"download_url",url)||!validDownloadUrl(url))
            return {{},"No valid HTTPS download address"};
        return {std::move(url),{}};
    }catch(...){return {{},"Invalid download authorization response"};}
}
CloudDownloadGrant requestQuarkDownload(const std::string& session,const CloudEntry& entry,
                                        const std::atomic<bool>* cancel) {
    if(!validQuarkSession(session)||entry.directory||!validCloudId(entry.id)||entry.bytes>MaxDownloadBytes)
        return {{},"Invalid download session or file"};
    if(cancel&&cancel->load())return {{},"Download cancelled"};
    // Single-file authorization protocol from Piz's MIT reference, pinned 992ca33.
    const std::string url="https://drive.quark.cn/1/clouddrive/file/download?entry=ft&fr=pc&pr=ucpro&uc_param_str=&__t="+
        std::to_string(static_cast<long long>(std::time(nullptr))*1000LL);
    const std::string body="{\"fids\":[\""+entry.id+"\"]}";
    std::unique_ptr<CURL,decltype(&curl_easy_cleanup)> h(curl_easy_init(),curl_easy_cleanup);
    if(!h)return {{},"HTTP allocation failed"};
    curl_slist* headers=curl_slist_append(nullptr,"Content-Type: application/json;charset=UTF-8");
    if(!headers)return {{},"HTTP allocation failed"};
    // Match the documented web API request context in the pinned reference,
    // retaining Ntream's own UA and the original cookie domains.
    for(const char* header:{"Accept: application/json, text/plain, */*",
        "Accept-Language: zh-CN,zh;q=0.9,en;q=0.8",
        "Origin: https://pan.quark.cn","Referer: https://pan.quark.cn/"}){
        auto* next=curl_slist_append(headers,header);
        if(!next){curl_slist_free_all(headers);return {{},"HTTP allocation failed"};}
        headers=next;
    }
    std::unique_ptr<curl_slist,decltype(&curl_slist_free_all)> guard(headers,curl_slist_free_all);
    Buffer b;CURLcode setup=CURLE_OK;
    auto option=[&](CURLoption k,auto v){if(setup==CURLE_OK)setup=curl_easy_setopt(h.get(),k,v);};
    option(CURLOPT_URL,url.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
    option(CURLOPT_PROTOCOLS_STR,"https");
#else
    option(CURLOPT_PROTOCOLS,static_cast<long>(CURLPROTO_HTTPS));
#endif
    option(CURLOPT_HTTPHEADER,guard.get());
    option(CURLOPT_POST,1L);option(CURLOPT_POSTFIELDS,body.c_str());option(CURLOPT_POSTFIELDSIZE,static_cast<long>(body.size()));
    option(CURLOPT_COOKIEFILE,"");
    std::size_t start=0;
    while(start<session.size()){
        const auto end=session.find('\n',start);
        const auto line=session.substr(start,end-start);
        option(CURLOPT_COOKIELIST,line.c_str());start=end+1;
    }
    option(CURLOPT_SSL_VERIFYPEER,1L);option(CURLOPT_SSL_VERIFYHOST,2L);
    option(CURLOPT_FOLLOWLOCATION,0L);option(CURLOPT_CONNECTTIMEOUT,10L);option(CURLOPT_TIMEOUT,20L);
    option(CURLOPT_NOSIGNAL,1L);option(CURLOPT_ACCEPT_ENCODING,"");
    // Match the authorization request in Piz-liu/switch-cloud-quark (MIT).
    constexpr const char* kQuarkDriveUserAgent =
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
        "(KHTML, like Gecko) quark-cloud-drive/2.5.20 Chrome/100.0.5496.160 "
        "Electron/18.3.5.4-b478491100 Safari/537.36 Channel/pckk_other_ch";
    option(CURLOPT_USERAGENT,kQuarkDriveUserAgent);
    option(CURLOPT_WRITEFUNCTION,&receive);option(CURLOPT_WRITEDATA,&b);
    if(cancel){option(CURLOPT_NOPROGRESS,0L);option(CURLOPT_XFERINFOFUNCTION,&progress);
        option(CURLOPT_XFERINFODATA,const_cast<std::atomic<bool>*>(cancel));}
    const auto rc=setup==CURLE_OK?curl_easy_perform(h.get()):setup;
    long status=0;curl_easy_getinfo(h.get(),CURLINFO_RESPONSE_CODE,&status);
    if(cancel&&cancel->load())return {{},"Download cancelled"};
    if(rc!=CURLE_OK)return {{},b.exceeded?"Download authorization response too large":"HTTPS download authorization failed"};
    if(status!=200)return {{},quarkDownloadHttpError(status,b.data)};
    auto grant=parseQuarkDownload(b.data,entry.id,entry.bytes);
    if(!grant.ok())return grant;
    curl_slist* cookies=nullptr;
    if(curl_easy_getinfo(h.get(),CURLINFO_COOKIELIST,&cookies)!=CURLE_OK)return {{},"Cannot read authorization session"};
    std::unique_ptr<curl_slist,decltype(&curl_slist_free_all)> jar(cookies,curl_slist_free_all);
    std::vector<std::string> records;
    for(auto* node=cookies;node;node=node->next)if(node->data)records.emplace_back(node->data);
    grant.session=filterQuarkSession(records);
    if(!validQuarkSession(grant.session))return {{},"Authorization session unavailable"};
    return grant;
}

}
