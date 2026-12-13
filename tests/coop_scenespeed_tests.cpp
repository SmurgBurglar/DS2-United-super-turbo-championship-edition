// Dead Space 2 United by Richard Hafer.
// Cutscene fast-forward: who decides the speed of a scene, and the wire packet.
#include <cassert>
#include <cstdio>
#include <limits>
#include "../src/coop_scenespeed.h"

using namespace coop_scenespeed;

namespace {
void Clamp() {
    assert(ClampFast(3.0f) == 3.0f);
    assert(ClampFast(1.0f) == kMinFast && ClampFast(0.0f) == kMinFast && ClampFast(-2.0f) == kMinFast);
    assert(ClampFast(20.0f) == kMaxFast);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    assert(ClampFast(nan) == kDefaultFast);
}

void Alone() {
    // no partners: the local wish in a cinematic is all it takes
    Decision d = Lead(kHold, true, true, true, nullptr, 0, 3.0f, true);
    assert(d.speed == 3.0f && d.why == Why::Fast);
    d = Lead(kHold, true, true, false, nullptr, 0, 3.0f, true);
    assert(d.speed == 1.0f && d.why == Why::NotWanted);
    // a prompt, a QTE or an aiming part: normal speed, held or not
    d = Lead(kHold, true, false, true, nullptr, 0, 3.0f, true);
    assert(d.speed == 1.0f && d.why == Why::NotCinematic);
    d = Lead(kHold, false, true, true, nullptr, 0, 3.0f, true);
    assert(d.speed == 1.0f && d.why == Why::NoScene);
    d = Lead(kOff, true, true, true, nullptr, 0, 3.0f, true);
    assert(d.speed == 1.0f && d.why == Why::Off);
    // the speed is clamped
    d = Lead(kAlways, true, true, true, nullptr, 0, 50.0f, true);
    assert(d.speed == kMaxFast);
}

void Coop() {
    Partner p[3];
    p[0].counted = true; p[0].fresh = true; p[0].inScene = true; p[0].followsMe = true;
    // a follower's wish speeds up the leader's scene
    p[0].wants = true;
    Decision d = Lead(kHold, true, true, false, p, 3, 2.5f, true);
    assert(d.speed == 2.5f && d.why == Why::Fast);
    // a follower who follows somebody else does not count as a wish, and blocks with AllInScene
    p[0].followsMe = false;
    d = Lead(kHold, true, true, true, p, 3, 2.5f, true);
    assert(d.speed == 1.0f && d.why == Why::PartnerOutside && d.partner == 0);
    d = Lead(kHold, true, true, true, p, 3, 2.5f, false);
    assert(d.speed == 2.5f);
    p[0].followsMe = true;
    // a partner who sends nothing (an older build) holds it back with AllInScene
    p[2].counted = true;
    d = Lead(kHold, true, true, true, p, 3, 2.5f, true);
    assert(d.speed == 1.0f && d.why == Why::PartnerSilent && d.partner == 2);
    p[2].fresh = true; p[2].inScene = false;
    d = Lead(kHold, true, true, true, p, 3, 2.5f, true);
    assert(d.why == Why::PartnerOutside && d.partner == 2);
    p[2].inScene = true; p[2].followsMe = true;
    d = Lead(kHold, true, true, true, p, 3, 2.5f, true);
    assert(d.speed == 2.5f);
    // a stale wish is no wish
    p[0].fresh = false; p[0].wants = true;
    d = Lead(kHold, true, true, false, p, 3, 2.5f, false);
    assert(d.speed == 1.0f && d.why == Why::NotWanted);
}

void Follower() {
    Decision d = Follow(kHold, true, true, 3.0f);
    assert(d.speed == 3.0f && d.why == Why::Fast);
    d = Follow(kHold, true, true, 1.0f);
    assert(d.speed == 1.0f && d.why == Why::Leader);
    d = Follow(kHold, true, false, 3.0f);
    assert(d.speed == 1.0f && d.why == Why::LeaderSilent);
    d = Follow(kHold, false, true, 3.0f);
    assert(d.speed == 1.0f && d.why == Why::NotCinematic);
    d = Follow(kOff, true, true, 3.0f);
    assert(d.speed == 1.0f);
    d = Follow(kHold, true, true, 40.0f);
    assert(d.speed == kMaxFast);
    // the follower's own mode does not decide the speed, only whether it takes part
    d = Follow(kAlways, true, true, 1.0f);
    assert(d.speed == 1.0f);
}

void Wire() {
    Packet p{kMagic, kVersion, 7, 1, 0, 3.0f, 1, 1, 1, 0};
    assert(Valid(p));
    p.token = 0; assert(!Valid(p)); p.token = 7;
    p.version = 2; assert(!Valid(p)); p.version = kVersion;
    p.applied = std::numeric_limits<float>::quiet_NaN(); assert(!Valid(p)); p.applied = 100.0f; assert(!Valid(p)); p.applied = 3.0f;
    p.magic = 0; assert(!Valid(p));
}
}  // namespace

int main() {
    Clamp();
    Alone();
    Coop();
    Follower();
    Wire();
    std::printf("coop_scenespeed_tests: all passed\n");
    return 0;
}
