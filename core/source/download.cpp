#include <ntream/download.hpp>
#include <ntream/resume_state.hpp>
#include <ntream/cloud_auth.hpp>
#include <sys/select.h>
#include <curl/curl.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <limits>
#include <algorithm>
#include <string_view>
#include <chrono>
#include <array>
#include <vector>
#include <memory>
#include <fstream>
#ifdef NTREAM_SWITCH
#include <sys/socket.h>
#include <switch.h>
// newlib hides ftruncate behind _POSIX_C_SOURCE even though libnx's devoptab
// implements ftruncate_r via fsFileSetSize. Declare it explicitly for Switch.
extern "C" int ftruncate(int fd, off_t length);
#endif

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
// Some SD drivers reject long multilingual directory components. Preserve
// the hierarchy and use an ASCII label only after the original mkdir fails.
std::string compatibleDownloadDirectory(const std::string& relative) {
    if(relative.empty() || relative.size()>512 || relative.back()=='/') return {};
    std::string out;
    for(std::size_t start=0;start<relative.size();){
        const auto end=relative.find('/',start);
        const auto part=relative.substr(start,end-start);
        if(!validDownloadName(part)) return {};
        std::string label=part;
        const auto close=part.find(']');
        if(part.front()=='[' && close!=part.npos && close+1<part.size())
            label=part.substr(close+1);
        const auto first=label.find_first_not_of(' ');
        if(first!=label.npos) label.erase(0,first);
        if(label.size()>48 || !validDownloadName(label) ||
           std::any_of(label.begin(),label.end(),[](unsigned char c){return c>=128;})){
            std::uint64_t hash=1469598103934665603ULL;
            for(unsigned char c:part){ hash^=c;hash*=1099511628211ULL; }
            label="Files-"+std::to_string(hash);
        }
        if(!out.empty()) out+='/';
        out+=label;
        if(end==relative.npos)break;
        start=end+1;
    }
    return out.size()<=512 ? out : std::string{};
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
    bool writePaused = false;
    int ioError = 0;
    long rangeProbeStatus = 0;
    int rangeProbeResult = 0, rangeProbeContentRange = 0;
    std::chrono::steady_clock::duration rangeWriteTime{};
    std::string pending{};
    std::uint64_t resumeOffset = 0;
    std::uint64_t flushed = 0;
    static constexpr std::size_t kFlushAt = 256 * 1024;
};
static size_t flushChunk(Writer& w);
#ifdef NTREAM_SWITCH
int extendReceiveBuffer(void*,curl_socket_t socket,curlsocktype purpose) {
    if(purpose==CURLSOCKTYPE_IPCXN){
        const int desired=512*1024;
        setsockopt(socket,SOL_SOCKET,SO_RCVBUF,&desired,sizeof(desired));
    }
    return CURL_SOCKOPT_OK;
}
#endif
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
    if (w.progress.pause.load()) {w.writePaused = true;return CURL_WRITEFUNC_PAUSE;}
    if (size && count > std::numeric_limits<size_t>::max()/size) return 0;
    const auto bytes = size*count;
    if (bytes > w.limit-w.written) { w.tooLarge = true; return 0; }
    // Coalesce small chunks to cut FS IPC on Switch (see rangeBody).
    w.pending.append(data,bytes);
    if (w.pending.size() < Writer::kFlushAt) return bytes;
    return flushChunk(w) ? bytes : 0;
}
// Write out one coalesced buffer. Used by the sequential writer and by the
// final flush so both paths count bytes identically.
static size_t flushChunk(Writer& w) {
    if (w.pending.empty()) return 0;
    const char* src = w.pending.data();
    const std::size_t total = w.pending.size();
    std::size_t offset=0;
    while (offset<total) {
        if (w.progress.cancel.load(std::memory_order_relaxed)) return 0;
        const auto n = write(w.fd,src+offset,total-offset);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) {w.ioFailed=true;w.ioError=n<0?errno:EIO;return 0;}
        offset+=static_cast<std::size_t>(n);
        w.written+=static_cast<std::uint64_t>(n);
        w.flushed+=static_cast<std::uint64_t>(n);
        w.progress.received.store(w.written,std::memory_order_relaxed);
    }
    w.pending.clear();
    return total;
}
int transferProgress(void* opaque, curl_off_t total, curl_off_t, curl_off_t, curl_off_t) {
    auto& w = *static_cast<Writer*>(opaque);
    if (!w.expectedKnown && total > 0) {
        w.progress.total.store(w.resumeOffset+static_cast<std::uint64_t>(total),std::memory_order_relaxed);
        if (static_cast<std::uint64_t>(total) > w.limit-w.resumeOffset) { w.tooLarge = true; return 1; }
    }
    return w.progress.cancel.load(std::memory_order_relaxed) ? 1 : 0;
}
struct RangePart {
    Writer& writer;
    std::uint64_t first, last, total;
    bool probe;
    std::uint64_t written = 0;
    bool contentRange = false;
    std::string etag;
    std::string expectedEtag;
    bool writePaused = false;
    int fd = -1;
    std::string partPath = "";
    // Write coalescing: curl hands over small (~16 KiB) chunks; on Switch each
    // write() is an FS-service IPC. Buffer until ~256 KiB so the syscall count
    // drops ~16x and the SD path stops being the throughput bottleneck.
    std::string pending;
    std::uint64_t flushed = 0; // bytes already written to fd for this lane
    static constexpr std::size_t kFlushAt = 256 * 1024;
    // Keep cumulative offsets across HTTP requests on the same lane.
    static constexpr std::uint64_t window = 16ULL * 1024 * 1024;
    std::uint64_t laneEnd = 0;
    void nextWindow() {
        last = std::min(laneEnd, first + flushed + window - 1);
        contentRange = false;
        etag.clear();
    }
    std::string range() const {
        // Resume from the bytes already flushed to disk so a retried lane
        // continues exactly where it stopped instead of restarting.
        return std::to_string(first + flushed) + "-" + std::to_string(last);
    }
};

