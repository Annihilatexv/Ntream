#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <utility>
#include <vector>
#include "ncz_reader.hpp"
#ifdef NTREAM_SWITCH
#include <switch.h>
#include <switch/services/ncm.h>
#include <switch/services/fs.h>
#include <switch/services/ns.h>
#include <switch/services/sm.h>
#endif

namespace ntream {

struct PackageEntry {
    std::string name;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
};

struct GamePackageContent {
    std::vector<PackageEntry> entries;
    bool valid = false;
    std::string error;
};

struct CnmtInfo {
    std::uint64_t titleId = 0;
    std::uint32_t version = 0;
    std::uint8_t metaType = 0;
    std::uint8_t attributes = 0;
    std::uint16_t extendedHeaderSize = 0;
    std::uint16_t contentCount = 0;
    std::uint16_t contentMetaCount = 0;
    std::vector<std::uint8_t> extendedHeader;
    std::vector<std::array<std::uint8_t, 0x18>> contentInfos;
    std::vector<std::array<std::uint8_t, 0x10>> metaInfos;
    std::vector<std::uint8_t> patchExtendedData;
    bool valid = false;
};

inline std::uint32_t installLe32(const unsigned char* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
        (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}
inline std::uint64_t installLe64(const unsigned char* p) {
    return std::uint64_t(installLe32(p)) | (std::uint64_t(installLe32(p + 4)) << 32);
}
inline void installPutLe64(std::uint8_t* p, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) p[i] = static_cast<std::uint8_t>(v >> (i * 8));
}
inline bool installHexByte(char c, std::uint8_t& out) {
    if (c >= '0' && c <= '9') { out = static_cast<std::uint8_t>(c - '0'); return true; }
    if (c >= 'a' && c <= 'f') { out = static_cast<std::uint8_t>(c - 'a' + 10); return true; }
    if (c >= 'A' && c <= 'F') { out = static_cast<std::uint8_t>(c - 'A' + 10); return true; }
    return false;
}
inline bool installNcaIdFromName(const std::string& name, std::array<std::uint8_t, 16>& out) {
    if (name.size() < 32) return false;
    for (std::size_t i = 0; i < 16; ++i) {
        std::uint8_t hi = 0, lo = 0;
        if (!installHexByte(name[i * 2], hi) || !installHexByte(name[i * 2 + 1], lo)) return false;
        out[i] = static_cast<std::uint8_t>((hi << 4) | lo);
    }
    return true;
}
inline bool installHasSuffix(const std::string& name, const char* suffix) {
    const auto len = std::strlen(suffix);
    return name.size() >= len && name.compare(name.size() - len, len, suffix) == 0;
}
inline std::uint64_t installBaseTitleId(std::uint64_t id, std::uint8_t metaType) {
    if (metaType == 0x81) return id ^ 0x800ULL;
    if (metaType == 0x82) return (id ^ 0x1000ULL) & ~0xFFFULL;
    return id;
}
inline bool installReadAt(std::ifstream& file, std::uint64_t offset, void* data, std::size_t size) {
    if (offset > static_cast<std::uint64_t>(std::numeric_limits<std::streamoff>::max()) ||
        size > static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max())) return false;
    file.clear();
    file.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    return file && static_cast<bool>(file.read(static_cast<char*>(data), static_cast<std::streamsize>(size)));
}

inline bool installParseHfs0(std::ifstream& file, std::uint64_t headerOffset, std::uint64_t fileSize,
                             std::vector<PackageEntry>& entries, std::string& error,
                             std::uint64_t declaredHeaderSize = 0) {
    std::array<unsigned char, 0x10> header{};
    if (headerOffset > fileSize || fileSize - headerOffset < 0x10 ||
        !installReadAt(file, headerOffset, header.data(), header.size()) ||
        std::memcmp(header.data(), "HFS0", 4) != 0) {
        error = "安装包缺少 HFS0 表头";
        return false;
    }
    const auto count = installLe32(header.data() + 4);
    const auto stringBytes = installLe32(header.data() + 8);
    if (count == 0 || count > 8192 || stringBytes == 0 || stringBytes > 8u * 1024u * 1024u) {
        error = "HFS0 表项或字符串区无效";
        return false;
    }
    const std::uint64_t entriesBytes = std::uint64_t(count) * 0x40;
    const std::uint64_t minimumHeader = 0x10 + entriesBytes + stringBytes;
    const std::uint64_t headerSize = declaredHeaderSize ? declaredHeaderSize : minimumHeader;
    if (headerSize < minimumHeader || headerSize > fileSize - headerOffset) {
        error = "HFS0 声明的头部范围无效";
        return false;
    }
    const std::uint64_t dataBase = headerOffset + headerSize;
    if (dataBase > fileSize) {
        error = "HFS0 文件表越过文件边界";
        return false;
    }
    std::vector<unsigned char> strings(stringBytes), rawEntries(static_cast<std::size_t>(entriesBytes));
    if (!installReadAt(file, headerOffset + 0x10, rawEntries.data(), rawEntries.size()) ||
        !installReadAt(file, headerOffset + 0x10 + entriesBytes, strings.data(), strings.size())) {
        error = "HFS0 文件表读取失败";
        return false;
    }
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto* entry = rawEntries.data() + std::size_t(i) * 0x40;
        const auto offset = installLe64(entry);
        const auto size = installLe64(entry + 8);
        const auto nameOffset = installLe32(entry + 16);
        if (nameOffset >= strings.size() || offset > fileSize - dataBase ||
            size > fileSize - dataBase - offset) {
            error = "HFS0 条目越过文件边界";
            return false;
        }
        auto end = nameOffset;
        while (end < strings.size() && strings[end] != 0) ++end;
        if (end == strings.size()) { error = "HFS0 文件名未结束"; return false; }
        PackageEntry item;
        item.name.assign(reinterpret_cast<const char*>(strings.data() + nameOffset), end - nameOffset);
        item.offset = dataBase + offset;
        item.size = size;
        if (item.name.empty() || item.name == "." || item.name == ".." ||
            item.name.find('/') != std::string::npos || item.name.find('\\') != std::string::npos) {
            error = "HFS0 文件名无效";
            return false;
        }
        entries.push_back(std::move(item));
    }
    return true;
}

