#pragma once
#include <ntream/cloud.hpp>
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace ntream {

struct QuarkShareRef {
    std::string pwdId;
    std::string passcode;
};

struct QuarkShareEntry {
    std::string fid, name, shareFidToken;
    std::uint64_t bytes = 0;
    bool directory = false;
};

struct QuarkShareDetail {
    std::vector<QuarkShareEntry> entries;
    std::string error;
    std::uint64_t total = 0;
    bool authRejected = false;
    bool ok() const { return error.empty(); }
};

std::string editQuarkFiles(const std::string& session,const std::string& operation,
    const std::vector<std::string>& ids,const std::string& value,const std::atomic<bool>* cancel);
struct QuarkSaveResult {
    std::vector<CloudEntry> existingFiles;
    std::string conflictName, conflictFolder;
    bool existingNeedsReview=false;
    std::string error;
    std::string taskId;
    std::string folderName, toPdirFid;
    std::vector<std::string> entryNames;
    std::uint64_t savedCount = 0;
    std::size_t detailCount = 0;
    bool authRejected = false;
    bool ok() const { return error.empty(); }
};

// Extract share id and optional passcode from a validated pan.quark.cn/s/ URL.
QuarkShareRef parseQuarkShareUrl(const std::string& url);

// Request URL / body constructors (kept independent of network I/O for tests).
std::string quarkShareTokenUrl();
std::string quarkShareDetailUrl(const std::string& pwdId, const std::string& stoken, unsigned page,const std::string& parent="0");
std::string quarkShareSaveUrl();
std::string quarkTaskUrl(const std::string& taskId, unsigned retryIndex);
std::string quarkShareTokenBody(const std::string& pwdId, const std::string& passcode);
std::string quarkShareSaveBody(const std::string& pwdId, const std::string& stoken,
                               const std::string& toPdirFid,
                               const std::vector<std::string>& fids = {},
                               const std::vector<std::string>& fidTokens = {},const std::string& parent="0");

// Bounded response parsers. Only numeric HTTP/service codes and sanitized names
// are surfaced; response text, URLs and credentials never enter diagnostics.
std::string parseQuarkShareToken(const std::string& body, bool& authRejected);
QuarkShareDetail parseQuarkShareDetail(const std::string& body);
QuarkSaveResult parseQuarkSaveSubmit(const std::string& body);
// Returns true when the task has completed successfully; false while pending.
bool parseQuarkTaskStatus(const std::string& body, QuarkSaveResult& result);

// Full transfer: token -> share listing -> save task -> poll until completion.
QuarkSaveResult saveQuarkShare(const std::string& session, const std::string& shareUrl,
                               const std::string& toPdirFid = "0",
                               const std::atomic<bool>* cancel = nullptr);

inline constexpr std::size_t QuarkShareRoot=static_cast<std::size_t>(-1);
struct QuarkShareNode {
    QuarkShareEntry entry;
    std::size_t parent=QuarkShareRoot;
    bool expanded=true; // directories start unexpanded so only listed levels are fetched
};
struct QuarkShareTree {
    std::string pwdId, token, error;
    std::vector<QuarkShareNode> nodes;
};
QuarkShareTree previewQuarkShare(const std::string& session,const std::string& url,
                                const std::atomic<bool>* cancel);
// Loads the direct children of a directory node (pdir_fid = its fid) into tree
// without recursing, so large DLC shares never hit a global node cap.
bool loadQuarkShareFolder(QuarkShareTree& tree, std::size_t folderIndex,
                          const std::string& session, std::string& error, const std::atomic<bool>* cancel = nullptr);
QuarkSaveResult saveSelectedQuarkShare(const std::string& session,const QuarkShareTree& tree,
    const std::vector<bool>& selected,const std::string& destination,const std::atomic<bool>* cancel);
std::vector<CloudEntry> collectQuarkDownloads(const std::string& session,const std::string& parent,
    const std::vector<std::string>& names,const std::atomic<bool>* cancel,std::string& error);

bool isInstallableCloudName(const std::string& name);

// Find installable files created by a share transfer in `toPdirFid`.
// `names` pins the search to the transferred share entries; empty means every entry.
// Folders are expanded breadth-first (bounded depth and item count).
std::vector<CloudEntry> collectQuarkInstallables(const std::string& session,
                                                 const std::string& toPdirFid,
                                                 const std::vector<std::string>& names,
                                                 const std::atomic<bool>* cancel = nullptr,
                                                 std::string* error = nullptr);
}
