// Dead Space 2 United by Richard Hafer.
// 0.1.3.476: is Options > Extra really on the player's screen? The game builds the Controls screen
// ahead (with every pause menu too) and leaves its memory looking whole after it is closed, so a
// screen that reads well says nothing: only one the game has shown and not yet hidden takes keys,
// and only while its row cursor still has its list (the game deletes the list and zeroes the
// pointer when it unloads the screen; selecting a row without it crashes).
#pragma once
#include <cstdint>

namespace settings_open {
struct ShownScreen {
    uintptr_t shown = 0;

    void Show(uintptr_t screen) { shown = screen; }
    void Hide(uintptr_t screen) { if (shown == screen) shown = 0; }
    // `tracked`: the show and hide hooks are both in. Without them only the list can be asked.
    bool TakesKeys(uintptr_t screen, uintptr_t list, bool tracked) const {
        return screen && list && (!tracked || shown == screen);
    }
};
}  // namespace settings_open