inline GamePackageContent readGamePackageEntries(const std::string& path) {
    GamePackageContent result;
    const auto lowerName = [&]() {
        auto n = path.substr(path.find_last_of("/\\") == std::string::npos ? 0 : path.find_last_of("/\\") + 1);
        for (char& c : n) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        return n;
    }();
    const bool isNsp = installHasSuffix(lowerName, ".nsp") || installHasSuffix(lowerName, ".nsz");
    const bool isXci = installHasSuffix(lowerName, ".xci") || installHasSuffix(lowerName, ".xcz");
    if (!isNsp && !isXci) { result.error = "仅支持 NSP、NSZ、XCI 与 XCZ 安装包"; return result; }
    std::ifstream file(path, std::ios::binary);
    if (!file) { result.error = "无法打开安装包"; return result; }
    file.seekg(0, std::ios::end);
    const auto end = file.tellg();
    if (end < 0) { result.error = "无法读取安装包大小"; return result; }
    const auto fileSize = static_cast<std::uint64_t>(end);

    if (isNsp) {
        std::array<unsigned char, 0x10> header{};
        if (fileSize < 0x10 || !installReadAt(file, 0, header.data(), header.size()) ||
            std::memcmp(header.data(), "PFS0", 4) != 0) {
            result.error = "NSP 缺少 PFS0 文件头";
            return result;
        }
        const auto count = installLe32(header.data() + 4);
        const auto stringBytes = installLe32(header.data() + 8);
        if (count == 0 || count > 8192 || stringBytes == 0 || stringBytes > 8u * 1024u * 1024u) {
            result.error = "NSP 文件表数量或字符串区无效";
            return result;
        }
        const std::uint64_t entriesBytes = std::uint64_t(count) * 0x18;
        const std::uint64_t dataBase = 0x10 + entriesBytes + stringBytes;
        if (dataBase > fileSize) { result.error = "NSP 文件表越过文件边界"; return result; }
        std::vector<unsigned char> strings(stringBytes), rawEntries(static_cast<std::size_t>(entriesBytes));
        if (!installReadAt(file, 0x10, rawEntries.data(), rawEntries.size()) ||
            !installReadAt(file, 0x10 + entriesBytes, strings.data(), strings.size())) {
            result.error = "NSP 文件表读取失败";
            return result;
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto* entry = rawEntries.data() + std::size_t(i) * 0x18;
            const auto offset = installLe64(entry);
            const auto size = installLe64(entry + 8);
            const auto nameOffset = installLe32(entry + 16);
            if (nameOffset >= strings.size() || offset > fileSize - dataBase ||
                size > fileSize - dataBase - offset) {
                result.error = "NSP 条目越过容器边界";
                return result;
            }
            auto stop = nameOffset;
            while (stop < strings.size() && strings[stop] != 0) ++stop;
            if (stop == strings.size()) { result.error = "NSP 文件名未结束"; return result; }
            PackageEntry item;
            item.name.assign(reinterpret_cast<const char*>(strings.data() + nameOffset), stop - nameOffset);
            item.offset = dataBase + offset;
            item.size = size;
            if (item.name.empty() || item.name == "." || item.name == ".." ||
                item.name.find('/') != std::string::npos || item.name.find('\\') != std::string::npos) {
                result.error = "NSP 文件名无效";
                return result;
            }
            result.entries.push_back(std::move(item));
        }
        result.valid = true;
        return result;
    }

    std::array<unsigned char, 0x40> header{};
    if (fileSize < 0x140 || !installReadAt(file, 0x100, header.data(), header.size()) ||
        std::memcmp(header.data(), "HEAD", 4) != 0) {
        result.error = "XCI/XCZ 缺少有效 HEAD 卡头";
        return result;
    }
    const auto rootOffset = installLe64(header.data() + 0x30);
    const auto rootHeaderSize = installLe64(header.data() + 0x38);
    if (rootOffset < 0x200 || rootOffset > fileSize || rootHeaderSize < 0x10 ||
        rootHeaderSize > fileSize - rootOffset) {
        result.error = "XCI/XCZ 根分区越过文件边界";
        return result;
    }
    std::vector<PackageEntry> rootEntries;
    if (!installParseHfs0(file, rootOffset, fileSize, rootEntries, result.error, rootHeaderSize)) return result;
    for (const auto& root : rootEntries) {
        std::string lower = root.name;
        for (char& c : lower) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        if (lower != "secure") continue;
        // HFS0 条目偏移已由 installParseHfs0 转换为文件内绝对偏移。
        if (!installParseHfs0(file, root.offset, fileSize, result.entries, result.error)) return result;
        result.valid = true;
        return result;
    }
    result.error = "XCI/XCZ 缺少 secure 游戏分区";
    return result;
}

