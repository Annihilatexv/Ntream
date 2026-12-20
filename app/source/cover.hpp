#pragma once
#include <string>
#include <vector>
#include <cstdint>
struct Cover {
    std::string url, error;
    std::vector<std::uint32_t> pixels;
    int width = 0, height = 0;
};
void fetchCover(Cover& cover);
