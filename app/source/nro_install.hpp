#pragma once
#include <ntream/download.hpp>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace ntream {
inline bool isNroName(const std::string& name) {
    if (name.size() <= 4 || !validDownloadName(name)) return false;
    const auto i = name.size() - 4;
    return name[i] == '.' && (name[i+1] == 'n' || name[i+1] == 'N') &&
        (name[i+2] == 'r' || name[i+2] == 'R') && (name[i+3] == 'o' || name[i+3] == 'O');
}

inline bool nroInstallTargetAvailable(const std::string& destination, const std::string& name) {
    if (!isNroName(name)) return false;
    struct stat info{};
    const auto target = destination + "/" + name;
    return stat(target.c_str(), &info) != 0 && errno == ENOENT;
}

inline const char* installHomebrewNro(const std::string& directory, const std::string& destination,
                                    const std::string& name, const std::atomic<bool>& cancel) {
    if (!isNroName(name)) return "请选择 NRO 自制程序";
    if (cancel.load()) return "安装已取消";
    const auto source = directory + "/" + name;
    const auto target = destination + "/" + name;
    struct stat info{};
    if (!nroInstallTargetAvailable(destination, name))
        return "安装目标已存在或不可访问，未覆盖";
    const int input = open(source.c_str(), O_RDONLY);
    if (input < 0) return "无法打开已下载的安装文件";
    std::array<unsigned char, 0x80> header{};
    const auto count = read(input, header.data(), header.size());
    const auto read32 = [&](std::size_t at) {
        return std::uint32_t(header[at]) | std::uint32_t(header[at+1]) << 8 |
            std::uint32_t(header[at+2]) << 16 | std::uint32_t(header[at+3]) << 24;
    };
    const auto imageSize = read32(0x18);
    bool valid = count == static_cast<ssize_t>(header.size()) &&
        std::memcmp(header.data()+0x10, "NRO0", 4) == 0 && imageSize >= header.size() &&
        fstat(input, &info) == 0 && S_ISREG(info.st_mode) &&
        info.st_size >= static_cast<off_t>(header.size()) &&
        imageSize <= static_cast<std::uint64_t>(info.st_size) &&
        static_cast<std::uint64_t>(info.st_size) <= MaxDownloadBytes;
    for (std::size_t at : {0x20U, 0x28U, 0x30U}) {
        const auto offset = read32(at), length = read32(at+4);
        valid &= offset <= imageSize && length <= imageSize-offset;
    }
    if (!valid || lseek(input, 0, SEEK_SET) != 0) {
        close(input);
        return "NRO 文件无效或不完整";
    }
    const auto expected = static_cast<std::uint64_t>(info.st_size);
    std::string partial;
    int output = -1;
    for (int i = 0; i < 16; ++i) {
        partial = destination + "/Ntream-install-" + std::to_string(i) + ".part";
        output = open(partial.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (output >= 0 || errno != EEXIST) break;
    }
    if (output < 0) {close(input);return "无法创建安装临时文件，请检查 SD 卡";}
    std::array<char, 32*1024> buffer{};
    std::uint64_t copied = 0;
    const char* error = nullptr;
    while (!cancel.load() && !error) {
        const auto n = read(input, buffer.data(), buffer.size());
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 || (n > 0 && static_cast<std::uint64_t>(n) > expected-copied)) {
            error = "读取安装文件失败";break;
        }
        if (n == 0) break;
        ssize_t offset = 0;
        while (offset < n && !cancel.load()) {
            const auto written = write(output, buffer.data()+offset, static_cast<std::size_t>(n-offset));
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) {error = "安装写入失败，请检查 SD 卡空间";break;}
            offset += written;
            copied += static_cast<std::uint64_t>(written);
        }
    }
    close(input);
    if (close(output) != 0 && !error) error = "无法完成安装写入";
    if (cancel.load()) error = "安装已取消";
    if (!error && copied != expected) error = "安装文件大小不一致";
    if (!error && (stat(target.c_str(), &info) == 0 || errno != ENOENT ||
                   std::rename(partial.c_str(), target.c_str()) != 0))
        error = "无法发布安装文件，未覆盖现有文件";
    if (error) std::remove(partial.c_str());
    return error;
}
}
