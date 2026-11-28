// Dead Space 2 United by Richard Hafer.
// A Pregnant's brood ([DS2Randomizer] PregnantBroodChance and its neighbours): with that
// chance a Pregnant's swarmers are replaced by Lurkers or a pack. pregnant_brood.h has the
// rules; this is the game side.
//
// A Pregnant builds its swarm units out of its own package, past every spawner (see
// runtime_pool_ownership.inc), and its class vtable is not in our class map. So:
// - OnCreated (observer.cpp, the post-create observer) names every enemy a spawner builds by
//   its catalog family: a Pregnant is remembered (NoteCreated), a swarmer a spawner built (an
//   authored swarm, a MoreEnemies horde) is marked as nobody's brood.
// - Four times a second (DrainDeferredRepeats, game thread) the SimManager's objects are walked
//   as npcwatch does for SwarmEnemy (vtable 0x01B864F8); a new one next to a remembered Pregnant
//   is her brood. Her roll is made at the first; the replacements are spawned once through a
//   live spawner with the donor forced (DriveForcedSpawn, like an extra-spawn area rule) and
//   placed at the burst; only when at least one was made do her swarmers die (SetHealth 0, the
//   survival director's checked call). Nothing made: the swarmers live.
// Host or solo only: a client's enemies are the host's ghosts.
namespace pregnant_brood {
constexpr uint32_t kSwarmVtableRva = 0x17864F8, kSimManagerRva = 0x1C1C0A0, kGuid = 0x24, kPos = 0xC0;
constexpr uint32_t kScanMs = 250;
ds2_brood::Settings cfg;
bool enabled = false, installed = false;
// No lock: OnCreated and the scan both run on the game thread, and the scan's own spawns come
// back through OnCreated (a lock held there would deadlock; one held across a caught fault
// would never be let go).
ds2_brood::Mother mothers[ds2_brood::kMaxMothers];
ds2_brood::Rng rng;
struct Swarmer { uint32_t entity = 0, guid0 = 0; bool seen = false; };
std::vector<Swarmer> knownSwarmers;          // every swarmer already looked at (alive at the last scan)
std::vector<Swarmer> spawnerSwarmers;        // built by a spawner: never a brood (until the next scan takes them in)
bool baseline = false;                       // the first scan of a level takes what stands as known
DWORD scanAt = 0;
volatile LONG mothersSeen = 0, broods = 0, broodsReplaced = 0, replacementsMade = 0, swarmersKilled = 0, spawnMisses = 0, scans = 0, faults = 0, lines = 0;

template<class... A> void Line(const char* format, A... args) {
    if (InterlockedIncrement(&lines) <= 200) survival_rt::Event(format, args...);
}

// OnCreated, game thread: what a spawner just built.
void NoteCreated(uint32_t actor, const std::string& family) {
    if (!installed || !actor) return;
    if (family == "SwarmEnemy") {
        uint32_t guid0 = 0;
        Read(actor + kGuid, &guid0, 4);
        if (spawnerSwarmers.size() < 256) spawnerSwarmers.push_back({actor, guid0, false});
        return;
    }
    if (family != "Pregnant") return;
    ds2_brood::Mother m;
    m.entity = actor;
    if (!Read(actor, &m.vtable, 4) || !Read(actor + kGuid, m.guid, 16)) return;
    m.havePos = Read(actor + kPos, m.pos, 12) && std::isfinite(m.pos[0]) && std::isfinite(m.pos[1]) && std::isfinite(m.pos[2]);
    const DWORD now = GetTickCount();
    unsigned slot = ds2_brood::kMaxMothers;
    for (unsigned i = 0; i < ds2_brood::kMaxMothers; ++i) {
        if (mothers[i].entity == actor) { slot = i; break; }
        if (slot == ds2_brood::kMaxMothers && ds2_brood::Expired(mothers[i], now, cfg.windowMs)) slot = i;
    }
    if (slot == ds2_brood::kMaxMothers) {
        // all 32 in use: the oldest one that never burst makes room
        for (unsigned i = 0; i < ds2_brood::kMaxMothers && slot == ds2_brood::kMaxMothers; ++i)
            if (!mothers[i].firstAt) slot = i;
        if (slot == ds2_brood::kMaxMothers) return;
    }
    mothers[slot] = m;
    InterlockedIncrement(&mothersSeen);
}

bool SameMother(const ds2_brood::Mother& m) {
    uint32_t vtable = 0, guid[4]{};
    return Read(m.entity, &vtable, 4) && vtable == m.vtable && Read(m.entity + kGuid, guid, 16) && std::memcmp(guid, m.guid, 16) == 0;
}
bool KillSwarmer(uint32_t actor) {
    const uint32_t component = survival_rt::FindHealth(actor);
    uint32_t vtable = 0, slot = 0;
    if (!component || !Read(component, &vtable, 4) || !Read(vtable + survival_rt::kSetHealthSlot, &slot, 4) || slot != base + survival_rt::kSetHealth) return false;
    return survival_rt::SetHealthRaw(component, 0.0f);
}
// Her replacements, at `at`. How many were made.
unsigned SpawnBrood(ds2_brood::Kind kind, const float at[3]) {
    const unsigned count = ds2_brood::CountFor(cfg, kind);
    const char* family = ds2_brood::KindName(kind);
    size_t donor = SIZE_MAX;
    for (int attempt = 0; donor == SIZE_MAX; ++attempt) {
        const char* name = ds2_brood::DonorKind(kind, attempt);
        if (!name) break;
        donor = DonorForKind(name);
        if (donor != SIZE_MAX) family = name;
    }
    if (donor == SIZE_MAX) { Line("brood: no %s donor in the pool; the swarmers stay", ds2_brood::KindName(kind)); return 0; }
    const uintptr_t spawner = SpawnerForAreaRule();
    if (!spawner) { Line("brood: no live spawner to build %s with; the swarmers stay", family); return 0; }
    unsigned made = 0;
    for (unsigned n = 0; n < count; ++n) {
        ds2::ExtraSpawnRule rule;
        rule.kind = family;
        rule.count = 1;
        rule.hasPosition = true;
        ds2_brood::Spot(at, n, count, rule.position);
        rule.arrival = ds2::ExtraArrival::Direct;
        if (DriveForcedSpawn(spawner, rule, donor)) ++made;
    }
    return made;
}

void ScanInner(DWORD now) {
    uint32_t sim = 0;
    if (!Read(base + kSimManagerRva, &sim, 4) || !sim) return;
    InterlockedIncrement(&scans);
    // the mothers: still there, and where
    for (auto& m : mothers) {
        if (!m.Used()) continue;
        if (ds2_brood::Expired(m, now, cfg.windowMs)) { m = ds2_brood::Mother{}; continue; }
        if (m.goneAt) continue;
        float pos[3]{};
        if (!SameMother(m)) { m.goneAt = now ? now : 1; continue; }
        if (Read(m.entity + kPos, pos, 12) && std::isfinite(pos[0]) && std::isfinite(pos[1]) && std::isfinite(pos[2])) {
            std::memcpy(m.pos, pos, sizeof(pos));
            m.havePos = true;
        }
    }
    for (auto& s : knownSwarmers) s.seen = false;
    const uint32_t swarmVtable = static_cast<uint32_t>(base + kSwarmVtableRva);
    std::vector<std::pair<uint32_t, int>> fresh;   // a new swarmer and its mother
    float firstPos[ds2_brood::kMaxMothers][3]{};
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vtable = 0;
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vtable, 4) && vtable == swarmVtable) {
                uint32_t guid0 = 0;
                Read(object + kGuid, &guid0, 4);
                bool known = false;
                for (auto& s : knownSwarmers)
                    if (s.entity == object && s.guid0 == guid0) { s.seen = known = true; break; }
                if (!known) {
                    bool authored = false;
                    for (const auto& s : spawnerSwarmers)
                        if (s.entity == object && s.guid0 == guid0) { authored = true; break; }
                    knownSwarmers.push_back({object, guid0, true});
                    float pos[3]{};
                    if (baseline && !authored && Read(object + kPos, pos, 12) && std::isfinite(pos[0])) {
                        const int mother = ds2_brood::MotherOf(mothers, ds2_brood::kMaxMothers, pos, cfg.radius, now, cfg.windowMs);
                        if (mother >= 0) {
                            if (!mothers[mother].firstAt) std::memcpy(firstPos[mother], pos, sizeof(pos));
                            fresh.emplace_back(object, mother);
                        }
                    }
                }
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
    knownSwarmers.erase(std::remove_if(knownSwarmers.begin(), knownSwarmers.end(), [](const Swarmer& s) { return !s.seen; }), knownSwarmers.end());
    spawnerSwarmers.clear();
    baseline = true;
    for (const auto& f : fresh) {
        ds2_brood::Mother& m = mothers[f.second];
        if (m.kind == ds2_brood::Kind::Undecided) {
            m.firstAt = now ? now : 1;
            m.kind = ds2_brood::Decide(cfg, rng.Percent(), rng.Percent());
            InterlockedIncrement(&broods);
            if (m.kind != ds2_brood::Kind::Swarm) {
                m.made = SpawnBrood(m.kind, firstPos[f.second]);
                m.spawned = true;
                InterlockedExchangeAdd(&replacementsMade, static_cast<LONG>(m.made));
                if (m.made) InterlockedIncrement(&broodsReplaced);
                else InterlockedIncrement(&spawnMisses);
                Line("brood: Pregnant %08X burst at (%.1f %.1f %.1f): %u of %u %s made instead of her swarmers%s", m.entity, firstPos[f.second][0],
                     firstPos[f.second][1], firstPos[f.second][2], m.made, ds2_brood::CountFor(cfg, m.kind), ds2_brood::KindName(m.kind),
                     m.made ? "" : " (none: the swarmers stay)");
                if (!m.made) m.kind = ds2_brood::Kind::Swarm;
            } else {
                Line("brood: Pregnant %08X burst: swarmers as usual (chance %u%%)", m.entity, cfg.chance);
            }
        }
        if (ds2_brood::Replaces(m.kind)) {
            if (KillSwarmer(f.first)) { ++m.killed; InterlockedIncrement(&swarmersKilled); }
        }
    }
}
int Filter(unsigned code) {
    if (InterlockedIncrement(&faults) <= 5) survival_rt::Event("brood: FAULT %08X in the scan; caught", code);
    return EXCEPTION_EXECUTE_HANDLER;
}
__declspec(noinline) void ScanGuarded(DWORD now) {
    __try {
        ScanInner(now);
    } __except (Filter(GetExceptionCode())) {
    }
}
// DrainDeferredRepeats, game thread.
void Tick() {
    if (!installed || CoopClient()) return;
    const DWORD now = GetTickCount();
    if (now - scanAt < kScanMs) return;
    scanAt = now;
    if (InterlockedCompareExchange(&faults, 0, 0) >= 5) return;   // something is wrong with the walk: leave the game alone
    ScanGuarded(now);
}
// The level's streams went: every pointer is stale.
void Reset() {
    for (auto& m : mothers) m = ds2_brood::Mother{};
    knownSwarmers.clear();
    spawnerSwarmers.clear();
    baseline = false;
}

