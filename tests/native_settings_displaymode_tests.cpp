// Dead Space 2 United by Richard Hafer.
// Unit tests for the split Resolution / Refresh Rate rows' stepping logic
// (src/native_settings_displaymode.h).
#include "native_settings_displaymode.h"

#include <cassert>
#include <cstdio>
#include <cstring>

int main() {
    using namespace settings_display;

    // The game's list: sizes in any order, each size with its own rates.
    const Mode modes[] = {
        {1280, 720, 60},  {1280, 720, 144}, {1920, 1080, 60}, {1920, 1080, 120},
        {1920, 1080, 144}, {800, 600, 60},  {2560, 1440, 60}, {1280, 720, 120},
    };
    const int n = static_cast<int>(sizeof(modes) / sizeof(modes[0]));

    // Resolution right from 1280x720@144 keeps 144 at 1920x1080.
    assert(StepResolution(modes, n, 1, false) == 4);
    // Right from 1920x1080@120: 2560x1440 has no 120, so its highest (60).
    assert(StepResolution(modes, n, 3, false) == 6);
    // Right from the largest 16:9 wraps to the smallest 16:9.
    assert(StepResolution(modes, n, 6, false) == 0);
    // Left from the smallest 16:9 wraps to the largest.
    assert(StepResolution(modes, n, 0, true) == 6);
    // Left from 1920x1080@60 goes to 1280x720@60.
    assert(StepResolution(modes, n, 2, true) == 0);
    // Left from 1280x720@144 wraps to 2560x1440: no 144 there, so its 60.
    assert(StepResolution(modes, n, 1, true) == 6);

    // Refresh at 1280x720: 60 -> 120 -> 144 -> wraps to 60.
    assert(StepRefresh(modes, n, 0, false) == 7);
    assert(StepRefresh(modes, n, 7, false) == 1);
    assert(StepRefresh(modes, n, 1, false) == 0);
    // And back the other way: 60 wraps to 144.
    assert(StepRefresh(modes, n, 0, true) == 1);
    // One rate at the size: nothing moves.
    assert(StepRefresh(modes, n, 5, false) == 5);
    assert(StepRefresh(modes, n, 6, true) == 6);

    // Bad input leaves the index alone.
    assert(StepResolution(modes, n, -1, false) == -1);
    assert(StepRefresh(nullptr, 0, 0, false) == 0);
    const Mode one[] = {{1920, 1080, 60}};
    assert(StepResolution(one, 1, 0, false) == 0);

    // Aspect ratios: 800x600 is 4:3, the rest here 16:9 (2560x1440 too).
    assert(AspectKey(modes[5]) == 1333 && AspectKey(modes[0]) == 1778 && AspectKey(modes[6]) == 1778);
    assert(AspectKey({1366, 768, 60}) == 1778 && AspectKey({2560, 1080, 60}) == 2333 && AspectKey({3440, 1440, 60}) == 2333);
    char label[16];
    assert(!std::strcmp(AspectLabel(1778, label, sizeof label), "16:9"));
    assert(!std::strcmp(AspectLabel(1850, label, sizeof label), "1.85:1"));
    // Resolution stays inside the aspect: right from 2560x1440 wraps to 1280x720, not 800x600.
    assert(StepResolution(modes, n, 6, false) == 0);
    // 800x600 is the only 4:3 size: nothing moves.
    assert(StepResolution(modes, n, 5, false) == 5);
    // Aspect right from 4:3 goes to 16:9's largest size (2560x1440, which only has 60).
    assert(StepAspect(modes, n, 5, false) == 6);
    // Aspect left from 16:9 @ 144 wraps... only two shapes: to 4:3 (800x600@60).
    assert(StepAspect(modes, n, 1, true) == 5);
    assert(StepAspect(one, 1, 0, false) == 0);

    assert(Plausible({1920, 1080, 144}));
    assert(!Plausible({0, 0, 0}));
    assert(!Plausible({1920, 1080, 5000}));

    std::printf("native_settings_displaymode_tests: ok\n");
    return 0;
}