size_t rangeHeader(char* data, size_t size, size_t count, void* opaque) {
    const auto bytes = size * count;
    auto& part = *static_cast<RangePart*>(opaque);
    try {
        std::string_view line(data, bytes);
        if (line.substr(0, 5) == "HTTP/") {
            part.contentRange = false;
            part.etag.clear();
            return bytes;
        }
        const auto colon = line.find(':');
        if (colon == line.npos || colon > 16) return bytes;
        std::string key(line.substr(0, colon));
        for (auto& ch : key) if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
        auto value = line.substr(colon + 1);
        const auto start = value.find_first_not_of(" \t\r\n");
        if (start == value.npos) return bytes;
        value = value.substr(start, value.find_last_not_of(" \t\r\n") - start + 1);
        if (key == "content-range")
            part.contentRange = value == "bytes " + part.range() + "/" + std::to_string(part.total);
        if (key == "etag" && value.size() >= 2 && value.size() <= 256 &&
            value.front() == '"' && value.back() == '"' &&
            value.find_first_of("\r\n") == value.npos)
            part.etag.assign(value);
        return bytes;
    } catch (...) {
        return 0;
    }
}

size_t rangeBody(char* data, size_t size, size_t count, void* opaque) {
    auto& part = *static_cast<RangePart*>(opaque);
    auto& writer = part.writer;
    const auto bytes = size * count;
    if (writer.progress.cancel.load() || !part.contentRange ||
        (!part.probe && !part.expectedEtag.empty() && part.etag != part.expectedEtag) ||
        bytes > part.last - part.first + 1 - part.written) return 0;
    if (!part.probe && writer.progress.pause.load()) {part.writePaused = true;return CURL_WRITEFUNC_PAUSE;}
    if (!part.probe) {
        // Coalesce small curl chunks. On Switch every write() is an FS IPC; a
        // ~16 KiB chunk stream turns into 6-8x that many syscalls per second
        // and starves the socket reader. Flush at 256 KiB or at lane end.
        part.pending.append(data, bytes);
        const bool last = part.written + bytes == part.last - part.first + 1;
        if (part.pending.size() < RangePart::kFlushAt && !last) {
            part.written += bytes;
            return bytes;
        }
        const auto offset = static_cast<off_t>(part.first + part.flushed);
        // Preallocated mode: the main file is already extended to the full
        // size, so seeking into this lane's window stays inside EOF and never
        // triggers an exFAT/FAT32 zero-fill. Segment mode: plain append.
        if (part.fd == writer.fd && lseek(part.fd, offset, SEEK_SET) != offset) {
            writer.ioFailed = true;
            writer.ioError = errno;
            return 0;
        }
        const char* src = part.pending.data();
        const std::size_t total = part.pending.size();
        std::size_t done = 0;
        const auto writeStarted=std::chrono::steady_clock::now();
        while (done < total) {
            if (writer.progress.cancel.load()) return 0;
            const auto n = write(part.fd, src + done, total - done);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) {
                writer.ioFailed = true;
                writer.ioError = n<0?errno:EIO;
                return 0;
            }
            done += static_cast<std::size_t>(n);
            part.flushed += static_cast<std::uint64_t>(n);
            writer.written += static_cast<std::uint64_t>(n);
            writer.progress.received.store(writer.written, std::memory_order_relaxed);
        }
        part.pending.clear();
        writer.rangeWriteTime+=std::chrono::steady_clock::now()-writeStarted;
    }
    part.written += bytes;
    return bytes;
}

bool configureRange(CURL* curl, RangePart& part, const std::string& range) {
    if(!part.probe && part.writer.progress.byteLimit){
        const auto limit=part.writer.progress.byteLimit/std::max(1,part.writer.progress.lanes.load());
        if(curl_easy_setopt(curl,CURLOPT_MAX_RECV_SPEED_LARGE,static_cast<curl_off_t>(limit))!=CURLE_OK)return false;
    }
    return curl_easy_setopt(curl, CURLOPT_RANGE, range.c_str()) == CURLE_OK &&
        curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, &rangeHeader) == CURLE_OK &&
        curl_easy_setopt(curl, CURLOPT_HEADERDATA, &part) == CURLE_OK &&
        curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &rangeBody) == CURLE_OK &&
        curl_easy_setopt(curl, CURLOPT_WRITEDATA, &part) == CURLE_OK;
}

bool completeRange(CURL* curl, CURLcode result, const RangePart& part) {
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    return result == CURLE_OK && status == 206 && part.contentRange &&
        part.written == part.last - part.first + 1;
}

CURLcode performTransfer(CURL* curl, DownloadProgress& progress, bool& writePaused) {
    using Multi = std::unique_ptr<CURLM, decltype(&curl_multi_cleanup)>;
    Multi multi(curl_multi_init(), &curl_multi_cleanup);
    if (!multi || curl_multi_add_handle(multi.get(), curl) != CURLM_OK)
        return CURLE_FAILED_INIT;
    CURLcode result = CURLE_RECV_ERROR;
    int running = 0;
    do {
        if (progress.cancel.load()) {result = CURLE_ABORTED_BY_CALLBACK;break;}
        if (writePaused && !progress.pause.load()) {
            writePaused = false;
            result = curl_easy_pause(curl, CURLPAUSE_CONT);
            if (result != CURLE_OK) break;
        }
        if (curl_multi_perform(multi.get(), &running) != CURLM_OK) {
            result = CURLE_RECV_ERROR;break;
        }
        int pending = 0;
        if (const auto* message = curl_multi_info_read(multi.get(), &pending)) {
            if (message->msg == CURLMSG_DONE) {result = message->data.result;break;}
        }
        if (running && curl_multi_poll(multi.get(), nullptr, 0, 20, nullptr) != CURLM_OK) {
            result = CURLE_RECV_ERROR;break;
        }
    } while (running);
    curl_multi_remove_handle(multi.get(), curl);
    return result;
}

struct RangeSpeeds {
    std::array<double, 8> parts{};
    double total = 0;
    int lanes = 0;
};
constexpr int kMaxLanes = 8;
// A single lane may hit a transient CDN drop or a stalled socket. Retry the
// same lane a few times (resuming from its flushed offset) before declaring
// the whole multi-lane attempt failed.
constexpr int kMaxLaneRetries = 3;
// Device measurement (download-fallback.log, curl code 7 = CURLE_COULDNT_CONNECT)
// shows the 4th concurrent TLS connection is stably refused by the Quark CDN —
// it retried 3 times and never connected, while the other 3 lanes ran fine. So
// three lanes is the real ceiling: request exactly three instead of four and
// avoid the doomed 4th lane plus the wasteful 4→2 cascade.
inline int lanesForBytes(std::uint64_t bytes) {
    (void)bytes;
    return 3;
}

