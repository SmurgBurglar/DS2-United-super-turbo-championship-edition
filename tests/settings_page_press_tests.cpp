// Dead Space 2 United by Richard Hafer.
// 0.1.3.475: A and B on Options > Extra (src/settings/page_press.h).
#include "../src/settings/page_press.h"

#undef NDEBUG
#include <cassert>
#include <cstdio>

using namespace settings_press;

int main() {
    {   // the pad first, the game's event a frame later: one press
        PagePress p;
        assert(p.Take(true, false, 1000));
        assert(!p.Take(false, true, 1016));
        assert(!p.Take(false, false, 1032));
    }
    {   // the game first
        PagePress p;
        assert(p.Take(false, true, 1000));
        assert(!p.Take(true, false, 1016));
    }
    {   // both in one tick
        PagePress p;
        assert(p.Take(true, true, 1000));
        assert(p.Take(true, true, 1100));   // a quick second press counts
    }
    {   // two quick presses, each seen by both sides
        PagePress p;
        assert(p.Take(true, false, 1000));
        assert(!p.Take(false, true, 1016));
        assert(p.Take(true, false, 1120));
        assert(!p.Take(false, true, 1136));
    }
    {   // only one side ever sees the press (mouse; a pad XInput does not list)
        PagePress p;
        for (unsigned t = 1000; t < 2000; t += 100) assert(p.Take(false, true, t));
        PagePress q;
        for (unsigned t = 1000; t < 2000; t += 100) assert(q.Take(true, false, t));
    }
    {   // the half that never came does not eat a later press
        PagePress p;
        assert(p.Take(true, false, 1000));
        assert(p.Take(false, true, 1000 + kPairMs));
    }
    {   // the tick counter wraps
        PagePress p;
        assert(p.Take(true, false, 0xFFFFFFF8u));
        assert(!p.Take(false, true, 8));
    }
    assert(OnCancel(false, false) == Cancel::Up);
    assert(OnCancel(false, true) == Cancel::Up);     // Bots More -> Bots: still a sub page
    assert(OnCancel(true, true) == Cancel::Drop);    // the press that just went up to Main
    assert(OnCancel(true, false) == Cancel::Game);   // B on Main closes the menu
    std::puts("settings_page_press_tests: ok");
}
