// Dead Space 2 United by Richard Hafer.
// The buff timer on the vacuum air counter: src/coop_buff_air.h.
#include "../src/coop_buff_air.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace coop_buff_air;

// A PlayerAir and the breathing bit as the game handles them (DS2AirProbe.log): the bit cleared,
// it counts down; the bit set, it refills.
struct Game {
    Air air{120.0f, 120.0f, 0};
    bool breathing = true;
    bool answers = true;   // false: the game ignores the bit
    void Apply(const Write& w) {
        if (w.clearBreathing) breathing = false;
        if (w.setBreathing) breathing = true;
        if (w.writeLeft) air.left = w.left;
    }
    void Frame(float seconds) {
        if (!breathing && answers) air.flags = kCounting;
        if (breathing && (air.flags & kCounting)) air.flags = kRefilling;
        if (air.flags & kCounting) air.left -= seconds;
        if (air.flags & kRefilling) {
            air.left += 60.0f * seconds;
            if (air.left >= air.max) { air.left = air.max; air.flags = 0; }
        }
    }
};

static void ShowsAndGivesBack() {
    Timer t;
    Game g;
    Write w;
    uint32_t clock = 1000;
    assert(t.Step(0x1000, g.air, g.breathing, 30000, clock, &w) == Act::Take);
    assert(w.clearBreathing && w.writeLeft && w.left == 30.0f && t.Holding());
    g.Apply(w);
    float lowest = 1e9f;
    bool released = false;
    for (int32_t step = 29900; step >= 0 && !released; step -= 100) {
        const uint32_t left = static_cast<uint32_t>(step);
        clock += 100;
        g.Frame(0.1f);
        const Act a = t.Step(0x1000, g.air, g.breathing, left, clock, &w);
        g.Apply(w);
        if (g.air.flags & kCounting) lowest = g.air.left < lowest ? g.air.left : lowest;
        if (a == Act::Release) {
            // when the buff is over: the bit back, the air full at the old maximum
            assert(left == 0);
            assert(g.breathing && g.air.left == 120.0f);
            released = true;
            break;
        }
        assert(a == Act::Hold || a == Act::None);
        if (a == Act::Hold) {
            const float want = static_cast<float>(left) / 1000.0f < kFloorS ? kFloorS : static_cast<float>(left) / 1000.0f;
            assert(std::fabs(g.air.left - want) < 0.001f);
        }
    }
    // never near 0: at most one frame (0.1 s here) below the floor before the next write
    assert(released && !t.Holding() && lowest >= kFloorS - 0.11f && lowest > 0.15f);
    // the game finishes its refill by itself; nothing more while no buff runs
    for (int i = 0; i < 10; ++i) g.Frame(0.1f);
    assert(g.air.flags == 0 && g.air.left == 120.0f);
    assert(t.Step(0x1000, g.air, g.breathing, 0, clock, &w) == Act::None && !w.clearBreathing && !w.setBreathing && !w.writeLeft);
    std::printf("shows and gives back ok\n");
}

static void LeavesTheGameAlone() {
    Timer t;
    Write w;
    // in a vacuum (no breathing bit), counting or refilling, too little buff, no Isaac: never taken
    assert(t.Step(0x1000, Air{120, 80, kCounting}, false, 30000, 0, &w) == Act::None);
    assert(t.Step(0x1000, Air{120, 80, 0}, false, 30000, 0, &w) == Act::None);
    assert(t.Step(0x1000, Air{120, 80, kRefilling}, true, 30000, 0, &w) == Act::None);
    assert(t.Step(0x1000, Air{120, 120, 0}, true, kStartMs - 1, 0, &w) == Act::None);
    assert(t.Step(0, Air{120, 120, 0}, true, 30000, 0, &w) == Act::None);
    assert(t.Step(0x1000, Air{0, 0, 0}, true, 30000, 0, &w) == Act::None);
    assert(!w.clearBreathing && !w.setBreathing && !w.writeLeft);
    std::printf("leaves the game alone ok\n");
}