// Merge downloaded segment files into the single target fd, in order. Each
// segment is read sequentially and appended, so the target is written
// contiguously and never seeks beyond EOF (safe for exFAT/FAT32).
static int openDownloadFile(const std::string& path,int flags,std::uint64_t capacity){
#ifdef NTREAM_SWITCH
    if(requiresBigFile(capacity)){
        struct stat st{};
        if(stat(path.c_str(),&st)!=0){
            if(errno!=ENOENT || path.rfind("sdmc:/",0)!=0)return -1;
            FsFileSystem sd{};
            if(R_FAILED(fsOpenSdCardFileSystem(&sd))){errno=EIO;return -1;}
            const auto result=fsFsCreateFile(&sd,path.c_str()+5,0,FsCreateOption_BigFile);
            fsFsClose(&sd);
            if(R_FAILED(result)){errno=EIO;return -1;}
        }
        return open(path.c_str(),flags);
    }
#else
    (void)capacity;
#endif
    return open(path.c_str(),flags|O_CREAT,0600);
}

static bool mergeSegmentFiles(int outFd,const std::string& base,int lanes,Writer& writer){
    writer.progress.merged.store(0);
    writer.progress.merging.store(true);
    std::uint64_t copied=0;
    if (lseek(outFd, 0, SEEK_SET) != 0) { writer.ioFailed = true; writer.ioError = errno; return false; }
    std::vector<char> buf(256 * 1024);
    for(int i=0;i<lanes;++i){
        const auto path=base+".seg"+std::to_string(i);
        const int in=open(path.c_str(),O_RDONLY);
        if (in < 0) { writer.ioFailed = true; writer.ioError = errno; return false; }
        bool ok = true;
        ssize_t n;
        while ((n = read(in, buf.data(), buf.size())) > 0) {
            while(writer.progress.pause.load()&&!writer.progress.cancel.load()){
#ifdef NTREAM_SWITCH
                svcSleepThread(60000000);
#else
                usleep(60000);
#endif
            }
            if(writer.progress.cancel.load()){close(in);return false;}
            if(static_cast<std::uint64_t>(n)>writer.limit-copied){
                close(in);writer.ioFailed=true;writer.ioError=EINVAL;return false;
            }
            std::size_t off = 0;
            while (off < static_cast<std::size_t>(n)) {
                const ssize_t w = write(outFd, buf.data() + off, static_cast<std::size_t>(n) - off);
                if (w < 0 && errno == EINTR) continue;
                if (w <= 0) { writer.ioFailed = true; writer.ioError = w < 0 ? errno : EIO; ok = false; break; }
                off += static_cast<std::size_t>(w);
                copied+=static_cast<std::uint64_t>(w);writer.progress.merged.store(copied);
            }
            if (!ok) break;
        }
        if (n < 0 && ok) { writer.ioFailed = true; writer.ioError = errno; ok = false; }
        close(in);
        if(!ok)return false;
        if(copied!=writer.limit*(i+1)/lanes){writer.ioFailed=true;writer.ioError=EIO;return false;}
    }
    struct stat output{};
    if(fstat(outFd,&output)!=0 || output.st_size<0 || std::uint64_t(output.st_size)!=writer.limit){
        writer.ioFailed=true;writer.ioError=EIO;return false;
    }
    return true;
}

static std::string resumeMetaPath(const std::string& partialBase) {
    return partialBase + ".resume";
}

static bool writeResumeMeta(const std::string& partialBase, const ResumePlan& plan) {
    const auto tmp = resumeMetaPath(partialBase) + ".tmp";
    const auto data = serializeResumePlan(plan) + plan.validator + "\n";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (!f) return false;
        f.write(data.data(), static_cast<std::streamsize>(data.size()));
        f.close();
        if (!f) return false;
    }
    if (std::rename(tmp.c_str(), resumeMetaPath(partialBase).c_str()) != 0)
        return false;
    return true;
}

static bool readResumeMeta(const std::string& partialBase, ResumePlan& plan) {
    std::ifstream f(resumeMetaPath(partialBase), std::ios::binary);
    if (!f) return false;
    std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (!parseResumePlan(text, plan)) return false;
    const auto line = text.find('\n');
    if (line != text.npos) plan.validator = text.substr(line+1, text.find('\n',line+1)-line-1);
    return true;
}

// v0.4.1 did not save a layout until its first window completed.
// Recover contiguous legacy segments only when the full set is unambiguous.
static bool loadLayout(const std::string& base, std::uint64_t bytes, ResumePlan& plan) {
    if (!readResumeMeta(base,plan)) {
        struct stat st{};
        if (stat(resumeMetaPath(base).c_str(),&st)==0 || errno!=ENOENT) return false;
        int count=0;
        for(int i=0;i<kMaxLanes;++i) {
            if(stat((base+".seg"+std::to_string(i)).c_str(),&st)==0) {
                if(i!=count) return false;
                ++count;
            } else if(errno!=ENOENT) return false;
        }
        if(!count) return true;
        if(count!=3) return false;
        plan=makeResumePlan(bytes,count);
    }
    if(plan.totalBytes!=bytes) return false;
    for(int i=0;i<plan.lanes;++i) {
        struct stat st{};
        if(stat((base+".seg"+std::to_string(i)).c_str(),&st)!=0) {
            if(errno!=ENOENT) return false;
            plan.laneDone[i]=0;
            continue;
        }
        if(st.st_size<0 || static_cast<std::uint64_t>(st.st_size)>bytes*(i+1)/plan.lanes-bytes*i/plan.lanes) return false;
        plan.laneDone[i]=static_cast<std::uint64_t>(st.st_size);
    }
    return true;
}

static void removeResumeFiles(const std::string& partialBase, int maxLanes = 8) {
    std::remove(resumeMetaPath(partialBase).c_str());
    std::remove((resumeMetaPath(partialBase) + ".tmp").c_str());
    for (int i = 0; i < maxLanes; ++i)
        std::remove((partialBase + ".seg" + std::to_string(i)).c_str());
}

