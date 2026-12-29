#pragma once
#include "theme.hpp"
#include <switch.h>
#include "cover.hpp"
#include <ft2build.h>
#include FT_FREETYPE_H
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ui_controls.hpp"

class SearchUi {
public:
    bool initialize();
    ~SearchUi();
    void close();
    void coverImage(int x, int y, const Cover& cover);
    void coverImageScaled(int x, int y, int width, int height, const Cover& cover);
    void coverRounded(int x, int y, int width, int height, int radius, const Cover& cover);
    // Aspect-preserving center-crop fill: no distortion, no letterbox bars.
    void coverCropped(int x, int y, int width, int height, int radius, const Cover& cover);
    // Stretch-fill with rounded top corners only (board cards show the full
    // cover; slight distortion is accepted to avoid cropping the box art).
    void coverStretchTop(int x, int y, int width, int height, int radius, const Cover& cover);
    // Letterbox fit: show the whole cover at its aspect, centered, no crop.
    void coverContained(int x, int y, int width, int height, int radius, const Cover& cover);
    void begin();
    void beginOverlay();
    void clipVertical(int top, int bottom);
    void clipHorizontal(int left, int right);
    void resetClip();
    void end();
    bool needsFrame() const {return moreFrames;}
    void modal(){hasModal=true;}
    bool modalVisible() const {return hasModal;}
    void dialog(UiBox box,bool dim=true);
    void dialogTitle(int x,int y,int w,const std::string& label,int symbol,bool danger=false);
    void button(UiBox box,const std::string& label,ButtonTone tone=ButtonTone::Neutral);
    void themeButton();
    void section(int id){scene=id;}
    void row(int x,int y,int w,int h,bool selected,bool hover=false);
    void toggle(int x,int y,bool enabled);
    void emptyState(int x,int y,int width,int kind,const std::string& title,const std::string& hint);
    void progress(int slot,const std::string& id,int x,int y,int width,double fraction,std::uint32_t color);
    void meter(int x,int y,int w,int h,double fraction,std::uint32_t color);
    void selection(int id,int x,int y,int height);

    void rect(int x, int y, int width, int height, std::uint32_t color);
    void blendRect(int x, int y, int width, int height, std::uint32_t color, unsigned int alpha = 255);
    void roundRect(int x, int y, int width, int height, int radius, std::uint32_t color, unsigned int alpha = 255);
    void shadowRect(int x, int y, int width, int height, int radius);
    void blurredCover(int x, int y, int width, int height, const Cover& cover);
    void text(int x, int y, const std::string& value, int size = 22,
              std::uint32_t color = RGBA8_MAXALPHA(230, 235, 245), int maxWidth = 1200, bool alignRight = false);
    void filename(int x, int y, std::string_view value, int size, std::uint32_t color, int width);
    bool scrollingFilename(int x, int y, std::string_view value, int size,
                           std::uint32_t color, int width, std::int64_t elapsedMs);
    // Shared native pixel icons for file lists (share dialog and downloads).
    // kind: 0 directory, 1 game package, 2 NRO homebrew, 3 generic file.
    void fileTile(UiBox box,const std::string& name,const std::string& info,int glyph,int mark,bool focused,bool hover=false);
    void viewToggle(UiBox box,bool grid,const char* shortcut);
    void fileIcon(int x, int y, int kind, bool focused = false);
    // Outlined empty box and filled check mark share one hit target.
    void shareCheckBox(int x, int y, int mark, std::uint32_t accent);
    void checkBox(int x, int y, int size, bool checked, std::uint32_t accent);
    void triangleDown(int x, int y, int size, std::uint32_t color);
    void triangleLeft(int x, int y, int size, std::uint32_t color);
    void triangleRight(int x, int y, int size, std::uint32_t color);
    // SF Symbols inspired vector icons drawn from primitives (no emoji/font glyphs).
    // kind: 0 games, 1 search, 2 folder, 3 downloads, 4 moon, 5 sun, 6 settings.
    void themedIcon(int x, int y, int kind, std::uint32_t color);
    struct SidebarProgress {
        bool show = false;
        unsigned active = 0;        // tasks currently transferring
        unsigned waiting = 0;       // tasks queued behind them
        std::uint64_t bytesPerSecond = 0;
        unsigned percent=0;
    };
    void drawSidebar(int activeIndex, const std::string& version,
                     const char* const* hints = nullptr, std::size_t hintCount = 0,
                     const SidebarProgress* progress = nullptr);
    // Sidebar hint row: renders leading button glyphs (L/R/ZL/ZR/X/Y/A/B/stick,
    // arrows, +/-) as key-cap graphics, then the remaining label as text.
    int hintRow(int x, int y, const std::string& hint);
    // Unified icon API: draws a Phosphor glyph scaled to size x size, vertically
    // centered when the box height is provided. kind 0..22 maps to icons.hpp.
    void icon(int x, int y, int size, int kind, std::uint32_t color);
    // Measure rendered text width in pixels (for laying out adjacent labels).
    int textWidth(const std::string& value, int size);
private:
    int labelWidth(const std::string& value, int size);
    int layoutText(int x, int y, std::string_view value, int size, std::uint32_t color,
                   int width, bool alignRight, bool measure, int scroll);
    bool hasModal=false,lastModal=false,moreFrames=false;
    int scene=0,oldScene=-1,oldRail=0,fade=0,railFade=0,dialogFade=0;
    struct Bar {std::string id;double value=0;} bars[8];
    int markerId=-1,markerY=0;
    Framebuffer framebuffer{};
    std::vector<std::uint32_t> blurCache;
    std::string blurCacheKey;
    FT_Library library = nullptr;
    std::vector<FT_Face> fonts;
    bool framebufferReady = false;
    bool plReady = false;
    std::uint32_t* pixels = nullptr;
    u32 stride = 0;
    int clipTop=0, clipBottom=720, clipLeft=0, clipRight=1280;
};
