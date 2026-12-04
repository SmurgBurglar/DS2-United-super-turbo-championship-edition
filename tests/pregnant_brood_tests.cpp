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

static void Emergence() {
    const float joint[3] = {3, 1, -2};
    const float feet[3] = {3, 0, -2};
    const float forward[3] = {0, 0, 1};
    const float clear[3] = {3, 0.1f, -0.9f};
    float exit[3]{}, out[3]{};
    ExitPoint(joint, feet, forward, clear, true, exit);
    assert(Dist2(exit, clear) == 0.0f);
    EmergePoint(joint, exit, 0, out);
    assert(Dist2(out, joint) == 0.0f);
    EmergePoint(joint, exit, kEmergeMs / 2, out);
    assert(out[2] > joint[2] && out[2] < exit[2] && out[1] > 0.55f);
    EmergePoint(joint, exit, kEmergeMs, out);
    assert(Dist2(out, exit) < 0.00001f);
    EmergePoint(joint, exit, kBetweenChildrenMs, out);
    assert(Dist2(out, exit) < 0.00001f);
    const float far[3] = {3, 0, 20};
    ExitPoint(joint, feet, forward, far, true, exit);
    assert(exit[0] == joint[0] && exit[1] == feet[1] && std::abs(exit[2] - (joint[2] + 0.85f)) < 0.00001f);
    assert(kBetweenChildrenMs > kEmergeMs);
    std::printf("emergence ok\n");
}
int main() {
    Settings_();
    Decisions();
    Emergence();
    std::printf("pregnant brood tests passed\n");
    return 0;
}
