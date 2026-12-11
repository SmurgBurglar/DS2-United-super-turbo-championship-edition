// Dead Space 2 United by Richard Hafer.
// The game's Visuals menu has one Resolution row that walks a single list of
// display modes, each a width, a height and a refresh rate ("%u x %u , %uHz",
// the formatter at 0x01098E20). United splits it into a Resolution row and a
// Refresh Rate row over that same list, plus (0.1.3.375) an Aspect Ratio row
// (src/settings/display_mode.inc). This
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

// Aspect ratios: a key that sorts by ratio (the ratio times 1000), with the
// common shapes snapped so that e.g. 1366 x 768 counts as 16:9 and 2560 x 1080
// and 3440 x 1440 both count as 21:9.
struct Shape final { const char* label; int key; double low, high; };
constexpr Shape kShapes[] = {
    {"5:4", 1250, 1.24, 1.26},   {"4:3", 1333, 1.32, 1.345},  {"3:2", 1500, 1.49, 1.51},
    {"16:10", 1600, 1.59, 1.61}, {"5:3", 1667, 1.66, 1.675},  {"16:9", 1778, 1.76, 1.79},
    {"21:9", 2333, 2.30, 2.45},  {"32:9", 3556, 3.50, 3.60},
};

inline int AspectKey(const Mode& m) {
    if (!m.height) return 0;
    const double ratio = double(m.width) / m.height;
    for (const auto& shape : kShapes)
        if (ratio >= shape.low && ratio <= shape.high) return shape.key;
    return int(ratio * 1000.0 + 0.5);
}

// "16:9", or "1.85:1" for a shape not in the table.
inline const char* AspectLabel(int key, char* out, int size) {
    for (const auto& shape : kShapes)
        if (shape.key == key) return shape.label;
    if (out && size > 0) {
        const int whole = key / 1000, hundredths = (key % 1000 + 5) / 10;
        // two decimals without printf, so the header stays dependency-free
        int at = 0;
        char digits[12];
        int n = 0, w = whole;
        do { digits[n++] = char('0' + w % 10); w /= 10; } while (w && n < 10);
        while (n && at < size - 1) out[at++] = digits[--n];
        const char tail[] = {'.', char('0' + (hundredths / 10) % 10), char('0' + hundredths % 10), ':', '1'};
        for (char c : tail) if (at < size - 1) out[at++] = c;
        out[at] = 0;
        return out;
    }
    return "";
}

// One step to the next larger (right) or smaller (left) resolution of the
// current aspect ratio, wrapping at either end like the game's own row.
// Returns current when nothing moves.
inline int StepResolution(const Mode* modes, int count, int current, bool left) {
    if (!modes || current < 0 || current >= count) return current;
    const Mode& now = modes[current];
    int next = -1, wrap = -1;
    for (int i = 0; i < count; ++i) {
        const Mode& m = modes[i];
        if (SameSize(m, now) || AspectKey(m) != AspectKey(now)) continue;   // sizes of the current aspect only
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

// One step to the next wider (right) or narrower (left) aspect ratio, wrapping.
// Lands on that shape's largest size, keeping the refresh rate where it can.
inline int StepAspect(const Mode* modes, int count, int current, bool left) {
    if (!modes || current < 0 || current >= count) return current;
    const Mode& now = modes[current];
    const int here = AspectKey(now);
    int nextKey = -1, wrapKey = -1;
    for (int i = 0; i < count; ++i) {
        const int key = AspectKey(modes[i]);
        if (key == here) continue;
        const bool beyond = left ? key < here : key > here;
        if (beyond && (nextKey < 0 || (left ? key > nextKey : key < nextKey))) nextKey = key;
        if (wrapKey < 0 || (left ? key > wrapKey : key < wrapKey)) wrapKey = key;
    }
    const int target = nextKey >= 0 ? nextKey : wrapKey;
    if (target < 0) return current;
    int largest = -1;
    for (int i = 0; i < count; ++i)
        if (AspectKey(modes[i]) == target && (largest < 0 || Smaller(modes[largest], modes[i]))) largest = i;
    if (largest < 0) return current;
    const int pick = PickAtSize(modes, count, modes[largest], now.refresh);
    return pick >= 0 ? pick : current;
}

// A plausible display mode: what the table is checked against before use.
inline bool Plausible(const Mode& m) {
    return m.width >= 320 && m.width <= 16384 && m.height >= 200 && m.height <= 16384 && m.refresh <= 1000;
}

}  // namespace settings_display