bool downloadRanges(CURL* base, const std::string& session, Writer& writer, std::uint64_t bytes, RangeSpeeds& speeds, const std::string& partialBase) {
    // Duplicate the configured HTTPS handle so each request inherits its URL and TLS rules.
    using Easy = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;
    auto copyCookies = [&](CURL* curl) {
        if (!curl) return false;
        std::size_t start = 0;
        while (start < session.size()) {
            const auto end = session.find('\n', start);
            const auto line = session.substr(start, end - start);
            if (curl_easy_setopt(curl, CURLOPT_COOKIELIST, line.c_str()) != CURLE_OK) return false;
            start = end + 1;
        }
        return true;
    };
    RangePart probe{writer, 0, 0, bytes, true, 0, false, {}, {}, false, -1, "", {}, 0};
    // Probe the CDN with a 1-byte range, retrying once. A single refused or
    // timed-out probe used to collapse the whole transfer to one slow
    // connection, so tolerate a transient failure.
    CURLcode probeResult = CURLE_FAILED_INIT;
    long probeStatus = 0, probeOsErrno = 0;
    bool probeOk = false;
    for (int probeAttempt = 0; probeAttempt < 2 && !probeOk; ++probeAttempt) {
        Easy pc(curl_easy_duphandle(base), &curl_easy_cleanup);
        if (!pc || !copyCookies(pc.get()) ||
            !configureRange(pc.get(), probe, "0-0") ||
            curl_easy_setopt(pc.get(), CURLOPT_TIMEOUT, 20L) != CURLE_OK) break;
        probeResult = performTransfer(pc.get(), writer.progress, probe.writePaused);
        curl_easy_getinfo(pc.get(), CURLINFO_RESPONSE_CODE, &probeStatus);
        curl_easy_getinfo(pc.get(), CURLINFO_OS_ERRNO, &probeOsErrno);
        probeOk = completeRange(pc.get(), probeResult, probe);
        if (!probeOk) {
            probe.written = 0;
            probe.contentRange = false;
            probe.etag.clear();
            probe.writePaused = false;
        }
    }
    // ETag is optional: some CDNs omit it or use weak/unquoted forms. The
    // exact Content-Range + 206 check already guarantees each lane's byte
    // window, so requiring a quoted ETag forced every transfer down to a
    // single slow connection.
    if (!probeOk) {
        writer.rangeProbeStatus = probeStatus;
        writer.rangeProbeResult = probeResult;
        writer.rangeProbeContentRange = probe.contentRange ? 1 : 0;
#ifdef NTREAM_SWITCH
        if(verboseDownloads.load()) if(auto* log=std::fopen("sdmc:/switch/Ntream/download-probe.log", "w")) {
            std::fprintf(log, "probe result=%d status=%ld contentRange=%d osErrno=%ld\n",
                (int)probeResult, probeStatus, probe.contentRange ? 1 : 0, probeOsErrno);
            std::fclose(log);
        }
#endif
        return false;
    }

    ResumePlan saved;
    if(!loadLayout(partialBase,bytes,saved) ||
       (!saved.validator.empty() && saved.validator!=probe.etag)) {
        writer.ioFailed=true;
        writer.ioError=EINVAL;
        return false;
    }

    auto closePartsKeep = [&](std::vector<RangePart>& parts) {
        for (auto& p : parts) {
            if (p.fd >= 0 && p.fd != writer.fd) {
                if(close(p.fd)!=0) {writer.ioFailed=true;writer.ioError=errno;}
                p.fd = -1;
            }
        }
    };


    auto attempt = [&](int lanes, bool allowResume) {
        writer.written = 0;
        speeds = {};
        if(!allowResume) removeResumeFiles(partialBase);
        // Persist the immutable layout before opening any lane. File lengths
        // give exact flushed offsets even if the application is killed.
        ResumePlan plan = makeResumePlan(bytes,lanes);
        plan.validator=probe.etag;
        ResumePlan existing;
        if(!readResumeMeta(partialBase,existing) && !writeResumeMeta(partialBase,plan)) {
            writer.ioFailed=true;
            writer.ioError=errno?errno:EIO;
            return false;
        }
        std::vector<RangePart> parts;
        std::vector<Easy> handles;
        parts.reserve(lanes);
        handles.reserve(lanes);
        std::array<std::uint64_t,kMaxLanes> initial{};
        std::uint64_t resumedBytes = 0;
        for (int i = 0; i < lanes; ++i) {
            writer.progress.lanes.store(lanes);
            const auto sliceStart = bytes * i / lanes;
            const auto sliceLen = bytes * (i + 1) / lanes - sliceStart;
            parts.push_back({writer, sliceStart, sliceStart + sliceLen - 1, bytes, false, 0, false, {}, probe.etag, false, -1, "", {}, 0});
            auto& part = parts.back();
            writer.progress.laneSize[i].store(sliceLen);
            part.laneEnd = sliceStart + sliceLen - 1;
            {
                part.partPath = partialBase + ".seg" + std::to_string(i);
                part.fd = openDownloadFile(part.partPath,O_RDWR,sliceLen);
                if (part.fd < 0) {
                    writer.ioError = errno;
                    writer.ioFailed = true;
                    closePartsKeep(parts);
                    return false;
                }
                const auto statSize = lseek(part.fd, 0, SEEK_END);
                const auto done = static_cast<std::uint64_t>(statSize);
                if (statSize < 0 || done > sliceLen) {
                    writer.ioError = statSize < 0 ? errno : EINVAL;
                    writer.ioFailed = true;
                    closePartsKeep(parts);
                    return false;
                }
                part.flushed = done;
                part.written = done;
                initial[i] = done;
                resumedBytes += done;
                part.nextWindow();
            }
            handles.emplace_back(curl_easy_duphandle(base), &curl_easy_cleanup);
            if (!copyCookies(handles.back().get())) { closePartsKeep(parts); return false; }
        }

        writer.written = resumedBytes;
        writer.progress.received.store(resumedBytes);
        using Multi = std::unique_ptr<CURLM, decltype(&curl_multi_cleanup)>;
        Multi multi(curl_multi_init(), &curl_multi_cleanup);
        if (!multi) { closePartsKeep(parts); return false; }
        std::array<bool, kMaxLanes> complete{};
        std::array<bool, kMaxLanes> attached{};
        int added = 0;
        for (int i = 0; i < lanes; ++i) {
            if(parts[i].flushed==parts[i].laneEnd-parts[i].first+1) {
                complete[i]=true;
                ++added;
                continue;
            }
            if (!configureRange(handles[i].get(), parts[i], parts[i].range()) ||
                curl_multi_add_handle(multi.get(), handles[i].get()) != CURLM_OK) break;
            attached[i]=true;
            ++added;
        }
        const auto started = std::chrono::steady_clock::now();
#ifdef NTREAM_SWITCH
        std::array<std::uint64_t,kMaxLanes> previousBytes{};
        auto lastSample=started;
        for(int i=0;i<lanes;++i) previousBytes[i]=parts[i].flushed;
        std::uint64_t sampledBytes=resumedBytes;
        auto previousWriteTime=writer.rangeWriteTime;
#endif
        std::array<int, kMaxLanes> retries{};
        std::array<long, kMaxLanes> lastCode{};
        std::array<long, kMaxLanes> lastStatus{};
        std::array<long, kMaxLanes> lastOsErrno{};
        CURLMcode result = CURLM_OK;
        int running = 0;
        if (added == lanes) {
            bool failed = false;
            bool rearmed = false;
            do {
                if (writer.progress.cancel.load()) break;
                rearmed = false;
                if (!writer.progress.pause.load()) {
                    for (int i = 0; i < lanes; ++i) {
                        if (!parts[i].writePaused) continue;
                        parts[i].writePaused = false;
                        if (curl_easy_pause(handles[i].get(), CURLPAUSE_CONT) != CURLE_OK) failed = true;
                    }
                    if (failed) break;
                }
                result = curl_multi_perform(multi.get(), &running);
                writer.progress.activeRequests.store(running);
                for(int j=0;j<lanes;++j)writer.progress.laneBytes[j].store(parts[j].flushed);
#ifdef NTREAM_SWITCH
                const auto now=std::chrono::steady_clock::now();
                const double sampleSeconds=std::chrono::duration<double>(now-lastSample).count();
                if(sampleSeconds>=5.0){
                    if(verboseDownloads.load()) if(auto* log=std::fopen("sdmc:/switch/Ntream/download-live.log","w")){
                        long connections=0;
                        for(const auto& handle:handles){
                            long count=0;
                            curl_easy_getinfo(handle.get(),CURLINFO_NUM_CONNECTS,&count);
                            connections+=count;
                        }
                        int laneRetries=0;
                        for(int i=0;i<lanes;++i)laneRetries+=retries[i];
                        const double sdSeconds=std::chrono::duration<double>(writer.rangeWriteTime-previousWriteTime).count();
                        std::fprintf(log,"Ntream 0.4.14 | %d lanes, %d running, %d retries, %ld new connections | %.0f B/s | %s | SD writes %.1f%%\n",
                            lanes,running,laneRetries,connections,(writer.written-sampledBytes)/sampleSeconds,
                            "segment files",100*sdSeconds/sampleSeconds);
                        std::fprintf(log,"file=%llu bytes | elapsed=%.1fs | window=16 MiB | lane B/s:",
                            static_cast<unsigned long long>(bytes),std::chrono::duration<double>(now-started).count());
                        for(int i=0;i<lanes;++i){
                            std::fprintf(log," %.0f",(parts[i].flushed-previousBytes[i])/sampleSeconds);
                            previousBytes[i]=parts[i].flushed;
                        }
                        std::fputc('\n',log);
                        std::fclose(log);
                    }
                    sampledBytes=writer.written;
                    lastSample=now;
                    previousWriteTime=writer.rangeWriteTime;
                }
#endif
                if (result != CURLM_OK) break;
                int pending = 0;
                while (const auto* message = curl_multi_info_read(multi.get(), &pending)) {
                    if (message->msg != CURLMSG_DONE) continue;
                    for (int i = 0; i < lanes; ++i) {
                        if (message->easy_handle != handles[i].get()) continue;
                        lastCode[i] = message->data.result;
                        curl_easy_getinfo(handles[i].get(), CURLINFO_RESPONSE_CODE, &lastStatus[i]);
                        curl_easy_getinfo(handles[i].get(), CURLINFO_OS_ERRNO, &lastOsErrno[i]);
                        if (completeRange(handles[i].get(), message->data.result, parts[i])) {
                            auto& part = parts[i];


                            if (part.last == part.laneEnd) {
                                complete[i] = true;
                                break;
                            }
                            // Reuse the multi connection pool and append to the same
                            // segment. A completed window is not a retry.
                            if (curl_multi_remove_handle(multi.get(), handles[i].get()) != CURLM_OK) {
                                failed = true;
                                break;
                            }
                            part.nextWindow();
                            if (!configureRange(handles[i].get(), part, part.range()) ||
                                curl_multi_add_handle(multi.get(), handles[i].get()) != CURLM_OK) {
                                failed = true;
                            } else {
                                rearmed = true;
                            }
                            break;
                        }
                        // Lane failed. Give up only on cancel / SD I/O error /
                        // exhausted retries; otherwise resume this lane from
                        // its flushed offset on a fresh connection.
                        if (writer.progress.cancel.load() || writer.ioFailed ||
                            retries[i] >= kMaxLaneRetries) { failed = true; break; }
                        auto& part = parts[i];
                        part.written = part.flushed;
                        part.pending.clear();
                        part.contentRange = false;
                        part.etag.clear();
                        part.writePaused = false;
                        if (part.first + part.flushed > part.last ||
                            curl_multi_remove_handle(multi.get(), handles[i].get()) != CURLM_OK) {
                            failed = true;
                            break;
                        }
                        handles[i].reset(curl_easy_duphandle(base));
                        if (!handles[i] || !copyCookies(handles[i].get()) ||
                            !configureRange(handles[i].get(), part, part.range()) ||
                            curl_multi_add_handle(multi.get(), handles[i].get()) != CURLM_OK) {
                            failed = true;
                        } else {
                            ++retries[i];
                            rearmed = true;
                        }
                        break;
                    }
                    if (failed) break;
                }
                if (running && !rearmed && !failed)
                    result = curl_multi_poll(multi.get(), nullptr, 0, 20, nullptr);
            } while ((running || rearmed) && !failed && result == CURLM_OK && !writer.progress.cancel.load());
        }
        for (int i = 0; i < lanes; ++i)
            if(attached[i] && handles[i]) curl_multi_remove_handle(multi.get(), handles[i].get());
        bool allComplete = true;
        for (int i = 0; i < lanes; ++i) if (!complete[i]) allComplete = false;
#ifdef NTREAM_SWITCH
        if (!allComplete) {
            if(verboseDownloads.load()) if(auto* log=std::fopen("sdmc:/switch/Ntream/download-fallback.log", "w")) {
                std::fprintf(log, "lanes=%d added=%d result=%d running=%d\n", lanes, added, (int)result, running);
                for (int i = 0; i < lanes; ++i)
                    std::fprintf(log, "lane %d complete=%d code=%ld status=%ld osErrno=%ld retries=%d\n",
                        i, (int)complete[i], lastCode[i], lastStatus[i], lastOsErrno[i], retries[i]);
                std::fclose(log);
            }
        }
#endif
        closePartsKeep(parts);
        // Keep the segments until the merged output has actually been published.
        if (!allComplete || writer.ioFailed || writer.progress.cancel.load() ||
            !mergeSegmentFiles(writer.fd,partialBase,lanes,writer)) return false;
        for (int i = 0; i < lanes; ++i) {
            const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now()-started).count();
            speeds.parts[i] = seconds > 0 ? (parts[i].written-initial[i]) / seconds : 0;
        }
        const double elapsed = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - started).count();
        speeds.total = elapsed > 0 ? (bytes-resumedBytes) / elapsed : 0;
        speeds.lanes = lanes;
        return true;
    };
    if (writer.ioFailed || writer.progress.cancel.load()) return false;
    const int lanes=saved.lanes?saved.lanes:std::min(lanesForBytes(bytes),std::clamp(writer.progress.rangeConnections,1,kMaxLanes));
    // Step down one lane at a time (3→2→1) instead of the old 4→2 jump, so a
    // single refused connection degrades gracefully rather than discarding the
    // lanes that did connect.
    for(int count=lanes;count>=1;--count){
        if(attempt(count, count == lanes))return true;
        if(writer.ioFailed || writer.progress.cancel.load())return false;
        // Only step down lanes when this attempt did not commit any segment
        // bytes (e.g. CDN refused all ranges). Once bytes exist, preserve
        // them for resuming instead of discarding progress on a lane cascade.
        bool hasSegmentBytes = false;
        for (int i = 0; i < 8; ++i) {
            struct stat segStat{};
            if (stat((partialBase + ".seg" + std::to_string(i)).c_str(), &segStat) == 0 &&
                segStat.st_size > 0) { hasSegmentBytes = true; break; }
        }
        if (hasSegmentBytes) return false;
    }
    return false;
}

