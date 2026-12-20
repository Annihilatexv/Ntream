#include "cover.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <webp/encode.h>
int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string directory = argv[1];
    int failures = 0;
    auto check = [&](bool value, const char* name) {
        std::cout << (value ? "PASS " : "FAIL ") << name << '\n';
        if (!value) ++failures;
    };
    // Encode a real WebP fixture, then exercise the exact runtime decoder.
    std::vector<std::uint8_t> rgba(640*360*4,255);
    std::uint8_t* encoded=nullptr;
    const auto size=WebPEncodeLosslessRGBA(rgba.data(),640,360,640*4,&encoded);
    if (!size) return 2;
    std::string body(reinterpret_cast<const char*>(encoded),size);
    WebPFree(encoded);
    Cover decoded;
    check(decodeCover(decoded,body) && decoded.width==266 && decoded.height==150 &&
          decoded.pixels.size()==266*150 && decoded.pixels.front()==0xffffffffu,"decode and scale real WebP");
    check(!decodeCover(decoded,"<html>not an image</html>") && decoded.pixels.empty(),"reject HTML response");
    check(!decodeCover(decoded,body.substr(0,12)),"reject truncated WebP");
    Cover original;
    original.url = "https://example.com/cover.png";
    original.width = 2; original.height = 2;
    original.pixels = {1, 2, 3, 4};
    Cover loaded; loaded.url = original.url;
    check(!readCoverCache(directory, loaded), "initial miss");
    check(writeCoverCache(directory, original), "save thumbnail");
    check(readCoverCache(directory, loaded) && loaded.width == 2 && loaded.height == 2 &&
          loaded.pixels == original.pixels, "restore decoded pixels");
    original.pixels = {5, 6, 7, 8};
    check(writeCoverCache(directory, original) && readCoverCache(directory, loaded) &&
          loaded.pixels == original.pixels, "replace thumbnail");
    auto invalid = original; invalid.width = CoverWidth + 1;
    check(!writeCoverCache(directory, invalid), "reject invalid dimensions");
    invalid = original; invalid.error = "failed";
    check(!writeCoverCache(directory, invalid), "do not persist failures");
    auto path = std::filesystem::directory_iterator(directory)->path();
    { std::ofstream file(path, std::ios::binary | std::ios::app); file.put('x'); }
    check(!readCoverCache(directory, loaded), "reject malformed trailing data");
    check(writeCoverCache(directory, original), "repair corrupt cache entry");
    // Populate more URLs than slots; collisions must never display another URL's pixels.
    for (int i = 0; i < 300; ++i) {
        auto item = original; item.url += std::to_string(i); item.pixels[0] = i;
        if (!writeCoverCache(directory, item)) return 2;
    }
    std::size_t entries = 0;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        (void)entry; ++entries;
    }
    check(entries <= CoverDiskSlots, "disk cache bounded");
    bool correct = true;
    for (int i = 0; i < 300; ++i) {
        Cover item; item.url = original.url + std::to_string(i);
        if (readCoverCache(directory, item) && item.pixels[0] != static_cast<unsigned>(i)) correct = false;
    }
    check(correct, "collisions cannot show wrong covers");
    std::atomic<bool> cancel{true};
    Cover skipped; skipped.url = "https://example.com/cancel.png";
    fetchCover(skipped, directory, &cancel);
    check(skipped.pixels.empty(), "cancel before network");
    return failures ? 1 : 0;
}
