#pragma once
#include "theme.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace ntream::settings {
inline constexpr const char* Path = "sdmc:/switch/Ntream/settings.json";
inline constexpr const char* Temp = "sdmc:/switch/Ntream/settings.tmp";

struct Settings { theme::Mode mode = theme::Mode::Dark; int parallelDownloads=2; };

inline Settings load() {
    Settings out;
    if (FILE* f = std::fopen(Path, "rb")) {
        std::string body(1025, '\0');
        const auto n = std::fread(body.data(), 1, body.size(), f);
        std::fclose(f);
        body.resize(n);
        const auto key=body.find("\"parallelDownloads\"");
        if(key!=std::string::npos){
            const auto colon=body.find(':',key);
            if(colon!=std::string::npos){
                const auto value=std::strtol(body.c_str()+colon+1,nullptr,10);
                if(value>=1 && value<=5)out.parallelDownloads=static_cast<int>(value);
            }
        }
        if (body.find("\"light\"") != std::string::npos) out.mode = theme::Mode::Light;
        else if (body.find("\"dark\"") != std::string::npos) out.mode = theme::Mode::Dark;
    }
    return out;
}

inline bool save(theme::Mode mode,int parallelDownloads) {
    std::remove(Temp);
    FILE* f = std::fopen(Temp, "wb");
    if (!f) return false;
    const std::string body = std::string("{\"schema\":1,\"theme\":\"") +
        (mode == theme::Mode::Light ? "light" : "dark") +
        "\",\"parallelDownloads\":" + std::to_string(std::clamp(parallelDownloads,1,5)) + "}\n";
    const bool ok = std::fwrite(body.data(), 1, body.size(), f) == body.size();
    if (std::fclose(f) != 0) return false;
    if (!ok) { std::remove(Temp); return false; }
    std::remove(Path);
    if (std::rename(Temp, Path) == 0) return true;
    std::remove(Temp);
    return false;
}
}
