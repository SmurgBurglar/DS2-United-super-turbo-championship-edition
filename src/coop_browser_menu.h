// Dead Space 2 United by Richard Hafer.
// 0.1.3.407: the text of the Online Games page (Options > Extra, settings/extra_pages.inc), the
// server browser's list in the game's own settings list. Header-only, no Windows: the unit tests
// (tests/coop_browser_menu_tests.cpp) build it on any machine.
//  - a row's label is the game's name, its value "2/4 players, Survival, Zealot";
//  - the top row (Refresh) tells how the list stands, or how the last join went;
//  - after the list comes again, the cursor stays on the game it was on (by its id).
// Text from the directory is already plain ASCII (coop_browser::CleanText). The game's menu text
// still treats some characters as markup ("[Fire]" becomes a key, "<" may start a tag), so those
// are swapped for harmless ones before a name reaches a row.
#pragma once
#include "coop_browser.h"
#include <cstdio>
#include <cstring>
#include <vector>

namespace coop_browser_menu {

// Rows on the page around the games: Refresh, Join With Invite Code, Back, and one more for
// "N more games" when the list is longer than the page (24 slots, settings/extra_pages.inc).
constexpr int kOtherRows = 4;
inline int GamesShown(int listed, int slots) {
    const int room = slots - kOtherRows;
    if (room <= 0 || listed <= 0) return 0;
    return listed < room ? listed : room;
}

// '[' and ']' name input actions in the game's text, '<' '>' '&' are markup in a Flash text field.
inline void SafeMenuText(const char* in, char* out, size_t size) {
    if (!size) return;
    size_t n = 0;
    for (const char* p = in ? in : ""; *p && n + 1 < size; ++p) {
        char c = *p;
        if (c == '[' || c == '<') c = '(';
        else if (c == ']' || c == '>') c = ')';
        else if (c == '&') c = '+';
        else if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7E) c = '?';
        out[n++] = c;
    }
    out[n] = 0;
}

// The game's name, with " (password)" when it has one; cut to fit.
inline void Label(const coop_browser::Server& s, char* out, size_t size) {
    char name[coop_browser::kNameChars + 1];
    SafeMenuText(s.name[0] ? s.name : "(no name)", name, sizeof(name));
    std::snprintf(out, size, "%s%s", name, s.isProtected ? " (password)" : "");
}

// Why this game cannot be joined from here, or nullptr. `ours` is this game's build label.
inline const char* Refusal(const coop_browser::Server& s, const char* ours) {
    if (!coop_browser::SameBuild(s.build, ours)) return "Other version";
    if (s.players >= s.maxPlayers) return "Full";
    return nullptr;
}

// "Survival" from "survival", "Hard Core" from "hard core": the host sends its words as it has them.
inline void Titled(const char* in, char* out, size_t size) {
    SafeMenuText(in, out, size);
    bool start = true;
    for (char* c = out; *c; ++c) {
        if (start && *c >= 'a' && *c <= 'z') *c = static_cast<char>(*c - 'a' + 'A');
        start = *c == ' ' || *c == '/' || *c == '(';
    }
}

// The room for a row's value text (settings/extra_pages.inc slotText). The longest Value() can
// write is "Other version, 99/99 players, " + 20 + ", " + 16 = 68 characters.
constexpr size_t kValueSize = 96;

// "2/4 players, Survival, Zealot"; "Full 4/4, Story, Normal"; "Other version, 1/4 players".
inline void Value(const coop_browser::Server& s, const char* ours, char* out, size_t size) {
    char mode[coop_browser::kModeChars + 1], difficulty[coop_browser::kDifficultyChars + 1];
    Titled(s.mode, mode, sizeof(mode));
    Titled(s.difficulty, difficulty, sizeof(difficulty));
    const char* refusal = Refusal(s, ours);
    char players[32];
    if (refusal && !std::strcmp(refusal, "Full")) std::snprintf(players, sizeof(players), "Full %d/%d", s.players, s.maxPlayers);
    else std::snprintf(players, sizeof(players), "%d/%d players", s.players, s.maxPlayers);
    const bool other = refusal && std::strcmp(refusal, "Full");
    std::snprintf(out, size, "%s%s%s%s%s%s", other ? "Other version, " : "", players, mode[0] ? ", " : "", mode, difficulty[0] ? ", " : "", difficulty);
}

