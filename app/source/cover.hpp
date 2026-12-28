#pragma once
#include <string>
#include <vector>
#include <cstdint>
#include <atomic>
struct Cover {
    std::string url, error;
    std::vector<std::uint32_t> pixels;
    bool screenshot = false;
    int width = 0, height = 0;
};
// Bounded disk cache stores decoded thumbnails, never original image bodies.
constexpr int CoverWidth = 280, CoverHeight = 150;
constexpr std::size_t CoverDiskSlots = 256;
bool readCoverCache(const std::string& directory, Cover& cover);
bool writeCoverCache(const std::string& directory, const Cover& cover);
bool decodeCover(Cover& cover, const std::string& body);
void fetchCover(Cover& cover, const std::string& directory,
                const std::atomic<bool>* cancel = nullptr);

// Original resolution, bounded grayscale for local QR recognition.
bool decodeQrPixels(const std::string& body, std::vector<std::uint8_t>& pixels, int& w, int& h);

std::uint64_t manageCoverCache(const std::string& directory,bool clear);
