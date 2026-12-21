#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ntream {
template<class Measure>
std::string shortenFilename(std::string_view name, int available, Measure measure) {
    if (measure(name) <= available) return std::string(name);
    constexpr std::string_view ellipsis = "…";
    const int budget = available - measure(ellipsis);
    if (budget <= 0) return budget == 0 ? std::string(ellipsis) : std::string{};
    std::vector<std::size_t> boundaries{0};
    for (std::size_t i = 1; i < name.size(); ++i)
        if ((static_cast<unsigned char>(name[i]) & 0xc0) != 0x80) boundaries.push_back(i);
    boundaries.push_back(name.size());
    std::size_t lo = 0, hi = boundaries.size()-1;
    while (lo < hi) {
        const auto mid = lo+(hi-lo+1)/2;
        if (measure(name.substr(0,boundaries[mid])) <= budget*3/5) lo=mid;
        else hi=mid-1;
    }
    const auto prefix = name.substr(0,boundaries[lo]);
    const int suffixBudget = budget-measure(prefix);
    hi = boundaries.size()-1;
    lo = std::min(lo+1,hi);
    while (lo < hi) {
        const auto mid = lo+(hi-lo)/2;
        if (measure(name.substr(boundaries[mid])) <= suffixBudget) hi=mid;
        else lo=mid+1;
    }
    std::string display(prefix);
    display.append(ellipsis);
    display.append(name.substr(boundaries[lo]));
    return display;
}

inline int filenameScrollOffset(int overflow, std::int64_t elapsedMs) {
    if (overflow <= 0 || elapsedMs <= 0) return 0;
    constexpr std::int64_t pauseMs = 1200;
    constexpr std::int64_t pixelsPerSecond = 45;
    const auto travelMs = (std::int64_t(overflow)*1000+pixelsPerSecond-1)/pixelsPerSecond;
    const auto phase = elapsedMs % (2*pauseMs+travelMs);
    if (phase <= pauseMs) return 0;
    return static_cast<int>(std::min<std::int64_t>(overflow,(phase-pauseMs)*pixelsPerSecond/1000));
}
}
