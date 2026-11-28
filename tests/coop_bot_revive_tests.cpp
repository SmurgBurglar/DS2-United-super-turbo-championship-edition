// Dead Space 2 United by Richard Hafer.
// When a dead bot comes back ([Bot] Mortal=1): src/coop_bot_revive.h.
#include "../src/coop_bot_revive.h"

#include <cassert>
#include <cstdio>

using namespace coop_bot_revive;

static const uint8_t kA[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
static const uint8_t kB[16] = {16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1};
static const uint8_t kZero[16] = {};

static void Decisions() {
    assert(Decide(false, 0) == Rule::Checkpoint);
    assert(Decide(false, kStateWave) == Rule::Checkpoint);   // the story never has waves
    assert(Decide(true, kStateWave) == Rule::Wave);
    assert(Decide(true, 3) == Rule::Timer);    // the break
    assert(Decide(true, 5) == Rule::Timer);    // Mercenaries
    assert(Decide(true, 0) == Rule::Timer);    // Objective, Zone, no director
    std::printf("decisions ok\n");
}

static void Waves() {
    const Down d = Start(true, kStateWave, 7, kA, 1000);
    assert(d.rule == Rule::Wave);
    assert(!Ready(d, true, kStateWave, 7, kA, 500000, 30000));   // the wave runs on: no timer
    assert(Ready(d, true, kStateWave, 8, kA, 2000, 30000));      // a reward event: the wave was cleared
    assert(Ready(d, true, 3, 7, kA, 2000, 30000));               // the break
    assert(Ready(d, true, 4, 7, kA, 2000, 30000));               // game over (the run starts again)
    assert(Ready(d, false, kStateWave, 7, kA, 2000, 30000));     // left the map
    std::printf("waves ok\n");
}

static void Checkpoints() {
    const Down d = Start(false, 0, 0, kA, 1000);
    assert(d.rule == Rule::Checkpoint);
    assert(!Ready(d, false, 0, 0, kA, 9999999, 30000));    // the same restart point: still down
    assert(!Ready(d, false, 0, 5, kA, 9999999, 30000));    // reward events mean nothing in the story
    assert(!Ready(d, false, 0, 0, nullptr, 5000, 30000));  // unreadable: wait
    assert(!Ready(d, false, 0, 0, kZero, 5000, 30000));    // cleared for a load: wait
    assert(Ready(d, false, 0, 0, kB, 5000, 30000));        // a new checkpoint
    assert(Ready(d, true, 0, 0, kA, 5000, 30000));         // into a survival map
    const Down unknown = Start(false, 0, 0, nullptr, 1000);
    assert(!Ready(unknown, false, 0, 0, kZero, 5000, 30000));
    assert(Ready(unknown, false, 0, 0, kA, 5000, 30000));
    std::printf("checkpoints ok\n");
}

static void Timers() {
    const Down d = Start(true, 5, 0, kA, 0xFFFFF000u);   // across the GetTickCount wrap
    assert(d.rule == Rule::Timer);
    assert(!Ready(d, true, 5, 0, kA, 0xFFFFF000u + 29999u, 30000));
    assert(Ready(d, true, 5, 0, kA, 0xFFFFF000u + 30000u, 30000));
    Down none;
    assert(!none.Active() && Ready(none, true, kStateWave, 0, kA, 0, 30000));
    Down cleared = d;
    cleared.Clear();
    assert(!cleared.Active());
    std::printf("timers ok\n");
}

int main() {
    Decisions();
    Waves();
    Checkpoints();
    Timers();
    std::printf("bot revive tests passed\n");
    return 0;
}
