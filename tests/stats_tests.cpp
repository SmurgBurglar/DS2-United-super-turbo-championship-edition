// Dead Space 2 United by Richard Hafer.
#include "../src/stats.h"
#include <cassert>
#include <cstdio>
#include <string>

int main() {
    using namespace ds2;
    // a factor is applied once, however often the stat is looked at
    StatTrack t;
    float out = 0;
    assert(statStep(t, 10.0f, 3.0f, 0.0f, 1000.0f, out) && out == 30.0f);
    assert(!statStep(t, 30.0f, 3.0f, 0.0f, 1000.0f, out));   // it holds what was written
    assert(!statStep(t, 30.0f, 3.0f, 0.0f, 1000.0f, out));
    // the game writes it again (a new suit): its value is the new base
    assert(statStep(t, 20.0f, 3.0f, 0.0f, 1000.0f, out) && out == 60.0f);
    // the game writes the base back, as a recalculation does: multiplied again, not compounded
    assert(statStep(t, 20.0f, 3.0f, 0.0f, 1000.0f, out) && out == 60.0f);
    // a factor of 1 never writes and never clamps
    StatTrack one;
    assert(!statStep(one, 5000.0f, 1.0f, 0.0f, 100.0f, out));
    // clamped to its range
    StatTrack c;
    assert(statStep(c, 100.0f, 50.0f, 1.0f, 999.0f, out) && out == 999.0f);
    StatTrack lowT;
    assert(statStep(lowT, 100.0f, 0.001f, 1.0f, 999.0f, out) && out == 1.0f);
    // not finite values are left alone
    StatTrack n;
    assert(!statStep(n, NAN, 2.0f, 0, 10, out) && !statStep(n, 1.0f, INFINITY, 0, 10, out));

    // whole numbers round to nearest and keep to their range
    IntTrack i;
    int io = 0;
    assert(statStepInt(i, 8, 1.5f, 1, 9999, io) && io == 12);
    assert(!statStepInt(i, 12, 1.5f, 1, 9999, io));
    assert(statStepInt(i, 7, 1.5f, 1, 9999, io) && io == 11);    // 10.5 rounds up
    IntTrack j;
    assert(statStepInt(j, 3, 0.1f, 1, 9999, io) && io == 1);     // never below its minimum
    IntTrack k;
    assert(!statStepInt(k, 6, 1.0f, 1, 9999, io));

    // settings: a gun's own percent beats the one for all guns, -1 falls back
    StatSettings s;
    assert(!statsActive(s));
    s.enabled = true;
    assert(!statsActive(s));
    s.allGuns[StatDamage] = 150;
    assert(statsActive(s) && gunPercent(s, StatDamage, 1) == 150);
    s.perGun[StatDamage][1] = 200;
    assert(gunPercent(s, StatDamage, 1) == 200 && gunPercent(s, StatDamage, 0) == 150 && gunPercent(s, StatClip, 1) == 100);
    s.perGun[StatDamage][1] = 100;   // an explicit 100 means "unchanged for this gun"
    assert(gunPercent(s, StatDamage, 1) == 100);
    assert(gunPercent(s, StatDamage, -1) == 150 && gunPercent(s, 9, 0) == 100);
    StatSettings only;
    only.enabled = true;
    only.suitAir = 200;
    assert(statsActive(only));
    StatSettings off = only;
    off.enabled = false;
    assert(!statsActive(off));

    // fire rate is a speed, the stored value a time: twice as fast halves it
    assert(statFactor(StatFire, 200) == 0.5f && statFactor(StatDamage, 200) == 2.0f && statFactor(StatClip, 50) == 0.5f);
    assert(statFactor(StatClip, 0) == 1.0f);   // nonsense reads as unchanged
    assert(kStatGuns == 11 && std::string(kStatGunKeys[1]) == "PulseRifle");

    std::puts("Stats tests passed.");
    return 0;
}