inline bool parseCnmt(const std::vector<std::uint8_t>& data, CnmtInfo& out,
                      std::string* reason = nullptr) {
    const auto fail = [&](const char* why) {
        if (reason) *reason = why;
        return false;
    };
    if (data.size() < 0x20) return fail("CNMT 文件小于 0x20 字节");
    out = CnmtInfo{};
    out.titleId = installLe64(data.data());
    out.version = installLe32(data.data() + 8);
    out.metaType = data[0xC];
    out.extendedHeaderSize = static_cast<std::uint16_t>(data[0xE] | (std::uint16_t(data[0xF]) << 8));
    out.contentCount = static_cast<std::uint16_t>(data[0x10] | (std::uint16_t(data[0x11]) << 8));
    out.contentMetaCount = static_cast<std::uint16_t>(data[0x12] | (std::uint16_t(data[0x13]) << 8));
    out.attributes = data[0x14];
    if (out.extendedHeaderSize > 0x1000 || out.contentCount > 4096 || out.contentMetaCount > 4096)
        return fail("CNMT 头部字段超出范围");
    std::size_t at = 0x20;
    if (at + out.extendedHeaderSize > data.size()) return fail("CNMT 扩展头被截断");
    out.extendedHeader.assign(data.begin() + at, data.begin() + at + out.extendedHeaderSize);
    at += out.extendedHeaderSize;
    const std::uint64_t contentBytes = std::uint64_t(out.contentCount) * 0x38;
    const std::uint64_t metaBytes = std::uint64_t(out.contentMetaCount) * 0x10;
    if (at + contentBytes > data.size()) return fail("CNMT 内容记录被截断");
    for (std::uint16_t i = 0; i < out.contentCount; ++i) {
        std::array<std::uint8_t, 0x18> info{};
        std::memcpy(info.data(), data.data() + at + std::size_t(i) * 0x38 + 0x20, info.size());
        out.contentInfos.push_back(info);
    }
    at += static_cast<std::size_t>(contentBytes);
    // NcmContentMetaInfo 仅用于系统更新记录，部分补丁 CNMT 可能不包含完整尾部；
    // 有完整数据才读取，缺失时把计数归零以免 InstallContentMeta 内部不一致。
    if (out.contentMetaCount && at + metaBytes <= data.size()) {
        for (std::uint16_t i = 0; i < out.contentMetaCount; ++i) {
            std::array<std::uint8_t, 0x10> info{};
            std::memcpy(info.data(), data.data() + at + std::size_t(i) * 0x10, info.size());
            out.metaInfos.push_back(info);
        }
        at += static_cast<std::size_t>(metaBytes);
    } else {
        out.contentMetaCount = 0;
    }
    // PatchMetaExtendedHeader: 0x0 ApplicationId(8), 0x8 RequiredSystemVersion(4),
    // 0xC ExtendedDataSize(4)。补丁扩展数据（历史/增量记录）不属于安装元数据必需内容：
    // 按扩展头声明的长度预留零填充即可，不要求文件尾部一定包含完整数据（与参考安装器一致）。
    if (out.metaType == 0x81 && out.extendedHeader.size() >= 0x10) {
        const auto extra = installLe32(out.extendedHeader.data() + 0xC);
        if (extra > 4u * 1024u * 1024u) return fail("补丁扩展数据长度异常");
        out.patchExtendedData.assign(extra, 0);
    }
    out.valid = true;
    return true;
}

inline std::vector<std::uint8_t> buildInstallContentMeta(const CnmtInfo& cnmt,
                                                          const std::array<std::uint8_t, 0x18>& cnmtContentInfo) {
    std::vector<std::uint8_t> out;
    std::size_t included = 1;
    // NcmContentInfo: content_type 位于 0x16（0x17 是 id_offset），跳过 DeltaFragment(6)。
    for (const auto& info : cnmt.contentInfos) if (info[0x16] <= 5) ++included;
    const auto contentCount = static_cast<std::uint16_t>(included);
    out.reserve(8 + cnmt.extendedHeader.size() + std::size_t(contentCount) * 0x18 +
                cnmt.metaInfos.size() * 0x10 + cnmt.patchExtendedData.size());
    const std::array<std::uint8_t, 8> header{
        static_cast<std::uint8_t>(cnmt.extendedHeaderSize & 0xFF),
        static_cast<std::uint8_t>(cnmt.extendedHeaderSize >> 8),
        static_cast<std::uint8_t>(contentCount & 0xFF),
        static_cast<std::uint8_t>(contentCount >> 8),
        static_cast<std::uint8_t>(cnmt.contentMetaCount & 0xFF),
        static_cast<std::uint8_t>(cnmt.contentMetaCount >> 8),
        0, 0 // attributes、storage_id 与参考安装器一致写 0
    };
    out.insert(out.end(), header.begin(), header.end());
    out.insert(out.end(), cnmt.extendedHeader.begin(), cnmt.extendedHeader.end());
    out.insert(out.end(), cnmtContentInfo.begin(), cnmtContentInfo.end());
    for (const auto& info : cnmt.contentInfos) {
        // ContentType at offset 0x16; skip delta fragments (6).
        if (info[0x16] <= 5) out.insert(out.end(), info.begin(), info.end());
    }
    for (const auto& info : cnmt.metaInfos) out.insert(out.end(), info.begin(), info.end());
    out.insert(out.end(), cnmt.patchExtendedData.begin(), cnmt.patchExtendedData.end());
    return out;
}
inline std::array<std::uint8_t, 0x18> makeCnmtContentInfo(const std::array<std::uint8_t, 16>& id, std::uint64_t size) {
    std::array<std::uint8_t, 0x18> info{};
    std::copy(id.begin(), id.end(), info.begin());
    // size_low(4) + size_high(1) 共 5 字节，随后依次是 attr(0x15)、content_type(0x16)、id_offset(0x17)。
    for (int i = 0; i < 5; ++i) info[0x10 + i] = static_cast<std::uint8_t>(size >> (i * 8));
    info[0x15] = 0; // ContentAttributes
    info[0x16] = 0; // ContentType: Meta
    info[0x17] = 0; // IdOffset
    return info;
}
inline std::uint64_t installContentSize(const std::array<std::uint8_t, 0x18>& info) {
    std::uint64_t size = 0;
    for (int i = 0; i < 5; ++i) size |= std::uint64_t(info[0x10 + i]) << (i * 8);
    return size;
}

#ifdef NTREAM_SWITCH
struct GameInstallProgress {
    std::atomic<std::uint64_t> done{0};
    std::atomic<std::uint64_t> total{0};
    std::atomic<int> stage{0}; // 0 解析, 1 写入内容, 2 提交元数据, 3 完成
};

