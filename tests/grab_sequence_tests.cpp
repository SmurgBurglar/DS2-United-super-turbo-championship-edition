// Dead Space 2 United by Richard Hafer.
// The grab prompt's button sequence (src/grab_sequence.h, 0.1.3.461).
#include "../src/grab_sequence.h"
#include <cassert>
#include <cstdio>
using namespace grab_sequence;

namespace {
void Clamp() {
    assert(ClampButtons(3) == 3 && ClampButtons(1) == 1 && ClampButtons(5) == 5);
    assert(ClampButtons(0) == 1 && ClampButtons(-4) == 1 && ClampButtons(9) == kMaxButtons);
    assert(kDefaultButtons == 3);
}

void Picks() {
    // every slot 0..3, never the same twice in a row, all four seen over many grabs
    unsigned seenFirst = 0, seenAny = 0;
    for (uint32_t seed = 0; seed < 5000; ++seed) {
        int slots[kMaxButtons]{-1, -1, -1, -1, -1};
        Pick(seed * 2654435761u, kMaxButtons, slots);
        for (int i = 0; i < kMaxButtons; ++i) {
            assert(slots[i] >= 0 && slots[i] <= 3);
            if (i) assert(slots[i] != slots[i - 1]);
            seenAny |= 1u << slots[i];
        }
        seenFirst |= 1u << slots[0];
        // the same seed gives the same sequence; a shorter one is its start
        int again[3]{};
        Pick(seed * 2654435761u, 3, again);
        for (int i = 0; i < 3; ++i) assert(again[i] == slots[i]);
    }
    assert(seenFirst == 0xF && seenAny == 0xF);
    // one button: a single slot, nothing written past it
    int one[2]{-1, -7};
    Pick(12345, 1, one);
    assert(one[0] >= 0 && one[0] <= 3 && one[1] == -7);
}

void Judging() {
    // the right button: next, or passed on the last one
    assert(Judge(true, -1, 200, 1500, 0, 3) == Outcome::Next);
    assert(Judge(true, -1, 200, 1500, 1, 3) == Outcome::Next);
    assert(Judge(true, -1, 200, 1500, 2, 3) == Outcome::Passed);
    assert(Judge(true, -1, 200, 1500, 0, 1) == Outcome::Passed);
    // the right one within the grace after another input still counts (the game reads it a frame late)
    assert(Judge(true, 50, 200, 1500, 0, 3) == Outcome::Next);
    assert(Judge(false, 50, 200, 1500, 0, 3) == Outcome::Waiting);
    // another input past the grace: wrong
    assert(Judge(false, 100, 200, 1500, 1, 3) == Outcome::Wrong);
    // nothing in this button's time: timed out; each button has its own window
    assert(Judge(false, -1, 1499, 1500, 2, 3) == Outcome::Waiting);
    assert(Judge(false, -1, 1500, 1500, 2, 3) == Outcome::TimedOut);
    // a wrong press beats the clock running out in the same frame
    assert(Judge(false, 150, 1600, 1500, 0, 3) == Outcome::Wrong);
}

// A whole grab played through: three right presses pass, a wrong one at the second fails.
void Playthrough() {
    int slots[3]{};
    Pick(777, 3, slots);
    int step = 0;
    Outcome o = Outcome::Waiting;
    for (int press = 0; press < 3; ++press) {
        o = Judge(true, -1, 300, 1500, step, 3);
        if (o == Outcome::Next) ++step;
    }
    assert(o == Outcome::Passed && step == 2);
    step = 0;
    o = Judge(true, -1, 300, 1500, step, 3);
    assert(o == Outcome::Next);
    ++step;
    o = Judge(false, 120, 40, 1500, step, 3);
    assert(o == Outcome::Wrong);
}
}  // namespace

int main() {
    Clamp();
    Picks();
    Judging();
    Playthrough();
    std::printf("grab_sequence_tests: all passed\n");
    return 0;
}
