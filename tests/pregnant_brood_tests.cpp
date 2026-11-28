// Dead Space 2 United by Richard Hafer.
// A Pregnant's brood ([DS2Randomizer] PregnantBrood*): src/pregnant_brood.h.
#include "../src/pregnant_brood.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>

using namespace ds2_brood;

static void Settings_() {
    Settings s = Make(25, 40, 2, 4, 30, 3);
    assert(s.chance == 25 && s.lurkerShare == 40 && s.crawlerShare == 30 && s.lurkers == 2 && s.crawlers == 3 && s.pack == 4);
    s = Make(-5, 300, 0, 99, 50, 0);
    assert(s.chance == 0 && s.lurkerShare == 100 && s.crawlerShare == 0 && s.lurkers == 1 && s.crawlers == 1 && s.pack == 8);
    s = Make(25, 80, 2, 4, 50, 3);                 // the crawlers get what the Lurkers leave
    assert(s.lurkerShare == 80 && s.crawlerShare == 20);
    const Settings d = Settings{};
    assert(d.lurkerShare == 40 && d.crawlerShare == 30 && d.crawlers == 3);
    std::printf("settings ok\n");
}

static void Decisions() {
    const Settings s = Make(25, 40, 2, 4, 30, 3);
    assert(Decide(s, 0, 0) == Kind::Lurker);
    assert(Decide(s, 24, 39) == Kind::Lurker);
    assert(Decide(s, 24, 40) == Kind::Crawler);
    assert(Decide(s, 24, 69) == Kind::Crawler);
    assert(Decide(s, 24, 70) == Kind::Pack);
    assert(Decide(s, 24, 99) == Kind::Pack);
    assert(Decide(s, 25, 0) == Kind::Swarm);
    assert(Decide(s, 99, 0) == Kind::Swarm);
    assert(Decide(Make(0, 40, 2, 4), 0, 0) == Kind::Swarm);                   // off
    assert(Decide(Make(100, 0, 2, 4, 0, 3), 99, 0) == Kind::Pack);            // always, packs only
    assert(Decide(Make(100, 0, 2, 4, 100, 3), 99, 99) == Kind::Crawler);      // always, crawlers only
    assert(Decide(Make(100, 100, 2, 4, 100, 3), 99, 99) == Kind::Lurker);     // always Lurkers
    assert(CountFor(s, Kind::Lurker) == 2 && CountFor(s, Kind::Crawler) == 3 && CountFor(s, Kind::Pack) == 4 && CountFor(s, Kind::Swarm) == 0);
    assert(Replaces(Kind::Lurker) && Replaces(Kind::Crawler) && Replaces(Kind::Pack) && !Replaces(Kind::Swarm) && !Replaces(Kind::Undecided));
    // the crawler is found by its global package, then by its family
    assert(std::string(DonorKind(Kind::Crawler, 0)) == "crawler" && std::string(DonorKind(Kind::Crawler, 1)) == "TubeBeetle" && !DonorKind(Kind::Crawler, 2));
    assert(std::string(DonorKind(Kind::Lurker, 0)) == "Lurker" && !DonorKind(Kind::Lurker, 1));
    // the generator's shares come out near the setting over many Pregnants
    Rng rng;
    rng.Seed(12345);
    unsigned replaced = 0, lurkers = 0, crawlers = 0;
    for (int i = 0; i < 20000; ++i) {
        const Kind k = Decide(s, rng.Percent(), rng.Percent());
        if (k != Kind::Swarm) ++replaced;
        if (k == Kind::Lurker) ++lurkers;
        if (k == Kind::Crawler) ++crawlers;
    }
    assert(replaced > 4500 && replaced < 5500);
    assert(lurkers > replaced * 35 / 100 && lurkers < replaced * 45 / 100);
    assert(crawlers > replaced * 25 / 100 && crawlers < replaced * 35 / 100);
    std::printf("decisions ok (%u of 20000 replaced: %u Lurker, %u crawler, %u pack broods)\n", replaced, lurkers, crawlers, replaced - lurkers - crawlers);
}

static void Mothers() {
    Mother m[3];
    m[0].entity = 0x100; m[0].havePos = true; m[0].pos[0] = 0; m[0].pos[1] = 0; m[0].pos[2] = 0;
    m[1].entity = 0x200; m[1].havePos = true; m[1].pos[0] = 10; m[1].pos[1] = 0; m[1].pos[2] = 0;
    const float near0[3] = {1, 0.5f, 1}, near1[3] = {11, 0, 0}, between[3] = {5, 0, 0}, far[3] = {50, 0, 0};
    assert(MotherOf(m, 3, near0, 4.0f, 1000, 8000) == 0);
    assert(MotherOf(m, 3, near1, 4.0f, 1000, 8000) == 1);
    assert(MotherOf(m, 3, between, 4.0f, 1000, 8000) == -1);   // a vent swarm in the middle of the room
    assert(MotherOf(m, 3, far, 4.0f, 1000, 8000) == -1);
    // the burst with the death: still hers for the grace, not after
    m[0].goneAt = 1000;
    assert(MotherOf(m, 3, near0, 4.0f, 1000 + kMotherGraceMs, 8000) == 0);
    assert(MotherOf(m, 3, near0, 4.0f, 1001 + kMotherGraceMs, 8000) == -1);
    // past her window: no more brood
    m[1].firstAt = 2000;
    assert(MotherOf(m, 3, near1, 4.0f, 2000 + 8000, 8000) == 1);
    assert(MotherOf(m, 3, near1, 4.0f, 2001 + 8000, 8000) == -1);
    // forgetting
    assert(Expired(m[2], 0, 8000));                                   // unused
    assert(!Expired(m[1], 5000, 8000));                               // alive, in her window
    assert(Expired(m[0], 1001 + kMotherGraceMs, 8000));               // gone, never burst
    Mother burst = m[1];
    burst.goneAt = 3000;
    assert(!Expired(burst, 4000, 8000));
    assert(Expired(burst, 2001 + 8000 + kMotherGraceMs, 8000));
    std::printf("mothers ok\n");
}

static void Spots() {
    const float at[3] = {3, 1, -2};
    float out[3];
    Spot(at, 0, 4, out);
    assert(out[0] == 3 && out[1] == 1 && out[2] == -2);
    for (unsigned n = 1; n < 8; ++n) {
        Spot(at, n, 8, out);
        const float d = std::sqrt(Dist2(out, at));
        assert(out[1] == 1 && d > 1.1f && d < 1.3f);
        for (unsigned k = 1; k < n; ++k) {
            float other[3];
            Spot(at, k, 8, other);
            assert(Dist2(out, other) > 0.5f);   // no two on one spot
        }
    }
    std::printf("spots ok\n");
}

int main() {
    Settings_();
    Decisions();
    Mothers();
    Spots();
    std::printf("pregnant brood tests passed\n");
    return 0;
}
