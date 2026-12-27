#pragma once
#include <atomic>
#include <cstdint>
#include <string>

namespace ntream {
// Single-file ceiling for exFAT SD cards (Switch with Atmosphere).
// Ranged downloads use 64-bit offsets; no split-file assembly is performed.
constexpr std::uint64_t MaxDownloadBytes = 64ULL * 1024 * 1024 * 1024;
// Large files in one cloud batch share a single multi-range worker.
constexpr bool waitForBatchPeer(std::uint64_t batch, std::uint64_t bytes,
                                std::uint64_t peerBatch, std::uint64_t peerBytes) {
    constexpr std::uint64_t large = 64ULL * 1024 * 1024;
    return batch && batch == peerBatch && bytes >= large && peerBytes >= large;
}
std::string downloadPartialPath(const std::string& directory,const std::string& name,const std::string& source);
std::uint64_t savedDownloadBytes(const std::string& partial,std::uint64_t total);
struct DownloadProgress {
    std::string sourceId{};
    int rangeConnections=4;
    std::atomic<std::uint64_t> received{0}, total{0};
    std::atomic<bool> cancel{false}, pause{false};
};
struct DownloadResult {
    std::string error;
    bool ok() const { return error.empty(); }
};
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
