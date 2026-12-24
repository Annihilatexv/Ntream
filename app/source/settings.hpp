#pragma once
#include "theme.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>

namespace ntream::settings {
inline constexpr const char* Path = "sdmc:/switch/Ntream/settings.json";
inline constexpr const char* Temp = "sdmc:/switch/Ntream/settings.tmp";

struct Settings { theme::Mode mode = theme::Mode::Dark; };

inline Settings load() {
    Settings out;
    if (FILE* f = std::fopen(Path, "rb")) {
        std::string body(1025, '\0');
        const auto n = std::fread(body.data(), 1, body.size(), f);
        std::fclose(f);
        body.resize(n);
        if (body.find("\"light\"") != std::string::npos) out.mode = theme::Mode::Light;
        else if (body.find("\"dark\"") != std::string::npos) out.mode = theme::Mode::Dark;
    }
    return out;
}

inline bool save(theme::Mode mode) {
    std::remove(Temp);
    FILE* f = std::fopen(Temp, "wb");
    if (!f) return false;
    const std::string body = std::string("{\"schema\":1,\"theme\":\"") +
        (mode == theme::Mode::Light ? "light" : "dark") + "\"}\n";
    const bool ok = std::fwrite(body.data(), 1, body.size(), f) == body.size();
    if (std::fclose(f) != 0) return false;
    if (!ok) { std::remove(Temp); return false; }
    std::remove(Path);
    if (std::rename(Temp, Path) == 0) return true;
    std::remove(Temp);
    return false;
}
}
