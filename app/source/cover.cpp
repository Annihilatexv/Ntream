#include "cover.hpp"
#include <ntream/http.hpp>
#include <algorithm>
#include <memory>
#include <fstream>
#include <cstdio>
#include <ctime>
#include <mutex>
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 8192
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

namespace {
std::mutex diskMutex, decodeMutex;
constexpr std::uint32_t CacheMagic = 0x3143544e; // NTC1
constexpr std::uint64_t MaxAge = 7 * 24 * 60 * 60;
std::string slotPath(const std::string& directory, const std::string& url) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (unsigned char c : url) { hash ^= c; hash *= 1099511628211ULL; }
    return directory + "/" + std::to_string(hash % CoverDiskSlots) + ".bin";
}
template <typename T> bool readValue(std::ifstream& file, T& value) {
    return static_cast<bool>(file.read(reinterpret_cast<char*>(&value), sizeof(value)));
}
template <typename T> void writeValue(std::ofstream& file, T value) {
    file.write(reinterpret_cast<const char*>(&value), sizeof(value));
}
bool validSize(std::uint32_t w, std::uint32_t h) {
    return w > 0 && h > 0 && w <= CoverWidth && h <= CoverHeight;
}
bool cancelled(const std::atomic<bool>* flag) {
    return flag && flag->load(std::memory_order_relaxed);
}
}
bool readCoverCache(const std::string& directory, Cover& cover) {
    if (directory.empty() || cover.url.empty() || cover.url.size() > 2048) return false;
    std::lock_guard<std::mutex> lock(diskMutex);
    std::ifstream file(slotPath(directory, cover.url), std::ios::binary);
    std::uint32_t magic = 0, size = 0, w = 0, h = 0;
    std::uint64_t saved = 0;
    if (!readValue(file, magic) || !readValue(file, size) || !readValue(file, w) ||
        !readValue(file, h) || !readValue(file, saved) || magic != CacheMagic ||
        size != cover.url.size() || !validSize(w, h)) return false;
    const auto now = std::time(nullptr);
    if (now > 0 && saved > 0 && static_cast<std::uint64_t>(now) >= saved &&
        static_cast<std::uint64_t>(now) - saved > MaxAge) return false;
    std::string url(size, '\0');
    if (!file.read(url.data(), size) || url != cover.url) return false;
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(w) * h);
    if (!file.read(reinterpret_cast<char*>(pixels.data()), pixels.size() * sizeof(std::uint32_t)) ||
        file.peek() != std::char_traits<char>::eof()) return false;
    cover.width = static_cast<int>(w); cover.height = static_cast<int>(h);
    cover.pixels = std::move(pixels); cover.error.clear();
    return true;
}
bool writeCoverCache(const std::string& directory, const Cover& cover) {
    if (directory.empty() || cover.url.empty() || cover.url.size() > 2048 ||
        !cover.error.empty() || !validSize(cover.width, cover.height) ||
        cover.pixels.size() != static_cast<std::size_t>(cover.width) * cover.height) return false;
    std::lock_guard<std::mutex> lock(diskMutex);
    const auto path = slotPath(directory, cover.url);
    const auto temp = path + ".tmp";
    std::ofstream file(temp, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    writeValue(file, CacheMagic);
    writeValue(file, static_cast<std::uint32_t>(cover.url.size()));
    writeValue(file, static_cast<std::uint32_t>(cover.width));
    writeValue(file, static_cast<std::uint32_t>(cover.height));
    const auto now = std::time(nullptr);
    writeValue(file, now > 0 ? static_cast<std::uint64_t>(now) : std::uint64_t{0});
    file.write(cover.url.data(), cover.url.size());
    file.write(reinterpret_cast<const char*>(cover.pixels.data()), cover.pixels.size() * sizeof(std::uint32_t));
    file.close();
    if (file) {
        // Switch FS may not replace an existing destination; a cache miss is harmless.
        if (std::rename(temp.c_str(), path.c_str()) == 0) return true;
        std::remove(path.c_str());
        if (std::rename(temp.c_str(), path.c_str()) == 0) return true;
    }
    std::remove(temp.c_str());
    return false;
}
void fetchCover(Cover& cover, const std::string& directory, const std::atomic<bool>* cancel) {
    if (cancelled(cancel) || readCoverCache(directory, cover)) return;
    auto response = ntream::httpsGet(cover.url, {}, 8 * 1024 * 1024, true, cancel);
    if (cancelled(cancel)) return;
    if (!response.ok()) { cover.error = response.status ? "HTTP " + std::to_string(response.status) : response.error; return; }
    // Download concurrently, but allow only one full-size decode at a time
    // to bound peak RAM on Switch 1, especially in applet mode.
    {
    std::lock_guard<std::mutex> lock(decodeMutex);
    if (cancelled(cancel)) return;
    auto bytes = reinterpret_cast<const unsigned char*>(response.body.data());
    int w, h, channels;
    int length = static_cast<int>(response.body.size());
    if (!stbi_info_from_memory(bytes, length, &w, &h, &channels) || w <= 0 || h <= 0 ||
        static_cast<long long>(w) * h > 8000000) { cover.error = "图片尺寸或格式不支持"; return; }
    std::unique_ptr<unsigned char, decltype(&stbi_image_free)> data(
        stbi_load_from_memory(bytes, length, &w, &h, &channels, 4), stbi_image_free);
    if (!data) { cover.error = "图片解码失败"; return; }
    double scale = std::min({1.0, double(CoverWidth) / w, double(CoverHeight) / h});
    cover.width = std::max(1, int(w * scale));
    cover.height = std::max(1, int(h * scale));
    cover.pixels.resize(cover.width * cover.height);
    for (int y = 0; y < cover.height; ++y)
        for (int x = 0; x < cover.width; ++x) {
            auto p = data.get() + 4 * ((y*h/cover.height)*w + x*w/cover.width);
            cover.pixels[y*cover.width+x] = p[0] | (unsigned(p[1])<<8) | (unsigned(p[2])<<16) | 0xff000000u;
        }
    }
    if (!cancelled(cancel)) writeCoverCache(directory, cover);
}
