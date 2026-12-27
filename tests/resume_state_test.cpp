#include <ntream/resume_state.hpp>
#include <cassert>
#include <iostream>

int main() {
    using namespace ntream;
    // Round trip of a partially downloaded 3-lane file.
    ResumePlan p = makeResumePlan(300, 3);
    p.laneDone[0] = 100;
    p.laneDone[1] = 40;
    p.laneDone[2] = 100;
    const auto text = serializeResumePlan(p);
    ResumePlan restored;
    assert(parseResumePlan(text, restored));
    assert(restored.totalBytes == 300 && restored.lanes == 3);
    assert(restored.laneDone == p.laneDone);

    // Window computation for lane 1: slice [100,200), 40 bytes done → [140, 199].
    std::uint64_t first = 0, last = 0;
    assert(resumeWindow(restored, 1, first, last, 60));
    assert(first == 140 && last == 199);

    // Window is capped by slice end.
    assert(resumeWindow(restored, 1, first, last, 1000));
    assert(first == 140 && last == 199);

    // Completed lane has no remaining window.
    assert(!resumeWindow(restored, 0, first, last));
    assert(!resumeWindow(restored, 2, first, last));

    // Corrupt/oversized segment is rejected.
    ResumePlan bad = p;
    bad.laneDone[1] = 101;
    assert(!parseResumePlan(serializeResumePlan(bad), restored));
    assert(!parseResumePlan("garbage 300 3 0 0 0", restored));

    // Zeroed fresh plan resumes every lane at slice start.
    ResumePlan fresh = makeResumePlan(300, 3);
    assert(resumeWindow(fresh, 0, first, last, 50));
    assert(first == 0 && last == 49);
    assert(resumeWindow(fresh, 2, first, last, 1000));
    assert(first == 200 && last == 299);

    std::cout << "PASS resume state\n";
    return 0;
}
