#include <ntream/http.hpp>
#ifdef NTREAM_SWITCH
#include <switch.h>
#endif
#include <sys/select.h>
#include <curl/curl.h>
#include <algorithm>
#include <cctype>
#include <limits>

namespace ntream {
namespace {
// Some currently served chains (Let's Encrypt "gen Y" roots) are not yet part
// of older Switch system trust stores, so those hosts fail at TLS handshake.
// These bundled roots are the official ISRG self-signed certificates from
// https://letsencrypt.org/certificates/. They are only used for the exact
// public hosts listed below, never for accounts, sharing or generic browsing.
// Peer and hostname verification remain enabled in every case.
constexpr const char* BundledRootGamer520 = "romfs:/gamer520-root-yr.pem";  // ISRG Root YR
constexpr const char* BundledRootQrServer = "romfs:/qrserver-root-ye.pem";  // ISRG Root YE
constexpr const char* KnownHostGamer520 = "https://www.gamer520.com/";
constexpr const char* KnownHostQrServer = "https://api.qrserver.com/";
bool hostMatches(const std::string& url, const char* prefix) {
    const auto len = std::char_traits<char>::length(prefix);
    return url.size() > len && url.compare(0, len, prefix) == 0;
}
}
std::string bundledCaFileForUrl(const std::string& url) {
    if (hostMatches(url, KnownHostGamer520)) return BundledRootGamer520;
    if (hostMatches(url, KnownHostQrServer)) return BundledRootQrServer;
    return {};
}
namespace {
int progress(void* opaque, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return static_cast<const std::atomic<bool>*>(opaque)->load(std::memory_order_relaxed) ? 1 : 0;
}
struct Buffer { std::string data; std::size_t limit; bool exceeded = false; };
std::size_t receive(char* data, std::size_t size, std::size_t count, void* opaque) {
    auto& buffer = *static_cast<Buffer*>(opaque);
    if (size && count > std::numeric_limits<std::size_t>::max() / size) return 0;
    const auto bytes = size * count;
    if (bytes > buffer.limit - buffer.data.size()) { buffer.exceeded = true; return 0; }
    try { buffer.data.append(data, bytes); } catch (...) { return 0; }
    return bytes;
}
}
bool initializeHttp() { return curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK; }
void shutdownHttp() { curl_global_cleanup(); }
HttpResponse httpsGet(const std::string& url, const std::string& caFile, std::size_t limit, bool followImageRedirects, const std::atomic<bool>* cancel) {
    HttpResponse result;
    if (cancel && cancel->load(std::memory_order_relaxed)) { result.error = "Request cancelled"; return result; }
    if (url.compare(0, 8, "https://") != 0 || url.find('\0') != std::string::npos ||
        caFile.find('\0') != std::string::npos) {
        result.error = "Invalid HTTPS request";
        return result;
    }
    CURL* handle = curl_easy_init();
    if (!handle) { result.error = "HTTP allocation failed"; return result; }
    Buffer buffer{{}, limit};
    CURLcode setup = CURLE_OK;
    auto option = [&](CURLoption key, auto value) {
        if (setup == CURLE_OK) setup = curl_easy_setopt(handle, key, value);
    };
    option(CURLOPT_URL, url.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
    option(CURLOPT_PROTOCOLS_STR, "https");
#else
    option(CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
#endif
    if (followImageRedirects) {
#if LIBCURL_VERSION_NUM >= 0x075500
        option(CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
        option(CURLOPT_REDIR_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
#endif
        option(CURLOPT_MAXREDIRS, 4L);
        option(CURLOPT_FOLLOWLOCATION, 1L);
    }
    option(CURLOPT_SSL_VERIFYPEER, 1L);
    option(CURLOPT_SSL_VERIFYHOST, 2L);
    option(CURLOPT_CONNECTTIMEOUT, followImageRedirects ? 5L : 10L);
    option(CURLOPT_TIMEOUT, followImageRedirects ? 12L : 20L);
    if (cancel) {
        option(CURLOPT_NOPROGRESS, 0L);
        option(CURLOPT_XFERINFOFUNCTION, &progress);
        option(CURLOPT_XFERINFODATA, const_cast<std::atomic<bool>*>(cancel));
    }
    option(CURLOPT_NOSIGNAL, 1L);
    if (!followImageRedirects) option(CURLOPT_ACCEPT_ENCODING, "");
    option(CURLOPT_USERAGENT, "Ntream/0.0.72");
    option(CURLOPT_WRITEFUNCTION, &receive);
    option(CURLOPT_WRITEDATA, &buffer);
    // A caller-provided store wins; otherwise use a bundled root for the few
    // public hosts whose chain is missing from the Switch system trust store.
    const auto bundled = caFile.empty() ? bundledCaFileForUrl(url) : std::string{};
    if (!caFile.empty()) option(CURLOPT_CAINFO, caFile.c_str());
    else if (!bundled.empty()) option(CURLOPT_CAINFO, bundled.c_str());
    const auto code = setup == CURLE_OK ? curl_easy_perform(handle) : setup;
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &result.status);
    char* contentType=nullptr;
    if(curl_easy_getinfo(handle,CURLINFO_CONTENT_TYPE,&contentType)==CURLE_OK && contentType) {
        std::string mime(contentType);
        mime.resize(std::min(mime.size(),mime.find(';')));
        while(!mime.empty() && std::isspace(static_cast<unsigned char>(mime.back()))) mime.pop_back();
        const auto begin=mime.find_first_not_of(" \t");
        if(begin!=std::string::npos) mime.erase(0,begin);
        std::transform(mime.begin(),mime.end(),mime.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
        result.mediaKind=(mime=="text/html" || mime=="application/xhtml+xml")?"html":
            (mime=="application/json" || (mime.size()>5 && mime.compare(mime.size()-5,5,"+json")==0))?"json":
            mime.compare(0,6,"image/")==0?"image":mime=="text/plain"?"text":"other";
    }
    if (code != CURLE_OK) {
        result.error = buffer.exceeded ? "Response exceeds limit" : curl_easy_strerror(code);
    } else if (result.status < 200 || result.status >= 300) {
        result.error = "HTTP request unsuccessful";
    }
    if (result.error.empty()) result.body = std::move(buffer.data);
    curl_easy_cleanup(handle);
    return result;
}
}