static void NoAnswer() {
    // the game ignores the bit: put back within kAnswerMs, not again during that buff
    Timer t;
    Game g;
    g.answers = false;
    Write w;
    assert(t.Step(0x1000, g.air, g.breathing, 30000, 0, &w) == Act::Take);
    g.Apply(w);
    Act a = Act::None;
    uint32_t clock = 0;
    for (; clock <= kAnswerMs + 200 && a != Act::Yield; clock += 100) {
        g.Frame(0.1f);
        a = t.Step(0x1000, g.air, g.breathing, 30000 - clock, clock, &w);
        g.Apply(w);
    }
    assert(a == Act::Yield && g.breathing && clock <= kAnswerMs + 100);
    assert(t.Step(0x1000, g.air, g.breathing, 20000, clock + 100, &w) == Act::None);
    assert(t.Step(0x1000, g.air, g.breathing, 0, clock + 200, &w) == Act::None);
    assert(t.Step(0x1000, g.air, g.breathing, 30000, clock + 300, &w) == Act::Take);
    std::printf("no answer ok\n");
}

static void TheGameActs() {
    for (int kind = 0; kind < 3; ++kind) {
        Timer t;
        Game g;
        Write w;
        assert(t.Step(0x1000, g.air, g.breathing, 25000, 0, &w) == Act::Take);
        g.Apply(w);
        g.Frame(0.1f);
        assert(t.Step(0x1000, g.air, g.breathing, 24900, 100, &w) == Act::Hold);
        g.Apply(w);
        if (kind == 0) g.breathing = true;                 // the game put the air back itself
        if (kind == 1) g.air.left += 30.0f;                // a canister
        if (kind == 2) g.air.flags = kRefilling;           // a refill station
        const Act a = t.Step(0x1000, g.air, g.breathing, 24800, 200, &w);
        g.Apply(w);
        assert(a == Act::Yield && !t.Holding() && g.breathing);
        // the bit is only set when it was still ours to set
        assert(w.setBreathing == (kind != 0) && !w.clearBreathing);
        assert(t.Step(0x1000, Air{120, 120, 0}, true, 20000, 300, &w) == Act::None);   // not again in this buff
    }
    std::printf("the game acts ok\n");
}

static void NewIsaac() {
    Timer t;
    Write w;
    assert(t.Step(0x1000, Air{120, 120, 0}, true, 25000, 0, &w) == Act::Take);
    // died, a new level: that PlayerAir is gone; nothing written to the new one in that step
    assert(t.Step(0x2000, Air{120, 120, 0}, true, 24000, 100, &w) == Act::None);
    assert(!t.Holding() && !w.clearBreathing && !w.setBreathing && !w.writeLeft);
    assert(t.Step(0x2000, Air{120, 120, 0}, true, 23000, 200, &w) == Act::Take);
    std::printf("a new Isaac ok\n");
}

static void Limits() {
    Timer t;
    Write w;
    // the seconds shown never exceed the air's maximum
    assert(t.Step(0x1000, Air{60, 60, 0}, true, 200000, 0, &w) == Act::Take && w.left == 60.0f);
    // the buff ends early (a level change of the buff, a clear): the air goes back at once
    t.Reset();
    assert(t.Step(0x1000, Air{120, 120, 0}, true, 30000, 0, &w) == Act::Take);
    assert(t.Step(0x1000, Air{120, 30, kCounting}, false, 0, 100, &w) == Act::Release && w.setBreathing && w.left == 120.0f);
    std::printf("limits ok\n");
}

int main() {
    ShowsAndGivesBack();
    LeavesTheGameAlone();
    NoAnswer();
    TheGameActs();
    NewIsaac();
    Limits();
    std::printf("buff air tests passed\n");
    return 0;
}