namespace game_install_detail {
struct ContentStorageRecord {
    NcmContentMetaKey key;
    std::uint8_t storage_id;
    std::uint8_t padding[7];
};
struct PushAppRecordIn {
    std::uint8_t event;
    std::uint8_t padding[7];
    std::uint64_t title_id;
};
struct ListAppRecordIn {
    std::uint64_t offset;
    std::uint64_t title_id;
};
struct DeleteAppRecordIn {
    std::uint64_t title_id;
};

inline FILE*& installLogFile() {
    static FILE* file = nullptr;
    return file;
}
inline void installLogOpen() {
    auto& file = installLogFile();
    if (file) { std::fclose(file); file = nullptr; }
    file = std::fopen("sdmc:/switch/Ntream/install.log", "w");
}
inline void installLogClose() {
    auto& file = installLogFile();
    if (file) { std::fclose(file); file = nullptr; }
}
inline void installLog(const std::string& text) {
    auto& file = installLogFile();
    if (!file) return;
    std::fwrite(text.data(), 1, text.size(), file);
    std::fputc('\n', file);
    std::fflush(file);
}
struct InstallLogGuard {
    InstallLogGuard() { installLogOpen(); }
    ~InstallLogGuard() { installLogClose(); }
};
inline std::string hex32(std::uint32_t value) {
    char buffer[16]{};
    std::snprintf(buffer, sizeof(buffer), "0x%08x", value);
    return buffer;
}
inline std::string hex64(std::uint64_t value) {
    char buffer[24]{};
    std::snprintf(buffer, sizeof(buffer), "0x%016llx", static_cast<unsigned long long>(value));
    return buffer;
}
inline std::string hexId(const std::array<std::uint8_t, 16>& id) {
    std::string text;
    char buffer[4]{};
    for (const auto value : id) {
        std::snprintf(buffer, sizeof(buffer), "%02x", value);
        text += buffer;
    }
    return text;
}
inline std::string hexDump(const std::uint8_t* data, std::size_t size) {
    std::string text;
    char buffer[4]{};
    for (std::size_t i = 0; i < size; ++i) {
        std::snprintf(buffer, sizeof(buffer), "%02x", data[i]);
        text += buffer;
        if ((i & 15) == 15 && i + 1 < size) text += '\n';
    }
    return text;
}
inline void dumpDebugFile(const char* path, const std::vector<std::uint8_t>& data) {
    if (FILE* file = std::fopen(path, "wb")) {
        if (!data.empty()) std::fwrite(data.data(), 1, data.size(), file);
        std::fclose(file);
    }
}

inline Result importTicket(const void* tik, std::size_t tikSize, const void* cert, std::size_t certSize) {
    Service es{};
    Result rc = smGetService(&es, "es");
    if (R_FAILED(rc)) return rc;
    rc = serviceDispatch(&es, 1,
        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In,
                          SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
        .buffers = { { tik, tikSize }, { cert, certSize } });
    serviceClose(&es);
    return rc;
}
inline Result deleteApplicationRecord(Service* appMan, std::uint64_t titleId) {
    const DeleteAppRecordIn in{titleId};
    return serviceDispatchIn(appMan, 27, in);
}
inline Result pushApplicationRecord(Service* appMan, std::uint64_t titleId,
                                    const ContentStorageRecord* records, std::size_t count) {
    const PushAppRecordIn in{3, {}, titleId};
    return serviceDispatchIn(appMan, 16, in,
        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
        .buffers = { { records, count * sizeof(ContentStorageRecord) } });
}
inline Result listApplicationRecordContentMeta(Service* appMan, std::uint64_t titleId,
                                               void* outBuf, std::size_t outSize, std::uint32_t* entriesRead) {
    const ListAppRecordIn in{0, titleId};
    std::uint32_t out = 0;
    const Result rc = serviceDispatchInOut(appMan, 17, in, out,
        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
        .buffers = { { outBuf, outSize } });
    if (R_SUCCEEDED(rc)) *entriesRead = out;
    return rc;
}

inline bool readCnmtFromStorage(NcmContentStorage* cs, const std::array<std::uint8_t, 16>& cnmtId,
                                std::vector<std::uint8_t>& cnmtData, Result& rc) {
    char path[FS_MAX_PATH]{};
    rc = ncmContentStorageGetPath(cs, path, sizeof(path), reinterpret_cast<const NcmContentId*>(cnmtId.data()));
    if (R_FAILED(rc)) { installLog("  GetPath failed: " + hex32(rc)); return false; }
    installLog(std::string("  content path: ") + path);
    FsFileSystem fs{};
    rc = fsOpenFileSystemWithId(&fs, 0, FsFileSystemType_ContentMeta, path, FsContentAttributes_None);
    if (R_FAILED(rc)) { installLog("  fsOpenFileSystemWithId failed: " + hex32(rc)); return false; }
    FsDir dir{};
    rc = fsFsOpenDirectory(&fs, "/", FsDirOpenMode_ReadFiles, &dir);
    if (R_FAILED(rc)) {
        installLog("  fsFsOpenDirectory failed: " + hex32(rc));
        fsFsClose(&fs);
        return false;
    }
    std::array<FsDirectoryEntry, 32> entries{};
    s64 total = 0;
    rc = fsDirRead(&dir, &total, entries.size(), entries.data());
    if (R_FAILED(rc) || total <= 0) {
        installLog("  fsDirRead failed: " + hex32(rc) + " total=" + std::to_string(static_cast<long long>(total)));
        fsDirClose(&dir);
        fsFsClose(&fs);
        return false;
    }
    std::string cnmtName;
    const auto count = std::min<s64>(total, static_cast<s64>(entries.size()));
    for (s64 i = 0; i < count; ++i) {
        installLog(std::string("  cnmt dir entry: ") + entries[static_cast<std::size_t>(i)].name);
        if (cnmtName.empty() && installHasSuffix(entries[static_cast<std::size_t>(i)].name, ".cnmt"))
            cnmtName = entries[static_cast<std::size_t>(i)].name;
    }
    if (cnmtName.empty()) {
        installLog("  no .cnmt file in content meta fs");
        fsDirClose(&dir);
        fsFsClose(&fs);
        return false;
    }
    FsFile file{};
    // ContentMeta 文件系统要求绝对路径（与 sphaira 的 "/" + name 写法一致）；
    // 裸文件名会返回 0x2eea02 (ResultInvalidPathFormat)。
    std::string cnmtPath = "/" + cnmtName;
    rc = fsFsOpenFile(&fs, cnmtPath.c_str(), FsOpenMode_Read, &file);
    if (R_FAILED(rc)) {
        installLog("  fsFsOpenFile(\"" + cnmtPath + "\") failed: " + hex32(rc));
        rc = fsFsOpenFile(&fs, cnmtName.c_str(), FsOpenMode_Read, &file);
        if (R_FAILED(rc)) {
            installLog("  fsFsOpenFile(\"" + cnmtName + "\") failed: " + hex32(rc));
            fsDirClose(&dir);
            fsFsClose(&fs);
            return false;
        }
    }
    s64 size = 0;
    rc = fsFileGetSize(&file, &size);
    if (R_FAILED(rc) || size <= 0 || size > 1024 * 1024) {
        installLog("  fsFileGetSize failed: " + hex32(rc) + " size=" + std::to_string(static_cast<long long>(size)));
        fsFileClose(&file);
        fsDirClose(&dir);
        fsFsClose(&fs);
        return false;
    }
    cnmtData.resize(static_cast<std::size_t>(size));
    u64 bytesRead = 0;
    rc = fsFileRead(&file, 0, cnmtData.data(), cnmtData.size(), FsReadOption_None, &bytesRead);
    const bool ok = R_SUCCEEDED(rc) && bytesRead == static_cast<u64>(size);
    if (!ok) installLog("  fsFileRead failed: " + hex32(rc) + " bytes=" + std::to_string(bytesRead));
    fsFileClose(&file);
    fsDirClose(&dir);
    fsFsClose(&fs);
    return ok;
}

inline bool writeNca(std::ifstream& package, const PackageEntry& entry, NcmContentStorage* cs,
                     const std::array<std::uint8_t, 16>& id, const std::atomic<bool>& cancel,
                     GameInstallProgress* progress, Result& rc) {
    const auto* contentId = reinterpret_cast<const NcmContentId*>(id.data());
    installLog("  write nca: " + entry.name + " size=" + std::to_string(entry.size));
    bool has = false;
    rc = ncmContentStorageHas(cs, &has, contentId);
    if (R_FAILED(rc)) {
        installLog("    Has failed: " + hex32(rc));
        return false;
    }
    if (has) {
        installLog("    already registered, skipped");
        if (progress) progress->done.store(progress->done.load() + entry.size);
        return true;
    }

    NcmPlaceHolderId placeholder{};
    rc = ncmContentStorageGeneratePlaceHolderId(cs, &placeholder);
    if (R_FAILED(rc)) {
        installLog("    GeneratePlaceHolderId failed: " + hex32(rc));
        return false;
    }
    rc = ncmContentStorageCreatePlaceHolder(cs, contentId, &placeholder, static_cast<s64>(entry.size));
    if (R_FAILED(rc)) {
        installLog("    CreatePlaceHolder failed: " + hex32(rc));
        ncmContentStorageDeletePlaceHolder(cs, &placeholder);
        return false;
    }
    std::vector<unsigned char> buffer(512 * 1024);
    std::uint64_t offset = 0;
    bool ok = true;
    while (offset < entry.size) {
        if (cancel.load()) {
            installLog("    cancelled at offset " + std::to_string(offset));
            ok = false;
            break;
        }
        const auto chunk = static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), entry.size - offset));
        if (!installReadAt(package, entry.offset + offset, buffer.data(), chunk)) {
            installLog("    package read failed at offset " + std::to_string(entry.offset + offset));
            ok = false;
            break;
        }
        rc = ncmContentStorageWritePlaceHolder(cs, &placeholder, offset, buffer.data(), chunk);
        if (R_FAILED(rc)) {
            installLog("    WritePlaceHolder failed at offset " + std::to_string(offset) + ": " + hex32(rc));
            ok = false;
            break;
        }
        offset += chunk;
        if (progress) progress->done.store(progress->done.load() + chunk);
    }
    if (ok) {
        rc = ncmContentStorageRegister(cs, contentId, &placeholder);
        if (R_FAILED(rc)) installLog("    Register failed: " + hex32(rc));
    }
    ncmContentStorageDeletePlaceHolder(cs, &placeholder);
    if (ok && R_SUCCEEDED(rc)) installLog("    wrote and registered " + std::to_string(entry.size) + " bytes");
    return ok && R_SUCCEEDED(rc);
}

