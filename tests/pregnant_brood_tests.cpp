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

static void MixedBroods() {
    Rng rng;
    rng.Seed(12345);
    assert(MakePlan(Make(0, 40, 2, 4), rng).count == 0);
    unsigned sizes[kMaxChildren + 1]{}, totals[5]{}, replacements = 0;
    const Settings settings = Make(100, 40, 2, 4, 30, 3);
    for (unsigned run = 0; run < 1000; ++run) {
        const Plan plan = MakePlan(settings, rng);
        assert(plan.count >= kMinChildren && plan.count <= kMaxChildren);
        assert(plan.children[0] != plan.children[1]);
        ++sizes[plan.count];
        unsigned local[5]{};
        for (unsigned i = 0; i < plan.count; ++i) {
            const auto index = static_cast<unsigned>(plan.children[i]);
            assert(index >= 1 && index <= 4);
            ++local[index];
            ++totals[index];
        }
        assert(local[static_cast<unsigned>(Kind::Lurker)] <= settings.lurkers);
        assert(local[static_cast<unsigned>(Kind::Pack)] <= settings.pack);
        assert(local[static_cast<unsigned>(Kind::Crawler)] <= settings.crawlers);
        replacements += MakePlan(Make(25, 40, 2, 4), rng).count != 0;
    }
    for (unsigned i = kMinChildren; i <= kMaxChildren; ++i) assert(sizes[i]);
    for (unsigned i = 1; i <= 4; ++i) assert(totals[i]);
    assert(replacements > 180 && replacements < 320);
    const Plan lurkers = MakePlan(Make(100, 100, 1, 1), rng);
    assert(lurkers.children[0] != lurkers.children[1]);
    for (unsigned i = 0; i < lurkers.count; ++i)
        assert(lurkers.children[i] == Kind::Lurker || lurkers.children[i] == Kind::Swarm);
    assert(std::string(DonorKind(Kind::Swarm, 0)) == "swarm" && std::string(DonorKind(Kind::Swarm, 1)) == "SwarmEnemy");
    assert(std::string(DonorKind(Kind::Crawler, 0)) == "crawler" && std::string(DonorKind(Kind::Crawler, 1)) == "TubeBeetle" && !DonorKind(Kind::Crawler, 2));
    std::printf("mixed broods ok\n");
}

static void Emergence() {
    const float joint[3] = {3, 1, -2};
    const float feet[3] = {3, 0, -2};
    const float forward[3] = {0, 0, 1};
    const float clear[3] = {3, 1.8f, -0.9f};
    float exit[3]{}, third[3]{}, start[3]{}, out[3]{};
    ExitPoint(joint, feet, forward, clear, true, 0, exit);
    ExitPoint(joint, feet, forward, clear, true, 2, third);
    assert(exit[1] == feet[1] && third[1] == feet[1]);
    assert(Dist2(exit, third) > 0.05f);
    for (Kind kind : {Kind::Pack, Kind::Lurker, Kind::Crawler, Kind::Swarm}) {
        StartPoint(kind, joint, exit, start);
        const float rise = kind == Kind::Pack || kind == Kind::Lurker ? 0.1f : 0.38f;
        assert(start[1] >= exit[1] && start[1] <= exit[1] + rise);
        EmergePoint(kind, start, exit, 0, out);
        assert(Dist2(out, start) == 0.0f);
        EmergePoint(kind, start, exit, EmergeMs(kind) / 2, out);
        assert(out[2] > start[2] && out[2] < exit[2] && out[1] <= start[1]);
        EmergePoint(kind, start, exit, kBetweenChildrenMs, out);
        assert(Dist2(out, exit) < 0.00001f);
        assert(EmergeMs(kind) < kBetweenChildrenMs);
    }
    std::printf("grounded emergence ok\n");
}

int main() {
    Settings_();
    MixedBroods();
    Emergence();
    std::printf("pregnant brood tests passed\n");
    return 0;
}
