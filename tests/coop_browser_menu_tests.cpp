// Dead Space 2 United by Richard Hafer.
// 0.1.3.407 / 0.1.3.408 / 0.1.3.411: the Online Games page's text (src/coop_browser_menu.h) and the game type /
// difficulty fields of the listing, registration and heartbeat (src/coop_browser.h).
//   coop_browser_menu_tests                 the checks below
//   coop_browser_menu_tests --bodies        prints a registration and a heartbeat body, one a line
//   coop_browser_menu_tests --listing FILE  checks a real listing (tests/browser_menu_live_check.py)
#include "../src/coop_browser_menu.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

using namespace coop_browser;
using namespace coop_browser_menu;

static const char kOurs[] = "DS2 United 0.1.3.411 #0011223344556677";

static Server Game(const char* name, int players, int max, bool locked, const char* mode, const char* difficulty, const char* build = kOurs) {
    Server s;
    std::snprintf(s.id, sizeof(s.id), "%s", "0123456789abcdef");
    std::snprintf(s.name, sizeof(s.name), "%s", name);
    std::snprintf(s.build, sizeof(s.build), "%s", build);
    std::snprintf(s.mode, sizeof(s.mode), "%s", mode);
    std::snprintf(s.difficulty, sizeof(s.difficulty), "%s", difficulty);
    s.players = players;
    s.maxPlayers = max;
    s.isProtected = locked;
    return s;
}

static void Labels() {
    char out[64];
    Label(Game("Kate's game", 1, 4, false, "", ""), out, sizeof(out));
    assert(!std::strcmp(out, "Kate's game"));
    Label(Game("Kate's game", 1, 4, true, "", ""), out, sizeof(out));
    assert(!std::strcmp(out, "Kate's game (password)"));
    // markup and input-action brackets never reach the menu's text
    Label(Game("[Fire] <b>me</b> & co", 1, 4, false, "", ""), out, sizeof(out));
    assert(!std::strcmp(out, "(Fire) (b)me(/b) + co"));
    Label(Game("", 1, 4, false, "", ""), out, sizeof(out));
    assert(!std::strcmp(out, "(no name)"));
    char small[8];
    SafeMenuText("abcdefghijk", small, sizeof(small));
    assert(!std::strcmp(small, "abcdefg"));
    SafeMenuText("a\x01\xC3\xA9z", small, sizeof(small));
    assert(!std::strcmp(small, "a???z"));
}

static void Values() {
    char out[64];
    Value(Game("g", 2, 4, false, "Survival", "Zealot"), kOurs, out, sizeof(out));
    assert(!std::strcmp(out, "2/4 players, Survival, Zealot"));
    Value(Game("g", 4, 4, false, "Story", "Hard Core"), kOurs, out, sizeof(out));
    assert(!std::strcmp(out, "Full 4/4, Story, Hard Core"));
    Value(Game("g", 1, 4, false, "Lobby", ""), kOurs, out, sizeof(out));
    assert(!std::strcmp(out, "1/4 players, Lobby"));
    // an older host or directory: players only
    Value(Game("g", 1, 2, false, "", ""), kOurs, out, sizeof(out));
    assert(!std::strcmp(out, "1/2 players"));
    // the host's own words are titled ("hard core" from an older build's name)
    Value(Game("g", 1, 2, false, "mercenaries", "hard core"), kOurs, out, sizeof(out));
    assert(!std::strcmp(out, "1/2 players, Mercenaries, Hard Core"));
    Value(Game("g", 1, 4, false, "Survival", "Normal", "DS2 United 0.1.3.400 #ffffffffffffffff"), kOurs, out, sizeof(out));
    assert(!std::strcmp(out, "Other version, 1/4 players, Survival, Normal"));
    assert(Refusal(Game("g", 4, 4, false, "", ""), kOurs) && !std::strcmp(Refusal(Game("g", 4, 4, false, "", ""), kOurs), "Full"));
    assert(!Refusal(Game("g", 3, 4, true, "", ""), kOurs));
    // 0.1.3.408: the longest row fits whole in the page's value text (it was cut at 64 bytes):
    // another version, full, the longest game type and difficulty the directory lets through
    char row[kValueSize];
    const std::string mode(kModeChars, 'm'), difficulty(kDifficultyChars, 'd');
    Value(Game("g", 99, 99, false, mode.c_str(), difficulty.c_str(), "DS2 United 0.1.3.400 #ffffffffffffffff"), kOurs, row, sizeof(row));
    const std::string want = "Other version, 99/99 players, " + std::string("M") + std::string(kModeChars - 1, 'm') + ", D" + std::string(kDifficultyChars - 1, 'd');
    assert(row == want);
    assert(want.size() + 1 <= kValueSize);
    assert(want.size() > 63);   // what 0.1.3.407's 64 bytes cut
    Value(Game("g", 99, 99, false, mode.c_str(), difficulty.c_str()), kOurs, row, sizeof(row));
    assert(std::string(row) == "Full 99/99, M" + std::string(kModeChars - 1, 'm') + ", D" + std::string(kDifficultyChars - 1, 'd'));
}

