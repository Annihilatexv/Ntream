#include <ntream/download.hpp>
#include <sys/select.h>
#include <curl/curl.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <limits>
#include <algorithm>

namespace ntream {
bool validDownloadName(const std::string& name) {
    if (name.empty() || name.size() > 128 || name.front() == '.' || name.front() == ' ' ||
        name.back() == '.' || name.back() == ' ') return false;
    for (unsigned char c : name)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' || c == ' ')) return false;
    std::string lower = name;
    for (char& c : lower) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    constexpr const char* suffix = ".ntream.part";
    return lower.size() < 12 || lower.compare(lower.size()-12,12,suffix) != 0;
}
bool validDownloadUrl(const std::string& url) {
    if (url.size() <= 8 || url.size() > 2048 || url.compare(0,8,"https://") != 0 ||
        url.find('#') != std::string::npos || url.find('\\') != std::string::npos) return false;
    for (unsigned char c : url) if (c <= 32 || c >= 127) return false;
    auto end = url.find_first_of("/?",8);
    if (end == std::string::npos) end = url.size();
    return end > 8 && url.substr(8,end-8).find('@') == std::string::npos;
}
namespace {
struct Writer {
    int fd;
    DownloadProgress& progress;
    std::uint64_t limit;
    std::uint64_t written = 0;
    bool tooLarge = false, ioFailed = false;
};
size_t receive(char* data, size_t size, size_t count, void* opaque) {
    auto& w = *static_cast<Writer*>(opaque);
    if (w.progress.cancel.load(std::memory_order_relaxed)) return 0;
    if (size && count > std::numeric_limits<size_t>::max()/size) return 0;
    const auto bytes = size*count;
    if (bytes > w.limit-w.written) { w.tooLarge = true; return 0; }
    size_t offset=0;
    while (offset<bytes) {
        if (w.progress.cancel.load(std::memory_order_relaxed)) return 0;
        const auto n = write(w.fd,data+offset,bytes-offset);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) {w.ioFailed=true;return 0;}
        offset+=static_cast<size_t>(n);
        w.written+=static_cast<std::uint64_t>(n);
        w.progress.received.store(w.written,std::memory_order_relaxed);
    }
    return bytes;
}
int transferProgress(void* opaque, curl_off_t total, curl_off_t, curl_off_t, curl_off_t) {
    auto& w = *static_cast<Writer*>(opaque);
    if (total > 0) {
        w.progress.total.store(static_cast<std::uint64_t>(total),std::memory_order_relaxed);
        if (static_cast<std::uint64_t>(total) > w.limit) { w.tooLarge = true; return 1; }
    }
    return w.progress.cancel.load(std::memory_order_relaxed) ? 1 : 0;
}
bool absent(const std::string& path) {
    struct stat s{};
    return stat(path.c_str(),&s) != 0 && errno == ENOENT;
}
}
DownloadResult downloadHttps(const std::string& url,const std::string& directory,
    const std::string& name,DownloadProgress& progress,const std::string& caFile,std::uint64_t limit) {
    progress.received.store(0); progress.total.store(0);
    if (progress.cancel.load()) return {"Download cancelled"};
    if (!validDownloadUrl(url) || !validDownloadName(name) || directory.empty() ||
        directory.find('\0') != std::string::npos || caFile.find('\0') != std::string::npos ||
        limit == 0 || limit > MaxDownloadBytes) return {"Invalid HTTPS download or filename"};
    const auto target = directory + "/" + name;
    const auto partial = target + ".ntream.part";
    if (!absent(target)) return {"Destination exists or is inaccessible"};
    const int fd = open(partial.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
    if (fd < 0) return {"Cannot create temporary file; check SD or stale .ntream.part"};
    Writer writer{fd,progress,limit};
    CURL* curl = curl_easy_init();
    CURLcode code = CURLE_FAILED_INIT;
    long status = 0;
    if (curl) {
        CURLcode setup = CURLE_OK;
        auto option = [&](CURLoption key, auto value) {
            if (setup == CURLE_OK) setup = curl_easy_setopt(curl,key,value);
        };
        option(CURLOPT_URL,url.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
        option(CURLOPT_PROTOCOLS_STR,"https");
#else
        option(CURLOPT_PROTOCOLS,static_cast<long>(CURLPROTO_HTTPS));
#endif
        option(CURLOPT_FOLLOWLOCATION,0L);
        option(CURLOPT_SSL_VERIFYPEER,1L);
        option(CURLOPT_SSL_VERIFYHOST,2L);
        option(CURLOPT_FAILONERROR,1L);
        option(CURLOPT_NOSIGNAL,1L);
        option(CURLOPT_CONNECTTIMEOUT,15L);
        option(CURLOPT_LOW_SPEED_LIMIT,1L);
        option(CURLOPT_LOW_SPEED_TIME,45L);
        option(CURLOPT_MAXFILESIZE_LARGE,static_cast<curl_off_t>(limit));
        option(CURLOPT_USERAGENT,"Ntream/0.0.27");
        option(CURLOPT_WRITEFUNCTION,&receive);
        option(CURLOPT_WRITEDATA,&writer);
        option(CURLOPT_NOPROGRESS,0L);
        option(CURLOPT_XFERINFOFUNCTION,&transferProgress);
        option(CURLOPT_XFERINFODATA,&writer);
        if (!caFile.empty()) option(CURLOPT_CAINFO,caFile.c_str());
        code = setup == CURLE_OK ? curl_easy_perform(curl) : setup;
        curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status);
        curl_easy_cleanup(curl);
    }
    if (close(fd) != 0) writer.ioFailed = true;
    std::string error;
    if (progress.cancel.load()) error = "Download cancelled";
    else if (writer.tooLarge || code == CURLE_FILESIZE_EXCEEDED) error = "File exceeds FAT32-compatible limit";
    else if (writer.ioFailed) error = "SD write failed";
    else if (status != 0 && status != 200) error = "HTTP " + std::to_string(status);
    else if (code != CURLE_OK) error = curl_easy_strerror(code);
    else if (status != 200) error = "Unexpected HTTP response";
    else if (progress.total.load() && progress.total.load() != writer.written) error = "Incomplete response";
    else if (!absent(target) || std::rename(partial.c_str(),target.c_str()) != 0) error = "Cannot publish file";
    if (!error.empty()) { std::remove(partial.c_str()); return {error}; }
    progress.total.store(writer.written);
    return {};
}
}
