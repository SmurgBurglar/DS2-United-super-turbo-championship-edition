// Dead Space 2 United by Richard Hafer.
// 0.1.3.409: options column, seeded active chance, random picks, multiply, chains.
#include "../src/extra_spawns.h"
#include <cassert>
#include <cstdio>

using namespace ds2;

static const std::string kHeader = std::string(kExtraSpawnsHeader) + "\n";

static ExtraAreaRules areasOf(const std::string& body) {
    ExtraSpawnRules byGuid;
    ExtraAreaRules areas;
    const bool ok = parseExtraSpawns(kHeader + body, byGuid, &areas);
    assert(ok);
    return areas;
}
static bool parses(const std::string& body) {
    ExtraSpawnRules byGuid;
    ExtraAreaRules areas;
    return parseExtraSpawns(kHeader + body, byGuid, &areas);
}

int main() {
    // ------------------------------------------------------------ options parse and format
    {
        auto a = areasOf("near:6\tnone\t1\t100\t1\t2\t3\t0\tdirect\tlevel_04\tid=door;activate=wave1,wave2\n"
                         "near\trandom\t2\t60\t5\t2\t3\t90\tdirect\tlevel_04\tid=wave1;trigger=chain;delay=1500;pick=Slasher|Lurker;multiply=1\n"
                         "near\tPuker\t1\t100\t9\t2\t3\t0\tdirect\tlevel_04\tid=wave2;trigger=armed\n");
        assert(a.size() == 3);
        assert(!a[0].rule.spawns() && a[0].rule.id == "door" && a[0].rule.activate.size() == 2 && a[0].rule.activate[1] == "wave2");
        assert(a[1].rule.random() && a[1].rule.trigger == ExtraTrigger::Chain && a[1].rule.delayMs == 1500 && a[1].rule.multiply);
        assert(a[1].rule.pick.size() == 2 && a[1].rule.pick[0] == "Slasher" && a[1].rule.chance == 60);
        assert(a[2].rule.trigger == ExtraTrigger::Armed);
        // formatting gives the same row back, and an old row stays nine columns
        ExtraSpawnLine line;
        line.type = ExtraSpawnLine::Type::Area;
        line.radius = a[1].radius;
        line.rule = a[1].rule;
        assert(formatExtraSpawnRow(line) == "near\trandom\t2\t60\t5\t2\t3\t90\tdirect\tlevel_04\tid=wave1;trigger=chain;delay=1500;pick=Slasher|Lurker;multiply=1");
        line.rule = areasOf(formatExtraSpawnRow(line) + "\n")[0].rule;
        assert(line.rule.pick.size() == 2 && line.rule.delayMs == 1500);
        // options with no level keep an empty level column
        ExtraSpawnLine any;
        any.type = ExtraSpawnLine::Type::Area;
        any.rule = a[2].rule;
        any.rule.level.clear();
        const auto row = formatExtraSpawnRow(any);
        assert(row.find("\t\tid=wave2;trigger=armed") != std::string::npos);
        assert(areasOf(row + "\n")[0].rule.level.empty());
    }
    // refusals
    assert(!parses("near\tnone\t1\t100\t1\t2\t3\t0\tdirect\t\tid=a\n"));                  // none activates nothing
    assert(!parses("near\tZombie\t1\t100\t1\t2\t3\t0\tdirect\t\ttrigger=chain\n"));       // chain without a name
    assert(!parses("near\tZombie\t1\t100\t1\t2\t3\t0\tdirect\t\tid=a;activate=a\n"));     // activates itself
    assert(!parses("near\tZombie\t1\t100\t1\t2\t3\t0\tdirect\t\tpick=Lurker\n"));         // pick needs random
    assert(!parses("near\trandom\t1\t100\t1\t2\t3\t0\tdirect\t\tpick=random\n"));         // pick of random
    assert(!parses("near\tZombie\t1\t100\t1\t2\t3\t0\tdirect\t\tid=a;id=b\n"));           // repeated key
    assert(!parses("near\tZombie\t1\t100\t1\t2\t3\t0\tdirect\t\tcolour=red\n"));          // unknown key
    assert(!parses("near\tZombie\t1\t100\t1\t2\t3\t0\tdirect\t\tdelay=60001\n"));         // delay bound
    assert(!parses("near\tZombie\t1\t100\t1\t2\t3\t0\tdirect\t\tid=this_name_is_longer_than_24\n"));
    assert(!parses("near\tZombie\t1\t100\t1\t2\t3\t0\tdirect\t\tid=a b\n"));
    assert(!parses("near\tZombie\t1\t100\t1\t2\t3\t0\tdirect\t\tid=a;activate=b,b\n"));
    assert(!parses("near\tZombie\t1\t100\t1\t2\t3\t0\tdirect\t\tid=a;activate=b,c,d,e,f,g,h,i,j\n"));
    assert(!parses("near\tZombie\t1\t100\t1\t2\t3\t0\tdirect\t\tmultiply=2\n"));
    assert(!parses("near\tZombie\t1\t100\t1\t2\t3\t0\tdirect\t\tid=a\t\n"));                // twelve columns
    // a name twice on one level is refused, on two levels it is fine
    assert(!parses("near\tZombie\t1\t100\t1\t2\t3\t0\tdirect\tl1\tid=a\nnear\tZombie\t1\t100\t1\t2\t3\t0\tdirect\tl1\tid=a\n"));
    assert(!parses("near\tZombie\t1\t100\t1\t2\t3\t0\tdirect\t\tid=a\nnear\tZombie\t1\t100\t1\t2\t3\t0\tdirect\tl1\tid=a\n"));
    assert(parses("near\tZombie\t1\t100\t1\t2\t3\t0\tdirect\tl1\tid=a\nnear\tZombie\t1\t100\t1\t2\t3\t0\tdirect\tl2\tid=a\n"));
    // spawner rows can activate and pick, but not be activated
    assert(parses("35CAAF64-AB812255-44455257-38343145\trandom\t1\t100\t\t\t\t\t\t\tpick=Lurker;activate=x;multiply=1\n"));
    assert(!parses("35CAAF64-AB812255-44455257-38343145\tZombie\t1\t100\t\t\t\t\t\t\tid=x\n"));
    assert(!parses("35CAAF64-AB812255-44455257-38343145\tZombie\t1\t100\t\t\t\t\t\t\tdelay=5\n"));
    // the old nine column header still reads
    {
        ExtraSpawnRules byGuid;
        ExtraAreaRules areas;
        assert(parseExtraSpawns("source_guid\tkind\tcount\tchance\tx\ty\tz\tyaw\tarrival\nnear\tZombie\t1\t100\t1\t2\t3\n", byGuid, &areas) && areas.size() == 1);
    }

    // ------------------------------------------------------------ seeded active chance
    {
        auto a = areasOf("near\tZombie\t1\t50\t1\t2\t3\t0\tdirect\tlevel_04\tid=p\n");
        unsigned on = 0;
        for (uint32_t seed = 1; seed <= 2000; ++seed) {
            const bool first = extraPointActive(seed, a[0]);
            assert(first == extraPointActive(seed, a[0]));   // same seed, same answer
            on += first;
        }
        assert(on > 850 && on < 1150);                       // about half
        // the level's spelling does not change it, the name does
        auto b = areasOf("near\tZombie\t1\t50\t1\t2\t3\t0\tdirect\tLEVEL_04\tid=p\n");
        auto c = areasOf("near\tZombie\t1\t50\t1\t2\t3\t0\tdirect\tlevel_04\tid=q\n");
        unsigned same = 0, differ = 0;
        for (uint32_t seed = 1; seed <= 500; ++seed) {
            same += extraPointActive(seed, a[0]) == extraPointActive(seed, b[0]);
            differ += extraPointActive(seed, a[0]) != extraPointActive(seed, c[0]);
        }
        assert(same == 500 && differ > 150);
        // 100 always, 1 rarely
        auto always = areasOf("near\tZombie\t1\t100\t1\t2\t3\n");
        auto rare = areasOf("near\tZombie\t1\t1\t1\t2\t3\n");
        unsigned rareOn = 0;
        for (uint32_t seed = 1; seed <= 2000; ++seed) { assert(extraPointActive(seed, always[0])); rareOn += extraPointActive(seed, rare[0]); }
        assert(rareOn < 60);
    }
    // ------------------------------------------------------------ random picks and multiply
    {
        const std::vector<std::string> kinds{"Slasher", "Lurker", "Puker"};
        unsigned seen[3]{};
        for (uint32_t copy = 0; copy < 300; ++copy) {
            const auto k = extraPickKind(7, "lvl|w", 0, copy, kinds);
            assert(k == extraPickKind(7, "lvl|w", 0, copy, kinds));
            seen[k == "Slasher" ? 0 : k == "Lurker" ? 1 : 2]++;
        }
        assert(seen[0] > 50 && seen[1] > 50 && seen[2] > 50);
        assert(extraPickKind(7, "x", 0, 0, {}).empty());
        assert(extraCopies(2, false, 3) == 2 && extraCopies(2, true, 3) == 6 && extraCopies(8, true, 4) == 16 && extraCopies(0, false, 1) == 1);
    }
    {
        auto p = areasOf("near\trandom\t3\t100\t0\t0\t0\t0\tdirect\t\tpick=Slasher|Lurker;multiply=1\n"
                         "near\tPuker\t2\t100\t0\t0\t0\t0\tdirect\t\tmultiply=1\n"
                         "near\trandom\t8\t100\t0\t0\t0\t0\tdirect\n"
                         "near\tnone\t1\t100\t0\t0\t0\t0\tdirect\t\tid=n;activate=x\n");
        auto totals = [](const std::string& k) { return k == "Slasher" ? 3u : k == "Puker" ? 4u : 1u; };
        const std::vector<std::string> ordinary{"Zombie", "Pack"};
        auto a = extraFiringKinds(p[0].rule, 9, "i", 0, ordinary, totals);
        unsigned slashers = 0;
        for (auto& k : a) { assert(k == "Slasher" || k == "Lurker"); slashers += k == "Slasher"; }
        assert(a.size() == slashers + (3 - slashers / 3) && slashers % 3 == 0);
        assert(a == extraFiringKinds(p[0].rule, 9, "i", 0, ordinary, totals));     // the seed decides
        assert(extraFiringKinds(p[1].rule, 9, "i", 0, ordinary, totals).size() == 8);
        auto c = extraFiringKinds(p[2].rule, 9, "i", 0, ordinary, totals);
        assert(c.size() == 8);
        for (auto& k : c) assert(k == "Zombie" || k == "Pack");
        assert(extraFiringKinds(p[3].rule, 9, "i", 0, ordinary, totals).empty());
        assert(extraFiringKinds(p[2].rule, 9, "i", 0, {}, totals).empty());
    }
    // ------------------------------------------------------------ chains
    {
        // door (none) activates a then b; a activates c; c activates a (a cycle); b is armed
        auto p = areasOf("near\tnone\t1\t100\t0\t0\t0\t0\tdirect\tL\tid=door;activate=a,b\n"
                         "near\tZombie\t1\t100\t10\t0\t0\t0\tdirect\tL\tid=a;trigger=chain;activate=c\n"
                         "near\tLurker\t1\t100\t20\t0\t0\t0\tdirect\tL\tid=b;trigger=armed\n"
                         "near\tPuker\t1\t100\t30\t0\t0\t0\tdirect\tL\tid=c;trigger=chain;activate=a\n"
                         "near\tPuker\t1\t100\t30\t0\t0\t0\tdirect\tOTHER\tid=a;trigger=chain\n");
        std::vector<bool> active(p.size(), true);
        std::vector<ExtraChainState> st(p.size());
        std::vector<size_t> spawn;
        // chain points never fire on proximity, an armed point not before its activation
        assert(!extraProximityDue(p[1], st[1], true));
        assert(!extraProximityDue(p[2], st[2], true));
        assert(extraProximityDue(p[0], st[0], true));
        extraChainFire(p, active, st, 0, "L", 1000, spawn);
        // door spawns nothing, a then c spawn, the cycle back to a stops, the other level's a is untouched
        assert(spawn.size() == 2 && spawn[0] == 1 && spawn[1] == 3);
        assert(st[0].arm.fired && st[1].arm.fired && st[3].arm.fired && !st[4].arm.fired);
        assert(st[2].armed && !st[2].arm.fired);
        // the armed point fires when the player gets there, once
        assert(!extraProximityDue(p[2], st[2], false));
        assert(extraProximityDue(p[2], st[2], true));
        st[2].arm.fired = true;
        assert(!extraProximityDue(p[2], st[2], true));
        // firing again does nothing
        spawn.clear();
        extraChainFire(p, active, st, 0, "L", 2000, spawn);
        assert(spawn.empty());
    }
    {
        // a point that is not there this run neither spawns nor passes the chain on,
        // and a point that it would activate is not reached through it
        auto p = areasOf("near\tZombie\t1\t100\t0\t0\t0\t0\tdirect\t\tid=s;activate=m\n"
                         "near\tZombie\t1\t100\t0\t0\t0\t0\tdirect\t\tid=m;trigger=chain;activate=e\n"
                         "near\tZombie\t1\t100\t0\t0\t0\t0\tdirect\t\tid=e;trigger=chain\n");
        std::vector<bool> active{true, false, true};
        std::vector<ExtraChainState> st(p.size());
        std::vector<size_t> spawn;
        extraChainFire(p, active, st, 0, "any", 0, spawn);
        assert(spawn.size() == 1 && spawn[0] == 0 && !st[1].arm.fired && !st[2].arm.fired);
    }
    {
        // delays: activated at 1000 with delay 1500, due at 2500
        auto p = areasOf("near\tZombie\t1\t100\t0\t0\t0\t0\tdirect\t\tid=s;activate=d\n"
                         "near\tLurker\t1\t100\t0\t0\t0\t0\tdirect\t\tid=d;trigger=chain;delay=1500;activate=s\n");
        std::vector<bool> active(2, true);
        std::vector<ExtraChainState> st(2);
        std::vector<size_t> spawn;
        extraChainFire(p, active, st, 0, "x", 1000, spawn);
        assert(spawn.size() == 1 && st[1].pending && !st[1].arm.fired);
        extraChainDue(p, active, st, "x", 2499, spawn);
        assert(spawn.size() == 1);
        extraChainDue(p, active, st, "x", 2500, spawn);
        assert(spawn.size() == 2 && spawn[1] == 1 && st[1].arm.fired && !st[1].pending);
        // the timer wraps safely
        std::vector<ExtraChainState> wrap(2);
        spawn.clear();
        extraChainFire(p, active, wrap, 0, "x", 0xFFFFFF00u, spawn);
        extraChainDue(p, active, wrap, "x", 0xFFFFFF00u + 1499, spawn);
        assert(spawn.size() == 1);
        extraChainDue(p, active, wrap, "x", 0xFFFFFF00u + 1600, spawn);
        assert(spawn.size() == 2);
    }
    {
        // a big ring of 200 points ends, each fires once
        std::string body;
        for (int i = 0; i < 200; ++i) {
            char row[160];
            std::snprintf(row, sizeof(row), "near\tZombie\t1\t100\t%d\t0\t0\t0\tdirect\t\tid=p%d;trigger=%s;activate=p%d\n", i, i, i ? "chain" : "near", (i + 1) % 200);
            body += row;
        }
        auto p = areasOf(body);
        std::vector<bool> active(p.size(), true);
        std::vector<ExtraChainState> st(p.size());
        std::vector<size_t> spawn;
        extraChainFire(p, active, st, 0, "x", 0, spawn);
        assert(spawn.size() == 200);
    }
    std::puts("Extra spawn chains passed: options, seed roll, picks, multiply, chains, cycles, delays");
    return 0;
}
