#pragma once
#include <switch.h>
#include <cstdint>

namespace ntream::theme {
enum class Mode { Dark, Light };
inline Mode mode = Mode::Dark;

// Runtime palette: all references to ntream::theme::* automatically follow the
// active light/dark mode after setMode() is called.
inline std::uint32_t backdrop     = RGBA8_MAXALPHA(16,17,20);
inline std::uint32_t sidebar      = RGBA8_MAXALPHA(22,23,27);
inline std::uint32_t card         = RGBA8_MAXALPHA(32,33,38);
inline std::uint32_t cardElevated = RGBA8_MAXALPHA(41,43,49);
inline std::uint32_t glass        = RGBA8_MAXALPHA(30, 38, 56);
inline std::uint32_t separator    = RGBA8_MAXALPHA(56, 68, 92);
inline std::uint32_t accent       = RGBA8_MAXALPHA(102,174,255);
inline std::uint32_t mint         = RGBA8_MAXALPHA(85, 217, 179);
inline std::uint32_t gold         = RGBA8_MAXALPHA(224, 184, 93);
inline std::uint32_t danger       = RGBA8_MAXALPHA(250, 145, 123);
inline std::uint32_t textPrimary  = RGBA8_MAXALPHA(242, 245, 252);
inline std::uint32_t textSecondary= RGBA8_MAXALPHA(171,179,194);
inline std::uint32_t textTertiary = RGBA8_MAXALPHA(149,159,178);
inline std::uint32_t focus        = RGBA8_MAXALPHA(29,53,82);
inline std::uint32_t cardFocused  = RGBA8_MAXALPHA(36,52,75);
inline std::uint32_t rowSelected  = RGBA8_MAXALPHA(29,53,82);
inline std::uint32_t panelAlpha   = 0xe6262120u;     // dark glass card
inline std::uint32_t imageAlpha   = 0xe61b1716u;     // dark glass image well
inline std::uint32_t veil         = 0xaa0a0e18u;     // dark veil over blurred cover
inline std::uint32_t rowDanger    = RGBA8_MAXALPHA(94, 42, 40);
inline std::uint32_t cardBorder   = RGBA8_MAXALPHA(64, 80, 108);
inline unsigned int shadowFar     = 70;
inline unsigned int shadowNear    = 45;
inline std::uint32_t track        = RGBA8_MAXALPHA(46, 58, 80);
inline std::uint32_t rowFill      = RGBA8_MAXALPHA(24, 32, 48);

inline constexpr int titleSize=29, headingSize=22, bodySize=19, labelSize=17, captionSize=15;
inline constexpr int gutter=16, gap=10;
inline constexpr int radiusCard   = 14;
inline constexpr int radiusPill   = 999;
inline constexpr int radiusSmall  = 10;
inline constexpr int radiusMedium = 12;
// Sidebar geometry is runtime-adjustable: collapsed rail shows icons only.
// sidebarExpandedWidth is the single source of truth for the expanded width;
// applySidebarLayout and the startup initializer both use it (bug: it used
// to hardcode 218 while the initializer said 170, so the width jumped after
// the first collapse toggle).
inline constexpr int sidebarExpandedWidth = 176;
inline int sidebarWidth = sidebarExpandedWidth;
inline bool sidebarCollapsed = false;
inline constexpr int sidebarRailWidth = 68;
inline constexpr int contentRight   = 1268;
inline int contentX     = sidebarWidth + 12;
inline int contentW     = contentRight - contentX;
inline void applySidebarLayout(bool collapsed) {
    sidebarCollapsed = collapsed;
    sidebarWidth = collapsed ? sidebarRailWidth : sidebarExpandedWidth;
    contentX = sidebarWidth + 12;
    contentW = contentRight - contentX;
}
inline constexpr int pad          = 16;
inline constexpr int gutter       = 12;

inline void setMode(Mode m) {
    mode = m;
    if (m == Mode::Dark) {
        backdrop=RGBA8_MAXALPHA(16,17,20); sidebar=RGBA8_MAXALPHA(22,23,27);
        card=RGBA8_MAXALPHA(32,33,38); cardElevated=RGBA8_MAXALPHA(41,43,49);
        glass=RGBA8_MAXALPHA(30,38,56); separator=RGBA8_MAXALPHA(56,68,92);
        accent=RGBA8_MAXALPHA(102,174,255); mint=RGBA8_MAXALPHA(85,217,179);
        gold=RGBA8_MAXALPHA(224,184,93); danger=RGBA8_MAXALPHA(250,145,123);
        textPrimary=RGBA8_MAXALPHA(242,245,252); textSecondary=RGBA8_MAXALPHA(171,179,194);
        textTertiary=RGBA8_MAXALPHA(149,159,178);
        focus=RGBA8_MAXALPHA(29,53,82); cardFocused=RGBA8_MAXALPHA(36,52,75);
        rowSelected=RGBA8_MAXALPHA(29,53,82);
        panelAlpha=0xe6262120u; imageAlpha=0xe61b1716u; veil=0xaa0a0e18u;
        rowDanger=RGBA8_MAXALPHA(94,42,40);
        cardBorder=RGBA8_MAXALPHA(64,80,108);
        shadowFar=70; shadowNear=45;
        track=RGBA8_MAXALPHA(46,58,80); rowFill=RGBA8_MAXALPHA(24,32,48);
    } else {
        backdrop=RGBA8_MAXALPHA(245,246,248); sidebar=RGBA8_MAXALPHA(255,255,255);
        card=RGBA8_MAXALPHA(255,255,255); cardElevated=RGBA8_MAXALPHA(247,249,253);
        glass=0xe6ffffffu; separator=RGBA8_MAXALPHA(205,212,224);
        accent=RGBA8_MAXALPHA(0,86,188); mint=RGBA8_MAXALPHA(12,116,86);
        gold=RGBA8_MAXALPHA(139,92,9); danger=RGBA8_MAXALPHA(215,62,56);
        textPrimary=RGBA8_MAXALPHA(22,30,44); textSecondary=RGBA8_MAXALPHA(90,102,122);
        textTertiary=RGBA8_MAXALPHA(99,110,130);
        focus=RGBA8_MAXALPHA(221,237,255); cardFocused=RGBA8_MAXALPHA(232,242,255);
        rowSelected=RGBA8_MAXALPHA(214,234,255);
        panelAlpha=0xe8ffffffu; imageAlpha=0xe8f1f5fau; veil=0xaaf2f4f8u;
        rowDanger=RGBA8_MAXALPHA(255,226,222);
        cardBorder=RGBA8_MAXALPHA(206,214,227);
        shadowFar=22; shadowNear=12;
        track=RGBA8_MAXALPHA(220,226,236); rowFill=RGBA8_MAXALPHA(247,249,252);
    }
}
inline unsigned int scrimAlpha() { return mode==Mode::Dark ? 210u : 150u; }
inline std::uint32_t scrimColor() { return mode==Mode::Dark ? RGBA8_MAXALPHA(8,12,20) : RGBA8_MAXALPHA(40,52,74); }
inline Mode current() { return mode; }
}