static void Top() {
    char out[64];
    ListState st;
    st.available = false;
    TopValue(st, out, sizeof(out));
    assert(!std::strcmp(out, "Server browser off"));
    st = ListState{};
    TopValue(st, out, sizeof(out));
    assert(!std::strcmp(out, "Loading..."));
    st.loaded = true;
    st.count = 3;
    st.listAge = 4200;
    TopValue(st, out, sizeof(out));
    assert(!std::strcmp(out, "3 games, 4 s ago"));
    st.count = 1;
    st.busy = true;
    TopValue(st, out, sizeof(out));
    assert(!std::strcmp(out, "1 game, refreshing..."));
    st.busy = false;
    st.failed = true;
    st.error = "could not connect to the directory";
    TopValue(st, out, sizeof(out));
    assert(!std::strcmp(out, "Failed: could not connect to the directory"));
    // a join's outcome wins while it is fresh
    st.status = "Joining Kate's game: hello sent";
    st.statusAge = 1000;
    TopValue(st, out, sizeof(out));
    assert(!std::strcmp(out, "Joining Kate's game: hello sent"));
    st.statusAge = 7000;
    TopValue(st, out, sizeof(out));
    assert(!std::strncmp(out, "Failed:", 7));
}

static void Rows() {
    assert(GamesShown(0, 24) == 0);
    assert(GamesShown(5, 24) == 5);
    assert(GamesShown(20, 24) == 20);
    assert(GamesShown(150, 24) == 20);
    assert(GamesShown(5, 3) == 0);
    char ids[3][17] = {"aaaaaaaaaaaaaaaa", "bbbbbbbbbbbbbbbb", "cccccccccccccccc"};
    assert(KeepGame(ids, 3, "cccccccccccccccc", 0) == 2);
    assert(KeepGame(ids, 3, "dddddddddddddddd", 1) == 1);   // gone: the same row
    assert(KeepGame(ids, 2, "dddddddddddddddd", 5) == 1);   // cut to the rows there are
    assert(KeepGame(ids, 0, "aaaaaaaaaaaaaaaa", 0) == -1);
    assert(KeepGame(ids, 3, "", -2) == 0);
}

static void Wire() {
    const std::string reg = RegisterBody("Kate's game", 27015, kOurs, 4, "", true, "", "Survival", "Zealot");
    assert(reg.find(",\"mode\":\"Survival\",\"difficulty\":\"Zealot\"}") != std::string::npos);
    // nothing sent for what is not known: an older directory sees the body it always did
    assert(RegisterBody("n", 1, "b", 2, "", true) == RegisterBody("n", 1, "b", 2, "", true, "", "", ""));
    assert(RegisterBody("n", 1, "b", 2, "", true, "", "Lobby", "").find("difficulty") == std::string::npos);
    const std::string hb = HeartbeatBody("tok", 2, "Story", "Normal");
    assert(hb == "{\"token\":\"tok\",\"players\":2,\"mode\":\"Story\",\"difficulty\":\"Normal\"}");
    assert(HeartbeatBody("tok", 2) == "{\"token\":\"tok\",\"players\":2}");
    // quotes are escaped, long words cut
    assert(HeartbeatBody("t", 1, "a\"b", std::string(40, 'x')).find("\"mode\":\"a\\\"b\",\"difficulty\":\"" + std::string(16, 'x') + "\"}") != std::string::npos);

    std::vector<Server> list;
    const char body[] = "{\"servers\":[{\"id\":\"0123456789abcdef\",\"name\":\"A\",\"build\":\"b\",\"players\":2,\"max_players\":4,\"protected\":false,"
                        "\"mode\":\"Survival\",\"difficulty\":\"Zealot\"},"
                        "{\"id\":\"fedcba9876543210\",\"name\":\"B\",\"build\":\"b\",\"players\":1,\"max_players\":2,\"protected\":true},"
                        "{\"id\":\"00000000000000aa\",\"name\":\"C\",\"build\":\"b\",\"mode\":{\"x\":1},\"difficulty\":\"\\u0001Way too long a difficulty\"}],"
                        "\"ttl_seconds\":90}";
    assert(ParseListing(body, list) == 3);
    assert(!std::strcmp(list[0].mode, "Survival") && !std::strcmp(list[0].difficulty, "Zealot"));
    assert(!list[1].mode[0] && !list[1].difficulty[0]);           // an older directory: none
    assert(!list[2].mode[0]);                                       // not text: dropped
    assert(std::strlen(list[2].difficulty) <= static_cast<size_t>(kDifficultyChars));
    assert(!std::strchr(list[2].difficulty, '\x01'));
}

