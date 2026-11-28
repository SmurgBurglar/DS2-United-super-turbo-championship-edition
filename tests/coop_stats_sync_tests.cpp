// Dead Space 2 United by Richard Hafer.
// Player Stats in co-op (src/coop_stats_sync.h): the wire, its checks, the join line, and the
// stat tracker's undo that a switch of settings (a join, a leave) depends on (src/stats.h).
#include "../src/coop_stats_sync.h"

#include <cassert>
#include <cstdio>
#include <string>

using namespace coop_stats_sync;

static void Wire_() {
    ds2::StatSettings s;
    s.enabled = true;
    s.allGuns[ds2::StatDamage] = 200;
    s.suitHealth = 300;
    s.perGun[ds2::StatClip][3] = 150;
    s.perGun[ds2::StatFire][10] = 0;   // the INI allows 0 (statFactor treats it as 100)
    const Wire w = Pack(s);
    ds2::StatSettings back;
    assert(Unpack(w, back) && Same(s, back) && back.enabled && back.allGuns[ds2::StatDamage] == 200 && back.suitHealth == 300 &&
           back.perGun[ds2::StatClip][3] == 150 && back.perGun[ds2::StatClip][4] == -1);
    Wire bad = w;
    bad.version = 2;
    assert(!Unpack(bad, back));
    bad = w;
    bad.enabled = 7;
    assert(!Unpack(bad, back));
    bad = w;
    bad.allGuns[0] = 5;
    assert(!Unpack(bad, back));
    bad = w;
    bad.suit[2] = 1001;
    assert(!Unpack(bad, back));
    bad = w;
    bad.perGun[1][1] = -2;
    assert(!Unpack(bad, back));
    // a refused copy leaves the target as it was
    ds2::StatSettings untouched;
    assert(!Unpack(bad, untouched) && !untouched.enabled && untouched.allGuns[0] == 100);
    std::printf("wire ok (%zu bytes)\n", sizeof(Wire));
}

static void Summaries() {
    ds2::StatSettings s;
    assert(Summary(s).empty());                       // off
    s.enabled = true;
    assert(Summary(s).empty());                       // on, everything at 100
    s.allGuns[ds2::StatDamage] = 200;
    s.allGuns[ds2::StatClip] = 150;
    s.suitHealth = 300;
    assert(Summary(s) == "damage 200%, magazine 150%, health 300%");
    s.perGun[ds2::StatReload][2] = 400;
    assert(Summary(s) == "damage 200%, magazine 150%, health 300%, per-gun changes");
    ds2::StatSettings only;
    only.enabled = true;
    only.perGun[ds2::StatDamage][0] = 500;
    assert(Summary(only) == "per-gun changes");
    only.perGun[ds2::StatDamage][0] = 100;            // a gun set to what all guns have: no change
    assert(Summary(only).empty());
    ds2::StatSettings off = s;
    off.enabled = false;
    assert(Summary(off).empty() && !Same(off, s));
    std::printf("summaries ok\n");
}

// The host's 200% damage, then the partner leaves the game (back to "nothing"): the game's own
// value comes back once, and nothing is written after that.
static void Undo() {
    ds2::StatTrack t;
    float out = 0.0f;
    float field = 1.0f;                               // the gun's damage multiplier as the game has it
    assert(ds2::statStep(t, field, 2.0f, 0.01f, 1000.0f, out) && out == 2.0f);
    field = out;
    assert(!ds2::statStep(t, field, 2.0f, 0.01f, 1000.0f, out));   // stays
    assert(ds2::statStep(t, field, 1.0f, 0.01f, 1000.0f, out) && out == 1.0f);   // switched to 100: the base back
    field = out;
    assert(!ds2::statStep(t, field, 1.0f, 0.01f, 1000.0f, out));   // and then left alone
    // the game recalculated meanwhile (an upgrade): its new value is the base, never undone to the old one
    ds2::StatTrack u;
    field = 1.0f;
    assert(ds2::statStep(u, field, 2.0f, 0.01f, 1000.0f, out));
    field = 1.3f;                                     // the game wrote 1.3 over our 2.0
    assert(ds2::statStep(u, field, 1.0f, 0.01f, 1000.0f, out) == false);
    // a stat never touched at 100 is never written
    ds2::StatTrack fresh;
    assert(!ds2::statStep(fresh, 0.75f, 1.0f, 0.01f, 1000.0f, out));
    // the magazine: an int, the same rules
    ds2::IntTrack c;
    int clip = 0;
    assert(ds2::statStepInt(c, 12, 1.5f, 1, 9999, clip) && clip == 18);
    assert(ds2::statStepInt(c, 18, 1.0f, 1, 9999, clip) && clip == 12);
    assert(!ds2::statStepInt(c, 12, 1.0f, 1, 9999, clip));
    std::printf("undo ok\n");
}

int main() {
    Wire_();
    Summaries();
    Undo();
    std::printf("stats sync tests passed\n");
    return 0;
}