inline bool writeNcz(std::ifstream& package, const PackageEntry& entry, NcmContentStorage* cs,
                     const std::array<std::uint8_t, 16>& id, std::uint64_t expectedSize,
                     std::uint64_t& ncaSizeOut, const std::atomic<bool>& cancel,
                     GameInstallProgress* progress, Result& rc, std::string& error) {
    ncaSizeOut = 0;
    const auto* contentId = reinterpret_cast<const NcmContentId*>(id.data());
    installLog("  write ncz: " + entry.name + " compressed=" + std::to_string(entry.size) +
               " expected=" + std::to_string(expectedSize));
    NczReader reader;
    std::string reason;
    if (!reader.open(package, entry.offset, entry.size, expectedSize, reason)) {
        error = reason;
        installLog("    ncz open failed: " + reason);
        return false;
    }
    const std::uint64_t ncaSize = reader.ncaSize();
    ncaSizeOut = ncaSize;
    installLog("    ncz ncaSize=" + std::to_string(ncaSize) +
               " sections=" + std::to_string(reader.info().sections.size()) +
               (reader.blockMode() ? " block-mode" : " solid-mode"));
    bool has = false;
    rc = ncmContentStorageHas(cs, &has, contentId);
    if (R_FAILED(rc)) {
        installLog("    Has failed: " + hex32(rc));
        error = "查询内容注册状态失败 " + hex32(rc);
        return false;
    }
    if (has) {
        installLog("    already registered, skipped");
        if (progress) progress->done.store(progress->done.load() + ncaSize);
        return true;
    }
    NcmPlaceHolderId placeholder{};
    rc = ncmContentStorageGeneratePlaceHolderId(cs, &placeholder);
    if (R_FAILED(rc)) {
        installLog("    GeneratePlaceHolderId failed: " + hex32(rc));
        error = "创建占位标识失败 " + hex32(rc);
        return false;
    }
    rc = ncmContentStorageCreatePlaceHolder(cs, contentId, &placeholder, static_cast<s64>(ncaSize));
    if (R_FAILED(rc)) {
        installLog("    CreatePlaceHolder failed: " + hex32(rc));
        ncmContentStorageDeletePlaceHolder(cs, &placeholder);
        error = "创建内容占位失败 " + hex32(rc);
        return false;
    }
    std::vector<unsigned char> buffer(512 * 1024);
    std::uint64_t offset = 0;
    bool ok = true;
    while (offset < ncaSize) {
        if (cancel.load()) {
            installLog("    cancelled at offset " + std::to_string(offset));
            error = "安装已取消";
            ok = false;
            break;
        }
        const auto want = static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), ncaSize - offset));
        std::size_t got = 0;
        if (!reader.read(buffer.data(), want, got, reason)) {
            installLog("    ncz read failed at offset " + std::to_string(offset) + ": " + reason);
            error = reason.empty() ? "读取 NCZ 数据失败" : reason;
            ok = false;
            break;
        }
        if (!got) {
            installLog("    ncz produced no data at offset " + std::to_string(offset));
            error = "NCZ 解压未产生数据";
            ok = false;
            break;
        }
        rc = ncmContentStorageWritePlaceHolder(cs, &placeholder, offset, buffer.data(), got);
        if (R_FAILED(rc)) {
            installLog("    WritePlaceHolder failed at offset " + std::to_string(offset) + ": " + hex32(rc));
            error = "写入游戏内容失败 " + hex32(rc);
            ok = false;
            break;
        }
        offset += got;
        if (progress) progress->done.store(progress->done.load() + got);
    }
    if (ok) {
        rc = ncmContentStorageRegister(cs, contentId, &placeholder);
        if (R_FAILED(rc)) {
            installLog("    Register failed: " + hex32(rc));
            error = "注册游戏内容失败 " + hex32(rc);
        }
    }
    ncmContentStorageDeletePlaceHolder(cs, &placeholder);
    if (ok && R_SUCCEEDED(rc))
        installLog("    wrote and registered " + std::to_string(ncaSize) + " bytes (decompressed from " +
                   std::to_string(entry.size) + ")");
    return ok && R_SUCCEEDED(rc);
}
} // namespace game_install_detail

