// Dead Space 2 United by Richard Hafer.
// Cursed waves ([Curses] in DS2Survival.ini): src/survival_curses.h.
#include "../src/survival_curses.h"

#include <cassert>
#include <cstdio>
#include <string>

using namespace survival_curses;

// 0.191: curse levels: 15, 20, 25, 30 on its own waves; from the 5th time permanent at 5%, +5% each
// time again, at most 50; Hunted one Ubermorph per level
void Levels() {
    Config c;
    for (int curse = kFrail; curse < kCurseEnd; ++curse) {
        if (curse == kMiasma) continue;   // weight 0
        unsigned n = 0, lastPermanent = 0;
        for (unsigned w = 1; w <= 500; ++w) {
            const bool now = HasCurse(w, c, curse);
            if (now) ++n;
            assert(Occurrences(curse, w, c) == n);
            const unsigned p = PercentFor(curse, w, c);
            if (n == 0) assert(p == 0);
            else if (n < 5) assert(p == (now ? 15 + 5 * (n - 1) : 0u));
            else {
                const unsigned want = 5 + 5 * (n - 5) > 50 ? 50 : 5 + 5 * (n - 5);
                assert(p == want && p >= lastPermanent);
                lastPermanent = p;
            }
            if (curse == kHunted) {
                const unsigned h = HuntersFor(w, c);
                if (n == 0) assert(h == 0);
                else if (n < 5) assert(h == (now ? n : 0u));
                else assert(h == (n - 4 > 6 ? 6u : n - 4));
            }
        }
        assert(n >= 5);   // over 500 waves every curse gets permanent
    }
    // levels off: the old whole-wave curse
    Config off;
    off.levels = false;
    off.decades = false;
    for (unsigned w = 5; w < 200; w += 5) {
        const int k = CurseFor(w, off);
        assert(PercentFor(k, w, off) == 100 && PercentFor(k, w + 1, off) == 0);
    }
    // a forced curse counts as one more time on its wave
    assert(PercentFor(kFrail, 1, c, kFrail) == 15);
    // the shares and the pick
    assert(ShareOf(20, 15) == 3 && ShareOf(3, 15) == 1 && ShareOf(10, 0) == 0 && ShareOf(10, 100) == 10);
    unsigned picked = 0;
    for (uint32_t k = 1; k <= 20000; ++k) picked += Picked(k * 2654435761u, kFrail, 7, 25) ? 1u : 0u;
    assert(picked > 4500 && picked < 5500);
    assert(!Picked(123, kFrail, 7, 0) && Picked(123, kFrail, 7, 100));
}

// 0.1.3.388: the campaign curse's draw never gives the curse the last turn drew while another one
// has a weight, also after a turn whose CampaignChance said no (the simulated turn loop below)
void CampaignDraw() {
    unsigned w[kCurseEnd]{};
    assert(DrawAvoiding(w, kNone, 12345) == kNone);
    w[kFrail] = 1;
    for (uint32_t r = 0; r < 50; ++r) assert(DrawAvoiding(w, kFrail, r) == kFrail);   // the only one comes again
    w[kDrought] = 1;
    w[kPoverty] = 3;
    unsigned seen[kCurseEnd]{};
    for (uint32_t r = 0; r < 5000; ++r) {
        const int c = DrawAvoiding(w, kDrought, r * 2654435761u);
        assert(c == kFrail || c == kPoverty);
        ++seen[c];
    }
    assert(seen[kFrail] > 1000 && seen[kFrail] < 1500 && seen[kPoverty] > 3500);   // 1 : 3
    // the turns: draw, then a 50% chance; the next turn avoids the last one drawn either way
    uint32_t rng = 0x1234567u;
    auto next = [&] { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; };
    int last = kNone;
    unsigned misses = 0;
    for (int turn = 0; turn < 10000; ++turn) {
        const int pick = DrawAvoiding(w, last, next());
        assert(Valid(pick) && pick != last);
        last = pick;
        if (next() % 100u >= 50) ++misses;   // said no: nothing comes, the pick still counts as drawn
    }
    assert(misses > 4000 && misses < 6000);
}

