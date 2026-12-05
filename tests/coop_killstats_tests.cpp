// Dead Space 2 United by Richard Hafer.
// Kill statistics (src/coop_killstats.h).
#include "../src/coop_killstats.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace coop_killstats;

int main() {
    // what killed
    assert(Classify(0x40000, false) == kKinesis);
    assert(Classify(0x40021, true) == kKinesis);   // a thrown object, whatever else is named
    assert(Classify(0x21, true) == kMelee);        // a swing with the plasma cutter
    assert(Classify(0x0, true) == kMelee);         // a stomp: the body, nothing named
    assert(Classify(0x22, true) == 0);             // a plasma cutter shot (RANGED + the cutter)
    assert(Classify(0x8000, false) == 10 && std::strcmp(GunName(10), "Seeker Rifle") == 0);
    assert(Classify(0x20000, false) == 8);         // a laid mine: the Detonator
    assert(Classify(0x10, false) == kOther);       // the environment
    assert(Classify(0x10000, false) == kOther);    // past the eleven flagged guns: never the Hand Cannon by flags
    assert(std::strcmp(GunName(kHandCannon), "Hand Cannon") == 0);
    assert(Classify(0x0, false) == kOther);
    // counting and the summary
    Tally t;
    char text[160];
    Summary(t, text, sizeof(text));
    assert(std::strcmp(text, "No kills") == 0);
    for (int i = 0; i < 12; ++i) t.Add(0);
    for (int i = 0; i < 5; ++i) t.Add(kMelee);
    for (int i = 0; i < 3; ++i) t.Add(kKinesis);
    t.Add(kOther);
    t.Add(2);
    t.Add(2);
    assert(t.total == 23 && t.gun[0] == 12 && t.melee == 5 && t.kinesis == 3 && t.other == 1 && t.gun[2] == 2);
    Summary(t, text, sizeof(text));
    assert(std::strcmp(text, "23 kills: Plasma Cutter 12, Melee 5, Kinesis 3, Line Gun 2, more 1") == 0);
    Summary(t, text, sizeof(text), 10);
    assert(std::strcmp(text, "23 kills: Plasma Cutter 12, Melee 5, Kinesis 3, Line Gun 2, Other 1") == 0);
    Tally one;
    one.Add(kMelee);
    Summary(one, text, sizeof(text));
    assert(std::strcmp(text, "1 kill: Melee 1") == 0);
    t.Clear();
    assert(t.total == 0 && t.gun[0] == 0);
    // the wave's stats and the one line about it
    Tally a, b;
    for (int i = 0; i < 10; ++i) a.Add(0);
    for (int i = 0; i < 4; ++i) a.Add(kMelee);
    for (int i = 0; i < 3; ++i) b.Add(kKinesis);
    StatsPacket ps[2] = {MakeStats(11, 4, "ISAAC", a, 35.0f), MakeStats(22, 4, "NOVAK", b, 120.0f)};
    assert(Valid(ps[0]) && Valid(ps[1]) && ps[0].total == 14 && ps[1].kinesis == 3);
    for (uint32_t seed = 1; seed < 50; ++seed) {
        char line[64];
        assert(PickStat(ps, 2, seed, line, sizeof(line)));
        assert(std::strcmp(line, "MOST KILLS: ISAAC 14") == 0);   // always the highest
        assert(std::strlen(line) <= 22);
    }
    Tally gunner;
    for (int i = 0; i < 5; ++i) gunner.Add(0);
    StatsPacket solo = MakeStats(11, 6, "SMURG", gunner, 3.0f);
    char soloLine[64];
    PickStat(&solo, 1, 9, soloLine, sizeof(soloLine));
    assert(std::strcmp(soloLine, "MOST KILLS: SMURG 5") == 0);   // a tie with the gun: the total
    StatsPacket none = MakeStats(11, 5, "ISAAC", Tally{}, 0.0f);
    char line[64];
    assert(PickStat(&none, 1, 3, line, sizeof(line)) && std::strcmp(line, "NO KILLS THIS WAVE") == 0);
    std::printf("killstats tests passed\n");
    {
        // four stats after a round: categories highest first, each once with its best player
        StatsPacket a{}, b{};
        std::snprintf(a.name, sizeof(a.name), "AAA");
        std::snprintf(b.name, sizeof(b.name), "BBB");
        a.total = 10; a.melee = 2; a.gun[0] = 8;
        b.total = 6; b.kinesis = 5; b.gun[0] = 1;
        StatsPacket ps2[2] = {a, b};
        char lines[4][64];
        const int got = PickStats(ps2, 2, lines, 4);
        assert(got == 4);
        assert(std::strcmp(lines[0], "MOST KILLS: AAA 10") == 0);
        assert(std::strcmp(lines[1], "CUTTER: AAA 8") == 0);
        assert(std::strcmp(lines[2], "KINESIS: BBB 5") == 0);
        assert(std::strcmp(lines[3], "MELEE: AAA 2") == 0);
        StatsPacket none2{};
        assert(PickStats(&none2, 1, lines, 4) == 0);
    }
    {
        // chain reactions: counted, the longest kept, sent, shown
        Tally t{};
        t.Add(0); t.Chain(1);
        t.Add(0); t.Chain(2);
        t.Add(0); t.Chain(3);
        t.Add(0); t.Chain(1);
        assert(t.chain == 4 && t.longestChain == 3);
        char sum[200];
        Summary(t, sum, sizeof(sum));
        assert(std::strstr(sum, "chain reactions 4 (longest 3)"));
        StatsPacket p = MakeStats(5, 2, "ISAAC", t, 0.0f);
        assert(Valid(p) && p.version == 3 && p.chain == 4 && p.longestChain == 3);
        char lines[4][64];
        const int got = PickStats(&p, 1, lines, 4);
        bool chainLine = false, bestLine = false;
        for (int k = 0; k < got; ++k) { chainLine = chainLine || std::strstr(lines[k], "CHAIN KILLS: ISAAC 4"); bestLine = bestLine || std::strstr(lines[k], "BEST CHAIN: ISAAC 3"); }
        assert(chainLine && bestLine);
    }
    return 0;
}
