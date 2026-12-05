// Dead Space 2 United by Richard Hafer.
// Weapon and suit stats ([PlayerStats], and the four per-gun tables [WeaponClip], [WeaponDamage],
// [WeaponReload], [WeaponFireRate]). The offsets come from the Dead Space 2 v1.2 Cheat Engine
// table (Paul44) and agree with what the plugin already knew:
//   gun object   +0x39C rounds in the magazine, +0x3E4 magazine size (both whole numbers),
//                +0x3E8 damage multiplier, +0x3F0 reload speed multiplier, +0x320 the fire
//                rate value (the table's "Increased Fire Speed" writes 0.1, so smaller = faster)
//   health comp. +0xE4 max / +0xE8 health, +0xF4 max / +0xF0 stasis energy (GetDHC, 0xAB8D80)
//   PlayerAir    [player+0xFC0]-0x10: +0x70 max, +0x74 left
// The game owns these and writes some of them again (a weapon switch or an upgrade recalculates
// a gun, a suit change its maxima), so a stat is not set once: four times a second every stat
// is looked at, the game's own value is remembered as its base and base x factor is written if
// it is not there (ds2::statStep keeps the factor from compounding).
// Only the local player's own guns and suit are changed; game thread only (the more-enemies tick).
//
// Co-op (coop_stats_sync.h): the host decides. A partner gets the host's settings from its co-op
// plugin (DS2Stats_UseHost) and uses them in place of its own while connected; with no fresh copy
// from the host (an older host, a host without the plugin) a partner changes nothing. Solo and
// on the host it is this file's own settings. Because the settings in use can change mid-game
// (a join, a leave), a stat going back to 100 puts the game's own value back once.