inline bool installGamePackage(const std::string& path, const std::atomic<bool>& cancel,
                               std::string& error, GameInstallProgress* progress = nullptr) {
    error.clear();
    if (progress) {
        progress->done.store(0);
        progress->total.store(0);
        progress->stage.store(0);
    }
    game_install_detail::InstallLogGuard logGuard;
    game_install_detail::installLog("=== install start ===");
    game_install_detail::installLog("package: " + path);
    const auto package = readGamePackageEntries(path);
    if (!package.valid) {
        error = package.error;
        game_install_detail::installLog("package parse failed: " + error);
        return false;
    }
    game_install_detail::installLog("container entries: " + std::to_string(package.entries.size()));
    for (const auto& entry : package.entries) {
        game_install_detail::installLog("  entry " + entry.name + " size=" + std::to_string(entry.size));
    }
    if (cancel.load()) { error = "安装已取消"; return false; }
    std::vector<const PackageEntry*> cnmtNcas;
    for (const auto& entry : package.entries) {
        std::string lower = entry.name;
        for (char& c : lower) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        if (installHasSuffix(lower, ".cnmt.nca") || installHasSuffix(lower, ".cnmt.ncz")) cnmtNcas.push_back(&entry);
    }
    if (cnmtNcas.empty()) {
        error = "安装包中未找到 CNMT 元数据";
        game_install_detail::installLog(error);
        return false;
    }
    game_install_detail::installLog("cnmt nca count: " + std::to_string(cnmtNcas.size()));
    std::ifstream file(path, std::ios::binary);
    if (!file) { error = "无法打开安装包"; return false; }

    // 导入包内票据；没有票据（XCI）或导入失败不阻止后续安装，仅记录。
    const auto findEntry = [&](const std::string& name) -> const PackageEntry* {
        for (const auto& entry : package.entries) if (entry.name == name) return &entry;
        return nullptr;
    };
    std::vector<std::string> tikNames, certNames;
    for (const auto& entry : package.entries) {
        std::string lower = entry.name;
        for (char& c : lower) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        if (installHasSuffix(lower, ".tik")) tikNames.push_back(entry.name);
        else if (installHasSuffix(lower, ".cert")) certNames.push_back(entry.name);
    }
    game_install_detail::installLog("tickets: " + std::to_string(tikNames.size()) +
                                    " certs: " + std::to_string(certNames.size()));
    for (const auto& tikName : tikNames) {
        const auto* tikEntry = findEntry(tikName);
        const auto base = tikName.substr(0, tikName.size() - 4);
        const PackageEntry* certEntry = findEntry(base + ".cert");
        if (!certEntry && tikNames.size() == 1 && certNames.size() == 1) certEntry = findEntry(certNames.front());
        if (!tikEntry || !tikEntry->size || tikEntry->size > 64 * 1024 || !certEntry ||
            !certEntry->size || certEntry->size > 64 * 1024) {
            game_install_detail::installLog("  ticket skipped (invalid or missing cert): " + tikName);
            continue;
        }
        std::vector<unsigned char> tik(static_cast<std::size_t>(tikEntry->size));
        std::vector<unsigned char> cert(static_cast<std::size_t>(certEntry->size));
        if (!installReadAt(file, tikEntry->offset, tik.data(), tik.size()) ||
            !installReadAt(file, certEntry->offset, cert.data(), cert.size())) {
            game_install_detail::installLog("  ticket read failed: " + tikName);
            continue;
        }
        const Result ticketRc = game_install_detail::importTicket(tik.data(), tik.size(), cert.data(), cert.size());
        game_install_detail::installLog("  importTicket " + tikName + ": " + game_install_detail::hex32(ticketRc));
    }

    bool fsReady = false, ncmReady = false, nsReady = false;
    bool csOpened = false, dbOpened = false, appManReady = false;
    NcmContentStorage cs{};
    NcmContentMetaDatabase db{};
    Service appMan{};
    Result rc = 0;
    const NcmStorageId storage = NcmStorageId_SdCard;
    const auto cleanup = [&]() {
        if (appManReady) serviceClose(&appMan);
        if (dbOpened) ncmContentMetaDatabaseClose(&db);
        if (csOpened) ncmContentStorageClose(&cs);
        if (ncmReady) ncmExit();
        if (nsReady) nsExit();
        if (fsReady) fsExit();
    };
    const auto fail = [&](const std::string& message) {
        error = message;
        game_install_detail::installLog("failed: " + error);
        cleanup();
        return false;
    };

    rc = fsInitialize();
    game_install_detail::installLog("fsInitialize: " + game_install_detail::hex32(rc));
    if (R_FAILED(rc)) return fail("文件系统服务不可用 " + game_install_detail::hex32(rc));
    fsReady = true;

    rc = ncmInitialize();
    game_install_detail::installLog("ncmInitialize: " + game_install_detail::hex32(rc));
    if (R_FAILED(rc)) return fail("内容管理服务不可用 " + game_install_detail::hex32(rc));
    ncmReady = true;

    rc = ncmOpenContentStorage(&cs, storage);
    game_install_detail::installLog("ncmOpenContentStorage: " + game_install_detail::hex32(rc));
    if (R_FAILED(rc)) return fail("无法打开 SD 卡内容存储 " + game_install_detail::hex32(rc));
    csOpened = true;

    rc = ncmOpenContentMetaDatabase(&db, storage);
    game_install_detail::installLog("ncmOpenContentMetaDatabase: " + game_install_detail::hex32(rc));
    if (R_FAILED(rc)) return fail("无法打开 SD 卡元数据数据库 " + game_install_detail::hex32(rc));
    dbOpened = true;

    rc = nsInitialize();
    game_install_detail::installLog("nsInitialize: " + game_install_detail::hex32(rc));
    if (R_FAILED(rc)) return fail("应用管理服务不可用 " + game_install_detail::hex32(rc));
    nsReady = true;

    rc = nsGetApplicationManagerInterface(&appMan);
    game_install_detail::installLog("nsGetApplicationManagerInterface: " + game_install_detail::hex32(rc));
    if (R_FAILED(rc)) return fail("无法获取应用管理接口 " + game_install_detail::hex32(rc));
    appManReady = true;

    if (progress) {
        std::uint64_t total = 0;
        for (const auto* entry : cnmtNcas) total += entry->size;
        progress->total.store(total);
        progress->done.store(0);
        progress->stage.store(1);
    }

    bool ok = true;
    for (const auto* cnmtEntry : cnmtNcas) {
        if (cancel.load()) { error = "安装已取消"; ok = false; break; }
        game_install_detail::installLog("-- cnmt: " + cnmtEntry->name + " size=" + std::to_string(cnmtEntry->size));
        std::array<std::uint8_t, 16> cnmtId{};
        if (!installNcaIdFromName(cnmtEntry->name, cnmtId)) { error = "CNMT NCA 文件名无效"; ok = false; break; }
        std::uint64_t cnmtEntrySize = cnmtEntry->size;
        std::string cnmtLower = cnmtEntry->name;
        for (char& c : cnmtLower) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
        const bool cnmtCompressed = installHasSuffix(cnmtLower, ".ncz");
        if (cnmtCompressed) {
            if (!game_install_detail::writeNcz(file, *cnmtEntry, &cs, cnmtId, 0, cnmtEntrySize, cancel,
                                               progress, rc, error)) {
                if (error.empty()) error = "写入 CNMT 压缩内容失败 " + game_install_detail::hex32(rc);
                ok = false;
                break;
            }
            if (progress) progress->total.store(progress->total.load() + (cnmtEntrySize - cnmtEntry->size));
        } else if (!game_install_detail::writeNca(file, *cnmtEntry, &cs, cnmtId, cancel, progress, rc)) {
            error = "写入 CNMT 内容失败 " + game_install_detail::hex32(rc);
            ok = false;
            break;
        }
        if (progress) progress->stage.store(2);
        std::vector<std::uint8_t> cnmtData;
        if (!game_install_detail::readCnmtFromStorage(&cs, cnmtId, cnmtData, rc)) {
            error = "读取 CNMT 元数据失败 " + game_install_detail::hex32(rc);
            ok = false;
            break;
        }
        CnmtInfo cnmt;
        std::string cnmtReason;
        if (!parseCnmt(cnmtData, cnmt, &cnmtReason) || cnmt.titleId == 0) {
            game_install_detail::installLog("  parseCnmt failed: " +
                (cnmtReason.empty() ? std::string("titleId 为 0") : cnmtReason) +
                " size=" + std::to_string(cnmtData.size()));
            if (!cnmtData.empty()) {
                game_install_detail::installLog("  cnmt head:\n" + game_install_detail::hexDump(
                    cnmtData.data(), std::min<std::size_t>(0x60, cnmtData.size())));
                game_install_detail::dumpDebugFile("sdmc:/switch/Ntream/cnmt-failed.bin", cnmtData);
            }
            error = "CNMT 元数据无效";
            ok = false;
            break;
        }
        game_install_detail::installLog("  cnmt title=" + game_install_detail::hex64(cnmt.titleId) +
            " version=" + std::to_string(cnmt.version) +
            " type=" + game_install_detail::hex32(cnmt.metaType) +
            " ext=" + std::to_string(cnmt.extendedHeaderSize) +
            " contents=" + std::to_string(cnmt.contentCount) +
            " metas=" + std::to_string(cnmt.contentMetaCount) +
            " attrs=" + std::to_string(cnmt.attributes) +
            " patchExt=" + std::to_string(cnmt.patchExtendedData.size()));
        const NcmContentMetaKey metaKey{cnmt.titleId, cnmt.version, cnmt.metaType,
                                        NcmContentInstallType_Full, {0, 0}};
        const auto installMeta = buildInstallContentMeta(cnmt, makeCnmtContentInfo(cnmtId, cnmtEntrySize));
        game_install_detail::installLog("  installMeta bytes=" + std::to_string(installMeta.size()));
        rc = ncmContentMetaDatabaseSet(&db, &metaKey, installMeta.data(), installMeta.size());
        game_install_detail::installLog("  ncmContentMetaDatabaseSet: " + game_install_detail::hex32(rc));
        if (R_FAILED(rc)) { error = "写入内容元数据记录失败 " + game_install_detail::hex32(rc); ok = false; break; }
        rc = ncmContentMetaDatabaseCommit(&db);
        game_install_detail::installLog("  ncmContentMetaDatabaseCommit: " + game_install_detail::hex32(rc));
        if (R_FAILED(rc)) { error = "提交内容元数据失败 " + game_install_detail::hex32(rc); ok = false; break; }

        const auto baseId = installBaseTitleId(cnmt.titleId, cnmt.metaType);
        s32 count = 0;
        rc = nsCountApplicationContentMeta(baseId, &count);
        game_install_detail::installLog("  nsCountApplicationContentMeta: " + game_install_detail::hex32(rc) +
                                        " count=" + std::to_string(count));
        if (R_FAILED(rc) && rc != 0x410) { error = "读取已安装应用记录失败 " + game_install_detail::hex32(rc); ok = false; break; }
        std::vector<game_install_detail::ContentStorageRecord> records;
        if (count > 0 && count <= 256) {
            records.resize(static_cast<std::size_t>(count));
            std::uint32_t read = 0;
            rc = game_install_detail::listApplicationRecordContentMeta(&appMan, baseId, records.data(),
                                                                       records.size() * sizeof(game_install_detail::ContentStorageRecord), &read);
            game_install_detail::installLog("  listApplicationRecordContentMeta: " + game_install_detail::hex32(rc) +
                                            " read=" + std::to_string(read));
            if (R_FAILED(rc) || read != static_cast<std::uint32_t>(count)) {
                error = "读取应用记录列表失败 " + game_install_detail::hex32(rc);
                ok = false;
                break;
            }
            records.resize(read);
        }
        records.push_back(game_install_detail::ContentStorageRecord{metaKey, static_cast<std::uint8_t>(storage), {}});
        rc = game_install_detail::deleteApplicationRecord(&appMan, baseId);
        game_install_detail::installLog("  deleteApplicationRecord: " + game_install_detail::hex32(rc));
        rc = game_install_detail::pushApplicationRecord(&appMan, baseId, records.data(), records.size());
        game_install_detail::installLog("  pushApplicationRecord: " + game_install_detail::hex32(rc) +
                                        " records=" + std::to_string(records.size()));
        if (R_FAILED(rc)) { error = "更新应用记录失败 " + game_install_detail::hex32(rc); ok = false; break; }

        if (progress) {
            std::uint64_t extra = 0;
            for (const auto& ci : cnmt.contentInfos) if (ci[0x16] <= 5) extra += installContentSize(ci);
            progress->total.store(progress->total.load() + extra);
            progress->stage.store(1);
        }
        for (const auto& ci : cnmt.contentInfos) {
            if (cancel.load()) { error = "安装已取消"; ok = false; break; }
            if (ci[0x16] > 5) continue;
            std::array<std::uint8_t, 16> id{};
            std::copy(ci.begin(), ci.begin() + 16, id.begin());
            const auto size = installContentSize(ci);
            const PackageEntry* target = nullptr;
            const PackageEntry* compressedTarget = nullptr;
            for (const auto& entry : package.entries) {
                std::array<std::uint8_t, 16> entryId{};
                if (!installNcaIdFromName(entry.name, entryId) || entryId != id) continue;
                std::string lower = entry.name;
                for (char& c : lower) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
                if (installHasSuffix(lower, ".ncz")) { compressedTarget = &entry; continue; }
                if (entry.size != size) continue;
                target = &entry;
                break;
            }
            if (!target && compressedTarget) {
                std::uint64_t ncaSize = 0;
                if (!game_install_detail::writeNcz(file, *compressedTarget, &cs, id, size, ncaSize, cancel,
                                                   progress, rc, error)) {
                    if (error.empty()) error = "写入游戏压缩内容失败 " + game_install_detail::hex32(rc);
                    game_install_detail::installLog("  ncz content failed: " + game_install_detail::hexId(id) +
                                                    " error=" + error);
                    ok = false;
                    break;
                }
                continue;
            }
            if (!target) {
                error = "安装包缺少内容文件 " + game_install_detail::hexId(id);
                game_install_detail::installLog("  missing content: " + game_install_detail::hexId(id) +
                                                " size=" + std::to_string(size));
                ok = false;
                break;
            }
            if (!game_install_detail::writeNca(file, *target, &cs, id, cancel, progress, rc)) {
                error = "写入游戏内容失败 " + game_install_detail::hex32(rc);
                ok = false;
                break;
            }
        }
        if (!ok) break;
    }
    if (ok) {
        rc = serviceDispatch(&appMan, 401); // InvalidateAllApplicationControlCache
        game_install_detail::installLog("  InvalidateAllApplicationControlCache: " + game_install_detail::hex32(rc));
        if (progress) { progress->done.store(progress->total.load()); progress->stage.store(3); }
    }
    cleanup();
    game_install_detail::installLog(std::string("=== install ") + (ok ? "success" : "failed: " + error) + " ===");
    return ok;
}
#else
struct GameInstallProgress {
    std::atomic<std::uint64_t> done{0};
    std::atomic<std::uint64_t> total{0};
    std::atomic<int> stage{0};
};
inline bool installGamePackage(const std::string&, const std::atomic<bool>&, std::string& error,
                               GameInstallProgress* = nullptr) {
    error = "当前平台不支持游戏安装";
    return false;
}
#endif
}