void Install(FILE* log, const std::string& ini) {
    cfg = ds2_brood::Make(ConfigInt(ini, "DS2Randomizer", "PregnantBroodChance", 25, 0, 100), ConfigInt(ini, "DS2Randomizer", "PregnantBroodLurkerShare", 40, 0, 100),
                          ConfigInt(ini, "DS2Randomizer", "PregnantBroodLurkers", 2, 1, 6), ConfigInt(ini, "DS2Randomizer", "PregnantBroodPack", 4, 1, 8),
                          ConfigInt(ini, "DS2Randomizer", "PregnantBroodCrawlerShare", 30, 0, 100), ConfigInt(ini, "DS2Randomizer", "PregnantBroodCrawlers", 3, 1, 8));
    enabled = cfg.chance > 0;
    // The replacements are forced donors: the selection hook and the extra-spawn path must be in.
    installed = enabled && selectionHook && extraSpawnsEnabled;
    rng.Seed(GetTickCount() ^ 0xB5007u);
    std::fprintf(log, "pregnant brood %s: chance=%u%% lurker_share=%u%% crawler_share=%u%% pack_share=%u%% lurkers=%u crawlers=%u pack=%u radius=%.1fm%s\n",
                 installed ? "on" : "off", cfg.chance, cfg.lurkerShare, cfg.crawlerShare, 100u - cfg.lurkerShare - cfg.crawlerShare, cfg.lurkers, cfg.crawlers, cfg.pack,
                 cfg.radius,
                 !enabled ? " ([DS2Randomizer] PregnantBroodChance=0)" : !installed ? " (needs the selection hook and extra spawns: see the lines above)" : "");
}
void WriteDiagnostics(FILE* log) {
    if (!installed) return;
    static LONG last = -1;
    const LONG now = mothersSeen + broods * 3 + broodsReplaced * 7 + replacementsMade * 11 + swarmersKilled * 13 + spawnMisses * 17 + faults * 19;
    if (now == last) return;
    last = now;
    std::fprintf(log, "pregnant brood pregnants_seen=%ld bursts=%ld replaced=%ld replacements_made=%ld swarmers_killed=%ld spawn_misses=%ld faults=%ld\n",
                 mothersSeen, broods, broodsReplaced, replacementsMade, swarmersKilled, spawnMisses, faults);
}
}  // namespace pregnant_brood