// The top row's value. `listAge` / `statusAge` in ms; a join's status counts for `statusMs`.
struct ListState {
    bool available = true;     // the browser is on ([Browser] Enabled, the overlay installed)
    bool loaded = false, failed = false, busy = false;
    const char* error = "";
    int count = 0;
    unsigned listAge = 0;
    const char* status = "";   // the browser's last status line (a join), "" for none
    unsigned statusAge = 0, statusMs = 6000;
};
inline void TopValue(const ListState& st, char* out, size_t size) {
    if (!st.available) { std::snprintf(out, size, "%s", "Server browser off"); return; }
    if (st.status && st.status[0] && st.statusAge < st.statusMs) {
        char safe[96];
        SafeMenuText(st.status, safe, sizeof(safe));
        std::snprintf(out, size, "%s", safe);
        return;
    }
    if (!st.loaded) { std::snprintf(out, size, "%s", "Loading..."); return; }
    if (st.failed) {
        char safe[96];
        SafeMenuText(st.error && st.error[0] ? st.error : "the directory did not answer", safe, sizeof(safe));
        std::snprintf(out, size, "Failed: %s", safe);
        return;
    }
    const unsigned s = st.listAge / 1000;
    if (st.busy) std::snprintf(out, size, "%d game%s, refreshing...", st.count, st.count == 1 ? "" : "s");
    else std::snprintf(out, size, "%d game%s, %u s ago", st.count, st.count == 1 ? "" : "s", s);
}

// What a press on the Online Games page does (settings/extra_pages.inc GamesTick).
//  busy:  the overlay panel is open, a field is being typed in, or the lobby-screen browser is up:
//         its keys are its own (Enter submits a password or an invite code there), so the page
//         does nothing with them (0.1.3.408: Enter used to start the same join again and empty
//         the password box);
//  fresh: the press that opened the page (the Extra page's own 300 ms guard handles it).
//  moved: 0.1.3.411: a new list came in the same tick and the game the cursor was on is not the
//         one under it now (it left the list): Enter / A is dropped, so it never joins a game the
//         player did not pick. X still refreshes.
enum class RowKind { Refresh, Game, Code, More, Other };
enum class PagePress {
    Ignore,     // the page and the Extra page leave the press alone
    Pass,       // not the page's: the Extra page's own handling
    Refresh, Join, JoinCode, OpenPanel,
    Lost,       // 0.1.3.411: Enter / A on a game that just left the list: dropped, and the page says so
};
inline PagePress Decide(bool busy, bool fresh, bool select, bool roll, RowKind row, bool moved = false) {
    if (busy) return PagePress::Ignore;
    if (fresh || (!select && !roll)) return PagePress::Pass;
    if (roll) return PagePress::Refresh;
    if (moved) return PagePress::Lost;
    switch (row) {
    case RowKind::Refresh: return PagePress::Refresh;
    case RowKind::Game: return PagePress::Join;
    case RowKind::Code: return PagePress::JoinCode;
    case RowKind::More: return PagePress::OpenPanel;
    default: return PagePress::Pass;
    }
}

// 0.1.3.411: after a new list, did the cursor leave the game it was on? `before` is the id of the
// game under it before the list came ("" when it was on another row), `after` the id under it now
// ("" when it is on another row). Only a game the cursor was on can be lost.
inline bool GameMoved(const char* before, const char* after) {
    if (!before || !before[0]) return false;
    return !after || std::strcmp(before, after) != 0;
}

// After a new list: the row of the game with `id` among the `shown` ids, else `fallback` cut to
// the rows there are (-1: no game shown).
inline int KeepGame(const char (*ids)[17], int shown, const char* id, int fallback) {
    if (id && id[0])
        for (int i = 0; i < shown; ++i)
            if (!std::strcmp(ids[i], id)) return i;
    if (shown <= 0) return -1;
    return fallback < 0 ? 0 : fallback >= shown ? shown - 1 : fallback;
}

}  // namespace coop_browser_menu
