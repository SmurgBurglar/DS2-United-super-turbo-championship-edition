// Dead Space 2 United by Richard Hafer.
#include "../src/reenable.h"
#include <cassert>
#include <cstdio>

int main() {
    using namespace ds2;
    ReenableSettings cfg;
    cfg.enabled = true; cfg.chance = 100; cfg.minDistance = 10; cfg.radius = 25; cfg.cooldownMs = 1000; cfg.gapMs = 500; cfg.maxPerSpot = 2;
    ReenableSpot spot;
    spot.source = {1, 2, 3, 4};
    spot.firedAt = 0;
    const float near_[3]{5, 0, 0}, ring[3]{15, 0, 0}, far_[3]{40, 0, 0};

    // standing where it arrived does nothing, and neither does coming back before the player ever left
    assert(reenableStep(cfg, spot, near_, 5000, 0) == ReenableVerdict::Wait);
    assert(reenableStep(cfg, spot, ring, 5000, 0) == ReenableVerdict::Wait);
    // too soon after the arrival: leaving does not arm it yet
    assert(reenableStep(cfg, spot, far_, 500, 0) == ReenableVerdict::Wait && !spot.armed);
    // leaving arms it, a return into the ring fires it
    assert(reenableStep(cfg, spot, far_, 5000, 0) == ReenableVerdict::Armed && spot.armed);
    assert(reenableStep(cfg, spot, far_, 5100, 0) == ReenableVerdict::Wait);
    assert(reenableStep(cfg, spot, near_, 5200, 0) == ReenableVerdict::Wait && spot.armed);   // inside the minimum: waits armed
    assert(reenableStep(cfg, spot, ring, 5300, 0) == ReenableVerdict::Fire && !spot.armed);
    spot.rounds = 1; spot.firedAt = 5300;
    // after a roll the spot needs another trip out
    assert(reenableStep(cfg, spot, ring, 9000, 5300) == ReenableVerdict::Wait);
    assert(reenableStep(cfg, spot, far_, 9100, 5300) == ReenableVerdict::Armed);
    // the global gap holds a ready spot back
    assert(reenableStep(cfg, spot, ring, 9200, 9000) == ReenableVerdict::Wait && spot.armed);
    assert(reenableStep(cfg, spot, ring, 9600, 9000) == ReenableVerdict::Fire);
    spot.rounds = 2;
    // the per-spot limit
    assert(reenableStep(cfg, spot, far_, 99999, 0) == ReenableVerdict::Wait);
    assert(reenableStep(cfg, spot, ring, 99999, 0) == ReenableVerdict::Wait);

    // chance 0 never fires, off never fires
    ReenableSpot s2 = spot; s2.rounds = 0; s2.armed = true;
    ReenableSettings zero = cfg; zero.chance = 0;
    assert(reenableStep(zero, s2, ring, 99999, 0) == ReenableVerdict::Wait);
    ReenableSettings off = cfg; off.enabled = false;
    assert(reenableStep(off, s2, ring, 99999, 0) == ReenableVerdict::Wait);

    // a middle chance lands near its share over many spots, and is repeatable
    cfg.chance = 30; cfg.maxPerSpot = 99;
    unsigned hits = 0;
    for (unsigned i = 0; i < 2000; ++i) {
        ReenableSpot s; s.source = {i, 9, 8, 7}; s.armed = true;
        const auto a = reenableStep(cfg, s, ring, 99999, 0);
        ReenableSpot t; t.source = {i, 9, 8, 7}; t.armed = true;
        assert(reenableStep(cfg, t, ring, 99999, 0) == a);
        hits += a == ReenableVerdict::Fire;
    }
    assert(hits > 500 && hits < 700);
    // a tick counter that wrapped still measures the gap right
    cfg.chance = 100;
    ReenableSpot w; w.source = {5, 5, 5, 5}; w.armed = true;
    assert(reenableStep(cfg, w, ring, 100, 0xFFFFFC00u) == ReenableVerdict::Fire);

    std::puts("Reenable tests passed.");
    return 0;
}
