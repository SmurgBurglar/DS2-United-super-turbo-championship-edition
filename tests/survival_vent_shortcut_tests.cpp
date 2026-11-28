// Dead Space 2 United by Richard Hafer.
// The vent shortcut ([Survival] VentShortcutMeters): survival::ShortcutDue and its settings.
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include "../src/survival.h"

static void Due() {
    uint32_t since = 0;
    // near, or seen: never, and the clock starts again
    assert(!survival::ShortcutDue(15.0f, 20.0f, false, since, 1000, 3000) && since == 0);
    assert(!survival::ShortcutDue(30.0f, 20.0f, true, since, 1000, 3000) && since == 0);
    // far and unseen: after the wait
    assert(!survival::ShortcutDue(30.0f, 20.0f, false, since, 1000, 3000) && since == 1000);
    assert(!survival::ShortcutDue(30.0f, 20.0f, false, since, 3999, 3000));
    assert(survival::ShortcutDue(30.0f, 20.0f, false, since, 4000, 3000));
    // one glance in between starts the wait again
    since = 0;
    assert(!survival::ShortcutDue(30.0f, 20.0f, false, since, 1000, 3000));
    assert(!survival::ShortcutDue(30.0f, 20.0f, true, since, 2500, 3000) && since == 0);
    assert(!survival::ShortcutDue(30.0f, 20.0f, false, since, 3000, 3000));
    assert(!survival::ShortcutDue(30.0f, 20.0f, false, since, 5999, 3000));
    assert(survival::ShortcutDue(30.0f, 20.0f, false, since, 6000, 3000));
    // 0 m = off; 0 s = at once; tick count 0 still starts the clock; across the wrap
    since = 0;
    assert(!survival::ShortcutDue(500.0f, 0.0f, false, since, 1000, 0));
    assert(survival::ShortcutDue(30.0f, 20.0f, false, since, 1000, 0));
    since = 0;
    assert(!survival::ShortcutDue(30.0f, 20.0f, false, since, 0, 3000) && since == 1);
    since = 0xFFFFF000u;
    assert(survival::ShortcutDue(30.0f, 20.0f, false, since, 0xFFFFF000u + 3000u, 3000));
    std::printf("shortcut due ok\n");
}

static void Settings(const char* iniPath) {
    auto parse = [](const std::string& extra) { return survival::ParseConfig("[Survival]\nEnabled=1\n" + extra + "[Wave1]\nEnemies=Slasher*2\n"); };
    survival::Config c = parse("");
    assert(c.ventShortcutMeters == 20.0f && c.ventShortcutMs == 3000 && c.ventShortcutVersus);
    c = parse("VentShortcutMeters=0\nVentShortcutSeconds=0\nVentShortcutVersus=0\n");
    assert(c.ventShortcutMeters == 0.0f && c.ventShortcutMs == 0 && !c.ventShortcutVersus);
    c = parse("VentShortcutMeters=5\nVentShortcutSeconds=1.5\n");
    assert(c.ventShortcutMeters == 10.0f && c.ventShortcutMs == 1500);
    bool warned = false;
    for (const auto& w : c.warnings) warned = warned || w.find("VentShortcutMeters") != std::string::npos;
    assert(warned);
    if (iniPath) {
        std::ifstream f(iniPath, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        c = survival::ParseConfig(text);
        assert(c.ventShortcutMeters == 20.0f && c.ventShortcutMs == 3000 && c.ventShortcutVersus && c.warnings.empty());
        std::printf("%s: vent shortcut %.0f m / %u ms, versus %d, no warnings\n", iniPath, c.ventShortcutMeters, c.ventShortcutMs, c.ventShortcutVersus ? 1 : 0);
    }
    std::printf("settings ok\n");
}

int main(int argc, char** argv) {
    Due();
    Settings(argc > 1 ? argv[1] : nullptr);
    std::printf("vent shortcut tests passed\n");
    return 0;
}
