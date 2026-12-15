// Dead Space 2 United by Richard Hafer.
// Super Stasis's arithmetic without a game: settings, freeze length, reach, the held list and
// the co-op packet.
#include <cassert>
#include <cmath>
#include <cstdio>
#include "../src/coop_superstasis.h"

namespace {
using namespace coop_superstasis;

bool Near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

void Settings() {
    const Config d = Sanitized(Config{});
    assert(d.lengthPercent == 300 && Near(d.radiusMeters, 6.0f));   // 3x longer, 3x the reach
    Config c;
    c.lengthPercent = 20; c.radiusMeters = 99.0f;
    c = Sanitized(c);
    assert(c.lengthPercent == 100 && Near(c.radiusMeters, 15.0f));
    c.lengthPercent = 5000; c.radiusMeters = std::nanf("");
    c = Sanitized(c);
    assert(c.lengthPercent == 1000 && Near(c.radiusMeters, 6.0f));
    c.radiusMeters = -1.0f;
    assert(Near(Sanitized(c).radiusMeters, 0.0f));
    std::printf("settings ok\n");
}

void Length() {
    assert(Near(SuperSeconds(8.0f, 300), 24.0f));
    assert(Near(SuperSeconds(5.5f, 100), 5.5f));
    assert(Near(SuperSeconds(std::nanf(""), 300), 24.0f));   // unreadable: 8 s fallback
    assert(Near(SuperSeconds(-2.0f, 200), 16.0f));
    assert(Near(SuperSeconds(60.0f, 1000), kMaxSeconds));    // capped
    assert(Ms(24.0f) == 24000 && Ms(0.0f) == 0 && Ms(std::nanf("")) == 0);
    std::printf("length ok\n");
}

void Reach() {
    const V3 c{1, 0, 1};
    assert(InReach(c, {7, 0, 1}, 6.0f));          // the edge is in
    assert(!InReach(c, {7.1f, 0, 1}, 6.0f));
    assert(InReach(c, {1, 5.9f, 1}, 6.0f));       // a sphere: above counts too
    assert(!InReach(c, {1, 0, 1}, -1.0f));
    assert(!InReach({std::nanf(""), 0, 0}, {0, 0, 0}, 6.0f));
    std::printf("reach ok\n");
}

void Holding() {
    HeldList h;
    assert(h.Add(10, 5000) && h.count == 1 && h.Has(10));
    assert(!h.Add(10, 4000) && h.items[0].until == 5000);   // a shorter one keeps the later end
    assert(h.Add(10, 9000) && h.items[0].until == 9000 && h.count == 1);
    assert(!h.Add(0, 9000));
    assert(h.Add(11, 2000) && h.count == 2);
    assert(h.LeftMs(10, 1000) == 8000 && h.LeftMs(11, 3000) == 0 && h.LeftMs(99, 0) == 0);
    assert(!h.Expired(0, 8999) && h.Expired(0, 9000) && h.Expired(1, 2500));
    assert(h.Add(12, 0xFFFFF000u) && !h.Expired(2, 0xFFFFE000u) && h.Expired(2, 0x10u));   // across the wrap
    h.RemoveAt(1);
    assert(h.count == 2 && h.Has(10) && h.Has(12) && !h.Has(11));
    for (uint32_t e = 100; e < 100 + kMaxHeld; ++e) h.Add(e, 1);
    assert(h.count == kMaxHeld && !h.Add(9999, 1));
    h.Clear();
    assert(h.count == 0 && !h.Has(10));
    std::printf("holding ok\n");
}

void Wire() {
    Packet p{};
    p.magic = kMagic; p.token = 7; p.sequence = 1; p.map = 0xABCD; p.generation = 3; p.durationMs = 24000; p.count = 2;
    p.guid[0][0] = 1; p.guid[1][3] = 2;
    assert(Valid(p));
    Packet q = p; q.magic = 0; assert(!Valid(q));
    q = p; q.count = 0; assert(!Valid(q));
    q = p; q.count = kMaxGuids + 1; assert(!Valid(q));
    q = p; q.count = 3; assert(!Valid(q));                    // an empty GUID
    q = p; q.durationMs = 50; assert(!Valid(q));
    q = p; q.durationMs = 121000; assert(!Valid(q));
    q = p; q.map = 0; assert(!Valid(q));
    assert(Newer(2, 1) && !Newer(1, 1) && !Newer(1, 2) && Newer(1, 0xFFFFFFFFu));
    std::printf("wire ok\n");
}

}  // namespace

int main() {
    Settings();
    Length();
    Reach();
    Holding();
    Wire();
    std::printf("coop_superstasis_tests: all ok\n");
    return 0;
}
