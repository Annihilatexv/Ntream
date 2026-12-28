#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace ntream {
constexpr unsigned CloudPageSize = 100;
constexpr unsigned CloudMaxPage = 50;
struct CloudEntry {
    std::string id, name;
    std::uint64_t bytes = 0;
    bool directory = false;
    std::string relativeDirectory{};
    std::uint64_t modified=0;
};
struct CloudPage {
    std::vector<CloudEntry> entries;
    std::string error;
    bool hasNext = false, authRejected = false, localSizeSort = false;
    bool ok() const { return error.empty(); }
};
struct CloudDownloadGrant {
    std::string url,error;
    std::string session{};
    bool ok() const { return error.empty() && !url.empty(); }
};
// Only numeric service status and code are included in diagnostics; never response text.
std::string quarkDownloadHttpError(long http,const std::string& body);
CloudDownloadGrant parseQuarkDownload(const std::string& body,const std::string& id,std::uint64_t expectedBytes);
CloudDownloadGrant requestQuarkDownload(const std::string& session,const CloudEntry& entry,
                                        const std::atomic<bool>* cancel=nullptr);
bool validCloudCookie(const std::string& cookie);
bool validCloudId(const std::string& id);
struct CloudProfile {
    std::string name,avatar;
    std::uint64_t used=0,total=0;
};
CloudProfile parseCloudProfile(const std::string& info,const std::string& capacity);
CloudProfile loadCloudProfile(const std::string& session,const std::atomic<bool>* cancel);
std::string quarkListUrl(const std::string& id, unsigned page,int sort=0);
void ensureSizeOrder(CloudPage& page,int sort);
CloudPage parseQuarkPage(const std::string& body, unsigned page);
CloudPage listQuarkFolder(const std::string& session, const std::string& id, unsigned page,
                          const std::atomic<bool>* cancel = nullptr,int sort=0);
}
