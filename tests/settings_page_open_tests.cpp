// Dead Space 2 United by Richard Hafer.
// 0.1.3.476: when Options > Extra takes keys (src/settings/page_open.h).
#include "../src/settings/page_open.h"

#undef NDEBUG
#include <cassert>
#include <cstdio>

using settings_open::ShownScreen;

int main() {
    constexpr uintptr_t menu = 0x1000, pause = 0x2000, list = 0x3000;
    ShownScreen s;
    assert(!s.TakesKeys(0, list, true));
    assert(!s.TakesKeys(pause, 0, true));      // the crash: built for the pause menu, never shown, no list (B in the store)
    assert(!s.TakesKeys(pause, list, true));   // built and loaded, not shown
    s.Show(menu);
    assert(s.TakesKeys(menu, list, true));
    assert(!s.TakesKeys(menu, 0, true));       // unloaded without a hide
    assert(!s.TakesKeys(pause, list, true));
    s.Hide(pause);                             // another screen's hide
    assert(s.TakesKeys(menu, list, true));
    s.Hide(menu);
    assert(!s.TakesKeys(menu, list, true));    // closed: its list lives a little longer
    s.Show(menu);
    assert(s.TakesKeys(menu, list, true));     // opened again, same memory
    ShownScreen untracked;                     // a hook is missing: the list decides
    assert(untracked.TakesKeys(menu, list, false));
    assert(!untracked.TakesKeys(menu, 0, false));
    std::puts("settings_page_open_tests: ok");
}
