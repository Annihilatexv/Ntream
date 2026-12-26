#pragma once
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include <algorithm>
#include <ntream/search.hpp>

namespace ntream::favorites {
inline constexpr const char* Path = "sdmc:/switch/Ntream/favorites.txt";
inline constexpr const char* Temp = "sdmc:/switch/Ntream/favorites.tmp";

// Favorites are stored as one "pageUrl" per line (no credentials or share URLs).
inline std::vector<std::string> load() {
    std::vector<std::string> out;
    if (FILE* f = std::fopen(Path, "rb")) {
        std::string body(65537, '\0');
        const auto n = std::fread(body.data(), 1, body.size() - 1, f);
        std::fclose(f);
        body.resize(n);
        std::size_t pos = 0;
        while (pos < body.size()) {
            const auto end = body.find('\n', pos);
            std::string line = body.substr(pos, end == std::string::npos ? end : end - pos);
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (!line.empty() && std::find(out.begin(), out.end(), line) == out.end() && out.size() < 500)
                out.push_back(line);
            if (end == std::string::npos) break;
            pos = end + 1;
        }
    }
    return out;
}

inline bool save(const std::vector<std::string>& urls) {
    std::remove(Temp);
    FILE* f = std::fopen(Temp, "wb");
    if (!f) return false;
    std::string body;
    for (const auto& u : urls) { body += u; body += '\n'; }
    const bool ok = std::fwrite(body.data(), 1, body.size(), f) == body.size();
    if (std::fclose(f) != 0) return false;
    if (!ok) { std::remove(Temp); return false; }
    std::remove(Path);
    if (std::rename(Temp, Path) == 0) return true;
    std::remove(Temp);
    return false;
}

inline bool has(const std::vector<std::string>& urls, const GameResult& game) {
    return std::any_of(game.listings.begin(), game.listings.end(), [&](const auto& l) {
        return !l.pageUrl.empty() && std::find(urls.begin(), urls.end(), l.pageUrl) != urls.end();
    });
}

inline bool toggle(std::vector<std::string>& urls, const GameResult& game) {
    if (game.listings.empty() || game.listings.front().pageUrl.empty()) return false;
    const auto& url = game.listings.front().pageUrl;
    const auto it = std::find(urls.begin(), urls.end(), url);
    if (it != urls.end()) urls.erase(it);
    else if (urls.size() < 500) urls.push_back(url);
    else return false;
    return save(urls);
}
} // namespace ntream::favorites
