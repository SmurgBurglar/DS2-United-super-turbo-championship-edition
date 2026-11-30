// Dead Space 2 United by Richard Hafer.
// Poison enemies ([Poison] in DS2Survival.ini): Percent of the enemies of a survival wave carry a
// poison cloud; this machine's Isaac within Meters of a living one loses DamagePerSecond health.
// Which enemies: decided by the enemy's GUID (+0x24) and Seed alone, so every machine picks the
// same ones without a message, each machine poisons its own Isaac. The enemies are found as the
// Phantom curse finds them (the simulation's buckets, every 250 ms; bosses never).
// The health: the Isaac's HealthComponent current (+0xE8) lowered directly, never below 1: the
// poison weakens, an enemy's hit finishes (a written 0 is no death the game knows of).
// (27.11. (12): no notice; off by default until poison enemies have a visible cloud.)
namespace poison {
bool enabled = false;
unsigned percent = 10, seed = 0;
// The curse MIASMA ([Curses] MiasmaPercent, 26.11.): while it runs, this share of the wave's
// enemies carries the cloud instead of [Poison] Percent (even with [Poison] Enabled=0).
unsigned miasmaPercent = 10;
bool Miasma() { return escalation::Share(survival_curses::kMiasma) > 0; }   // 0.191: its level's share
unsigned PercentNow() { return Miasma() ? static_cast<unsigned>(escalation::Share(survival_curses::kMiasma)) : (enabled ? percent : 0u); }
float meters = 3.0f, perSecond = 5.0f;
constexpr unsigned kMax = 64;
uint32_t enemies[kMax]{};
unsigned count = 0;
DWORD scanAt = 0, lastAt = 0, noticeAt = 0;
bool exposed = false;
volatile LONG ticksPoisoned = 0, chosenSeen = 0, faults = 0;
float dealt = 0.0f;
bool vfxProbe = false;                // [Poison] VfxProbe (below); 27.11. (12): [Poison] CloudProbe turns it on too
volatile bool pukerAlive = false;     // a living puker in the level (PukerScan, for the probe)
volatile LONG stasisEnergyNow = 0;   // this Isaac's stasis energy x10, for the probe
bool Chosen(uint32_t entity) {
    if (Miasma()) return escalation::Picked(entity, survival_curses::kMiasma);   // 0.191: each enemy, not each kind
    uint32_t guid[4]{};
    if (!Read(entity + 0x24, guid, sizeof(guid))) return false;
    uint32_t x = guid[0] ^ (guid[1] * 0x9E3779B1u) ^ (guid[2] * 0x85EBCA77u) ^ (guid[3] * 0xC2B2AE3Du) ^ (seed * 0x27D4EB2Fu);
    x ^= x >> 16; x *= 0x7FEB352Du; x ^= x >> 15; x *= 0x846CA68Bu; x ^= x >> 16;
    return x % 100u < PercentNow();
}
void Scan() {
    count = 0;
    uint32_t sim = 0;
    if (!Read(base + phasing::kSimRva, &sim, 4) || !sim) return;
    for (uint32_t b = 0; b < 4096 && count < kMax; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64 && count < kMax; ++guard) {
            uint32_t object = 0, vtable = 0;
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vtable, 4)) {
                const auto kind = bot_sense::KindOf(vtable);
                if (kind != coop_bot::EnemyKind::Unknown && kind != coop_bot::EnemyKind::Boss && !IsPlayerOrNecroEntity(object) && Chosen(object) &&
                    phasing::Alive(object))
                    enemies[count++] = object;
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
    InterlockedExchange(&chosenSeen, static_cast<LONG>(count));
}
// Every half second while the probe runs: is a puker alive (its vomit's effects are logged then).
void PukerScan(DWORD now) {
    static DWORD at = 0;
    if (now - at < 500) return;
    at = now;
    bool found = false;
    uint32_t sim = 0;
    if (Read(base + phasing::kSimRva, &sim, 4) && sim)
        for (uint32_t b = 0; b < 4096 && !found; ++b) {
            uint32_t node = 0;
            if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
            for (unsigned guard = 0; node && guard < 64 && !found; ++guard) {
                uint32_t object = 0, vtable = 0;
                if (Read(node + 0x40, &object, 4) && object && Read(object, &vtable, 4) && bot_sense::KindOf(vtable) == coop_bot::EnemyKind::Puker && phasing::Alive(object)) found = true;
                if (!Read(node + 0x34, &node, 4)) break;
            }
        }
    if (found != pukerAlive) gate::Event("poison cloud probe: %s", found ? "a puker is alive: other owners' effects are logged now" : "no puker alive");
    pukerAlive = found;
}
// Game thread, each tick.
void Tick(DWORD now) {
    if (vfxProbe) PukerScan(now);
    if (vfxProbe) {   // the stasis energy beside the probe's lines
        static DWORD energyAt = 0;
        if (now - energyAt >= 100) {
            energyAt = now;
            float energy = 0.0f;
            const uint32_t player = LocalCampaignPlayer();
            const uint32_t dhc = player ? mpmap::HealthComponent(player) : 0;
            if (dhc && Read(dhc + mpmap::kDhcEnergy, &energy, 4) && std::isfinite(energy)) InterlockedExchange(&stasisEnergyNow, static_cast<LONG>(energy * 10.0f));
        }
    }
    // 0.1.3.271: the campaign curse MIASMA acts outside the waves too
    const bool waveRuns = InterlockedCompareExchange(&survmusic::state, 0, 0) == 2 || (Miasma() && InterlockedCompareExchange(&escalation::campaigncurse::storyNow, 0, 0) != 0);   // 0.1.3.272: and its GAMEPLAY level there
    if (!PercentNow() || !waveRuns) { count = 0; exposed = false; lastAt = now; return; }
    if (now - scanAt >= 250) { scanAt = now; Scan(); }
    const DWORD dt = now - lastAt;   // game time: 0 in the pause, no damage then
    lastAt = now;
    const uint32_t isaac = LocalCampaignPlayer();
    turret::V3 me{};
    if (!isaac || !turret::Pos(isaac, me) || !count) { exposed = false; return; }
    bool close = false;
    for (unsigned i = 0; i < count && !close; ++i) {
        turret::V3 at{};
        if (!turret::Pos(enemies[i], at)) continue;
        const float dx = at.x - me.x, dy = at.y - me.y, dz = at.z - me.z;
        close = dx * dx + dy * dy + dz * dz <= meters * meters;
    }
    if (!close) { exposed = false; return; }
    // 27.11. (12): no "POISONED" notice any more (the user: removed until the enemies can be seen to be poisonous)

    exposed = true;
    if (!dt || dt > 500) return;   // the first tick near one, or a stall: no burst of damage
    const uint32_t hc = hits::FindHealthComponent(isaac);
    float health = 0.0f;
    if (!hc || !Read(hc + hits::kHealthCurrent, &health, 4) || !std::isfinite(health) || health <= 1.0f) return;
    const float lower = std::max(1.0f, health - perSecond * static_cast<float>(dt) / 1000.0f);
    if (WriteBytes(hc + hits::kHealthCurrent, &lower, 4)) {
        dealt += health - lower;
        InterlockedIncrement(&ticksPoisoned);
    } else {
        InterlockedIncrement(&faults);
    }
}
// The effect probe ([Poison] VfxProbe, 1 in this test build): to give the poisonous ones a glow
// as stasis gives its targets (each enemy kind's stasis effect, CMD_SetStasisLargeVFX /
// SmallVFX, spawned on it), its GUID is wanted. Every effect spawn passes 0x006A04A0
// (cdecl(out, &guid, owner+0xD0, bone 0xFFFF, 0, owner, n, template)); each new GUID spawned on an
// enemy is logged once (up to 150), with this Isaac's stasis energy at the time: the stasis
// effect is the one that comes as the energy drops.
safetyhook::MidHook vfxHook;
constexpr uint32_t kVfxSpawnRva = 0x2A04A0;
// sub esp,10h / mov eax,[esp+28h] / mov ecx,[esp+30h]
const unsigned char kVfxSpawnHead[] = {0x83, 0xEC, 0x10, 0x8B, 0x44, 0x24, 0x28, 0x8B, 0x4C, 0x24, 0x30};
uint32_t vfxSeen[400][2]{};
volatile LONG vfxSeenCount = 0, vfxSpawns = 0;
void OnVfxSpawnInner(safetyhook::Context& ctx) {
    InterlockedIncrement(&vfxSpawns);
    uint32_t args[8]{}, guid[4]{};
    if (!Read(static_cast<uint32_t>(ctx.esp) + 4, args, sizeof(args)) || !Read(args[1], guid, 16)) return;
    uint32_t owner = args[5], vtable = 0, kindVt = 0, caller = 0;
    if (!owner || !Read(owner, &vtable, 4)) return;
    Read(static_cast<uint32_t>(ctx.esp), &caller, 4);
    // this Isaac's own effects too (26.11.: the tutorial boxes are effects on him, owner Isaac +0x10)
    const uint32_t isaac = LocalCampaignPlayer();
    const bool onIsaac = isaac && (owner == isaac || owner - 0x10 == isaac);
    if (onIsaac) {
        owner = isaac;
        Read(isaac, &vtable, 4);
    } else {
        for (const uint32_t who : {owner, owner - 0x10})
            if (Read(who, &kindVt, 4) && bot_sense::KindOf(kindVt) != coop_bot::EnemyKind::Unknown) { vtable = kindVt; owner = who; break; }
        // 27.11. (12): the puker's vomit cloud is not spawned on the puker (the old probe saw only
        // its hit effect): while a puker lives, effects of any other owner are logged too (its
        // vomit's projectile among them), with the owner's class
        if (bot_sense::KindOf(vtable) == coop_bot::EnemyKind::Unknown && !pukerAlive) return;
    }
    const LONG n = InterlockedCompareExchange(&vfxSeenCount, 0, 0);
    for (LONG i = 0; i < n && i < 400; ++i)
        if (vfxSeen[i][0] == guid[0] && vfxSeen[i][1] == guid[3]) return;
    if (n >= 400) return;
    vfxSeen[n][0] = guid[0];
    vfxSeen[n][1] = guid[3];
    InterlockedIncrement(&vfxSeenCount);
    gate::Event("%s vfx probe: GUID %08X-%08X-%08X-%08X on %08X (vtable %08X, kind %d) bone %08X template %08X, from %08X, Isaac's stasis energy %.1f",
                onIsaac ? "isaac" : bot_sense::KindOf(vtable) == coop_bot::EnemyKind::Unknown ? "puker-time other" : bot_sense::KindOf(vtable) == coop_bot::EnemyKind::Puker ? "PUKER" : "poison", guid[0], guid[1], guid[2], guid[3], owner, vtable, static_cast<int>(bot_sense::KindOf(vtable)), args[3], args[7], caller,
                static_cast<float>(InterlockedCompareExchange(&stasisEnergyNow, 0, 0)) / 10.0f);
}
// The lower spawn (0x006A0430, cdecl(out, &guid, attach, bone, flags, &options), 84 callers; the
// HUD message spawns through it directly): attach is the owner +0xD0. Only Isaac's effects here
// (an enemy's come through 0x006A04A0 above), each GUID once with the caller.
safetyhook::MidHook vfxLowHook;
// mov eax,[esp+8] / cmp dword ptr [eax],0 / jne / cmp dword ptr [eax+4],0
const unsigned char kVfxLowHead[] = {0x8B, 0x44, 0x24, 0x08, 0x83, 0x38, 0x00, 0x75, 0x12, 0x83, 0x78, 0x04};
void OnVfxLowInner(safetyhook::Context& ctx) {
    uint32_t caller = 0, args[6]{}, guid[4]{};
    if (!Read(static_cast<uint32_t>(ctx.esp), &caller, 4) || !Read(static_cast<uint32_t>(ctx.esp) + 4, args, sizeof(args)) || !Read(args[1], guid, 16)) return;
    if (!(guid[0] | guid[1] | guid[2] | guid[3])) return;
    const uint32_t isaac = LocalCampaignPlayer();
    if (!isaac || (args[2] != isaac + 0xD0 && args[2] != isaac + 0x10 + 0xD0)) return;
    const LONG n = InterlockedCompareExchange(&vfxSeenCount, 0, 0);
    for (LONG i = 0; i < n && i < 400; ++i)
        if (vfxSeen[i][0] == guid[0] && vfxSeen[i][1] == guid[3]) return;
    if (n >= 400) return;
    vfxSeen[n][0] = guid[0];
    vfxSeen[n][1] = guid[3];
    InterlockedIncrement(&vfxSeenCount);
    gate::Event("isaac vfx probe (low): GUID %08X-%08X-%08X-%08X attach %08X bone %08X flags %08X from %08X", guid[0], guid[1], guid[2], guid[3], args[2], args[3], args[4],
                caller);
}
void OnVfxLow(safetyhook::Context& ctx) {
    __try {
        OnVfxLowInner(ctx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
    }
}
void OnVfxSpawn(safetyhook::Context& ctx) {
    __try {
        OnVfxSpawnInner(ctx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
    }
}
std::string settingsFile;
FILETIME settingsWritten{};
void ReadSettings(const std::string& file) {
    enabled = GetPrivateProfileIntA("Poison", "Enabled", 0, file.c_str()) != 0;   // 27.11. (12): off until they have a cloud to be seen by
    percent = std::min(100u, static_cast<unsigned>(GetPrivateProfileIntA("Poison", "Percent", 10, file.c_str())));
    seed = static_cast<unsigned>(GetPrivateProfileIntA("Poison", "Seed", 0, file.c_str()));
    miasmaPercent = std::min(100u, static_cast<unsigned>(GetPrivateProfileIntA("Curses", "MiasmaPercent", 10, file.c_str())));
    char text[32] = "";
    GetPrivateProfileStringA("Poison", "Meters", "3", text, sizeof(text), file.c_str());
    meters = static_cast<float>(std::atof(text));
    if (!std::isfinite(meters) || meters < 0.5f || meters > 20.0f) meters = 3.0f;
    GetPrivateProfileStringA("Poison", "DamagePerSecond", "5", text, sizeof(text), file.c_str());
    perSecond = static_cast<float>(std::atof(text));
    if (!std::isfinite(perSecond) || perSecond < 0.0f || perSecond > 100.0f) perSecond = 5.0f;
}
// As buffs::LiveReload: the poison settings again at the main menu or a loading screen.
DWORD reloadCheckedAt = 0;
bool reloadPending = false;
void LiveReload(DWORD now) {
    if (settingsFile.empty()) return;
    if (now - reloadCheckedAt >= 2000) {
        reloadCheckedAt = now;
        WIN32_FILE_ATTRIBUTE_DATA a{};
        if (GetFileAttributesExA(settingsFile.c_str(), GetFileExInfoStandard, &a) && CompareFileTime(&a.ftLastWriteTime, &settingsWritten) != 0) {
            settingsWritten = a.ftLastWriteTime;
            reloadPending = true;
        }
    }
    if (!reloadPending || LocalCampaignPlayer()) return;
    reloadPending = false;
    ReadSettings(settingsFile);
    gate::Event("poison: DS2Survival.ini read again (no Isaac in the world): enabled=%d percent=%u meters=%.1f damage_per_second=%.1f seed=%u", enabled ? 1 : 0, percent,
                meters, perSecond, seed);
}
void Install(FILE* log, const std::string& ini) {
    const size_t slash = ini.find_last_of("\\/");
    const std::string file = ds2coop::ConfigFile(slash == std::string::npos ? std::string() : ini.substr(0, slash + 1), "DS2Survival.ini");
    settingsFile = file;
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (GetFileAttributesExA(file.c_str(), GetFileExInfoStandard, &a)) settingsWritten = a.ftLastWriteTime;
    ReadSettings(file);
    vfxProbe = GetPrivateProfileIntA("Poison", "VfxProbe", 0, file.c_str()) != 0 || GetPrivateProfileIntA("Poison", "CloudProbe", 1, file.c_str()) != 0;
    if (vfxProbe) vfxProbe = hook_site::InstallMid(log, "effect spawns (poison vfx probe)", base + kVfxSpawnRva, kVfxSpawnHead, sizeof(kVfxSpawnHead), OnVfxSpawn, vfxHook);
    if (vfxProbe) hook_site::InstallMid(log, "effect spawns, the lower one (isaac vfx probe)", base + 0x2A0430, kVfxLowHead, sizeof(kVfxLowHead), OnVfxLow, vfxLowHook);
    std::fprintf(log, "poison enemies: enabled=%d percent=%u meters=%.1f damage_per_second=%.1f seed=%u (survival waves; never below 1 health)\n", enabled ? 1 : 0, percent,
                 meters, perSecond, seed);
}
void WriteDiagnostics(FILE* log) {
    static LONG last = -1;
    const LONG sum = ticksPoisoned / 30 + chosenSeen * 7 + faults * 11;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "poison chosen_enemies_now=%ld poisoned_ticks=%ld health_taken=%.0f faults=%ld\n", chosenSeen, ticksPoisoned, dealt, faults);
}
}  // namespace poison
