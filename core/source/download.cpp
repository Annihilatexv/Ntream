#include <ntream/download.hpp>
#include <ntream/cloud_auth.hpp>
#include <sys/select.h>
#include <curl/curl.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <limits>
#include <algorithm>
#include <string_view>

namespace ntream {
bool validDownloadName(const std::string& name) {
    if(name.empty()||name.size()>220||name.front()=='.'||name.front()==' '||name.back()=='.'||name.back()==' ')return false;
    for(std::size_t i=0;i<name.size();){
        const auto c=static_cast<unsigned char>(name[i++]);
        if(c<128){
            if(c<32||c==127||std::string("<>:\"/\\|?*").find(static_cast<char>(c))!=std::string::npos)return false;
            continue;
        }
        unsigned n=0;std::uint32_t cp=0,min=0;
        if(c>=0xc2&&c<=0xdf){n=1;cp=c&31;min=0x80;}
        else if(c>=0xe0&&c<=0xef){n=2;cp=c&15;min=0x800;}
        else if(c>=0xf0&&c<=0xf4){n=3;cp=c&7;min=0x10000;}
        else return false;
        if(n>name.size()-i)return false;
        for(unsigned j=0;j<n;++j){
            const auto d=static_cast<unsigned char>(name[i++]);if((d&0xc0)!=0x80)return false;
            cp=(cp<<6)|(d&63);
        }
        if(cp<min||cp>0x10ffff||(cp>=0xd800&&cp<=0xdfff)||(cp>=0x80&&cp<=0x9f)||
           (cp>=0x202a&&cp<=0x202e)||(cp>=0x2066&&cp<=0x2069))return false;
    }
    std::string lower=name;
    for(char& c:lower)if(c>='A'&&c<='Z')c=static_cast<char>(c+32);
    if(lower.size()>=12&&lower.compare(lower.size()-12,12,".ntream.part")==0)return false;
    const auto stem=lower.substr(0,lower.find('.'));
    if(stem=="con"||stem=="prn"||stem=="aux"||stem=="nul"||
       (stem.size()==4&&(stem.compare(0,3,"com")==0||stem.compare(0,3,"lpt")==0)&&stem[3]>='1'&&stem[3]<='9'))return false;
    return true;
}
bool validDownloadUrl(const std::string& url) {
    if (url.size() <= 8 || url.size() > 8192 || url.compare(0,8,"https://") != 0 ||
        url.find('#') != std::string::npos || url.find('\\') != std::string::npos) return false;
    for (unsigned char c : url) if (c <= 32 || c >= 127) return false;
    auto end = url.find_first_of("/?",8);
    if (end == std::string::npos) end = url.size();
    if(end<=8)return false;
    for(unsigned char c:url.substr(8,end-8))
        if(!((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='.'||c=='-'||c==':'||c=='['||c==']'))return false;
    return true;
}
namespace {
struct Writer {
    int fd;
    DownloadProgress& progress;
    std::uint64_t limit;
    std::uint64_t written = 0;
    long responses[12]{};
    std::size_t responseCount = 0;
    bool tooLarge = false, ioFailed = false, expectedKnown = false;
};
size_t recordResponse(char* data, size_t size, size_t count, void* opaque) {
    auto& writer = *static_cast<Writer*>(opaque);
    const auto bytes = size * count;
    if (bytes < 12 || writer.responseCount == 12) return bytes;
    const std::string_view line(data, bytes);
    if (line.substr(0, 5) != "HTTP/") return bytes;
    const auto space = line.find(' ');
    if (space == line.npos || bytes - space < 5) return bytes;
    long status = 0;
    for (std::size_t i = space + 1; i <= space + 3; ++i) {
        if (line[i] < '0' || line[i] > '9') return bytes;
        status = status * 10 + line[i] - '0';
    }
    writer.responses[writer.responseCount++] = status;
    return bytes;
}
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
    if (!w.expectedKnown && total > 0) {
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
static DownloadResult transferFile(const std::string& url,const std::string& directory,
    const std::string& name,DownloadProgress& progress,const std::string& caFile,std::uint64_t limit,
    const std::string* session,std::uint64_t expected) {
    progress.received.store(0); progress.total.store(session?expected:0);
    if (progress.cancel.load()) return {"Download cancelled"};
    if (!validDownloadUrl(url) || !validDownloadName(name) || directory.empty() ||
        directory.find('\0') != std::string::npos || caFile.find('\0') != std::string::npos ||
        limit == 0 || limit > MaxDownloadBytes) return {"Invalid HTTPS download or filename"};
    if(session&&(!validQuarkSession(*session)||expected>limit))return {"Invalid authorized session or file exceeds FAT32 limit"};
    const auto target = directory + "/" + name;
    const auto partial = target + ".ntream.part";
    if (!absent(target)) return {"Destination exists or is inaccessible"};
    const int fd = open(partial.c_str(),O_WRONLY|O_CREAT|O_EXCL,0600);
    if (fd < 0) return {"Cannot create temporary file; check SD or stale .ntream.part"};
    Writer writer{fd,progress,session?expected:limit};
    writer.expectedKnown=session!=nullptr;
    CURL* curl = curl_easy_init();
    CURLcode code = CURLE_FAILED_INIT;
    long status = 0;
    long redirects = 0;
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
        option(CURLOPT_FOLLOWLOCATION,session?1L:0L);
        if(session){
#if LIBCURL_VERSION_NUM >= 0x075500
            option(CURLOPT_REDIR_PROTOCOLS_STR,"https");
#else
            option(CURLOPT_REDIR_PROTOCOLS,static_cast<long>(CURLPROTO_HTTPS));
#endif
            option(CURLOPT_MAXREDIRS,5L);
            option(CURLOPT_BUFFERSIZE,64L * 1024L);
            option(CURLOPT_TCP_KEEPALIVE,1L);
            option(CURLOPT_REFERER,"https://pan.quark.cn/");
            option(CURLOPT_COOKIEFILE,"");
            std::size_t start=0;
            while(start<session->size()){
                const auto end=session->find('\n',start);
                const auto line=session->substr(start,end-start);
                option(CURLOPT_COOKIELIST,line.c_str());start=end+1;
            }
        }
        option(CURLOPT_SSL_VERIFYPEER,1L);
        option(CURLOPT_SSL_VERIFYHOST,2L);
        option(CURLOPT_FAILONERROR,1L);
        option(CURLOPT_NOSIGNAL,1L);
        option(CURLOPT_CONNECTTIMEOUT,session ? 20L : 15L);
        option(CURLOPT_LOW_SPEED_LIMIT,1L);
        option(CURLOPT_LOW_SPEED_TIME,session ? 60L : 45L);
        option(CURLOPT_MAXFILESIZE_LARGE,static_cast<curl_off_t>(limit));
        // Match the transfer request in Piz-liu/switch-cloud-quark (MIT).
        constexpr const char* kQuarkDriveUserAgent =
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
        "(KHTML, like Gecko) quark-cloud-drive/2.5.20 Chrome/100.0.4896.160 "
        "Electron/18.3.5.4-b478491100 Safari/537.36 Channel/pckk_other_ch";
        const auto hostEnd = url.find_first_of("/:?", 8);
        const auto host = std::string_view(url).substr(8, hostEnd - 8);
        const auto isQuark = host == "quark.cn" ||
            (host.size() > 9 && host.substr(host.size() - 9) == ".quark.cn");
        option(CURLOPT_USERAGENT,session && isQuark ? kQuarkDriveUserAgent : "Ntream/0.0.40");
        option(CURLOPT_HEADERFUNCTION,&recordResponse);
        option(CURLOPT_HEADERDATA,&writer);
        option(CURLOPT_WRITEFUNCTION,&receive);
        option(CURLOPT_WRITEDATA,&writer);
        option(CURLOPT_NOPROGRESS,0L);
        option(CURLOPT_XFERINFOFUNCTION,&transferProgress);
        option(CURLOPT_XFERINFODATA,&writer);
        if (!caFile.empty()) option(CURLOPT_CAINFO,caFile.c_str());
        code = setup == CURLE_OK ? curl_easy_perform(curl) : setup;
        curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status);
        curl_easy_getinfo(curl,CURLINFO_REDIRECT_COUNT,&redirects);
        curl_easy_cleanup(curl);
    }
    if (close(fd) != 0) writer.ioFailed = true;
    std::string error;
    if (progress.cancel.load()) error = "Download cancelled";
    else if (writer.tooLarge) error = session?"Download exceeds expected file size":"File exceeds FAT32-compatible limit";
    else if (code == CURLE_FILESIZE_EXCEEDED) error = "File exceeds FAT32-compatible limit";
    else if (writer.ioFailed) error = "SD write failed";
    else if (status != 0 && status != 200) error = "HTTP " + std::to_string(status);
    else if (code != CURLE_OK) error = curl_easy_strerror(code);
    else if (status != 200) error = "Unexpected HTTP response";
    else if (session && writer.written!=expected) error = "Downloaded size differs from cloud file";
    else if (progress.total.load() && progress.total.load() != writer.written) error = "Incomplete response";
    else if (!absent(target) || std::rename(partial.c_str(),target.c_str()) != 0) error = "Cannot publish file";
    if (!error.empty()) {
        std::remove(partial.c_str());
        if (session && !progress.cancel.load()) {
            const auto summary = " | transfer HTTP " + std::to_string(status) +
                " | redirects " + std::to_string(redirects) +
                " | curl " + std::to_string(static_cast<int>(code));
#ifdef NTREAM_SWITCH
            // Keep only the latest failed transfer. Never write request headers or URLs.
            if (auto* log = std::fopen("sdmc:/switch/Ntream/download-diagnostic.log", "w")) {
                std::fprintf(log, "Ntream 0.0.40%s\nResponse statuses:", summary.c_str());
                for (std::size_t i = 0; i < writer.responseCount; ++i)
                    std::fprintf(log, " %ld", writer.responses[i]);
                std::fprintf(log, "\nExpected bytes: %llu\nWritten bytes: %llu\n",
                    static_cast<unsigned long long>(expected),
                    static_cast<unsigned long long>(writer.written));
                std::fclose(log);
            }
#endif
            error += summary;
        }
        return {error};
    }
    progress.total.store(writer.written);
    return {};
}
DownloadResult downloadHttps(const std::string& url,const std::string& directory,
    const std::string& name,DownloadProgress& progress,const std::string& caFile,std::uint64_t limit) {
    return transferFile(url,directory,name,progress,caFile,limit,nullptr,0);
}
DownloadResult downloadAuthorizedHttps(const std::string& url,const std::string& directory,
    const std::string& name,DownloadProgress& progress,const std::string& session,
    std::uint64_t expectedBytes,const std::string& caFile) {
    return transferFile(url,directory,name,progress,caFile,MaxDownloadBytes,&session,expectedBytes);
}

}
