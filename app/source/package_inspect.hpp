#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace ntream {
enum class GamePackageFormat { Unsupported, Nsp, Nsz, Xci, Xcz };
struct GamePackageInspection {
    GamePackageFormat format = GamePackageFormat::Unsupported;
    bool valid = false;
    std::uint64_t bytes = 0;
    std::uint32_t entries = 0;
    std::string summary;
};
inline std::uint32_t packageLe32(const unsigned char* p) {
    return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) |
        (std::uint32_t(p[2]) << 16) | (std::uint32_t(p[3]) << 24);
}
inline std::uint64_t packageLe64(const unsigned char* p) {
    return std::uint64_t(packageLe32(p)) | (std::uint64_t(packageLe32(p + 4)) << 32);
}
inline std::string packageLower(std::string value) {
    for (char& c : value) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    return value;
}
inline GamePackageFormat gamePackageFormat(const std::string& path) {
    const auto slash = path.find_last_of("/\\");
    const auto name = packageLower(path.substr(slash == std::string::npos ? 0 : slash + 1));
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".nsp") == 0) return GamePackageFormat::Nsp;
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".nsz") == 0) return GamePackageFormat::Nsz;
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".xci") == 0) return GamePackageFormat::Xci;
    if (name.size() > 4 && name.compare(name.size() - 4, 4, ".xcz") == 0) return GamePackageFormat::Xcz;
    return GamePackageFormat::Unsupported;
}
inline bool isGamePackageName(const std::string& path) {
    return gamePackageFormat(path) != GamePackageFormat::Unsupported;
}
inline bool packageRead(std::ifstream& file, std::uint64_t offset, void* data, std::size_t size) {
    if (offset > static_cast<std::uint64_t>(std::numeric_limits<std::streamoff>::max()) ||
        size > static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max())) return false;
    file.clear();
    file.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    return file && static_cast<bool>(file.read(static_cast<char*>(data), static_cast<std::streamsize>(size)));
}
inline bool packageValidName(const std::string& name) {
    if (name.empty() || name == "." || name == "..") return false;
    for (unsigned char c : name) if (c < 32 || c == 127 || c == '/' || c == '\\') return false;
    return true;
}
inline bool packageValidateNcz(std::ifstream& file, std::uint64_t offset, std::uint64_t size) {
    if (size < 0x4010 + 64) return false;
    std::array<unsigned char, 0x10> head{};
    if (!packageRead(file, offset + 0x4000, head.data(), head.size()) ||
        std::memcmp(head.data(), "NCZSECTN", 8) != 0) return false;
    const auto sections = packageLe64(head.data() + 8);
    if (sections == 0 || sections > 4096) return false;
    const std::uint64_t afterTable = 0x4010 + sections * 64;
    if (afterTable > size || size - afterTable < 8) return false;
    std::array<unsigned char, 8> magic{};
    if (!packageRead(file, offset + afterTable, magic.data(), magic.size())) return false;
    if (std::memcmp(magic.data(), "NCZBLOCK", 8) != 0) return true;
    if (size - afterTable < 24) return false;
    std::array<unsigned char, 24> block{};
    if (!packageRead(file, offset + afterTable, block.data(), block.size())) return false;
    const auto exponent = block[11];
    const auto blocks = packageLe32(block.data() + 12);
    if (exponent < 14 || exponent > 26 || blocks == 0 || blocks > (1u << 22)) return false;
    const std::uint64_t listBytes = std::uint64_t(blocks) * 4;
    return listBytes <= size - afterTable - block.size();
}
inline GamePackageInspection inspectGamePackage(const std::string& path) {
    GamePackageInspection result;
    result.format = gamePackageFormat(path);
    if (result.format == GamePackageFormat::Unsupported) {
        result.summary = "仅检查 NSP、NSZ、XCI 与 XCZ 容器；NRO 和其他格式不在范围内";
        return result;
    }
    std::ifstream file(path, std::ios::binary);
    if (!file) { result.summary = "无法打开本地安装包"; return result; }
    file.seekg(0, std::ios::end);
    const auto end = file.tellg();
    if (end < 0) { result.summary = "无法读取安装包大小"; return result; }
    result.bytes = static_cast<std::uint64_t>(end);
    if (result.bytes < 0x10) { result.summary = "文件过短，不是完整安装包"; return result; }

    if (result.format == GamePackageFormat::Nsp || result.format == GamePackageFormat::Nsz) {
        std::array<unsigned char, 0x10> header{};
        if (!packageRead(file, 0, header.data(), header.size()) ||
            header[0] != 'P' || header[1] != 'F' || header[2] != 'S' || header[3] != '0') {
            result.summary = "NSP/NSZ 预检失败：缺少 PFS0 容器头"; return result;
        }
        const auto count = packageLe32(header.data() + 4);
        const auto stringBytes = packageLe32(header.data() + 8);
        if (count == 0 || count > 4096 || stringBytes == 0 || stringBytes > 1024 * 1024) {
            result.summary = "NSP/NSZ 预检失败：文件表数量或字符串区大小无效"; return result;
        }
        const std::uint64_t entriesBytes = std::uint64_t(count) * 0x18;
        const std::uint64_t dataBase = 0x10 + entriesBytes + stringBytes;
        if (dataBase > result.bytes) { result.summary = "NSP/NSZ 预检失败：文件表超出文件边界"; return result; }
        std::vector<unsigned char> strings(stringBytes), entries(static_cast<std::size_t>(entriesBytes));
        if (!packageRead(file, 0x10, entries.data(), entries.size()) ||
            !packageRead(file, 0x10 + entriesBytes, strings.data(), strings.size())) {
            result.summary = "NSP/NSZ 预检失败：文件表读取失败"; return result;
        }
        bool hasContent = false;
        std::uint32_t compressedCount = 0;
        std::vector<std::string> names;
        std::vector<std::pair<std::uint64_t, std::uint64_t>> ranges;
        names.reserve(count);
        ranges.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto* entry = entries.data() + std::size_t(i) * 0x18;
            const auto offset = packageLe64(entry);
            const auto size = packageLe64(entry + 8);
            const auto nameOffset = packageLe32(entry + 16);
            if (nameOffset >= strings.size() || offset > result.bytes - dataBase ||
                size > result.bytes - dataBase - offset) {
                result.summary = "NSP/NSZ 预检失败：文件条目越过容器边界"; return result;
            }
            auto terminator = nameOffset;
            while (terminator < strings.size() && strings[terminator] != 0) ++terminator;
            if (terminator == strings.size()) { result.summary = "NSP/NSZ 预检失败：文件名未结束"; return result; }
            const std::string entryName(reinterpret_cast<const char*>(strings.data() + nameOffset), terminator - nameOffset);
            if (!packageValidName(entryName) || std::find(names.begin(), names.end(), entryName) != names.end()) {
                result.summary = "NSP/NSZ 预检失败：文件名无效或重复"; return result;
            }
            names.push_back(entryName);
            if (size) ranges.emplace_back(offset, offset + size);
            const auto lowered = packageLower(entryName);
            if (lowered.size() >= 4 && lowered.compare(lowered.size() - 4, 4, ".nca") == 0) hasContent = true;
            if (lowered.size() >= 4 && lowered.compare(lowered.size() - 4, 4, ".ncz") == 0) {
                hasContent = true;
                if (!packageValidateNcz(file, dataBase + offset, size)) {
                    result.summary = "NSZ 预检失败：NCZ 压缩条目结构无效"; return result;
                }
                ++compressedCount;
            }
        }
        std::sort(ranges.begin(), ranges.end());
        for (std::size_t i = 1; i < ranges.size(); ++i) {
            if (ranges[i].first < ranges[i-1].second) {
                result.summary = "NSP/NSZ 预检失败：文件数据区间重叠"; return result;
            }
        }
        if (!hasContent) { result.summary = "NSP/NSZ 预检失败：未找到 NCA 或 NCZ 内容条目"; return result; }
        result.entries = count;
        result.valid = true;
        const std::string kind = result.format == GamePackageFormat::Nsz ? "NSZ" : "NSP";
        result.summary = kind + " 的 PFS0 文件表与数据边界有效（" + std::to_string(count) + " 项" +
            (compressedCount ? "，" + std::to_string(compressedCount) + " 项 NCZ 压缩" : "") +
            "）；不校验签名，安装时校验并解压内容";
        return result;
    }

    // XCI/XCZ CardHeader: HEAD at 0x100; root HFS0 offset and header size at 0x130/0x138.
    const bool isXcz = result.format == GamePackageFormat::Xcz;
    const std::string kind = isXcz ? "XCZ" : "XCI";
    const auto fail = [&](const std::string& reason) {
        result.summary = kind + " 预检失败：" + reason;
        return result;
    };
    std::array<unsigned char, 0x40> header{};
    if (result.bytes < 0x140 || !packageRead(file, 0x100, header.data(), header.size()) ||
        header[0] != 'H' || header[1] != 'E' || header[2] != 'A' || header[3] != 'D') {
        return fail("缺少有效 HEAD 卡头");
    }
    const auto rootOffset = packageLe64(header.data() + 0x30);
    const auto rootHeaderSize = packageLe64(header.data() + 0x38);
    if (rootOffset < 0x200 || rootOffset > result.bytes || result.bytes - rootOffset < 0x10 || rootHeaderSize < 0x10 ||
        rootHeaderSize > result.bytes - rootOffset) {
        return fail("根分区范围越过文件边界");
    }
    std::array<unsigned char, 0x10> root{};
    if (!packageRead(file, rootOffset, root.data(), root.size()) ||
        root[0] != 'H' || root[1] != 'F' || root[2] != 'S' || root[3] != '0') {
        return fail("根分区缺少 HFS0 容器头");
    }
    const auto count = packageLe32(root.data() + 4);
    const auto stringBytes = packageLe32(root.data() + 8);
    if (count == 0 || count > 4 || stringBytes == 0 || stringBytes > 4096) {
        return fail("根分区表数量或字符串区无效");
    }
    const std::uint64_t entriesBytes = std::uint64_t(count) * 0x40;
    const std::uint64_t minimumHeader = 0x10 + entriesBytes + stringBytes;
    if (minimumHeader > rootHeaderSize) return fail("根分区表超出声明的头部范围");
    std::vector<unsigned char> strings(stringBytes), entries(static_cast<std::size_t>(entriesBytes));
    if (!packageRead(file, rootOffset + 0x10, entries.data(), entries.size()) ||
        !packageRead(file, rootOffset + 0x10 + entriesBytes, strings.data(), strings.size())) {
        return fail("根分区表读取失败");
    }
    bool hasSecure = false;
    std::uint64_t secureOffset = 0, secureSize = 0;
    std::vector<std::string> names;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> ranges;
    names.reserve(count);
    ranges.reserve(count);
    const auto dataBase = rootOffset + rootHeaderSize;
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto* entry = entries.data() + std::size_t(i) * 0x40;
        const auto offset = packageLe64(entry);
        const auto size = packageLe64(entry + 8);
        const auto nameOffset = packageLe32(entry + 16);
        if (nameOffset >= strings.size() || dataBase > result.bytes || offset > result.bytes - dataBase ||
            size > result.bytes - dataBase - offset) {
            return fail("分区条目越过文件边界");
        }
        auto terminator = nameOffset;
        while (terminator < strings.size() && strings[terminator] != 0) ++terminator;
        if (terminator == strings.size()) return fail("分区名称未结束");
        const std::string partition(reinterpret_cast<const char*>(strings.data() + nameOffset), terminator - nameOffset);
        if (!packageValidName(partition) || std::find(names.begin(), names.end(), partition) != names.end()) {
            return fail("分区名称无效或重复");
        }
        names.push_back(partition);
        const auto lowered = packageLower(partition);
        if (lowered != "secure" && lowered != "normal" && lowered != "update" && lowered != "logo") {
            return fail("发现未知根分区");
        }
        if (lowered == "secure") {
            hasSecure = true;
            secureOffset = dataBase + offset;
            secureSize = size;
        }
        if (size) ranges.emplace_back(offset, offset + size);
    }
    std::sort(ranges.begin(), ranges.end());
    for (std::size_t i = 1; i < ranges.size(); ++i) {
        if (ranges[i].first < ranges[i-1].second) return fail("根分区数据区间重叠");
    }
    if (!hasSecure || secureSize < 0x10) return fail("未找到 secure 游戏分区");

    // Secure partition HFS0: file table and NCZ validation.
    std::array<unsigned char, 0x10> secure{};
    if (!packageRead(file, secureOffset, secure.data(), secure.size()) ||
        secure[0] != 'H' || secure[1] != 'F' || secure[2] != 'S' || secure[3] != '0') {
        return fail("secure 分区缺少 HFS0 容器头");
    }
    const auto secureCount = packageLe32(secure.data() + 4);
    const auto secureStringBytes = packageLe32(secure.data() + 8);
    if (secureCount == 0 || secureCount > 8192 || secureStringBytes == 0 ||
        secureStringBytes > 8u * 1024u * 1024u) {
        return fail("secure 分区表数量或字符串区无效");
    }
    const std::uint64_t secureEntriesBytes = std::uint64_t(secureCount) * 0x40;
    const std::uint64_t secureHeader = 0x10 + secureEntriesBytes + secureStringBytes;
    if (secureHeader > secureSize) return fail("secure 分区表超出分区边界");
    std::vector<unsigned char> secureStrings(secureStringBytes), secureEntries(static_cast<std::size_t>(secureEntriesBytes));
    if (!packageRead(file, secureOffset + 0x10, secureEntries.data(), secureEntries.size()) ||
        !packageRead(file, secureOffset + 0x10 + secureEntriesBytes, secureStrings.data(), secureStrings.size())) {
        return fail("secure 分区表读取失败");
    }
    const auto secureDataBase = secureOffset + secureHeader;
    bool hasContent = false;
    std::uint32_t compressedCount = 0;
    names.clear();
    ranges.clear();
    names.reserve(secureCount);
    ranges.reserve(secureCount);
    for (std::uint32_t i = 0; i < secureCount; ++i) {
        const auto* entry = secureEntries.data() + std::size_t(i) * 0x40;
        const auto offset = packageLe64(entry);
        const auto size = packageLe64(entry + 8);
        const auto nameOffset = packageLe32(entry + 16);
        if (nameOffset >= secureStrings.size() || offset > secureSize - secureHeader ||
            size > secureSize - secureHeader - offset) {
            return fail("secure 文件条目越过分区边界");
        }
        auto terminator = nameOffset;
        while (terminator < secureStrings.size() && secureStrings[terminator] != 0) ++terminator;
        if (terminator == secureStrings.size()) return fail("secure 文件名未结束");
        const std::string entryName(reinterpret_cast<const char*>(secureStrings.data() + nameOffset),
                                    terminator - nameOffset);
        if (!packageValidName(entryName) || std::find(names.begin(), names.end(), entryName) != names.end()) {
            return fail("secure 文件名无效或重复");
        }
        names.push_back(entryName);
        if (size) ranges.emplace_back(offset, offset + size);
        const auto lowered = packageLower(entryName);
        if (lowered.size() >= 4 && lowered.compare(lowered.size() - 4, 4, ".nca") == 0) hasContent = true;
        if (lowered.size() >= 4 && lowered.compare(lowered.size() - 4, 4, ".ncz") == 0) {
            hasContent = true;
            if (!packageValidateNcz(file, secureDataBase + offset, size)) {
                return fail("NCZ 压缩条目结构无效");
            }
            ++compressedCount;
        }
    }
    std::sort(ranges.begin(), ranges.end());
    for (std::size_t i = 1; i < ranges.size(); ++i) {
        if (ranges[i].first < ranges[i-1].second) return fail("secure 文件数据区间重叠");
    }
    if (!hasContent) return fail("secure 分区未找到 NCA 或 NCZ 内容条目");
    result.entries = secureCount;
    result.valid = true;
    result.summary = kind + " 的 HEAD 卡头、根 HFS0 分区表与 secure 文件表有效（" +
        std::to_string(secureCount) + " 项" +
        (compressedCount ? "，" + std::to_string(compressedCount) + " 项 NCZ 压缩" : "") +
        "）；不校验签名，" + std::string(compressedCount ? "安装时校验并解压内容" : "安装时校验内容");
    return result;
}
}
