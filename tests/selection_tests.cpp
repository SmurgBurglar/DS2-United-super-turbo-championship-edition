// Dead Space 2 United by Richard Hafer.
#include "../src/selection.h"
#include <cassert>
#include <cstdio>
int main() {
    using namespace ds2;
    EnemyRecord source{{1,2,3,4},{4,5,6,7},"Zombie","default_NONE_descriptor",true,true,true,false};
    EnemyRecord donor{{9,10,11,12},{8,9,10,11},"Zombie","SPAWNMODE_NONE",true,true,true,false};
    std::vector<EnemyRecord> pool{donor};
    PoolSettings cfg;
    // The gating rules, exercised through the plan the runtime actually uses.
    auto offers = [&]() { return !buildPlan(cfg, source, pool, 8).donors.empty(); };
    assert(!offers());
    cfg.enabled=true;
    assert(offers());
    cfg.chance=0; assert(!offers()); cfg.chance=100;
    source.sourceEnabled=false; assert(!offers()); source.sourceEnabled=true;
    pool[0].targetEnabled=false; assert(!offers()); pool[0].targetEnabled=true;
    pool[0].family="Puker"; assert(!offers());
    cfg.crossFamily=true; assert(offers());
    pool[0].context="SPAWNMODE_VENT|Wall"; assert(!offers());
    pool[0]=donor; source.context="SPAWNMODE_ANIM"; assert(!offers());
    source.context="default_NONE_descriptor";
    pool[0].ambiguous=true; assert(!offers()); pool[0]=donor;
    pool[0].ordinary=false; assert(!offers()); pool[0]=donor;
    pool[0].model=source.model; assert(!offers()); pool[0]=donor;
    // A blocklisted vent donor is still fine as a walk-in.
    pool[0].ventBlocked=true; assert(offers()); pool[0]=donor;
    // An enemy that never dies is refused wherever the source's death is
    // awaited, and offered where nothing is.
    {
        auto waited = source;
        waited.deathMessage = {"room_npc_dead", 0x1234u};
        pool[0].unkillable = true;
        assert(buildPlan(cfg, waited, pool, 8).donors.empty());
        auto counted = source;
        counted.healthModifiedMessage = {"room_npc_hurt", 0x5678u};
        assert(buildPlan(cfg, counted, pool, 8).donors.empty());
        assert(offers());
        pool[0] = donor;
    }
    // A variant's chance is its share of its family's spawns: a seeded roll
    // under the chance puts it in front of the family's plain models, a lost
    // roll puts it behind them. Chance 0 keeps it out entirely (13.09.).
    {
        EnemyRecord plain{{13,14,15,16},{12,13,14,15},"Zombie","SPAWNMODE_NONE",true,true,true,false};
        pool = {donor, plain};
        pool[0].variantName = "Test";
        pool[0].chance = 0;
        assert(offers());
        assert(buildPlan(cfg, source, pool, 8).model == plain.model);
        pool[0].chance = 100;
        assert(buildPlan(cfg, source, pool, 8).model == donor.model);
        pool[0].chance = 50;
        unsigned granted = 0;
        for (unsigned seed = 1; seed <= 200; ++seed) {
            cfg.seed = seed;
            const bool now = buildPlan(cfg, source, pool, 8).model == donor.model;
            for (int i = 0; i < 3; ++i) assert((buildPlan(cfg, source, pool, 8).model == donor.model) == now);
            granted += now;
        }
        assert(granted > 60 && granted < 140);
        cfg.seed = 1;
        pool = {donor};
    }
    const auto first=buildPlan(cfg,source,pool,8).model;
    for (int i=0;i<100;++i) assert(buildPlan(cfg,source,pool,8).model==first);
    auto plan = buildPlan(cfg, source, pool, 8);
    assert(plan.donors.size() == 1 && plan.model == donor.model);
    pool[0].weight = 0;
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    pool[0] = donor;
    auto duplicate = donor;
    duplicate.guid = {99,98,97,96};
    pool.push_back(duplicate);
    auto other = donor;
    other.guid = {88,87,86,85};
    other.model = {55,54,53,52};
    pool.push_back(other);
    const auto withDuplicate = buildPlan(cfg, source, pool, 8);
    std::vector<EnemyRecord> withoutDuplicate{donor, other};
    assert(withDuplicate.model == buildPlan(cfg, source, withoutDuplicate, 8).model);
    std::reverse(pool.begin(), pool.end());
    const auto reordered = buildPlan(cfg, source, pool, 8);
    assert(withDuplicate.model == reordered.model);
    assert(buildPlan(cfg, source, pool, 1).donors.size() == 1);
    assert(buildPlan(cfg, source, pool, 0).donors.empty());
    cfg.chance = 0;
    assert(buildPlan(cfg, source, pool, 8).status == SelectionStatus::ChanceSkipped);
    cfg.chance = 100;
    source.context = "SPAWNMODE_VENT|Wall";
    assert(buildPlan(cfg, source, pool, 8).status == SelectionStatus::UnsupportedArrival);
    source.context = "SPAWNMODE_NONE";
    source.ambiguous = true;
    assert(buildPlan(cfg, source, pool, 8).status == SelectionStatus::AmbiguousSource);
    source.ambiguous = false;
    source.context = "SPAWNMODE_VENT|Wall";
    source.arrivalKey = "same-vent-and-parameters";
    pool = {donor};
    pool[0].context = source.context;
    pool[0].arrivalKey = source.arrivalKey;
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    cfg.ventVariants = true;
    assert(buildPlan(cfg, source, pool, 8).donors.size() == 1);
    pool[0].arrivalKey = "another-vent";
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    pool[0].arrivalKey = source.arrivalKey;
    pool[0].context = "SPAWNMODE_VENT|Ceiling";
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    pool[0].context = source.context;
    pool[0].family = "Puker";
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    source.crossArrivalKey = "same-spawning-settings";
    pool[0].crossArrivalKey = source.crossArrivalKey;
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    cfg.crossFamilyVents = true;
    assert(buildPlan(cfg, source, pool, 8).donors.size() == 1);
    pool[0].crossArrivalKey = "different-vent-or-messages";
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    pool[0].crossArrivalKey = source.crossArrivalKey;
    cfg.crossFamily = false;
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    cfg.crossFamily = true;
    pool[0].family = source.family;
    source.arrivalKey.clear();
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    // Rebinding: two vent arrivals on different vents. Everything else about the
    // arrival has to be identical, which is what ventFreeKey carries.
    source.arrivalKey = "source-contract";
    source.crossArrivalKey = "source-spawn";
    source.ventFreeKey = "same-arrival-different-vent";
    source.vent = {1,2,3,4};
    pool[0].arrivalKey = "another-contract";
    pool[0].crossArrivalKey = "another-spawn";
    pool[0].ventFreeKey = source.ventFreeKey;
    pool[0].vent = {5,6,7,8};
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    cfg.ventRebinding = true;
    assert(buildPlan(cfg, source, pool, 8).donors.size() == 1);
    pool[0].family = "Exploder";
    assert(buildPlan(cfg, source, pool, 8).donors.size() == 1);
    // A different activation contract is refused even with rebinding on.
    pool[0].ventFreeKey = "different-activation";
    assert(buildPlan(cfg, source, pool, 8).donors.empty());

    // Two spawns that differ only in their spawn-done message. Refused by
    // default, because that message is what a level script waits for; allowed
    // with VentMessageContract, because the rebind hands the replacement the
    // source's own spawning component and the message comes with it.
    source.ventOpenKey = "same-arrival-without-the-message";
    pool[0].ventOpenKey = source.ventOpenKey;
    assert(!ventMessageRelaxed(cfg, source, pool[0]));
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    cfg.ventMessageContract = true;
    assert(ventMessageRelaxed(cfg, source, pool[0]));
    assert(buildPlan(cfg, source, pool, 8).donors.size() == 1);
    // It never outranks the rest of the contract: no rebinding, no relaxation.
    cfg.ventRebinding = false;
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    cfg.ventRebinding = true;
    // And an open key of its own is not enough when the vents are missing.
    pool[0].vent = {};
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    pool[0].vent = {5,6,7,8};
    // A pair that already agrees on the strict key is not counted as relaxed.
    pool[0].ventFreeKey = source.ventFreeKey;
    assert(!ventMessageRelaxed(cfg, source, pool[0]));
    cfg.ventMessageContract = false;
    source.ventOpenKey.clear();
    pool[0].ventOpenKey.clear();
    cfg.crossFamilyVents = false;
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    cfg.crossFamilyVents = true;
    pool[0].context = "SPAWNMODE_VENT|Ceiling";
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    pool[0].context = source.context;
    pool[0].vent = {};
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    // A donor that walks in has no way out of a vent, whatever its ventMask
    // claims and whether or not it comes from the private pool.
    pool[0].vent = {5,6,7,8};
    pool[0].privateTemplate = true;
    pool[0].context = "default_NONE_descriptor";
    pool[0].ventMask = 7;
    assert(buildPlan(cfg, source, pool, 8).donors.empty());
    pool[0].privateTemplate = false;
    pool[0].context = source.context;
    assert(buildPlan(cfg, source, pool, 8).donors.size() == 1);
    source.context = "default_NONE_descriptor";
    pool[0].context = "default_NONE_descriptor";
    pool.resize(2, pool[0]);
    pool[1].guid = {99,98,97,96};
    pool[1].privateTemplate = true;
    const auto preferred = buildPlan(cfg, source, pool, 1);
    assert(preferred.donors.size() == 1 && preferred.donors[0] == 1);

    // Scripted arrivals: authored animation, play-dead and infected contracts.
    PoolSettings scriptedCfg;
    scriptedCfg.enabled = true;
    EnemyRecord animated{{1,2,3,4},{4,5,6,7},"Zombie","SPAWNMODE_ANIM",true,true,false,false};
    EnemyRecord animatedDonor{{9,10,11,12},{8,9,10,11},"Zombie","SPAWNMODE_ANIM",true,true,false,false};
    std::vector<EnemyRecord> animatedPool{animatedDonor};
    // Off by default: an animated class keeps reporting unsupported_class.
    assert(buildPlan(scriptedCfg, animated, animatedPool, 8).status == SelectionStatus::UnsupportedClass);
    scriptedCfg.scriptedArrivals = true;
    // Enabling the switch alone proves nothing; both sides need an authored contract.
    assert(buildPlan(scriptedCfg, animated, animatedPool, 8).status == SelectionStatus::UnsupportedClass);
    animated.scriptedKey = "zombie_rail_climb|nopain|immediate";
    assert(buildPlan(scriptedCfg, animated, animatedPool, 8).donors.empty());
    animatedPool[0].scriptedKey = animated.scriptedKey;
    assert(buildPlan(scriptedCfg, animated, animatedPool, 8).donors.size() == 1);
    // A different authored animation, option set or message is a different contract.
    animatedPool[0].scriptedKey = "zombie_rail_climb_right|nopain|immediate";
    assert(buildPlan(scriptedCfg, animated, animatedPool, 8).donors.empty());
    animatedPool[0].scriptedKey = animated.scriptedKey;
    // Cross-family scripted arrivals stay refused even with both cross switches on.
    scriptedCfg.crossFamily = true;
    scriptedCfg.crossFamilyVents = true;
    animatedPool[0].family = "Puker";
    assert(buildPlan(scriptedCfg, animated, animatedPool, 8).donors.empty());
    animatedPool[0].family = "Zombie";
    // A scripted source never falls back to the direct or vent pools.
    scriptedCfg.ventVariants = true;
    scriptedCfg.ventRebinding = true;
    animatedPool[0].context = "default_NONE_descriptor";
    animatedPool[0].ordinary = true;
    assert(buildPlan(scriptedCfg, animated, animatedPool, 8).donors.empty());
    animatedPool[0].context = "SPAWNMODE_VENT|Wall";
    animatedPool[0].arrivalKey = "vent";
    animatedPool[0].crossArrivalKey = "vent";
    animatedPool[0].vent = {1,2,3,4};
    assert(buildPlan(scriptedCfg, animated, animatedPool, 8).donors.empty());
    animatedPool[0] = animatedDonor;
    animatedPool[0].scriptedKey = animated.scriptedKey;
    assert(buildPlan(scriptedCfg, animated, animatedPool, 8).donors.size() == 1);
    // A direct or vent source is never routed into the scripted pool.
    EnemyRecord ground = animated;
    ground.context = "default_NONE_descriptor";
    ground.ordinary = false;
    assert(buildPlan(scriptedCfg, ground, animatedPool, 8).status == SelectionStatus::UnsupportedClass);
    // Play-dead uses the same gate; infected has its own.
    animated.context = animatedPool[0].context = "SPAWNMODE_ZOMBIE_PLAYDEAD";
    assert(buildPlan(scriptedCfg, animated, animatedPool, 8).donors.size() == 1);
    animated.context = animatedPool[0].context = "SPAWNMODE_INFECTED";
    assert(buildPlan(scriptedCfg, animated, animatedPool, 8).status == SelectionStatus::UnsupportedClass);
    scriptedCfg.infectedArrivals = true;
    assert(buildPlan(scriptedCfg, animated, animatedPool, 8).donors.size() == 1);
    scriptedCfg.scriptedArrivals = false;
    animated.context = animatedPool[0].context = "SPAWNMODE_ANIM";
    assert(buildPlan(scriptedCfg, animated, animatedPool, 8).status == SelectionStatus::UnsupportedClass);
    // Contexts must still agree on both sides.
    scriptedCfg.scriptedArrivals = true;
    animatedPool[0].context = "SPAWNMODE_ZOMBIE_PLAYDEAD";
    assert(buildPlan(scriptedCfg, animated, animatedPool, 8).donors.empty());
    // The Severed tiers (18.10.): a twitcher roll on a plain slasher offers the security and
    // classic copies, on an enhanced slasher only the oracle copy; an ordinary draw keeps the
    // tiers apart in the family as well.
    {
        PoolSettings severed;
        severed.enabled = true;
        severed.chance = 0;
        severed.twitcherChance = 100;
        EnemyRecord plainSource{{30,31,32,33},{40,41,42,43},"Zombie","default_NONE_descriptor",true,true,true,false};
        EnemyRecord enhancedSource{{34,35,36,37},{44,45,46,47},"Zombie","default_NONE_descriptor",true,true,true,false};
        enhancedSource.enhanced = true;
        EnemyRecord security{{50,51,52,53},{60,61,62,63},"Zombie","SPAWNMODE_NONE",true,true,true,false};
        security.retargeted = true;
        EnemyRecord oracle{{54,55,56,57},{64,65,66,67},"Zombie","SPAWNMODE_NONE",true,true,true,false};
        oracle.retargeted = oracle.enhanced = true;
        EnemyRecord slasher{{58,59,60,61},{68,69,70,71},"Zombie","SPAWNMODE_NONE",true,true,true,false};
        const std::vector<EnemyRecord> tiers{security, oracle, slasher};
        const auto plainPlan = buildPlan(severed, plainSource, tiers, 8);
        assert(plainPlan.twitcherOnly && plainPlan.donors.size() == 1 && tiers[plainPlan.donors[0]].guid == security.guid);
        const auto enhancedPlan = buildPlan(severed, enhancedSource, tiers, 8);
        assert(enhancedPlan.twitcherOnly && enhancedPlan.donors.size() == 1 && tiers[enhancedPlan.donors[0]].guid == oracle.guid);
        severed.chance = 100;
        for (const size_t i : buildPlan(severed, plainSource, tiers, 8).donors) assert(tiers[i].guid != oracle.guid);
        for (const size_t i : buildPlan(severed, enhancedSource, tiers, 8).donors) assert(tiers[i].guid != security.guid);
    }
    // [SourceChance]: a family's own chance replaces the global one for its spawns only.
    {
        PoolSettings own;
        own.enabled = true; own.crossFamily = true; own.seed = 7; own.chance = 100;
        EnemyRecord zombie{{1,1,1,1},{2,2,2,2},"Zombie","default_NONE_descriptor",true,true,true,false};
        EnemyRecord leaper{{1,1,1,2},{2,2,2,3},"Leaper","default_NONE_descriptor",true,true,true,false};
        EnemyRecord donorA{{9,9,9,1},{8,8,8,1},"Puker","SPAWNMODE_NONE",true,true,true,false};
        const std::vector<EnemyRecord> donors{donorA};
        assert(chanceFor(own, "Zombie") == 100 && chanceFor(own, "Leaper") == 100);
        own.sourceChance["Zombie"] = 0;
        assert(chanceFor(own, "Zombie") == 0 && chanceFor(own, "Leaper") == 100);
        assert(buildPlan(own, zombie, donors, 8).status == SelectionStatus::ChanceSkipped);
        assert(!buildPlan(own, leaper, donors, 8).donors.empty());
        // a family above a global 0 still gets replaced
        own.chance = 0; own.sourceChance.clear(); own.sourceChance["Leaper"] = 100;
        assert(buildPlan(own, zombie, donors, 8).status == SelectionStatus::ChanceSkipped);
        assert(!buildPlan(own, leaper, donors, 8).donors.empty());
        // a middle value lands near its share over many spawns
        own.sourceChance["Leaper"] = 30;
        unsigned hits = 0;
        for (unsigned i = 0; i < 2000; ++i) {
            EnemyRecord spawn = leaper;
            spawn.guid = {i, 5, 6, 7};
            hits += buildPlan(own, spawn, donors, 8).status != SelectionStatus::ChanceSkipped;
        }
        assert(hits > 500 && hits < 700);
    }
    // EnhancedChance: the share of replacements that come as the enhanced look.
    {
        PoolSettings cfg2;
        cfg2.enabled = true; cfg2.seed = 11; cfg2.chance = 100;
        EnemyRecord source2{{1,1,1,1},{2,2,2,2},"Zombie","default_NONE_descriptor",true,true,true,false};
        EnemyRecord plain{{9,9,9,1},{8,8,8,1},"Zombie","SPAWNMODE_NONE",true,true,true,false};
        EnemyRecord super{{9,9,9,2},{8,8,8,2},"Zombie","SPAWNMODE_NONE",true,true,true,false};
        super.enhanced = true;
        const std::vector<EnemyRecord> both{plain, super};
        auto enhancedShare = [&](int percent) {
            cfg2.enhancedChance = percent;
            unsigned enhanced = 0;
            for (unsigned i = 0; i < 2000; ++i) {
                EnemyRecord spawn = source2;
                spawn.guid = {i, 1, 2, 3};
                const auto plan = buildPlan(cfg2, spawn, both, 8);
                assert(!plan.donors.empty());
                enhanced += both[plan.donors.front()].enhanced;
                if (percent == 0) for (const size_t d : plan.donors) assert(!both[d].enhanced);
            }
            return enhanced;
        };
        assert(enhancedShare(0) == 0);
        assert(enhancedShare(100) == 2000);
        const unsigned quarter = enhancedShare(25);
        assert(quarter > 400 && quarter < 600);
        // unset (-1): enhanced competes like any other model, nothing is gated
        cfg2.enhancedChance = -1;
        bool sawSuper = false, sawPlain = false;
        for (unsigned i = 0; i < 200; ++i) {
            EnemyRecord spawn = source2;
            spawn.guid = {i, 1, 2, 3};
            const auto plan = buildPlan(cfg2, spawn, both, 8);
            assert(plan.donors.size() == 2);
            (both[plan.donors.front()].enhanced ? sawSuper : sawPlain) = true;
        }
        assert(sawSuper && sawPlain);
        // a family without an enhanced look is untouched by the roll
        std::vector<EnemyRecord> plainOnly{plain};
        cfg2.enhancedChance = 0;
        assert(buildPlan(cfg2, source2, plainOnly, 8).donors.size() == 1);
        // Severed copies are not enhanced looks for this setting
        EnemyRecord oracle2 = super;
        oracle2.guid = {9,9,9,3}; oracle2.model = {8,8,8,3}; oracle2.retargeted = true;
        std::vector<EnemyRecord> withOracle{plain, oracle2};
        cfg2.enhancedChance = 0;
        EnemyRecord enhancedSource2 = source2; enhancedSource2.enhanced = true;
        for (const size_t d : buildPlan(cfg2, enhancedSource2, withOracle, 8).donors) assert(withOracle[d].guid == plain.guid || withOracle[d].guid == oracle2.guid);
    }
    // MoreEnemiesMixKinds: every repeat of one spawn gets another enemy type while the pool has one.
    {
        PoolSettings mix;
        mix.enabled = true; mix.crossFamily = true; mix.seed = 21; mix.chance = 100;
        EnemyRecord src{{1,1,1,1},{2,2,2,2},"Zombie","default_NONE_descriptor",true,true,true,false};
        auto donorOf = [](unsigned id, const char* family) {
            EnemyRecord r{{9,9,9,id},{8,8,8,id},family,"SPAWNMODE_NONE",true,true,true,false};
            return r;
        };
        EnemyRecord twitcher = donorOf(5, "Zombie");
        twitcher.retargeted = true;
        const std::vector<EnemyRecord> roster{donorOf(1, "Puker"), donorOf(2, "Leaper"), twitcher, donorOf(4, "Exploder")};
        unsigned allDistinct = 0, spawns = 300;
        for (unsigned i = 0; i < spawns; ++i) {
            EnemyRecord spawn = src;
            spawn.guid = {i, 3, 4, 5};
            const auto base = buildPlan(mix, spawn, roster, 8);
            assert(!base.donors.empty() && base.chosenKind == kindOf(roster[base.donors.front()]));
            // copy 0 is the ordinary plan, and a copy plan is a pure function of the spawn
            assert(buildCopyPlan(mix, spawn, roster, 8, 0).model == base.model);
            assert(buildCopyPlan(mix, spawn, roster, 8, 2).model == buildCopyPlan(mix, spawn, roster, 8, 2).model);
            std::vector<std::string> kinds{base.chosenKind};
            for (unsigned copy = 1; copy <= 3; ++copy) {
                const auto plan = buildCopyPlan(mix, spawn, roster, 8, copy);
                assert(!plan.donors.empty());
                kinds.push_back(plan.chosenKind);
            }
            std::sort(kinds.begin(), kinds.end());
            allDistinct += std::unique(kinds.begin(), kinds.end()) == kinds.end();
        }
        // four types in the pool for four slots: every spawn comes out with four different ones
        assert(allDistinct == spawns);
        // a spawn the chance leaves alone has no copy plan either
        mix.chance = 0;
        assert(buildCopyPlan(mix, src, roster, 8, 2).donors.empty());
        mix.chance = 100;
        // more copies than types: repeats are allowed, nothing comes out empty
        const std::vector<EnemyRecord> two{donorOf(1, "Puker"), donorOf(2, "Leaper")};
        for (unsigned copy = 1; copy <= 5; ++copy) assert(!buildCopyPlan(mix, src, two, 8, copy).donors.empty());
    }
    // 0.1.3.276 (the user: Mixed kinds "can allow a slasher to be replaced by a puker, twitcher and slasher"):
    // a slasher's copies may come as a slasher (another look, or its own model) besides the others
    {
        PoolSettings mix;
        mix.enabled = true; mix.crossFamily = true; mix.seed = 33; mix.chance = 100;
        EnemyRecord src{{1,1,1,1},{2,2,2,2},"Zombie","default_NONE_descriptor",true,true,true,false};
        auto donorOf = [](unsigned id, const char* family) {
            EnemyRecord r{{9,9,9,id},{8,8,8,id},family,"SPAWNMODE_NONE",true,true,true,false};
            return r;
        };
        EnemyRecord twitcher = donorOf(5, "Zombie");
        twitcher.retargeted = true;
        const std::vector<EnemyRecord> roster{donorOf(1, "Puker"), twitcher, donorOf(3, "Zombie")};
        unsigned all = 0;
        for (unsigned i = 0; i < 200; ++i) {
            EnemyRecord spawn = src;
            spawn.guid = {i, 7, 8, 9};
            std::vector<std::string> kinds;
            for (unsigned copy = 0; copy <= 2; ++copy) kinds.push_back(buildCopyPlan(mix, spawn, roster, 8, copy).chosenKind);
            std::sort(kinds.begin(), kinds.end());
            all += kinds == std::vector<std::string>{"Puker", "Zombie", "Zombie~severed"};
        }
        assert(all == 200);
        // a copy may also be the source's own model (the ordinary plan never is)
        EnemyRecord sameModel = donorOf(6, "Zombie");
        sameModel.model = src.model;
        const std::vector<EnemyRecord> own{donorOf(1, "Puker"), sameModel};
        assert(buildPlan(mix, src, own, 8).donors.size() == 1);
        assert(buildPlan(mix, src, own, 8, 1).donors.size() == 2);
    }
    std::puts("Selection tests passed.");
}