// 0.1.3.408: the review's case. The password box (or the invite code box) is open over the page,
// the cursor of the settings list is still on the game, and the player presses Enter: the press
// is the box's, the page does nothing with it, so the join is not started again (which emptied
// the box and ate the Enter that should have sent the password).
static void Presses() {
    // a small stand-in for the browser: MenuJoin on a protected game opens the box
    struct Browser {
        bool open = false, editing = false;
        int joins = 0, codeBoxes = 0, refreshes = 0, submitted = 0;
        std::string field;
        bool Busy() const { return open || editing; }
        void Join() { ++joins; open = editing = true; field.clear(); }
        void JoinCode() { ++codeBoxes; open = editing = true; field.clear(); }
        // the overlay's own tick: Enter submits what was typed
        void Tick(bool enter, const char* typed) {
            if (!editing) return;
            field += typed;
            if (enter) { ++submitted; editing = open = false; }
        }
    };
    auto page = [](Browser& b, bool select, bool roll, RowKind row) {
        switch (Decide(b.Busy(), false, select, roll, row)) {
        case PagePress::Join: b.Join(); return true;
        case PagePress::JoinCode: b.JoinCode(); return true;
        case PagePress::Refresh: ++b.refreshes; return true;
        case PagePress::Ignore: return true;
        default: return false;
        }
    };
    Browser b;
    page(b, true, false, RowKind::Game);   // Enter on the game: the password box opens
    b.Tick(false, "");
    assert(b.joins == 1 && b.editing);
    page(b, false, true, RowKind::Game);   // typing an X in the box: not X on the page
    b.Tick(false, "hunterX");
    assert(b.refreshes == 0);
    page(b, true, false, RowKind::Game);   // Enter in the box: the page runs first in the game's tick
    b.Tick(true, "2");
    assert(b.joins == 1 && b.submitted == 1 && b.field == "hunterX2");

    Browser c;
    page(c, true, false, RowKind::Code);   // the invite code box, the same way
    c.Tick(false, "");
    page(c, true, false, RowKind::Code);
    c.Tick(true, "ABCD-EFGH");
    assert(c.codeBoxes == 1 && c.submitted == 1 && c.field == "ABCD-EFGH");

    // with nothing open the page's rows do what they say
    assert(Decide(false, false, true, false, RowKind::Refresh) == PagePress::Refresh);
    assert(Decide(false, false, false, true, RowKind::Game) == PagePress::Refresh);
    assert(Decide(false, false, true, false, RowKind::Game) == PagePress::Join);
    assert(Decide(false, false, true, false, RowKind::Code) == PagePress::JoinCode);
    assert(Decide(false, false, true, false, RowKind::More) == PagePress::OpenPanel);
    assert(Decide(false, false, true, false, RowKind::Other) == PagePress::Pass);   // Back: the Extra page's
    assert(Decide(false, false, false, false, RowKind::Game) == PagePress::Pass);
    assert(Decide(false, true, true, false, RowKind::Game) == PagePress::Pass);     // the press that opened it
    assert(Decide(true, false, false, false, RowKind::Other) == PagePress::Ignore);
}

