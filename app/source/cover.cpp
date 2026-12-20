#include "cover.hpp"
#include <ntream/http.hpp>
#include <algorithm>
#include <memory>
#include <fstream>
#include <cstdio>
#include <ctime>
#include <mutex>
#include <cstring>
#include <webp/decode.h>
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
bool decodeCover(Cover& cover, const std::string& body) {
    cover.error.clear(); cover.pixels.clear(); cover.width = cover.height = 0;
    if (body.empty() || body.size() > 8*1024*1024) { cover.error = "图片响应大小异常"; return false; }
    const auto* bytes = reinterpret_cast<const unsigned char*>(body.data());
    const int length = static_cast<int>(body.size());
    int w = 0, h = 0, channels = 0;
    const bool webp = body.size() >= 12 && std::memcmp(bytes,"RIFF",4)==0 &&
        std::memcmp(bytes+8,"WEBP",4)==0;
    WebPDecoderConfig config{};
    if (webp) {
        if (!WebPInitDecoderConfig(&config) ||
            WebPGetFeatures(bytes,body.size(),&config.input)!=VP8_STATUS_OK) {
            cover.error = "WebP 数据无效"; return false;
        }
        w=config.input.width; h=config.input.height;
        if (config.input.has_animation) { cover.error = "暂不支持动态 WebP"; return false; }
    } else if (!stbi_info_from_memory(bytes,length,&w,&h,&channels)) {
        cover.error = "图片格式无法识别（可能返回了网页）"; return false;
    }
    if (w<=0 || h<=0 || w>8192 || h>8192 || static_cast<long long>(w)*h>8000000) {
        cover.error = "图片尺寸超限"; return false;
    }
    const double scale=std::min({1.0,double(CoverWidth)/w,double(CoverHeight)/h});
    const int tw=std::max(1,int(w*scale)), th=std::max(1,int(h*scale));
    std::vector<std::uint32_t> pixels(static_cast<std::size_t>(tw)*th);
    if (webp) {
        // Decode directly into thumbnail-sized RGBA storage.
        config.options.use_scaling=1; config.options.scaled_width=tw; config.options.scaled_height=th;
        config.output.colorspace=MODE_RGBA;
        config.output.is_external_memory=1;
        config.output.u.RGBA.rgba=reinterpret_cast<std::uint8_t*>(pixels.data());
        config.output.u.RGBA.stride=tw*4; config.output.u.RGBA.size=pixels.size()*4;
        const auto rc=WebPDecode(bytes,body.size(),&config);
        WebPFreeDecBuffer(&config.output);
        if (rc!=VP8_STATUS_OK) { cover.error="WebP 解码失败"; return false; }
        for (auto& pixel:pixels) pixel |= 0xff000000u;
    } else {
        std::unique_ptr<unsigned char,decltype(&stbi_image_free)> data(
            stbi_load_from_memory(bytes,length,&w,&h,&channels,4),stbi_image_free);
        if (!data) { cover.error="图片解码失败"; return false; }
        for (int y=0;y<th;++y) for(int x=0;x<tw;++x) {
            const auto* pixel=data.get()+4*((y*h/th)*w+x*w/tw);
            pixels[y*tw+x]=pixel[0]|(unsigned(pixel[1])<<8)|(unsigned(pixel[2])<<16)|0xff000000u;
        }
    }
    cover.width=tw; cover.height=th; cover.pixels=std::move(pixels);
    return true;
}
bool decodeQrPixels(const std::string& body, std::vector<std::uint8_t>& pixels, int& w, int& h) {
    pixels.clear();w=h=0;
    if(body.empty() || body.size()>4*1024*1024) return false;
    const auto* bytes=reinterpret_cast<const unsigned char*>(body.data());
    const auto length=static_cast<int>(body.size());
    const bool webp=body.size()>=12 && std::memcmp(bytes,"RIFF",4)==0 && std::memcmp(bytes+8,"WEBP",4)==0;
    int channels=0;
    if(webp) {
        WebPBitstreamFeatures info{};
        if(WebPGetFeatures(bytes,body.size(),&info)!=VP8_STATUS_OK || info.has_animation) return false;
        w=info.width;h=info.height;
    } else if(!stbi_info_from_memory(bytes,length,&w,&h,&channels)) return false;
    if(w<=0 || h<=0 || w>2048 || h>2048 || static_cast<long long>(w)*h>4194304) return false;
    const auto count=static_cast<std::size_t>(w)*h;
    pixels.resize(count);
    auto toGray=[&](const unsigned char* rgba) {
        for(std::size_t i=0;i<count;++i) {
            const auto* p=rgba+i*4;
            const unsigned int gray=(77u*p[0]+150u*p[1]+29u*p[2])>>8;
            pixels[i]=static_cast<std::uint8_t>((gray*p[3]+255u*(255u-p[3]))/255u);
        }
    };
    if(webp) {
        std::unique_ptr<unsigned char,decltype(&WebPFree)> rgba(WebPDecodeRGBA(bytes,body.size(),&w,&h),WebPFree);
        if(!rgba) {pixels.clear();return false;}
        toGray(rgba.get());
    } else {
        std::unique_ptr<unsigned char,decltype(&stbi_image_free)> rgba(
            stbi_load_from_memory(bytes,length,&w,&h,&channels,4),stbi_image_free);
        if(!rgba) {pixels.clear();return false;}
        toGray(rgba.get());
    }
    return true;
}
void fetchCover(Cover& cover, const std::string& directory, const std::atomic<bool>* cancel) {
    if (cancelled(cancel) || readCoverCache(directory, cover)) return;
    auto response=ntream::httpsGet(cover.url,{},8*1024*1024,true,cancel);
    if (cancelled(cancel)) return;
    if (!response.ok()) { cover.error=response.status ? "HTTP "+std::to_string(response.status) : response.error; return; }
    {
        std::lock_guard<std::mutex> lock(decodeMutex);
        if (cancelled(cancel) || !decodeCover(cover,response.body)) return;
    }
    if (!cancelled(cancel)) writeCoverCache(directory,cover);
}
