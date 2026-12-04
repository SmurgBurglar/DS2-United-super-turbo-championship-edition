// Dead Space 2 United by Richard Hafer.
// Pregnant::Update computes a burst joint and a clear position, then creates one Swarmer.
// These two sites identify the mother and the actual child even when there was no FuncSpawn.
// Defer all replacement spawning and placement to the observer's game-thread drain.
namespace pregnant_brood {
constexpr uint32_t kPregnantVtable = 0x176EFF8, kSwarmVtable = 0x17864F8;
constexpr uint32_t kBeforeSpawn = 0xC09621, kAfterSpawn = 0xC0967E, kSkipSpawn = 0xC098EA;
constexpr uint32_t kGuid = 0x24, kForward = 0xB0, kPosition = 0xC0, kSlotMs = 30000;
constexpr unsigned kMaxSpawnAttempts = 3;
ds2_brood::Settings cfg;
bool enabled = false, installed = false;
safetyhook::MidHook beforeHook, afterHook;
ds2_brood::Rng rng;

struct Actor {
    uint32_t entity = 0, vtable = 0;
    uint32_t guid[4]{};
};
bool Identify(uint32_t entity, Actor& out) {
    Actor actor;
    actor.entity = entity;
    if (!entity || !Read(entity, &actor.vtable, sizeof(actor.vtable)) || !Read(entity + kGuid, actor.guid, sizeof(actor.guid))) return false;
    out = actor;
    return true;
}
bool Same(const Actor& a, const Actor& b) {
    return a.entity && a.entity == b.entity && a.vtable == b.vtable && std::memcmp(a.guid, b.guid, sizeof(a.guid)) == 0;
}
bool Current(const Actor& actor) {
    Actor actual;
    return Identify(actor.entity, actual) && Same(actor, actual);
}
struct Brood {
    Actor mother, emerging;
    Actor swarmers[16]{};
    ds2_brood::Kind kind = ds2_brood::Kind::Undecided;
    float joint[3]{}, exit[3]{};
    uint32_t lastBurst = 0;
    uint32_t nextChild = 0, emergeAt = 0, moveAt = 0;
    unsigned swarmerCount = 0, wanted = 0, made = 0, attempts = 0;
};
Brood broods[ds2_brood::kMaxMothers]{};
volatile LONG bursts = 0, broodsReplaced = 0, replacementsMade = 0, swarmersKilled = 0, swarmersSkipped = 0;
volatile LONG spawnMisses = 0, faults = 0, lines = 0;

template<class... A> void Line(const char* format, A... args) {
    if (InterlockedIncrement(&lines) <= 240) survival_rt::Event(format, args...);
}

void OnNativeBurst(SafetyHookContext& ctx) {
    if (!installed || CoopClient()) return;
    Actor mother;
    if (!Identify(ctx.esi, mother) || mother.vtable != base + kPregnantVtable) return;
    const uint32_t now = survival_rt::SimMs();
    Brood* free = nullptr;
    for (auto& brood : broods) {
        if (brood.mother.entity && now - brood.lastBurst <= kSlotMs && Same(brood.mother, mother)) {
            brood.lastBurst = now;
            if (brood.made) {
                InterlockedIncrement(&swarmersSkipped);
                ctx.eip = base + kSkipSpawn;
            }
            return;
        }
        if (!free && (!brood.mother.entity || now - brood.lastBurst > kSlotMs)) free = &brood;
    }
    if (!free) return;
    float joint[3]{}, feet[3]{}, forward[3]{}, clear[3]{};
    // Stack points from GetBoneWorldPosition and FindSafeSpawningPos in the native burst.
    if (!Read(mother.entity + kPosition, feet, sizeof(feet)) || !ds2_brood::ValidPoint(feet)) {
        Line("brood: native burst %08X had no valid mother position; stock swarmers retained", mother.entity);
        return;
    }
    if (!Read(mother.entity + kForward, forward, sizeof(forward)) || !ds2_brood::ValidPoint(forward))
        std::memset(forward, 0, sizeof(forward));
    const bool haveJoint = Read(ctx.esp + 0x20, joint, sizeof(joint)) && ds2_brood::ValidPoint(joint) && ds2_brood::Dist2(joint, feet) <= 9.0f;
    if (!haveJoint) {
        joint[0] = feet[0] + 0.25f * forward[0];
        joint[1] = feet[1] + 0.65f;
        joint[2] = feet[2] + 0.25f * forward[2];
    }
    const bool haveClear = haveJoint && (ctx.ebx & 0xffu) && Read(ctx.esp + 0x30, clear, sizeof(clear)) && ds2_brood::ValidPoint(clear);
    Brood& brood = *free;
    brood = {};
    brood.mother = mother;
    brood.lastBurst = now;
    const unsigned chanceRoll = rng.Percent(), familyRoll = rng.Percent();
    brood.kind = ds2_brood::Decide(cfg, chanceRoll, familyRoll);
    brood.wanted = ds2_brood::CountFor(cfg, brood.kind);
    std::memcpy(brood.joint, joint, sizeof(joint));
    ds2_brood::ExitPoint(joint, feet, forward, clear, haveClear, brood.exit);
    brood.nextChild = now;
    InterlockedIncrement(&bursts);
    Line("brood: native burst %08X chance=%u%% kind=%s count=%u joint=(%.2f %.2f %.2f) %s", mother.entity, cfg.chance,
         ds2_brood::KindName(brood.kind), brood.wanted, joint[0], joint[1], joint[2], haveJoint ? "native" : "estimated");
}

void OnNativeChild(SafetyHookContext& ctx) {
    if (!installed || CoopClient()) return;
    Actor child;
    if (!Identify(ctx.eax, child) || child.vtable != base + kSwarmVtable) return;
    Actor mother;
    if (!Identify(ctx.esi, mother)) return;
    for (auto& brood : broods) {
        if (!Same(brood.mother, mother) || !ds2_brood::Replaces(brood.kind)) continue;
        if (brood.swarmerCount < std::size(brood.swarmers)) brood.swarmers[brood.swarmerCount++] = child;
        return;
    }
}

bool KillSwarmer(const Actor& child) {
    if (!Current(child)) return false;
    const uint32_t component = survival_rt::FindHealth(child.entity);
    uint32_t vtable = 0, slot = 0;
    if (!component || !Read(component, &vtable, 4) || !Read(vtable + survival_rt::kSetHealthSlot, &slot, 4) || slot != base + survival_rt::kSetHealth) return false;
    return survival_rt::SetHealthRaw(component, 0.0f);
}

void PlaceEmerging(Brood& brood, uint32_t now) {
    if (!brood.emerging.entity || now - brood.moveAt < 33) return;
    brood.moveAt = now;
    if (!Current(brood.emerging) || survival_rt::HealthOf(brood.emerging.entity) == 0.0f) { brood.emerging = {}; return; }
    ds2::ExtraSpawnRule rule;
    rule.hasPosition = true;
    const uint32_t elapsed = now - brood.emergeAt;
    ds2_brood::EmergePoint(brood.joint, brood.exit, elapsed, rule.position);
    if (!ApplyPlacement(brood.emerging.entity, rule) || elapsed >= ds2_brood::kEmergeMs) brood.emerging = {};
}

// A null result means that a replacement was created.
const char* SpawnChild(Brood& brood, uint32_t now) {
    size_t donor = SIZE_MAX;
    const char* family = nullptr;
    for (int attempt = 0; donor == SIZE_MAX; ++attempt) {
        family = ds2_brood::DonorKind(brood.kind, attempt);
        if (!family) break;
        donor = DonorForKind(family);
    }
    if (donor == SIZE_MAX) return "no donor";
    const uintptr_t spawner = SpawnerForAreaRule();
    if (!spawner) return "no live spawner";
    ds2::ExtraSpawnRule rule;
    rule.kind = family;
    rule.count = 1;
    rule.hasPosition = true;
    std::memcpy(rule.position, brood.joint, sizeof(rule.position));
    rule.arrival = ds2::ExtraArrival::Direct;
    if (!DriveForcedSpawn(spawner, rule, donor)) return "spawner rejected donor";
    Identify(lastCreatedActor, brood.emerging);
    brood.emergeAt = brood.moveAt = now;
    if (++brood.made == 1) InterlockedIncrement(&broodsReplaced);
    InterlockedIncrement(&replacementsMade);
    Line("brood: Pregnant %08X emerging %s %u/%u actor=%08X", brood.mother.entity, family, brood.made, brood.wanted, lastCreatedActor);
    return nullptr;
}
void TickInner() {
    const uint32_t now = survival_rt::SimMs();
    for (auto& brood : broods) {
        if (!brood.mother.entity || !ds2_brood::Replaces(brood.kind) || now - brood.lastBurst > kSlotMs) continue;
        PlaceEmerging(brood, now);
        if (brood.made < brood.wanted && static_cast<int32_t>(now - brood.nextChild) >= 0) {
            if (const char* failure = SpawnChild(brood, now); !failure) {
                brood.attempts = 0;
                brood.nextChild = now + ds2_brood::kBetweenChildrenMs;
            } else if (++brood.attempts < kMaxSpawnAttempts) {
                brood.nextChild = now + 250;
            } else {
                InterlockedIncrement(&spawnMisses);
                Line("brood: Pregnant %08X spawn failed after %u attempts (%s %u/%u, %s); remaining native swarmers %s",
                     brood.mother.entity, brood.attempts, ds2_brood::KindName(brood.kind), brood.made, brood.wanted, failure,
                     brood.made ? "suppressed" : "retained");
                if (!brood.made) brood.kind = ds2_brood::Kind::Swarm;
                brood.wanted = brood.made;
            }
        }
        if (brood.made && brood.swarmerCount) {
            for (unsigned i = 0; i < brood.swarmerCount; ++i)
                if (KillSwarmer(brood.swarmers[i])) InterlockedIncrement(&swarmersKilled);
            brood.swarmerCount = 0;
        }
    }
}
int Filter(unsigned code) {
    if (InterlockedIncrement(&faults) <= 5) survival_rt::Event("brood: FAULT %08X in the emergence queue", code);
    return EXCEPTION_EXECUTE_HANDLER;
}
void Tick() {
    if (!installed || moreEnemiesInside || CoopClient() || InterlockedCompareExchange(&faults, 0, 0) >= 5) return;
    __try { TickInner(); } __except (Filter(GetExceptionCode())) {}
}
void Reset() {
    for (auto& brood : broods) brood = {};
}

void Configure(const std::string& ini) {
    cfg = ds2_brood::Make(ConfigInt(ini, "DS2Randomizer", "PregnantBroodChance", 25, 0, 100), ConfigInt(ini, "DS2Randomizer", "PregnantBroodLurkerShare", 40, 0, 100),
                         ConfigInt(ini, "DS2Randomizer", "PregnantBroodLurkers", 2, 1, 6), ConfigInt(ini, "DS2Randomizer", "PregnantBroodPack", 4, 1, 8),
                         ConfigInt(ini, "DS2Randomizer", "PregnantBroodCrawlerShare", 30, 0, 100), ConfigInt(ini, "DS2Randomizer", "PregnantBroodCrawlers", 3, 1, 8));
    enabled = cfg.chance > 0;
}
void Install(FILE* log) {
    static const unsigned char kBefore[] = {0x8B, 0x54, 0x24, 0x1C, 0x8B, 0x1D, 0xA0, 0xC0, 0x01, 0x02};
    static const unsigned char kAfter[] = {0x8B, 0xD8, 0x85, 0xDB, 0x0F, 0x84, 0x62, 0x02, 0x00, 0x00};
    installed = enabled && selectionHook && moreEnemiesHook &&
                hook_site::InstallMid(log, "pregnant native child", base + kAfterSpawn, kAfter, sizeof(kAfter), OnNativeChild, afterHook) &&
                hook_site::InstallMid(log, "pregnant native burst", base + kBeforeSpawn, kBefore, sizeof(kBefore), OnNativeBurst, beforeHook);
    rng.Seed(GetTickCount() ^ 0xB5007u);
    std::fprintf(log, "pregnant brood %s: native burst, chance=%u%% lurker_share=%u%% crawler_share=%u%% pack_share=%u%% lurkers=%u crawlers=%u pack=%u%s\n",
                 installed ? "on" : "off", cfg.chance, cfg.lurkerShare, cfg.crawlerShare, 100u - cfg.lurkerShare - cfg.crawlerShare,
                 cfg.lurkers, cfg.crawlers, cfg.pack, installed && !extraSpawnsEnabled ? " (independent of ExtraSpawns=0)" : "");
}
void WriteDiagnostics(FILE* log) {
    if (!installed) return;
    static LONG last = -1;
    const LONG now = bursts + broodsReplaced * 3 + replacementsMade * 5 + swarmersKilled * 7 + swarmersSkipped * 11 + spawnMisses * 13 + faults * 17;
    if (now == last) return;
    last = now;
    std::fprintf(log, "pregnant brood bursts=%ld replaced=%ld replacements_made=%ld swarmers_killed=%ld swarmers_skipped=%ld spawn_misses=%ld faults=%ld\n",
                 bursts, broodsReplaced, replacementsMade, swarmersKilled, swarmersSkipped, spawnMisses, faults);
}
}  // namespace pregnant_brood