int main() {
    Levels();
    CampaignDraw();
    {   // 0.193: the decade schedule: tens digit, one more on 3, 6, 8; all different, the same each time
        Config d;
        const unsigned want[] = {0, 0, 0, 1, 0, 0, 1, 0, 1, 0, 1, 1, 1, 2, 1, 1, 2, 1, 2, 1, 2, 2, 2, 3};
        for (unsigned w = 0; w < sizeof(want) / sizeof(want[0]); ++w) assert(CountFor(w, d) == want[w]);
        for (unsigned w = 1; w < 400; ++w) {
            Curse a[kCurseCount], b[kCurseCount];
            const unsigned n = CursesFor(w, d, a, kCurseCount), m = CursesFor(w, d, b, kCurseCount);
            assert(n == m && n == (CountFor(w, d) < 12 ? CountFor(w, d) : 12u));   // Miasma weight 0: 12 can come
            for (unsigned i = 0; i < n; ++i) {
                assert(a[i] == b[i] && Valid(a[i]) && a[i] != kMiasma && HasCurse(w, d, a[i]));
                for (unsigned j = 0; j < i; ++j) assert(a[i] != a[j]);
            }
            assert((CurseFor(w, d) != kNone) == (n > 0));
        }
    }
    for (int c = kFrail; c < kCurseEnd; ++c) assert(Valid(c) && std::string(Name(c)) != "?" && Line(c)[0]);
    assert(!Valid(kNone) && !Valid(kCurseEnd));
    Config c;
    c.decades = false;   // the old schedule (Schedule=0)
    // waves 5, 10, 15 ... and only those
    for (unsigned w = 0; w < 60; ++w) assert((CurseFor(w, c) != kNone) == (w >= 5 && w % 5 == 0));
    // the same wave, the same curse (every machine agrees); every curse comes over many waves
    unsigned seen[kCurseEnd]{};
    for (unsigned w = 5; w < 5 + 5 * 600; w += 5) {
        assert(CurseFor(w, c) == CurseFor(w, c));
        ++seen[CurseFor(w, c)];
    }
    // about 50 each of 600; Miasma's default weight is 0 (27.11.: off until poison is visible)
    for (int k = kFrail; k < kCurseEnd; ++k) assert(k == kMiasma ? seen[k] == 0 : seen[k] > 30);
    // the seed changes the pick, a weight of 0 never comes, all 0 or off: no curse
    Config seeded = c;
    seeded.seed = 7;
    unsigned differ = 0;
    for (unsigned w = 5; w < 500; w += 5) differ += CurseFor(w, seeded) != CurseFor(w, c);
    assert(differ > 10);
    Config noHorde = c;
    noHorde.weights[kHorde - 1] = 0;
    for (unsigned w = 5; w < 5000; w += 5) assert(CurseFor(w, noHorde) != kHorde);
    Config none = c;
    for (auto& w : none.weights) w = 0;
    assert(CurseFor(10, none) == kNone);
    Config off = c;
    off.enabled = false;
    assert(CurseFor(10, off) == kNone);
    Config every = c;
    every.fromWave = 1;
    every.everyWaves = 1;
    for (unsigned w = 1; w < 20; ++w) assert(CurseFor(w, every) != kNone);
    // Horde: half as many again, rounded
    assert(HordeExtra(10, c) == 5 && HordeExtra(3, c) == 2 && HordeExtra(0, c) == 0);
    // Play Time! and POP!
    Config d;
    assert(ReplacesWave(kPlayTime) && !ReplacesWave(kPop) && !ReplacesWave(kHorde));   // 0.1.3.275: POP! gives crawlers, replaces nothing
    assert(PlayTimeCount(10, d) == 20 && PlayTimeCount(0, d) == 1 && PlayTimeCount(500, d) == 120);
    unsigned ex = 0, cr = 0;
    PopCounts(9, ex, cr);
    assert(ex == 5 && cr == 12);   // three times the crawlers' half
    PopCounts(9, ex, cr, 100);
    assert(ex == 5 && cr == 4);
    PopCounts(0, ex, cr);
    assert(ex == 1 && cr == 0);
    std::printf("curse tests passed\n");
    return 0;
}