// 0.1.3.411: Enter on a game in the tick a new list arrives. The page is rebuilt first and the
// cursor kept on the same game by its id; when that game has left the list, KeepGame puts the
// cursor on the game that took its row, and the press must not join that one.
static void LostGame() {
    // what GamesTick does: the id under the cursor before and after the rebuild, then Decide
    auto press = [](const char (*before)[17], int row, const char (*now)[17], int shown, bool select, bool roll) {
        const char* was = before[row];
        const int at = KeepGame(now, shown, was, row);
        const char* under = at >= 0 ? now[at] : "";
        return Decide(false, false, select, roll, at >= 0 ? RowKind::Game : RowKind::Refresh, GameMoved(was, under));
    };
    const char before[3][17] = {"aaaaaaaaaaaaaaaa", "bbbbbbbbbbbbbbbb", "cccccccccccccccc"};
    // B left: the cursor lands on C, which took B's row: Enter joins nothing
    const char gone[2][17] = {"aaaaaaaaaaaaaaaa", "cccccccccccccccc"};
    assert(press(before, 1, gone, 2, true, false) == PagePress::Lost);
    // B moved up a row but is still listed: the cursor follows it and Enter joins it
    const char moved[3][17] = {"bbbbbbbbbbbbbbbb", "aaaaaaaaaaaaaaaa", "cccccccccccccccc"};
    assert(press(before, 1, moved, 3, true, false) == PagePress::Join);
    // the list is empty now: the cursor is on Refresh, and Enter there does not refresh either
    assert(press(before, 1, moved, 0, true, false) == PagePress::Lost);
    // X still refreshes, and no press is no press
    assert(press(before, 1, gone, 2, false, true) == PagePress::Refresh);
    assert(press(before, 1, gone, 2, false, false) == PagePress::Pass);
    // the box has the keys: still Ignore before anything else
    assert(Decide(true, false, true, false, RowKind::Game, true) == PagePress::Ignore);

    assert(!GameMoved("", "aaaaaaaaaaaaaaaa"));                   // the cursor was not on a game
    assert(!GameMoved(nullptr, ""));
    assert(!GameMoved("aaaaaaaaaaaaaaaa", "aaaaaaaaaaaaaaaa"));
    assert(GameMoved("aaaaaaaaaaaaaaaa", "cccccccccccccccc"));
    assert(GameMoved("aaaaaaaaaaaaaaaa", ""));                     // now on Refresh or Back
    assert(GameMoved("aaaaaaaaaaaaaaaa", nullptr));
    // a press with no list change is as before
    assert(Decide(false, false, true, false, RowKind::Game) == PagePress::Join);
}

static int CheckListing(const char* path) {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    std::vector<Server> list;
    const int n = ParseListing(ss.str(), list);
    assert(n >= 2);
    bool sawNew = false, sawOld = false;
    for (const Server& s : list) {
        char value[64];
        Value(s, kOurs, value, sizeof(value));
        std::printf("  %-20s %s\n", s.name, value);
        if (!std::strcmp(s.name, "Menu test")) {
            assert(!std::strcmp(s.mode, "Survival") && !std::strcmp(s.difficulty, "Zealot") && s.players == 2);
            assert(!std::strcmp(value, "2/4 players, Survival, Zealot"));
            sawNew = true;
        }
        if (!std::strcmp(s.name, "Old host")) {
            assert(!s.mode[0] && !s.difficulty[0]);
            sawOld = true;
        }
    }
    assert(sawNew && sawOld);
    return n;
}

int main(int argc, char** argv) {
    if (argc > 1 && !std::strcmp(argv[1], "--bodies")) {
        std::printf("%s\n", RegisterBody("Menu test", 27015, kOurs, 4, "", true, "", "Lobby", "").c_str());
        std::printf("%s\n", HeartbeatBody("TOKEN", 2, "Survival", "Zealot").c_str());
        return 0;
    }
    if (argc > 2 && !std::strcmp(argv[1], "--listing")) {
        std::printf("listing: %d games read\n", CheckListing(argv[2]));
        return 0;
    }
    Labels();
    Values();
    Top();
    Rows();
    Wire();
    Presses();
    LostGame();
    std::printf("coop_browser_menu_tests: all passed\n");
    return 0;
}
