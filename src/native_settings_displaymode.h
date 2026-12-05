// Dead Space 2 United by Richard Hafer.
// The game's Visuals menu shows one row whose value text carries the resolution
// and the refresh rate together ("1280 x 720 @ 60Hz"). To split that row in two,
// each half has to be readable on its own first, so this header pulls the
// resolution and the refresh rate out of such a string. Pure logic: no game
// memory is read or written here. The spacing is matched loosely on purpose -
// the strings are localised, and the exact retail form comes from the probe
// log lines in src/settings/display_mode_probe.inc.
#pragma once

namespace settings_display {

constexpr int kTextSize = 24;

struct Part final {
    char text[kTextSize]{};
    bool found = false;
};

struct Split final {
    Part resolution;
    Part refresh;
    bool combined = false;   // one string carried both halves
};

bool IsDigit(char c) { return c >= '0' && c <= '9'; }

// Safe for index == the terminator: text[index + 1] is then in range.
bool IsHz(const char* text, int index) {
    return (text[index] == 'h' || text[index] == 'H') && (text[index + 1] == 'z' || text[index + 1] == 'Z');
}

// "1280 x 720": digits, one separator (x, X or *), digits. A lone number does
// not count: every display mode shows a width and a height. Returns the index
// just past the height, or 0 when the digits at index are not a resolution.
int ResolutionEnd(const char* text, int index) {
    int scan = index;
    while (IsDigit(text[scan])) ++scan;
    if (scan == index) return 0;
    int gap = scan;
    while (text[gap] == ' ') ++gap;
    if (text[gap] != 'x' && text[gap] != 'X' && text[gap] != '*') return 0;
    ++gap;
    while (text[gap] == ' ') ++gap;
    const int height = gap;
    while (IsDigit(text[gap])) ++gap;
    return gap > height ? gap : 0;
}

// "60Hz", "60 Hz", "144.00 Hz": digits, an optional fraction, an optional
// space, then Hz in any case. Returns the index just past the "z", or 0.
int RefreshEnd(const char* text, int index) {
    int scan = index;
    while (IsDigit(text[scan])) ++scan;
    if (scan == index) return 0;
    if (text[scan] == '.') {
        const int fraction = scan + 1;
        scan = fraction;
        while (IsDigit(text[scan])) ++scan;
        if (scan == fraction) return 0;
    }
    int gap = scan;
    while (text[gap] == ' ') ++gap;
    return IsHz(text, gap) ? gap + 2 : 0;
}

void Copy(Part& part, const char* text, int first, int last) {
    const int length = last - first;
    if (length <= 0 || length >= kTextSize) return;
    for (int index = 0; index < length; ++index) part.text[index] = text[first + index];
    part.text[length] = 0;
    part.found = true;
}

// Either half may come first, so both searches run over the whole string.
Split Parse(const char* text) {
    Split split;
    if (!text) return split;
    for (int index = 0; text[index]; ++index) {
        if (!split.resolution.found) {
            if (const int end = ResolutionEnd(text, index)) {
                Copy(split.resolution, text, index, end);
                index = end - 1;
            }
        }
        if (!split.refresh.found) {
            if (const int end = RefreshEnd(text, index)) {
                Copy(split.refresh, text, index, end);
                index = end - 1;
            }
        }
    }
    split.combined = split.resolution.found && split.refresh.found;
    return split;
}

}  // namespace settings_display
