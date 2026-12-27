#pragma once
// Resumable download state: persistence format and restore validation.
// Pure, header-only, no platform dependencies — unit-tested on host and used
// by download.cpp to keep partial segments across interruptions.

#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace ntream {

// Tracks per-lane resume offsets for a segmented transfer. Lane i owns
// [i*sliceSize, ...); its on-disk segment length is the authoritative offset,
// validated against totalBytes so stale or oversized segments never corrupt
// a resume.
struct ResumePlan {
    std::uint64_t totalBytes = 0;
    int lanes = 0;
    std::vector<std::uint64_t> laneDone;
    std::string validator{};
};

inline std::string serializeResumePlan(const ResumePlan& p) {
    std::ostringstream out;
    out << "ntream-resume-v1 " << p.totalBytes << " " << p.lanes;
    for (int i = 0; i < p.lanes; ++i)
        out << ' ' << (i < static_cast<int>(p.laneDone.size()) ? p.laneDone[i] : 0);
    out << '\n';
    return out.str();
}

inline bool parseResumePlan(const std::string& text, ResumePlan& out) {
    std::istringstream in(text);
    std::string magic;
    int lanes = 0;
    if (!(in >> magic) || magic != "ntream-resume-v1") return false;
    if (!(in >> out.totalBytes >> lanes)) return false;
    if (lanes < 1 || lanes > 8) return false;
    out.lanes = lanes;
    out.laneDone.assign(lanes, 0);
    for (int i = 0; i < lanes; ++i)
        if (!(in >> out.laneDone[i])) return false;
    for (int i = 0; i < lanes; ++i) {
        const auto sliceStart = out.totalBytes * i / lanes;
        const auto sliceEnd = out.totalBytes * (i + 1) / lanes;
        const auto maxLen = sliceEnd - sliceStart;
        if (out.laneDone[i] > maxLen) return false; // corrupt/oversized segment
        if (out.laneDone[i] > out.totalBytes) return false;
    }
    return true;
}

// Build a fresh resume plan (no segments completed yet).
inline ResumePlan makeResumePlan(std::uint64_t totalBytes, int lanes) {
    ResumePlan p;
    p.totalBytes = totalBytes;
    p.lanes = lanes;
    p.laneDone.assign(lanes, 0);
    return p;
}

// Compute per-lane first byte of its remaining range given on-disk segment
// sizes, and the absolute byte range to request for the next window of lane i.
// Returns false when lane i is already complete.
inline bool resumeWindow(const ResumePlan& p, int lane,
                         std::uint64_t& windowFirst, std::uint64_t& windowLast,
                         std::uint64_t windowSize = 16ULL * 1024 * 1024) {
    if (lane < 0 || lane >= p.lanes) return false;
    const auto sliceStart = p.totalBytes * lane / p.lanes;
    const auto sliceEnd = p.totalBytes * (lane + 1) / p.lanes; // exclusive
    const auto done = p.laneDone[lane];
    if (done >= sliceEnd - sliceStart) return false;
    windowFirst = sliceStart + done;
    const auto remaining = sliceEnd - windowFirst;
    windowLast = windowFirst + (remaining < windowSize ? remaining : windowSize) - 1;
    return true;
}

}
