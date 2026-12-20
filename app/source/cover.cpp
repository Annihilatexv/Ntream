#include "cover.hpp"
#include <ntream/http.hpp>
#include <algorithm>
#include <memory>
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_MAX_DIMENSIONS 4096
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

void fetchCover(Cover& cover) {
    auto response = ntream::httpsGet(cover.url, {}, 3 * 1024 * 1024, true);
    if (!response.ok()) { cover.error = response.status ? "HTTP " + std::to_string(response.status) : response.error; return; }
    auto bytes = reinterpret_cast<const unsigned char*>(response.body.data());
    int w, h, channels;
    int length = static_cast<int>(response.body.size());
    if (!stbi_info_from_memory(bytes, length, &w, &h, &channels) || w <= 0 || h <= 0 ||
        static_cast<long long>(w) * h > 4000000) { cover.error = "图片尺寸或格式不支持"; return; }
    std::unique_ptr<unsigned char, decltype(&stbi_image_free)> data(
        stbi_load_from_memory(bytes, length, &w, &h, &channels, 4), stbi_image_free);
    if (!data) { cover.error = "图片解码失败"; return; }
    double scale = std::min({1.0, 280.0 / w, 150.0 / h});
    cover.width = std::max(1, int(w * scale));
    cover.height = std::max(1, int(h * scale));
    cover.pixels.resize(cover.width * cover.height);
    for (int y = 0; y < cover.height; ++y)
        for (int x = 0; x < cover.width; ++x) {
            auto p = data.get() + 4 * ((y*h/cover.height)*w + x*w/cover.width);
            cover.pixels[y*cover.width+x] = p[0] | (unsigned(p[1])<<8) | (unsigned(p[2])<<16) | 0xff000000u;
        }
}
