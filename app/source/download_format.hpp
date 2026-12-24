#pragma once

#include <cstdint>
#include <ctime>
#include <string>

namespace ntream {
inline std::string formatDownloadDate(const std::tm& completed, const std::tm& today) {
    const char* format = completed.tm_year != today.tm_year ? "%Y-%m-%d" :
        completed.tm_yday == today.tm_yday ? "%H:%M" : "%m-%d";
    char label[24]{};
    return std::strftime(label, sizeof(label), format, &completed) ? label : "";
}

inline std::string formatDownloadBytes(std::uint64_t bytes) {
    constexpr std::uint64_t mib = 1024ULL * 1024;
    constexpr std::uint64_t gib = mib * 1024;
    if (bytes < 1024) return std::to_string(bytes) + " B";
    if (bytes < mib) return std::to_string(bytes / 1024) + " KiB";
    const auto unit = bytes >= gib ? gib : mib;
    const auto tenths = bytes / unit * 10 + (bytes % unit * 10 + unit / 2) / unit;
    return std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) +
        (unit == gib ? " GiB" : " MiB");
}

inline std::string formatDownloadEta(std::uint64_t seconds) {
    auto twoDigits = [](std::uint64_t value) {
        return (value < 10 ? "0" : "") + std::to_string(value);
    };
    const auto minutes = twoDigits(seconds / 60 % 60);
    const auto remainder = twoDigits(seconds % 60);
    if (seconds < 3600) return minutes + ":" + remainder;
    return twoDigits(seconds / 3600) + ":" + minutes + ":" + remainder;
}
}
