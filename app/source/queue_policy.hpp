#pragma once
#include <cstdint>
#include <string_view>
namespace queue_policy {
inline bool fits(std::uint64_t bytes, std::int64_t available) {
    return available < 0 || bytes <= static_cast<std::uint64_t>(available);
}
inline bool park(bool parking, bool cancelled, bool succeeded) {
    return parking && !cancelled && !succeeded;
}
inline bool restorePaused(std::string_view state) { return state=="paused"; }
}
