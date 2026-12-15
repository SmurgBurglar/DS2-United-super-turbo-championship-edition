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
    assert(ClampFast(20.0f) == 20.0f && ClampFast(30.0f) == 30.0f && ClampFast(50.0f) == 50.0f);
    assert(ClampFast(80.0f) == kMaxFast && kMaxFast >= 30.0f);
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
    d = Lead(kAlways, true, true, true, nullptr, 0, 35.0f, true);
    assert(d.speed == 35.0f);
    d = Lead(kAlways, true, true, true, nullptr, 0, 500.0f, true);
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
    assert(d.speed == 40.0f);
    d = Follow(kHold, true, true, 60.0f);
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
    p.applied = 50.0f; assert(Valid(p)); p.applied = 3.0f;
    p.magic = 0; assert(!Valid(p));
}
void StepGuard() {
    // no guard, or no frame time yet: no limit
    assert(FrameCap(16.7f, 0) == 0.0f && FrameCap(0.0f, 1000) == 0.0f);
    // 60 fps with 1000 ms: about 60x; 30 fps: about 30x; a 500 ms hitch: 2x; a 2 s load: normal speed
    assert(FrameCap(1000.0f / 60.0f, 1000) > 59.0f && FrameCap(1000.0f / 60.0f, 1000) < 61.0f);
    assert(FrameCap(1000.0f / 30.0f, 1000) > 29.0f && FrameCap(1000.0f / 30.0f, 1000) < 31.0f);
    assert(FrameCap(500.0f, 1000) == 2.0f && FrameCap(2000.0f, 1000) == 1.0f);
    assert(UnderCap(30.0f, 0.0f) == 30.0f && UnderCap(30.0f, 60.0f) == 30.0f && UnderCap(30.0f, 12.5f) == 12.5f && UnderCap(30.0f, 0.5f) == 1.0f);
    assert(UnderCap(1.0f, 2.0f) == 1.0f);
    assert(ClampMaxStep(0) == 0 && ClampMaxStep(-5) == 0 && ClampMaxStep(20) == kMinStepMs && ClampMaxStep(99999) == kMaxStepMs && ClampMaxStep(1000) == 1000);
    assert(ClampRamp(-1) == 0 && ClampRamp(300) == 300 && ClampRamp(99999) == kMaxRampMs);
    // the wire: whole speeds, rounded down, 0 = none
    assert(EncodeCap(0.0f) == 0 && EncodeCap(59.9f) == 59 && EncodeCap(0.4f) == 1 && EncodeCap(1000.0f) == 255);
    assert(DecodeCap(EncodeCap(30.0f)) == 30.0f);
    // a follower with slow frames holds the leader's scene to his cap; one in another scene does not
    Partner p[2];
    p[0].counted = true; p[0].fresh = true; p[0].inScene = true; p[0].followsMe = true; p[0].cap = 12.0f;
    Decision d = Lead(kHold, true, true, true, p, 2, 30.0f, true);
    assert(d.speed == 12.0f && d.why == Why::Fast);
    p[0].cap = 0.0f;   // an older build sends 0: no limit
    d = Lead(kHold, true, true, true, p, 2, 30.0f, true);
    assert(d.speed == 30.0f);
    p[0].followsMe = false; p[0].cap = 5.0f;
    d = Lead(kHold, true, true, true, p, 2, 30.0f, false);
    assert(d.speed == 30.0f);
}

void RampUp() {
    // climbs from 1 to 31 over 300 ms: 100 ms of real time adds 10
    assert(Ramp(1.0f, 31.0f, 100.0f, 300) == 11.0f);
    assert(Ramp(11.0f, 31.0f, 100.0f, 300) == 21.0f);
    assert(Ramp(21.0f, 31.0f, 500.0f, 300) == 31.0f);
    // down at once, at once with no ramp, and no step without time
    assert(Ramp(31.0f, 1.0f, 16.0f, 300) == 1.0f && Ramp(31.0f, 12.0f, 16.0f, 300) == 12.0f);
    assert(Ramp(1.0f, 31.0f, 16.0f, 0) == 31.0f);
    assert(Ramp(5.0f, 31.0f, 0.0f, 300) == 5.0f);
    // whole run at 60 fps: 30x is reached in about 300 ms (18 or 19 frames)
    float v = 1.0f; int frames = 0;
    while (v < 30.0f && frames < 100) { v = Ramp(v, 30.0f, 1000.0f / 60.0f, 300); ++frames; }
    assert(v == 30.0f && frames >= 17 && frames <= 19);
}
void Qtes() {
    // a prompt that needs 5 presses gets 6; one that already has enough is left alone
    assert(QtePresses(0.0f, 5.0f) == 6.0f && QtePresses(2.0f, 5.0f) == 6.0f);
    assert(QtePresses(6.0f, 5.0f) < 0.0f && QtePresses(9.0f, 5.0f) < 0.0f);
    // a single press prompt (needs 0 or 1)
    assert(QtePresses(0.0f, 0.0f) == 1.0f && QtePresses(0.0f, 1.0f) == 2.0f);
    // no sane need: nothing written
    const float nan = std::numeric_limits<float>::quiet_NaN();
    assert(QtePresses(0.0f, nan) < 0.0f && QtePresses(0.0f, -1.0f) < 0.0f && QtePresses(0.0f, 1e9f) < 0.0f);
    assert(QtePresses(nan, 3.0f) == 4.0f);
    // the scene keeps its speed through a QTE only with AutoQte and a prompt this machine passes
    assert(FastKind(true, false, false, false));
    assert(FastKind(false, true, true, true));
    assert(!FastKind(false, true, false, true) && !FastKind(false, true, true, false) && !FastKind(false, false, true, true));
    Decision d = Lead(kHold, true, FastKind(false, true, true, true), true, nullptr, 0, 30.0f, true);
    assert(d.speed == 30.0f);
    d = Lead(kHold, true, FastKind(false, true, true, false), true, nullptr, 0, 30.0f, true);
    assert(d.speed == 1.0f && d.why == Why::NotCinematic);
}
}  // namespace

int main() {
    Clamp();
    Alone();
    Coop();
    Follower();
    Wire();
    StepGuard();
    RampUp();
    Qtes();
    std::printf("coop_scenespeed_tests: all passed\n");
    return 0;
}