bool absent(const std::string& path) {
    struct stat s{};
    return stat(path.c_str(),&s) != 0 && errno == ENOENT;
}
}
std::string downloadPartialPath(const std::string& directory,const std::string& name,const std::string& source) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (unsigned char c : (directory+"/"+name+(source.empty()?"":"\n"+source))) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    char hex[17];
    std::snprintf(hex,sizeof(hex),"%016llx",static_cast<unsigned long long>(hash));
    return directory+"/.Ntream-"+hex+".part";
}
std::uint64_t savedDownloadBytes(const std::string& partial,std::uint64_t total) {
    ResumePlan saved;
    if(!loadLayout(partial,total,saved)) return 0;
    std::uint64_t sum=0;
    for(auto n:saved.laneDone) sum+=n;
    if(saved.lanes) return sum;
    struct stat st{};
    if(stat(partial.c_str(),&st)==0 && st.st_size>0 && static_cast<std::uint64_t>(st.st_size)<total)
        return static_cast<std::uint64_t>(st.st_size);
    return 0;
}
static bool verifiedLayout(const std::string& base,std::uint64_t expected,ResumePlan& plan){
    if(!expected || expected>MaxDownloadBytes || !readResumeMeta(base,plan) || plan.totalBytes!=expected)return false;
    for(int i=0;i<plan.lanes;++i){
        struct stat st{};
        const auto len=expected*(i+1)/plan.lanes-expected*i/plan.lanes;
        if(!len || stat((base+".seg"+std::to_string(i)).c_str(),&st)!=0 ||
           !S_ISREG(st.st_mode) || st.st_size<0 || std::uint64_t(st.st_size)!=len)return false;
    }
    return true;
}
bool completeSegments(const std::string& base,std::uint64_t expected){
    ResumePlan plan;
    return verifiedLayout(base,expected,plan);
}
DownloadResult finishSegments(const std::string& directory,const std::string& name,DownloadProgress& progress){
    if(!validDownloadName(name)||directory.empty())return {"文件名或目录无效"};
    const auto total=progress.total.load();
    const auto base=downloadPartialPath(directory,name,progress.sourceId);
    const auto target=directory+"/"+name;
    ResumePlan plan;
    if(!verifiedLayout(base,total,plan))return {"分段不完整，请重新检查下载进度"};
    if(!absent(target))return {"目标文件已存在或不可访问，已保留分段"};
    if(progress.cancel.load())return {"Download cancelled"};
    // An earlier failed merge may have left a plain FAT32 output. Rebuild
    // only that scratch file after validating every input, never the segments.
    struct stat old{};
    if(stat(base.c_str(),&old)==0){
        if(!S_ISREG(old.st_mode)||old.st_size<0||std::uint64_t(old.st_size)>total||
           std::remove(base.c_str())!=0)return {"无法重建临时输出，已保留分段"};
    }else if(errno!=ENOENT)return {"无法访问临时输出，已保留分段"};
    const int fd=openDownloadFile(base,O_WRONLY,total);
    if(fd<0)return {"无法创建大文件，已保留分段（SD "+std::to_string(errno)+"）"};
    progress.received.store(total);
    Writer output{fd,progress,total};
    bool ok=false;
    try{ok=mergeSegmentFiles(fd,base,plan.lanes,output);}
    catch(...){close(fd);throw;}
    if(close(fd)!=0){output.ioError=errno;ok=false;}
    if(progress.cancel.load())return {"Download cancelled"};
    if(!ok)return {"合并失败，分段已保留（SD "+std::to_string(output.ioError)+"）"};
    if(!absent(target)||std::rename(base.c_str(),target.c_str())!=0)
        return {"无法保存最终文件，已保留分段"};
    removeResumeFiles(base,plan.lanes);
    return {};
}
static DownloadResult transferFile(const std::string& url,const std::string& directory,
    const std::string& name,DownloadProgress& progress,const std::string& caFile,std::uint64_t limit,
    const std::string* session,std::uint64_t expected) {
    progress.merging.store(false);progress.merged.store(0);
    progress.total.store(session?expected:0);
    if (progress.cancel.load()) return {"Download cancelled"};
    if (!validDownloadUrl(url) || !validDownloadName(name) || directory.empty() ||
        directory.find('\0') != std::string::npos || caFile.find('\0') != std::string::npos ||
        limit == 0 || limit > MaxDownloadBytes) return {"Invalid HTTPS download or filename"};
    if(session&&(!validQuarkSession(*session)||expected>limit))return {"Invalid authorized session or file exceeds FAT32 limit"};
    struct stat directoryInfo{};
    if (stat(directory.c_str(), &directoryInfo) != 0) {
        const int checkError = errno;
        if (checkError != ENOENT)
            return {"Cannot access download directory (SD error " + std::to_string(checkError) + ")"};
        if (mkdir(directory.c_str(), 0777) != 0 && errno != EEXIST)
            return {"Cannot create download directory (SD error " + std::to_string(errno) + ")"};
        if (stat(directory.c_str(), &directoryInfo) != 0)
            return {"Cannot open download directory (SD error " + std::to_string(errno) + ")"};
    }
    if (!S_ISDIR(directoryInfo.st_mode)) return {"Download path is not a directory"};
    const auto target = directory + "/" + name;
    if (!absent(target)) return {"Destination exists or is inaccessible"};
    // Deterministic partial base per target file so an interrupted download
    // (app exit, network drop, cancel, failure) resumes into the exact same
    // .part / .seg files instead of starting from slot zero every time.
    const auto partial=downloadPartialPath(directory,name,progress.sourceId);
    progress.fallback.store(false);progress.lanes.store(0);progress.activeRequests.store(0);
    progress.merging.store(false);progress.merged.store(0);
    progress.received.store(savedDownloadBytes(partial,expected));
    if(session && expected && progress.received.load()==expected && completeSegments(partial,expected))
        return finishSegments(directory,name,progress);
    int fd = openDownloadFile(partial,O_WRONLY,expected);
    if (fd < 0) return {"无法创建 SD 卡临时文件（错误 "+std::to_string(errno)+"）"};
    Writer writer{fd,progress,session?expected:limit};
    writer.expectedKnown=session!=nullptr;
    CURL* curl = curl_easy_init();
    CURLcode code = CURLE_FAILED_INIT;
    long status = 0;
    long redirects = 0;
    RangeSpeeds speeds;
    bool ranged = false;
    int rangeIoError = 0;
    struct stat previous{};
    const bool plainPrefix = fstat(fd,&previous)==0 && previous.st_size>0 &&
        absent(resumeMetaPath(partial)) && absent(partial+".seg0");
    const bool tryRange = !plainPrefix && session && expected >= 1024 * 1024 &&
        expected <= static_cast<std::uint64_t>(std::numeric_limits<off_t>::max());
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
            option(CURLOPT_BUFFERSIZE,256L * 1024L);
#ifdef NTREAM_SWITCH
            option(CURLOPT_SOCKOPTFUNCTION,&extendReceiveBuffer);
#endif
            option(CURLOPT_TCP_KEEPALIVE,1L);
            option(CURLOPT_TCP_NODELAY,1L);
#ifdef CURLOPT_TCP_FASTOPEN
            option(CURLOPT_TCP_FASTOPEN,1L);
#endif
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
        // Force HTTP/1.1 so every range lane gets its own TCP connection. If
        // the CDN negotiates HTTP/2, curl multiplexes all lanes onto one or
        // two streams and a single connection's flow-control window caps the
        // aggregate throughput — the opposite of what range downloads want.
        if (session) option(CURLOPT_HTTP_VERSION,CURL_HTTP_VERSION_1_1);
        if(progress.byteLimit)option(CURLOPT_MAX_RECV_SPEED_LARGE,static_cast<curl_off_t>(progress.byteLimit));
        option(CURLOPT_LOW_SPEED_LIMIT,1L);
        // Low-speed timeout disabled: pausing a transfer (CURL_WRITEFUNC_PAUSE)
        // drives the average speed to zero and would otherwise trip the 120s
        // low-speed timeout and fail paused downloads. Connection setup is
        // still guarded by CONNECTTIMEOUT; a stalled stream is recoverable via
        // the user's cancel button.
        option(CURLOPT_LOW_SPEED_TIME,0L);
        option(CURLOPT_MAXFILESIZE_LARGE,static_cast<curl_off_t>(limit));
        // Match the transfer request in Piz-liu/switch-cloud-quark (MIT).
        constexpr const char* kQuarkDriveUserAgent =
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
        "(KHTML, like Gecko) quark-cloud-drive/2.5.20 Chrome/100.0.5596.160 "
        "Electron/18.3.5.4-b478491100 Safari/537.36 Channel/pckk_other_ch";
        const auto hostEnd = url.find_first_of("/:?", 8);
        const auto host = std::string_view(url).substr(8, hostEnd - 8);
        const auto isQuark = host == "quark.cn" ||
            (host.size() > 9 && host.substr(host.size() - 9) == ".quark.cn");
        option(CURLOPT_USERAGENT,session && isQuark ? kQuarkDriveUserAgent : "Ntream/0.4.14");
        option(CURLOPT_HEADERFUNCTION,&recordResponse);
        option(CURLOPT_HEADERDATA,&writer);
        option(CURLOPT_WRITEFUNCTION,&receive);
        option(CURLOPT_WRITEDATA,&writer);
        option(CURLOPT_NOPROGRESS,0L);
        option(CURLOPT_XFERINFOFUNCTION,&transferProgress);
        option(CURLOPT_XFERINFODATA,&writer);
        if (!caFile.empty()) option(CURLOPT_CAINFO,caFile.c_str());
        if(!tryRange){progress.lanes.store(1);progress.activeRequests.store(1);}
        if (setup == CURLE_OK && tryRange)
            ranged = downloadRanges(curl, *session, writer, expected, speeds, partial);
        if (ranged) {
            // The common completion checks require a successful full file.
            code = CURLE_OK;
            status = 200;
        } else if (!progress.cancel.load()) {
            if(tryRange){
                rangeIoError=writer.ioError;
                // If no byte was ever committed to segments, falling back to
                // one HTTP 200 connection is safe (needed by servers that
                // probe ranges but then serve full bodies). Once any segment
                // progress exists, keep the .seg files for resuming instead
                // of discarding them with an unrelated single stream.
                bool hasSegmentBytes = false;
                for (int i = 0; i < 8; ++i) {
                    struct stat segStat{};
                    if (stat((partial + ".seg" + std::to_string(i)).c_str(), &segStat) == 0 &&
                        segStat.st_size > 0) { hasSegmentBytes = true; break; }
                }
                if (hasSegmentBytes || writer.ioFailed) {
                    code = CURLE_ABORTED_BY_CALLBACK;
                } else {
                    removeResumeFiles(partial);
                    progress.fallback.store(true);progress.lanes.store(1);progress.activeRequests.store(1);
                    code = setup == CURLE_OK ? performTransfer(curl, progress, writer.writePaused) : setup;
                    curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status);
                }
            } else {
                // Plain (non-range) download: resume via CURLOPT_RESUME_FROM_LARGE
                // into the existing deterministic .part file.
                struct stat partStat{};
                curl_off_t resumeOffset = 0;
                if (fstat(fd, &partStat) == 0 && partStat.st_size > 0 &&
                    static_cast<std::uint64_t>(partStat.st_size) < writer.limit) {
                    resumeOffset = static_cast<curl_off_t>(partStat.st_size);
                    if (lseek(fd, 0, SEEK_END)!=partStat.st_size) { writer.ioFailed=true; writer.ioError=errno; }
                    option(CURLOPT_RESUME_FROM_LARGE, resumeOffset);
                    writer.written = static_cast<std::uint64_t>(resumeOffset);
                    writer.resumeOffset = writer.flushed = writer.written;
                    progress.received.store(writer.written);
                } else {
                    if (ftruncate(fd, 0) != 0) { writer.ioFailed = true; writer.ioError = errno; }
                    lseek(fd, 0, SEEK_SET);
                }
                if(!writer.ioFailed){
                    code = setup == CURLE_OK ? performTransfer(curl, progress, writer.writePaused) : setup;
                    curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status);
                    // If server ignored Range (HTTP 200) we already appended garbage
                    // to the old prefix — restart cleanly once from byte 0.
                    if (resumeOffset > 0 && status == 206 && code == CURLE_OK) status=200;
                    else if (resumeOffset > 0 && status == 200) {
                        writer.pending.clear();
                        writer.written = 0;
                        writer.resumeOffset = writer.flushed = 0;
                        progress.received.store(0);
                        option(CURLOPT_RESUME_FROM_LARGE, static_cast<curl_off_t>(0));
                        if (ftruncate(fd, 0) != 0) { writer.ioFailed = true; writer.ioError = errno; }
                        lseek(fd, 0, SEEK_SET);
                        code = setup == CURLE_OK ? performTransfer(curl, progress, writer.writePaused) : setup;
                        curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&status);
                    }
                    double seconds = 0;
                    curl_easy_getinfo(curl,CURLINFO_TOTAL_TIME,&seconds);
                    speeds.total = seconds > 0 ? writer.written / seconds : 0;
                }
            }
        }
        curl_easy_getinfo(curl,CURLINFO_REDIRECT_COUNT,&redirects);
        curl_easy_cleanup(curl);
    }
    if (fd>=0) {
        if(!progress.cancel.load() && !writer.ioFailed && code==CURLE_OK) flushChunk(writer);
        if (close(fd)!=0){writer.ioFailed=true;writer.ioError=errno;}
    }
    std::string error;
    if (progress.cancel.load()) error = "Download cancelled";
    else if (writer.tooLarge) error = session?"Download exceeds expected file size":"File exceeds FAT32-compatible limit";
    else if (code == CURLE_FILESIZE_EXCEEDED) error = "File exceeds FAT32-compatible limit";
    else if (writer.ioFailed) error = std::string(progress.merging.load()?"合并失败，分段已保留":"SD 卡写入失败")+"（错误 "+std::to_string(writer.ioError)+"）";
    else if (status != 0 && status != 200) error = "HTTP " + std::to_string(status);
    else if (code != CURLE_OK) error = curl_easy_strerror(code);
    else if (status != 200) error = "Unexpected HTTP response";
    else if (session && writer.written!=expected) error = "Downloaded size differs from cloud file";
    else if (progress.total.load() && progress.total.load() != writer.written) error = "Incomplete response";
    else if (!absent(target) || std::rename(partial.c_str(),target.c_str()) != 0) error = "Cannot publish file";
