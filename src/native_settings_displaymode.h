// Dead Space 2 United by Richard Hafer.
// The game's Visuals menu has one Resolution row that walks a single list of
// display modes, each a width, a height and a refresh rate ("%u x %u , %uHz",
// the formatter at 0x01098E20). United splits it into a Resolution row and a
// Refresh Rate row over that same list (src/settings/display_mode.inc). This
// header is the stepping logic: pure, no game memory. Both steps return the
// index of the list entry to select, which the game's own setter (0x01097380)
// then takes exactly as its native row would.
#pragma once

#include <cstdint>

namespace settings_display {

struct Mode final {
    uint32_t width = 0, height = 0, refresh = 0;
};

inline bool SameSize(const Mode& a, const Mode& b) { return a.width == b.width && a.height == b.height; }

// Sizes are ordered by pixel count, then width.
inline bool Smaller(const Mode& a, const Mode& b) {
    const uint64_t pa = uint64_t(a.width) * a.height, pb = uint64_t(b.width) * b.height;
    if (pa != pb) return pa < pb;
    return a.width < b.width;
}

// The entry at the given size: the same refresh rate as `keep` when that size
// has it, else that size's highest refresh rate. -1 when no entry has the size.
inline int PickAtSize(const Mode* modes, int count, const Mode& size, uint32_t keep) {
    int best = -1;
    for (int i = 0; i < count; ++i) {
        if (!SameSize(modes[i], size)) continue;
        if (modes[i].refresh == keep) return i;
        if (best < 0 || modes[i].refresh > modes[best].refresh) best = i;
    }
    return best;
}

// One step to the next larger (right) or smaller (left) resolution, wrapping
// at either end like the game's own row. Returns current when nothing moves.
inline int StepResolution(const Mode* modes, int count, int current, bool left) {
    if (!modes || current < 0 || current >= count) return current;
    const Mode& now = modes[current];
    int next = -1, wrap = -1;
    for (int i = 0; i < count; ++i) {
        const Mode& m = modes[i];
        if (SameSize(m, now)) continue;
        const bool beyond = left ? Smaller(m, now) : Smaller(now, m);
        if (beyond && (next < 0 || (left ? Smaller(modes[next], m) : Smaller(m, modes[next])))) next = i;
        // the far end: the largest size when stepping left, the smallest when stepping right
        if (wrap < 0 || (left ? Smaller(modes[wrap], m) : Smaller(m, modes[wrap]))) wrap = i;
    }
    const int target = next >= 0 ? next : wrap;
    if (target < 0) return current;
    const int pick = PickAtSize(modes, count, modes[target], now.refresh);
    return pick >= 0 ? pick : current;
}

// One step to the next higher (right) or lower (left) refresh rate at the
// current resolution, wrapping. Returns current when the size has one rate.
inline int StepRefresh(const Mode* modes, int count, int current, bool left) {
    if (!modes || current < 0 || current >= count) return current;
    const Mode& now = modes[current];
    int next = -1, wrap = -1;
    for (int i = 0; i < count; ++i) {
        const Mode& m = modes[i];
        if (!SameSize(m, now) || m.refresh == now.refresh) continue;
        const bool beyond = left ? m.refresh < now.refresh : m.refresh > now.refresh;
        if (beyond && (next < 0 || (left ? m.refresh > modes[next].refresh : m.refresh < modes[next].refresh))) next = i;
        if (wrap < 0 || (left ? m.refresh > modes[wrap].refresh : m.refresh < modes[wrap].refresh)) wrap = i;
    }
    return next >= 0 ? next : wrap >= 0 ? wrap : current;
}

// A plausible display mode: what the table is checked against before use.
inline bool Plausible(const Mode& m) {
    return m.width >= 320 && m.width <= 16384 && m.height >= 200 && m.height <= 16384 && m.refresh <= 1000;
}

}  // namespace settings_display