namespace stats {
ds2::StatSettings cfg;
SRWLOCK ownLock = SRWLOCK_INIT;
std::string statsIni;
settings_ini::Watch statsWatch;
std::atomic<bool> statsReady{false};
constexpr uint32_t kWeaponInventory = 0xC04, kInventoryEntries = 4, kInventorySize = 8, kInventoryEntry = 0xC;
constexpr uint32_t kGunLoaded = 0x39C, kGunCapacity = 0x3E4, kGunDamage = 0x3E8, kGunReload = 0x3F0, kGunFire = 0x320;
constexpr uint32_t kGetHealthRva = 0xAB8D80;
constexpr uint32_t kHealthMax = 0xE4, kHealthNow = 0xE8, kStasisNow = 0xF0, kStasisMax = 0xF4;
constexpr uint32_t kPlayerAirRef = 0xFC0, kAirMax = 0x70, kAirLeft = 0x74;
// Gun vtables by the progression feature's kind order (ds2::kStatGunKeys).
int GunKindByVtableRva(uint32_t rva) {
    static constexpr struct { uint32_t rva; int gun; } kVtables[] = {
        {0x17515D8, 0}, {0x1751A00, 1}, {0x17511B8, 2}, {0x1753520, 3}, {0x1752CE0, 4}, {0x1752580, 5},
        {0x1753948, 6}, {0x1750D98, 7}, {0x1753100, 8}, {0x174C9A0, 8}, {0x1778A78, 9}, {0x1773780, 10},
    };
    for (const auto& v : kVtables) if (v.rva == rva) return v.gun;
    return -1;
}

struct GunTrack {
    int kind = -1;
    ds2::IntTrack clip;
    ds2::StatTrack damage, reload, fire;
    DWORD seen = 0;
};
std::map<uint32_t, GunTrack> guns;
ds2::StatTrack healthMax, stasisMax, airMax;
uint32_t lastPlayer = 0;
DWORD lastPoll = 0;
// The host's settings on a partner (DS2Stats_UseHost), and which settings were used last.
ds2::StatSettings hostCfg;
volatile LONG hostAt = 0;
SRWLOCK hostLock = SRWLOCK_INIT;
bool anyWritten = false;      // something of ours stands in the game: a switch to "nothing" must undo it
int lastSource = -1;          // 0 own, 1 the host's, 2 none (a partner without the host's)
ds2::StatSettings lastUsed;
volatile LONG gunWrites = 0, suitWrites = 0, skipped = 0, faults = 0;
char lines[64][260]{};   // "stats gun" lines (one per gun object) and the rest, to DS2Randomizer.log
volatile LONG lineCount = 0, lineFlushed = 0;

void Say(const char* format, ...) {
    const LONG slot = InterlockedIncrement(&lineCount) - 1;
    if (slot < 0 || slot >= static_cast<LONG>(std::size(lines))) return;
    va_list args;
    va_start(args, format);
    std::vsnprintf(lines[slot], sizeof(lines[slot]), format, args);
    va_end(args);
}

__declspec(noinline) uint32_t DhcOf(uint32_t entity) {   // GetDHC, thiscall(entity)
    __try {
        return reinterpret_cast<uint32_t(__thiscall*)(uint32_t)>(base + kGetHealthRva)(entity);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
        return 0;
    }
}

bool PlausibleFloat(float v, float lo, float hi) { return std::isfinite(v) && v >= lo && v <= hi; }

// One line per gun object: its kind, the fields Player Stats scales, its entity GUID (+0x24: the DLC
// variants share their gun's class, this tells them apart) and its weapon class flags (the component
// Gun::GetBonusDamageModifier 0x00DBA1D0 reads, which picks the suit bonus field).
void LogGun(uint32_t gun, int kind, bool readCap, int capacity, int loaded, bool readFloats, float damage, float reload, float fire) {
    uint32_t id[4]{};
    Read(gun + 0x24, id, sizeof(id));
    uint32_t table = 0, kinds = 0, component = 0, flags = 0;
    uint8_t slot = 0, index = 0;
    const bool flagsRead = Read(gun + 0x48, &table, 4) && table && Read(gun + 0x44, &kinds, 4) && Read(base + 0x1CAB75A, &index, 1) &&
                           Read(kinds + index + 0xC, &slot, 1) && Read(table + slot * 4u, &component, 4) && component && Read(component + 0x24, &flags, 4);
    Say("stats gun %s %08X: magazine %d, loaded %d, damage %.3f, reload %.3f, fire %.3f, id %08X-%08X-%08X-%08X, class flags %08X%s", ds2::kStatGunKeys[kind], gun,
        readCap ? capacity : -1, readCap ? loaded : -1, readFloats ? damage : -1.0f, readFloats ? reload : -1.0f, readFloats ? fire : -1.0f, id[0], id[1], id[2], id[3],
        flags, flagsRead ? "" : " (unread)");
}
// With Player Stats off: the same lines, read only, once a second (for the per-variant entries).
std::map<uint32_t, int> censused;
DWORD censusAt = 0;
uint32_t censusPlayer = 0;
void GunCensus(uint32_t player, DWORD now) {
    if (now - censusAt < 1000) return;
    censusAt = now;
    if (player != censusPlayer) { censusPlayer = player; censused.clear(); }
    uint32_t entries = 0, size = 0;
    if (!Read(player + kWeaponInventory + kInventoryEntries, &entries, 4) || !entries || !Read(player + kWeaponInventory + kInventorySize, &size, 4)) return;
    for (uint32_t i = 0; i < size && i < 8; ++i) {
        uint32_t ref = 0, vtable = 0;
        if (!Read(entries + i * kInventoryEntry + 4, &ref, 4) || ref < 0x10010 || !Read(ref - 0x10, &vtable, 4)) continue;
        const int kind = GunKindByVtableRva(vtable - static_cast<uint32_t>(base));
        const uint32_t gun = ref - 0x10;
        if (kind < 0 || censused.count(gun)) continue;
        censused[gun] = kind;
        int capacity = 0, loaded = 0;
        float damage = 0.0f, reload = 0.0f, fire = 0.0f;
        const bool readCap = Read(gun + kGunCapacity, &capacity, 4) && Read(gun + kGunLoaded, &loaded, 4);
        const bool readFloats = Read(gun + kGunDamage, &damage, 4) && Read(gun + kGunReload, &reload, 4) && Read(gun + kGunFire, &fire, 4);
        LogGun(gun, kind, readCap, capacity, loaded, readFloats, damage, reload, fire);
    }
}

void GunsTick(uint32_t player, DWORD now, const ds2::StatSettings& use) {
    uint32_t entries = 0, size = 0;
    if (!Read(player + kWeaponInventory + kInventoryEntries, &entries, 4) || !entries ||
        !Read(player + kWeaponInventory + kInventorySize, &size, 4)) return;
    for (uint32_t i = 0; i < size && i < 8; ++i) {
        uint32_t ref = 0, vtable = 0;
        if (!Read(entries + i * kInventoryEntry + 4, &ref, 4) || ref < 0x10010 || !Read(ref - 0x10, &vtable, 4)) continue;
        const int kind = GunKindByVtableRva(vtable - static_cast<uint32_t>(base));
        if (kind < 0) continue;
        const uint32_t gun = ref - 0x10;
        auto found = guns.find(gun);
        const bool first = found == guns.end();
        GunTrack& track = first ? guns[gun] : found->second;
        track.kind = kind;
        track.seen = now;
        int capacity = 0, loaded = 0;
        float damage = 0.0f, reload = 0.0f, fire = 0.0f;
        const bool readCap = Read(gun + kGunCapacity, &capacity, 4) && Read(gun + kGunLoaded, &loaded, 4);
        const bool readFloats = Read(gun + kGunDamage, &damage, 4) && Read(gun + kGunReload, &reload, 4) && Read(gun + kGunFire, &fire, 4);
        if (first) LogGun(gun, kind, readCap, capacity, loaded, readFloats, damage, reload, fire);   // once per gun: what its fields held
        if (readCap && capacity > 0 && capacity <= 100000) {
            int out = 0;
            if (ds2::statStepInt(track.clip, capacity, ds2::statFactor(ds2::StatClip, ds2::gunPercent(use, ds2::StatClip, kind)), 1, 9999, out) &&
                WriteBytes(gun + kGunCapacity, &out, 4)) {
                anyWritten = true;
                // the rounds in the magazine follow the size: a bigger one comes filled by the difference
                const int now2 = out > capacity ? (std::min)(loaded + (out - capacity), out) : (std::min)(loaded, out);
                if (now2 != loaded) WriteBytes(gun + kGunLoaded, &now2, 4);
                InterlockedIncrement(&gunWrites);
            }
        }
        if (!readFloats) continue;
        struct Field { uint32_t offset; float value; ds2::StatTrack* track; int stat; float lo, hi; };
        const Field fields[] = {
            {kGunDamage, damage, &track.damage, ds2::StatDamage, 0.01f, 1000.0f},
            {kGunReload, reload, &track.reload, ds2::StatReload, 0.01f, 1000.0f},
            {kGunFire, fire, &track.fire, ds2::StatFire, 0.001f, 100.0f},
        };
        for (const Field& f : fields) {
            const int percent = ds2::gunPercent(use, f.stat, kind);
            // at 100 only a value of ours is put back (a switch of settings); otherwise left alone
            if (percent == 100 && !f.track->have) continue;
            if (!PlausibleFloat(f.value, 0.0001f, 10000.0f)) {   // a field that holds 0 or rubbish is left alone (the log line above shows it)
                if (first) InterlockedIncrement(&skipped);
                continue;
            }
            float out = 0.0f;
            if (ds2::statStep(*f.track, f.value, ds2::statFactor(f.stat, percent), f.lo, f.hi, out) && WriteBytes(gun + f.offset, &out, 4)) {
                InterlockedIncrement(&gunWrites);
                anyWritten = true;
            }
        }
    }
    // a gun that is no longer carried (dropped, a new level) is forgotten
    for (auto it = guns.begin(); it != guns.end();) it = it->second.seen == now ? std::next(it) : guns.erase(it);
}

// One suit stat: the maximum scaled, and the amount held moved along with it (a bigger maximum
// comes filled by the difference, a smaller one cuts what is over it). With `needsHeld` an
// empty one stays empty (health: a dead player is not revived by a bigger maximum).
void SuitStat(const char* name, uint32_t maxAddress, uint32_t heldAddress, ds2::StatTrack& track, int percent,
              float lo, float hi, bool needsHeld) {
    if (percent == 100 && !track.have) return;   // at 100 only a value of ours is put back
    float max = 0.0f, held = 0.0f;
    if (!Read(maxAddress, &max, 4) || !Read(heldAddress, &held, 4) || !PlausibleFloat(max, lo, hi) || !PlausibleFloat(held, 0.0f, 1.0e6f)) return;
    float out = 0.0f;
    if (!ds2::statStep(track, max, ds2::statFactor(ds2::StatClip, percent), lo, hi, out) || !WriteBytes(maxAddress, &out, 4)) return;
    anyWritten = true;
    float now = held;
    if (!(needsHeld && held <= 0.0f)) now = out > max ? (std::min)(held + (out - max), out) : (std::min)(held, out);
    if (now != held) WriteBytes(heldAddress, &now, 4);
    if (InterlockedIncrement(&suitWrites) <= 12) Say("stats suit %s: maximum %.1f -> %.1f, held %.1f -> %.1f", name, max, out, held, now);
}

void SuitTick(uint32_t player, const ds2::StatSettings& use) {
    if (use.suitHealth != 100 || use.suitStasis != 100 || healthMax.have || stasisMax.have) {
        const uint32_t dhc = DhcOf(player);
        if (dhc && dhc > 0x10000) {
            SuitStat("health", dhc + kHealthMax, dhc + kHealthNow, healthMax, use.suitHealth, 1.0f, 100000.0f, true);
            SuitStat("stasis", dhc + kStasisMax, dhc + kStasisNow, stasisMax, use.suitStasis, 1.0f, 100000.0f, false);
        }
    }
    if (use.suitAir != 100 || airMax.have) {
        uint32_t ref = 0;
        if (Read(player + kPlayerAirRef, &ref, 4) && ref >= 0x10010) {
            const uint32_t air = ref - 0x10;
            SuitStat("air", air + kAirMax, air + kAirLeft, airMax, use.suitAir, 5.0f, 36000.0f, false);
        }
    }
}

// The settings in use now: our own solo and on the host; on a partner the host's while a fresh
// copy is there, else none at all (the host decides, and a host that sends nothing has none).
const ds2::StatSettings& InUse(DWORD now, int& source) {
    static const ds2::StatSettings kNone{};
    static ds2::StatSettings hostCopy;
    if (!CoopClient()) { source = 0; return cfg; }
    const DWORD at = static_cast<DWORD>(InterlockedCompareExchange(&hostAt, 0, 0));
    if (at && now - at < coop_stats_sync::kHostFreshMs) {
        AcquireSRWLockShared(&hostLock);
        hostCopy = hostCfg;
        ReleaseSRWLockShared(&hostLock);
        source = 1;
        return hostCopy;
    }
    source = 2;
    return kNone;
}
// DS2Stats_UseHost (any thread): the host's settings, null to forget them.
void UseHost(const void* wire, int size) {
    if (!wire || size != static_cast<int>(sizeof(coop_stats_sync::Wire))) { InterlockedExchange(&hostAt, 0); return; }
    coop_stats_sync::Wire w;
    std::memcpy(&w, wire, sizeof(w));
    ds2::StatSettings s;
    if (!coop_stats_sync::Unpack(w, s)) return;
    AcquireSRWLockExclusive(&hostLock);
    hostCfg = s;
    ReleaseSRWLockExclusive(&hostLock);
    const DWORD now = GetTickCount();
    InterlockedExchange(&hostAt, static_cast<LONG>(now ? now : 1));
}

void ReadSettings(const std::string& ini);

// Game thread, from the more-enemies drain, four times a second.
void Tick() {
    if (!statsReady.load(std::memory_order_acquire)) return;
    const DWORD now = GetTickCount();
    if (statsWatch.Changed(statsIni.c_str(), now)) ReadSettings(statsIni);
    int source = 0;
    const ds2::StatSettings& use = InUse(now, source);
    const bool active = ds2::statsActive(use);
    if (source != lastSource || !coop_stats_sync::Same(use, lastUsed)) {
        static const char* const kSource[] = {"this PC's [PlayerStats]", "the host's", "none (a partner whose host sent none)"};
        const std::string summary = coop_stats_sync::Summary(use);
        Say("stats now use %s: %s", kSource[source], summary.empty() ? "nothing changed (all at 100 or off)" : summary.c_str());
        lastSource = source;
        lastUsed = use;
    }
    if (!active && !anyWritten) {
        float position[3]{}, forward[3]{};
        const uint32_t player = placement::PlayerTransform(position, forward) ? static_cast<uint32_t>(InterlockedCompareExchange(&placement::playerObject, 0, 0)) : 0;
        if (player) GunCensus(player, now);
        return;
    }
    if (now - lastPoll < 250) return;
    lastPoll = now;
    float position[3]{}, forward[3]{};
    if (!placement::PlayerTransform(position, forward)) return;
    const uint32_t player = static_cast<uint32_t>(InterlockedCompareExchange(&placement::playerObject, 0, 0));
    if (!player) return;
    if (player != lastPlayer) {   // a new level or a checkpoint restart built a new player: nothing is known of it
        lastPlayer = player;
        guns.clear();
        healthMax = airMax = stasisMax = ds2::StatTrack{};
    }
    GunsTick(player, now, use);
    SuitTick(player, use);
    // switched to nothing: everything of ours was put back this pass, so start from the game's values
    if (!active) {
        guns.clear();
        healthMax = airMax = stasisMax = ds2::StatTrack{};
        anyWritten = false;
    }
}

void ReadSettings(const std::string& ini) {
    ds2::StatSettings next;
    next.enabled = ConfigInt(ini, "PlayerStats", "Enabled", 0, 0, 1) != 0;
    static const char* const kAllKeys[ds2::StatGunStats] = {"WeaponClip", "WeaponDamage", "WeaponReload", "WeaponFireRate"};
    for (int stat = 0; stat < ds2::StatGunStats; ++stat) {
        next.allGuns[stat] = ConfigInt(ini, "PlayerStats", kAllKeys[stat], 100, 10, 1000);
        for (int gun = 0; gun < ds2::kStatGuns; ++gun)
            next.perGun[stat][gun] = ConfigInt(ini, kAllKeys[stat], ds2::kStatGunKeys[gun], -1, -1, 1000);
    }
    next.suitHealth = ConfigInt(ini, "PlayerStats", "SuitHealth", 100, 10, 1000);
    next.suitStasis = ConfigInt(ini, "PlayerStats", "SuitStasis", 100, 10, 1000);
    next.suitAir = ConfigInt(ini, "PlayerStats", "SuitAir", 100, 10, 1000);
    AcquireSRWLockExclusive(&ownLock);
    cfg = next;
    ReleaseSRWLockExclusive(&ownLock);
}

coop_stats_sync::Wire OwnWire() {
    AcquireSRWLockShared(&ownLock);
    const auto wire = coop_stats_sync::Pack(cfg);
    ReleaseSRWLockShared(&ownLock);
    return wire;
}

void Install(FILE* log, const std::string& ini) {
    statsIni = ini;
    statsWatch.Start(ini.c_str());
    ReadSettings(ini);
    std::fprintf(log, "player_stats enabled=%d active=%d guns clip=%d%% damage=%d%% reload=%d%% fire_rate=%d%% suit health=%d%% stasis=%d%% air=%d%%\n",
                 cfg.enabled ? 1 : 0, ds2::statsActive(cfg) ? 1 : 0, cfg.allGuns[ds2::StatClip], cfg.allGuns[ds2::StatDamage],
                 cfg.allGuns[ds2::StatReload], cfg.allGuns[ds2::StatFire], cfg.suitHealth, cfg.suitStasis, cfg.suitAir);
    statsReady.store(true, std::memory_order_release);
}

void WriteDiagnostics(FILE* log) {
    const LONG ready = (std::min)(static_cast<LONG>(lineCount), static_cast<LONG>(std::size(lines)));
    while (lineFlushed < ready) {
        std::fprintf(log, "%s\n", lines[lineFlushed]);
        InterlockedIncrement(&lineFlushed);
    }
    std::fflush(log);
    static LONG lastTotal = -1;
    const LONG total = static_cast<LONG>(gunWrites) + suitWrites + skipped + faults;
    if ((cfg.enabled || lastSource == 1) && total != lastTotal) {
        std::fprintf(log, "player_stats gun_writes=%ld suit_writes=%ld implausible_fields=%ld faults=%ld\n", gunWrites, suitWrites, skipped, faults);
        lastTotal = total;
    }
}
}  // namespace stats
