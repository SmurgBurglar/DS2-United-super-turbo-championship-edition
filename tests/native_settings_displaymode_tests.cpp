// Dead Space 2 United by Richard Hafer.
// Unit tests for splitting the game's combined display-mode text into the
// resolution and the refresh rate (src/native_settings_displaymode.h).
#include "native_settings_displaymode.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>

int main() {
    using namespace settings_display;

    // The retail shape the probe log is expected to show.
    const auto combined = Parse("1280 x 720 @ 60Hz");
    assert(combined.resolution.found && !std::strcmp(combined.resolution.text, "1280 x 720"));
    assert(combined.refresh.found && !std::strcmp(combined.refresh.text, "60Hz"));
    assert(combined.combined);

    // Spacing, a fraction and a lower-case unit are all tolerated.
    const auto spaced = Parse("1920 x 1080 (144.00 Hz)");
    assert(!std::strcmp(spaced.resolution.text, "1920 x 1080"));
    assert(!std::strcmp(spaced.refresh.text, "144.00 Hz"));
    assert(spaced.combined);

    // No spaces, an upper-case separator, a lower-case unit.
    const auto tight = Parse("800X600@30hz");
    assert(!std::strcmp(tight.resolution.text, "800X600"));
    assert(!std::strcmp(tight.refresh.text, "30hz"));

    // Either half may lead the string.
    const auto rateFirst = Parse("144Hz, 1280 x 720");
    assert(!std::strcmp(rateFirst.resolution.text, "1280 x 720"));
    assert(!std::strcmp(rateFirst.refresh.text, "144Hz"));
    assert(rateFirst.combined);

    // One half on its own is not a combined row.
    const auto noRate = Parse("1024 x 768");
    assert(!std::strcmp(noRate.resolution.text, "1024 x 768"));
    assert(!noRate.refresh.found && !noRate.combined);

    const auto noSize = Parse("60 Hz");
    assert(!noSize.resolution.found);
    assert(!std::strcmp(noSize.refresh.text, "60 Hz"));
    assert(!noSize.combined);

    // A lone number is a value, not a resolution.
    for (const int frameRate : {0, 30, 60, 90, 120, 144, 165, 180, 200, 240}) {
        char text[16];
        std::snprintf(text, sizeof text, "%d", frameRate);
        const auto plain = Parse(text);
        assert(!plain.resolution.found && !plain.refresh.found && !plain.combined);
    }

    // Nothing to split, and nothing dereferenced.
    const auto empty = Parse("");
    assert(!empty.resolution.found && !empty.refresh.found && !empty.combined);
    const auto missing = Parse(nullptr);
    assert(!missing.combined);

    // A part longer than the buffer is dropped rather than truncated.
    const auto oversized = Parse("1234567890123456789012345678 x 100");
    assert(!oversized.resolution.found);

    // Every mode the game can list still splits once the rate is attached.
    for (const int height : {480, 600, 720, 768, 900, 1080}) {
        for (const int rate : {30, 60, 75, 120, 144, 165, 180, 200, 240}) {
            char text[40];
            std::snprintf(text, sizeof text, "%d x %d @ %dHz", height * 16 / 9, height, rate);
            const int width = height * 16 / 9;
            char wantedSize[32];
            std::snprintf(wantedSize, sizeof wantedSize, "%d x %d", width, height);
            char wantedRate[16];
            std::snprintf(wantedRate, sizeof wantedRate, "%dHz", rate);
            const auto mode = Parse(text);
            assert(mode.combined);
            assert(!std::strcmp(mode.resolution.text, wantedSize));
            assert(!std::strcmp(mode.refresh.text, wantedRate));
        }
    }

    std::printf("native_settings_displaymode_tests: ok\n");
    return 0;
}
