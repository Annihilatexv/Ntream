#pragma once
#include <switch.h>
#include "cover.hpp"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <cstdint>
#include <string>
#include <vector>

class SearchUi {
public:
    bool initialize();
    ~SearchUi();
    void close();
    void coverImage(int x, int y, const Cover& cover);
    void begin();
    void clipVertical(int top, int bottom);
    void resetClip();
    void end();
    void rect(int x, int y, int width, int height, std::uint32_t color);
    void text(int x, int y, const std::string& value, int size = 22,
              std::uint32_t color = RGBA8_MAXALPHA(230, 235, 245), int maxWidth = 1200, bool alignRight = false);
private:
    Framebuffer framebuffer{};
    FT_Library library = nullptr;
    std::vector<FT_Face> fonts;
    bool framebufferReady = false;
    bool plReady = false;
    std::uint32_t* pixels = nullptr;
    u32 stride = 0;
    int clipTop=0, clipBottom=720;
};
