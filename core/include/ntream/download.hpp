#pragma once
#include <atomic>
#include <cstdint>
#include <string>

namespace ntream {
// First-stage direct HTTPS file transfer. No credentials are persisted.
// A FAT32-compatible single-file ceiling; split/resume are future work.
constexpr std::uint64_t MaxDownloadBytes = 0xffffffffULL;
struct DownloadProgress {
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
