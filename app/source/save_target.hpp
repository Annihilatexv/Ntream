#pragma once
#include <ntream/cloud.hpp>
#include <cerrno>
#include <cstdio>
#include <fcntl.h>
#include <string>
#include <unistd.h>

struct SaveTarget {
    std::string fid = "0";
    std::string name = "根目录";
    bool remember = false;
};

class SaveTargetStore {
    static constexpr const char* path = "sdmc:/switch/Ntream/save-target.dat";
    static constexpr const char* temp = "sdmc:/switch/Ntream/save-target.tmp";
    static bool cleanName(const std::string& value, std::string& out) {
        if (value.empty() || value.size() > 4096) return false;
        for (unsigned char c : value) if (c < 32 || c == 127) return false;
        out = value;
        return true;
    }
    static bool removeFile(const char* file) {
        return std::remove(file) == 0 || errno == ENOENT;
    }
public:
    static SaveTarget load() {
        SaveTarget out;
        std::FILE* file = std::fopen(path, "rb");
        if (!file) return out;
        char buffer[4352] = {};
        const auto size = std::fread(buffer, 1, sizeof(buffer) - 1, file);
        std::fclose(file);
        if (!size || buffer[size - 1] != '\n') return out;
        const std::string line(buffer, size - 1);
        const auto tab = line.find('\t');
        if (tab == std::string::npos) return out;
        const auto fid = line.substr(0, tab);
        std::string name;
        if (!(fid == "0" || ntream::validCloudId(fid))) return out;
        if (!cleanName(line.substr(tab + 1), name)) return out;
        out.fid = fid;
        out.name = name;
        out.remember = true;
        return out;
    }
    static bool store(const SaveTarget& target) {
        if (!target.remember) return removeFile(path);
        if (!(target.fid == "0" || ntream::validCloudId(target.fid))) return false;
        std::string name;
        if (!cleanName(target.name, name)) return false;
        if (!removeFile(temp)) return false;
        const int fd = ::open(temp, O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (fd < 0) return false;
        const std::string line = target.fid + "\t" + name + "\n";
        std::size_t pos = 0;
        bool ok = true;
        while (pos < line.size()) {
            const auto n = ::write(fd, line.data() + pos, line.size() - pos);
            if (n <= 0) { ok = false; break; }
            pos += static_cast<std::size_t>(n);
        }
        if (::close(fd) != 0) ok = false;
        if (ok && removeFile(path) && std::rename(temp, path) == 0) return true;
        removeFile(temp);
        return false;
    }
};
