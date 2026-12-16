// Dead Space 2 United by Richard Hafer.
// 0.1.3.475: one press of A or B on Options > Extra reaches the mod twice, in either order and a
// frame or more apart: once as the key / pad button ExtraTick reads itself, once as the game's own
// accept / cancel event (extra_tab.inc, the guards). PagePress makes one press of the two, and
// still counts a press only one of them saw (a mouse click, a pad XInput does not list).
#pragma once

namespace settings_press {
constexpr unsigned kPairMs = 250;

struct PagePress {
    unsigned rawAt = 0, gameAt = 0;   // when each side was last counted
    bool rawOpen = false, gameOpen = false;   // that press still waits for its other half

    void Reset() { *this = PagePress{}; }
    bool Take(bool raw, bool game, unsigned now) {
        if (rawOpen && now - rawAt >= kPairMs) rawOpen = false;
        if (gameOpen && now - gameAt >= kPairMs) gameOpen = false;
        if (raw && game) {
            rawOpen = gameOpen = false;
            return true;
        }
        if (raw) {
            if (gameOpen) { gameOpen = false; return false; }   // the game told us about this one already
            rawOpen = true;
            rawAt = now;
            return true;
        }
        if (game) {
            if (rawOpen) { rawOpen = false; return false; }
            gameOpen = true;
            gameAt = now;
            return true;
        }
        return false;
    }
};

// What the game's cancel does on the Extra page. Main page: the game's own (it closes the menu).
// A sub page: nothing, ExtraTick goes up one page. The same press can arrive after ExtraTick has
// already gone up to Main, so a cancel right after that is dropped too.
enum class Cancel { Game, Up, Drop };
inline Cancel OnCancel(bool mainPage, bool justWentUp) {
    if (!mainPage) return Cancel::Up;
    return justWentUp ? Cancel::Drop : Cancel::Game;
}
}  // namespace settings_press