#ifndef NTREAM_SWITCH
    (void)speeds;
#endif
#ifdef NTREAM_SWITCH
    if (session && !progress.cancel.load() && (error.empty() || tryRange)) {
        if(verboseDownloads.load()) if(auto* log=std::fopen("sdmc:/switch/Ntream/download-speed.log", "w")) {
            std::fprintf(log, "Ntream 0.4.14\nMode: %s\nCompleted: %d\nRanges: %d\n",
                ranged ? (speeds.lanes == 3 ? "three ranges" : speeds.lanes == 2 ? "two ranges" : "one range") :
                    tryRange ? "single fallback" : "single",
                error.empty() ? 1 : 0, speeds.lanes);
            for (int i = 0; i < speeds.lanes; ++i)
                std::fprintf(log, "Range %d B/s: %.0f\n", i + 1, speeds.parts[i]);
            std::fprintf(log, "Total B/s: %.0f\n", speeds.total);
            std::fclose(log);
        }
    }
#endif
    if (!error.empty()) {
        // Keep partial data on failure/cancellation so retry can resume from
        // the persisted offsets. Range segments live in .seg files; plain
        // downloads keep bytes inside .part. Only SD I/O corruption removes it.
        if (writer.tooLarge && !tryRange) {
            if (std::remove(partial.c_str()) != 0 && errno != ENOENT)
                error += " | Cannot remove temporary file";
            for (int i = 0; i < 8; ++i)
                std::remove((partial + ".seg" + std::to_string(i)).c_str());
            removeResumeFiles(partial);
        }
        if (session && !progress.cancel.load()) {
            const auto summary = " | transfer HTTP " + std::to_string(status) +
                " | redirects " + std::to_string(redirects) +
                " | curl " + std::to_string(static_cast<int>(code)) +
                " | range SD " + std::to_string(rangeIoError) +
                " | probe HTTP " + std::to_string(writer.rangeProbeStatus) +
                " | probe curl " + std::to_string(writer.rangeProbeResult) +
                " | probe CR " + std::to_string(writer.rangeProbeContentRange) +
                " | transfer SD " + std::to_string(writer.ioError);
#ifdef NTREAM_SWITCH
            // Keep only the latest failed transfer. Never write request headers or URLs.
            if (auto* log = std::fopen("sdmc:/switch/Ntream/download-diagnostic.log", "w")) {
                std::fprintf(log, "Ntream 0.4.14%s\nResponse statuses:", summary.c_str());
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
    removeResumeFiles(partial);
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
