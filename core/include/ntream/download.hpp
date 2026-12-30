#pragma once
#include <atomic>
#include <cstdint>
#include <string>

namespace ntream {
inline std::atomic<bool> verboseDownloads{false};
// Switch SD storage exposes concatenation files as a single logical file.
constexpr bool requiresBigFile(std::uint64_t bytes){return bytes>0xffffffffULL;}
constexpr std::uint64_t MaxDownloadBytes = 64ULL * 1024 * 1024 * 1024;
// Task slots are independent of file size and batch. Prefer three ranges
// for a lone transfer, and share the initial connections across a busy queue.
constexpr int downloadLanes(int limit,int running,int waiting) {
    if(running>=limit || waiting==0) return 0;
    if(running>0) return 1;
    if(limit==1 || waiting==1) return 3;
    return limit==2 || waiting==2 ? 2 : 1;
}
std::string downloadPartialPath(const std::string& directory,const std::string& name,const std::string& source);
std::uint64_t savedDownloadBytes(const std::string& partial,std::uint64_t total);
// The output file coexists with all range segments until publication.
constexpr std::uint64_t downloadSpace(std::uint64_t total,std::uint64_t saved,bool segmented){
    if(total>MaxDownloadBytes)return UINT64_MAX;
    return (saved<total?total-saved:0)+(segmented?total:0);
}
constexpr std::uint64_t remainingSpace(std::uint64_t free,std::uint64_t reserved){
    return reserved<free?free-reserved:0;
}
struct DownloadProgress {
    std::string sourceId{};
    int rangeConnections=4;
    std::uint64_t byteLimit=0;
    std::atomic<int> lanes{0},activeRequests{0};
    std::atomic<bool> fallback{false};
    std::atomic<std::uint64_t> laneBytes[8]{},laneSize[8]{};
    std::atomic<std::uint64_t> received{0}, total{0};
    std::atomic<bool> cancel{false}, pause{false}, merging{false};
    std::atomic<std::uint64_t> merged{0};
};
struct DownloadResult {
    std::string error;
    bool ok() const { return error.empty(); }
};
bool completeSegments(const std::string& base,std::uint64_t expected);
DownloadResult finishSegments(const std::string& directory,const std::string& name,DownloadProgress& progress);
std::string compatibleDownloadDirectory(const std::string& relative);
bool validDownloadName(const std::string& name);
bool validDownloadUrl(const std::string& url);
// Cloud URLs come from authorized provider responses, with original cookie scopes.
DownloadResult downloadAuthorizedHttps(const std::string& url,const std::string& directory,
    const std::string& name,DownloadProgress& progress,const std::string& session,
    std::uint64_t expectedBytes,const std::string& caFile = {});
// directory must be an existing, application-controlled local directory.
// Only a completed HTTP 200 transfer is published. No redirect or overwrite.
// caFile is for explicit trusted CA configuration, e.g. offline TLS tests.
DownloadResult downloadHttps(const std::string& url, const std::string& directory,
                             const std::string& name, DownloadProgress& progress,
                             const std::string& caFile = {},
                             std::uint64_t limit = MaxDownloadBytes);
}
