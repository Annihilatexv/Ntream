#pragma once
#include <cstdint>

namespace ntream::theme {
// iOS App Store inspired dark palette (RGBA8888 little-endian).
inline constexpr std::uint32_t backdrop    = RGBA8_MAXALPHA(10, 14, 24);
inline constexpr std::uint32_t sidebar     = RGBA8_MAXALPHA(16, 22, 36);
inline constexpr std::uint32_t card        = RGBA8_MAXALPHA(28, 36, 54);
inline constexpr std::uint32_t cardElevated= RGBA8_MAXALPHA(36, 46, 68);
inline constexpr std::uint32_t glass       = RGBA8_MAXALPHA(30, 38, 56);
inline constexpr std::uint32_t separator   = RGBA8_MAXALPHA(56, 68, 92);
inline constexpr std::uint32_t accent      = RGBA8_MAXALPHA(10, 132, 255);   // iOS system blue
inline constexpr std::uint32_t mint        = RGBA8_MAXALPHA(85, 217, 179);
inline constexpr std::uint32_t gold        = RGBA8_MAXALPHA(224, 184, 93);
inline constexpr std::uint32_t danger      = RGBA8_MAXALPHA(250, 145, 123);
inline constexpr std::uint32_t textPrimary = RGBA8_MAXALPHA(242, 245, 252);
inline constexpr std::uint32_t textSecondary=RGBA8_MAXALPHA(158, 171, 194);
inline constexpr std::uint32_t textTertiary= RGBA8_MAXALPHA(116, 130, 156);
inline constexpr std::uint32_t shadow      = 0x70000000u; // semi-transparent black

inline constexpr int radiusCard   = 14;
inline constexpr int radiusPill   = 18;
inline constexpr int radiusSmall  = 8;
inline constexpr int sidebarWidth = 246;
inline constexpr int contentX     = 274;
inline constexpr int contentW     = 970;
inline constexpr int pad          = 16;
}
