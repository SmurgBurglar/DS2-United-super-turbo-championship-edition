// Dead Space 2 United by Richard Hafer.
// 0.1.3.347: the kinesis hit machinery the mine pull reuses (hitmsg's template, superk's CallHit and
// JointOf) is defined further down runtime_coop_buffs.inc; forward declarations so this file, which
// buffs.inc includes at line 57, can call it. Same signatures as the definitions below.
namespace hitmsg { const unsigned char* Template(); }
namespace superk { __declspec(noinline) int CallHit(uint32_t npc, uint32_t component, uint32_t dd); __declspec(noinline) int JointOf(uint32_t entity, uint32_t zone); }
// Line Gun bench Special upgrade (0.1.3.329; runtime_rig_special.inc appends the cell): once it is
// filled in single-player story, glowing dots link each placed Line Gun mine to its nearest other
// mine, so a laid line reads as one laser ([Loadout] LineGunMineLasers).
// 0.1.3.390: two linked mines make a damage wall between them, three or more a damage field over the
// floor between them (src/linegun_field.h), and the Duration nodes make every mine last longer.
// The class of a placed mine is read off the Line Gun itself (0.1.3.332): its alt fire keeps the object
// it just fired at gun+0x374. The class is saved to DS2LineGunMine.txt next to DS2United.ini ("v2 <rva>")
// and reused from then on. The global list of placed mines the Detonator reads (base+0x1C976B8,
// 64 slots x 0xC, count at base+0x1C979B8) is a second source when its entries share that class.
// Everything logs with "linegun".
namespace lineLasers {
constexpr uint32_t kLineGunVtableRva = 0x17511B8;   // runtime_coop_bot.inc: the Line Gun's gun class
constexpr uint32_t kMineListRva = 0x1C976B8, kMineCountRva = 0x1C979B8;
constexpr unsigned kMaxMines = 12, kMaxDots = 96, kBuildPerTick = 24;
static_assert(kMaxMines == linegun_field::kMax, "a field plan holds every collected mine");
constexpr float kRange = 45.0f;        // metres from Isaac: mines further than this are not linked
constexpr float kLinkRange = 20.0f;    // a mine links to its nearest neighbour only within this

bool enabled = true;
volatile LONG force = 0;   // the TEST tab shows the lasers even without the bench Special filled
uint32_t mineVtableRva = 0;   // the learned class, file-backed; 0 while unknown
std::string kindFile;
LONG logLines = 0;
void Line(const char* format, ...) {
    if (++logLines > 150) return;
    char buffer[320];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    gate::Event("linegun: %s", buffer);
}

// The gun in his hands right now (Player+0xCEC holds a reference; the object is value - 0x10).
bool HoldingLineGun(uint32_t me) {
    uint32_t activeRef = 0, vt = 0;
    if (!me || !Read(me + bot::kActiveItem, &activeRef, 4) || activeRef <= 0x10010) return false;
    return Read(activeRef - 0x10, &vt, 4) && vt == base + kLineGunVtableRva;
}

bool ObjectPos(uint32_t object, float* p) {
    if (!Read(object + 0xC0, p, 12)) return false;
    return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]);
}

// 0.1.3.451 (the user: "the bolas are connected like linegun mines are"): the Bolas Gun is a Line Gun
// to the game, and its bolas are of the mines' class. They are told apart by the effect they fly
// with: the Projectile's spec is at +0xC, its CMD_FlyVFX GUID at spec+0xF4 (0x00DA1290), and the
// bolas stream gives it one of these two (DS3-extracted/ds3_bolas.py: ds2u_bolas_fly, _flyg).
constexpr uint32_t kObjectSpec = 0xC, kSpecFlyVfx = 0xF4;
constexpr uint32_t kBolasFly[2][4] = {{0x09BBDC41, 0x09BBDC41, 0x09BBDC41, 0xF6102093}, {0x0006D1AC, 0x0006D1AC, 0x0006D1AC, 0x6824C9A8}};
bool IsBolas(uint32_t object) {
    uint32_t spec = 0, fly[4]{};
    if (!Read(object + kObjectSpec, &spec, 4) || spec < 0x10000 || !Read(spec + kSpecFlyVfx, fly, 16)) return false;
    return !std::memcmp(fly, kBolasFly[0], 16) || !std::memcmp(fly, kBolasFly[1], 16);
}
// The SimManager's object table (the cyst mine probe's walk: buckets at sim+0x70, the object at node+0x40).
template <typename F> void EachObject(F f) {
    uint32_t sim = 0;
    if (!Read(base + phasing::kSimRva, &sim, 4) || !sim) return;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vt = 0;
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && vt >= base + gate::kRdataLo && vt < base + 0x1880000) f(object, vt);
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
}

// --- discovery: which class is a placed Line Gun mine? ---
// 0.1.3.332: read it off the gun. LineGun::ShootAlt (0xDC99D0, the Line Gun vtable's +0x2B4) runs the
// base alt fire and then writes the gun's fuse (+0x448) into the object it just fired, which it holds
// at gun+0x374 (a reference; the object is value - 0x10). So whatever sits at gun+0x374 while Isaac
// holds the Line Gun is a Line Gun mine. 0.1.3.329-331 guessed the class from new objects near Isaac
// after a press and on the Deck settled on 0175D5F0, something that moves, so the dots kept being
// torn down ("the mines moved") and no line showed. Files written by that guess carry no "v2" tag
// and are ignored.
constexpr uint32_t kLineGunFired = 0x374;
DWORD discoverAt = 0;

void RecordKind(uint32_t vt, const char* how) {
    mineVtableRva = vt - static_cast<uint32_t>(base);
    if (!kindFile.empty()) {
        FILE* f = nullptr;
        if (fopen_s(&f, kindFile.c_str(), "w") == 0 && f) { std::fprintf(f, "v2 %08X\n", mineVtableRva); std::fclose(f); }
    }
    Line("mine: class %08X recorded (%s); the bench Special fills give the lasers", mineVtableRva, how);
}

void DiscoveryTick(DWORD now) {
    if (!enabled || !inLevel || static_cast<LONG>(now - discoverAt) < 250) return;
    discoverAt = now;
    const uint32_t me = LocalCampaignPlayer();
    if (!me || !HoldingLineGun(me)) return;
    uint32_t activeRef = 0, fired = 0, vt = 0;
    if (!Read(me + bot::kActiveItem, &activeRef, 4) || activeRef <= 0x10010) return;
    if (!Read(activeRef - 0x10 + kLineGunFired, &fired, 4) || fired <= 0x10010) return;
    if (!Read(fired - 0x10, &vt, 4) || vt < base + gate::kRdataLo || vt >= base + 0x1880000) return;
    if (vt == base + mineVtableRva) return;
    if (mineVtableRva) Line("mine: class %08X replaces %08X (read from the gun)", vt - static_cast<uint32_t>(base), mineVtableRva);
    RecordKind(vt, "the Line Gun's last alt-fire object");
}
// --- the beams ---
struct Mine { uint32_t object; float x, y, z; };
Mine mines[kMaxMines];
unsigned mineCount = 0;
// 0.1.3.390: the walls and fields between linked mines (src/linegun_field.h); RenderTick plans them,
// DamageTick cuts with them. [Loadout] LineGunField / LineGunFieldHeight.
linegun_field::Plan plan;
bool fieldsOn = true;
float fieldHeight = 1.5f;
struct Dot { uint32_t handle = 0; };
Dot dots[kMaxDots];
float dotX[kMaxDots], dotY[kMaxDots], dotZ[kMaxDots];
unsigned dotCount = 0, builtIndex = 0;
uint32_t sig = 1;
DWORD refreshAt = 0;
const uint32_t* beamGuid = nullptr;

void CollectMines(uint32_t me) {
    mineCount = 0;
    if (!mineVtableRva) return;
    float ip[3]{};
    const bool haveIsaacPos = ObjectPos(me, ip);
    EachObject([&](uint32_t o, uint32_t vt) {
        if (vt != base + mineVtableRva || mineCount >= kMaxMines) return;
        if (IsBolas(o)) {
            static bool told = false;
            if (!told) { told = true; gate::Event("linegun: bolas: %08X is the Bolas Gun's, left out of the mines", o); }
            return;
        }
        float p[3]{};
        if (!ObjectPos(o, p)) return;
        const float dx = p[0] - ip[0], dy = p[1] - ip[1], dz = p[2] - ip[2];
        if (haveIsaacPos && std::sqrt(dx * dx + dy * dy + dz * dz) > kRange) return;
        for (unsigned i = 0; i < mineCount; ++i) if (mines[i].object == o) return;
        mines[mineCount++] = Mine{o, p[0], p[1], p[2]};
    });
    // The Detonator's list as a second source once its class is the recorded one.
    uint32_t count = 0;
    if (Read(base + kMineCountRva, &count, 4) && count >= 1 && count <= 64) {
        for (uint32_t i = 0; i < count && mineCount < kMaxMines; ++i) {
            uint32_t ref = 0, vt = 0;
            if (!Read(base + kMineListRva + i * 0xC + 4, &ref, 4) || ref <= 0x10010) continue;
            const uint32_t o = ref - 0x10;
            if (!Read(o, &vt, 4) || vt != base + mineVtableRva || IsBolas(o)) continue;
            float p[3]{};
            if (!ObjectPos(o, p)) continue;
            bool dup = false;
            for (unsigned j = 0; j < mineCount; ++j) if (mines[j].object == o) dup = true;
            if (!dup) mines[mineCount++] = Mine{o, p[0], p[1], p[2]};
        }
    }
}

void ReleaseAll(const char* why) {
    plan.wallCount = plan.triCount = 0;   // 0.1.3.342: the beams are gone, so the damage pass has nothing left to cut with
    unsigned live = 0;
    for (unsigned i = 0; i < kMaxDots; ++i) {
        if (!dots[i].handle) continue;
        if (turret::HandleLive(&dots[i].handle)) turret::SoftKillRaw(&dots[i].handle);
        dots[i].handle = 0;
        ++live;
    }
    dotCount = builtIndex = 0;
    sig = 1;
    if (live) Line("lasers: released %u dot(s) (%s)", live, why);
}

void PlanBeams() {
    // 0.1.3.390: mines within kLinkRange of each other form a group; two make a wall, three or more a
    // field over the floor between them (walls on its edge), in a line they link to their nearest
    // neighbours as before. Each wall reaches from the mines' base up fieldHeight (the top of their
    // lightning ball).
    linegun_field::P3 at[kMaxMines];
    for (unsigned i = 0; i < mineCount; ++i) at[i] = linegun_field::P3{mines[i].x, mines[i].y, mines[i].z};
    linegun_field::MakePlan(at, mineCount, kLinkRange, fieldsOn, plan);
    // Dots along each wall, at the mines' base and (0.1.3.390) along its top, spaced so the whole
    // set fits in kMaxDots.
    const bool topRow = fieldHeight >= 0.3f;
    float total = 0.0f;
    for (unsigned w = 0; w < plan.wallCount; ++w) total += std::sqrt(linegun_field::Dist2(plan.walls[w].a, plan.walls[w].b));
    if (topRow) total *= 2.0f;
    float spacing = 0.7f;
    if (total > 0.0f) { const float s = total / float(kMaxDots); if (s > spacing) spacing = s; }
    dotCount = 0;
    for (unsigned row = 0; row < (topRow ? 2u : 1u); ++row) {
        const float up = row ? fieldHeight : 0.0f;
        for (unsigned w = 0; w < plan.wallCount && dotCount < kMaxDots; ++w) {
            const linegun_field::P3& a = plan.walls[w].a;
            const linegun_field::P3& b = plan.walls[w].b;
            const float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
            const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (!(len > 0.2f)) continue;
            if (len < spacing * 2.5f) {   // too short for a chain: one dot in the middle
                dotX[dotCount] = a.x + dx * 0.5f; dotY[dotCount] = a.y + dy * 0.5f + up; dotZ[dotCount] = a.z + dz * 0.5f; ++dotCount;
                continue;
            }
            for (float t = spacing; t < len - spacing * 0.5f && dotCount < kMaxDots; t += spacing) {
                const float f = t / len;
                dotX[dotCount] = a.x + dx * f; dotY[dotCount] = a.y + dy * f + up; dotZ[dotCount] = a.z + dz * f;
                ++dotCount;
            }
        }
    }
    static unsigned loggedWalls = ~0u, loggedFields = ~0u;
    if (plan.wallCount != loggedWalls || plan.fields != loggedFields) {
        loggedWalls = plan.wallCount; loggedFields = plan.fields;
        Line("field: %u mine(s) -> %u group(s), %u wall(s), %u field(s) (%u triangle(s)), %.1f m high, %u dot(s)",
             mineCount, plan.groups, plan.wallCount, plan.fields, plan.triCount, fieldHeight, dotCount);
    }
    // Which effect to use: the stasis pickup's glow if it is resident, else its hologram stand-in.
    beamGuid = turret::Resident(gadgets::mineRingGuid) == 1 ? gadgets::mineRingGuid : gadgets::kStasisHologram;
    static const uint32_t* loggedGuid = nullptr;
    if (beamGuid != loggedGuid) {
        loggedGuid = beamGuid;
        Line("lasers: effect %08X-%08X-%08X-%08X, %.1f m spacing over %u link(s)", beamGuid[0], beamGuid[1], beamGuid[2], beamGuid[3], spacing, plan.wallCount);
    }
}

// Collect the placed mines (from the gun's last alt-fire object and the Detonator's list), off its
// own 500 ms refresh. Runs whenever the lasers OR the pull are active, so the drag has mines even
// with the lasers off (the user: LineGunMineLasers=0 keeps the pull on). Returns true if one exists.
// 0.1.3.354 build fix: 'pull' is defined ~308 but used here; declare it up front so the pull's own
// globals stay visible (they were moved down with the kinesis machinery in 0.1.3.347).
extern bool pull;
// --- 0.1.3.377 (the user: "change the line guns duration upgrade to mine radius") ---
// The gun keeps its bench Duration at +0x448 (the attribute 10 read at 0x00DBBFB8, 5.0 s from the
// constant 0x01AF2030 before any node) and copied it to every new mine's fuse (+0x248) at 0x00DC99F6
// and 0x00DC9A09. Both copies now load the constant instead (PatchFuse), so every mine keeps the
// 5 s fuse, and the Duration the nodes give sets the mines' reach: 5 s / the upgraded fuse (2.5 s
// fully upgraded = twice the reach), capped at three times. [Loadout] LineGunDurationRadius (1).
constexpr uint32_t kGunDuration = 0x448, kFuseConstRva = 0x16F2030;
constexpr uint32_t kFuseCopyRvas[2] = {0x9C99F6, 0x9C9A09};
bool durationRadius = true, fusePatched = false;
float radiusScale = 1.0f;
float Reach();
void UpdateRadiusScale(uint32_t me) {
    if (!durationRadius || !HoldingLineGun(me) || specials::Equipped(me) == 2) return;
    uint32_t ref = 0;
    float duration = 0.0f;
    if (!Read(me + bot::kActiveItem, &ref, 4) || ref <= 0x10010 || !Read(ref - 0x10 + kGunDuration, &duration, 4) ||
        !std::isfinite(duration) || duration < 0.5f || duration > 20.0f)
        return;
    float scale = duration < 5.0f ? 5.0f / duration : duration / 5.0f;
    if (scale > 3.0f) scale = 3.0f;
    if (std::fabs(scale - radiusScale) > 0.01f) {
        radiusScale = scale;
        Line("mine radius: the gun's Duration is %.2f s -> the mines reach x%.2f (%.1f m)", duration, scale, Reach());
    }
}
// --- 0.1.3.390 (the user: "the duration nodes make the mines last longer") ---
// Both fuse copies load mineFuse (this DLL's float) instead of the 5 s constant now, and UpdateLife
// sets it from the gun's Duration while Isaac holds the Line Gun, so every mine he lays lasts
// linegun_field::LifeSeconds: 5 s with no node, LineGunMineLifeHalf (8) half upgraded,
// LineGunMineLifeFull (12) fully upgraded (0.1.3.467, the user: "make it 5 8 12"; was 5 to 15).
// 0.1.3.468 (the user: "only apply with the special upgrade active"): only with the bench Special
// filled; without it every mine lasts 5 s. [Loadout] LineGunDurationLife (1; 0 = the 0.1.3.377
// fixed 5 s), the two lives 5-120. The reach of 0.1.3.377 still grows with the same nodes
// while LineGunDurationRadius is on. Log: "linegun: mine life".
bool durationLife = true;
float lifeHalf = 8.0f, lifeFull = 12.0f;
float mineFuse = 5.0f;   // read by the game's own fuse copies once PatchFuse ran
constexpr float kBolasFuse = 3.0f;
DWORD lifeAt = 0;
void UpdateLife(uint32_t me, DWORD now) {
    if (!fusePatched || static_cast<LONG>(now - lifeAt) < 250) return;
    lifeAt = now;
    // 0.1.3.451: a stuck bolas lasts DS3's 3 s, whatever the Line Gun's Duration says
    static bool bolasFuse = false;
    if (me && specials::Equipped(me) == 2) {
        if (!bolasFuse) gate::Event("linegun: bolas: a stuck one lasts %.1f s", kBolasFuse);
        bolasFuse = true;
        mineFuse = kBolasFuse;
        return;
    }
    if (bolasFuse) { bolasFuse = false; mineFuse = 5.0f; }   // and the Line Gun's own again
    if (!durationLife) return;
    if (!me || !HoldingLineGun(me)) return;
    uint32_t ref = 0;
    float duration = 0.0f;
    if (!Read(me + bot::kActiveItem, &ref, 4) || ref <= 0x10010 || !Read(ref - 0x10 + kGunDuration, &duration, 4) ||
        !std::isfinite(duration) || duration < 0.1f || duration > 30.0f)
        return;
    const bool special = rigSpecial::lineOwned || force;
    const float life = special ? linegun_field::LifeSeconds(duration, lifeHalf, lifeFull) : 5.0f;
    if (std::fabs(life - mineFuse) > 0.01f) {
        mineFuse = life;
        Line("mine life: the gun's Duration is %.2f s -> every mine laid lasts %.1f s (the Special is %s; half %.0f s, fully upgraded %.0f s)", duration, life, special ? "filled" : "not filled: 5 s", lifeHalf, lifeFull);
    }
}
// The 0.1.3.339 arm hold (runtime_detonator_mines.inc: no trigger for 10 s after a mine stands)
// grows with the fuse for a Line Gun mine, by the same factor (8 s: 16 s, 12 s: 24 s), so
// the fuse and the hold keep the order they had and the longer life is not cut short by either.
DWORD ArmHoldMs(uint32_t mine, DWORD hold) {
    if (!durationLife || !fusePatched || !mineVtableRva || !(mineFuse > 5.0f) || !mine) return hold;
    uint32_t vt = 0;
    if (!Read(mine, &vt, 4) || vt != base + mineVtableRva) return hold;
    return static_cast<DWORD>(static_cast<float>(hold) * (mineFuse / 5.0f));
}
// Once, in the first level (the image is unpacked by then, as the vacuum check found).
bool fuseTried = false;
void PatchFuse() {
    float five = 0.0f;
    if (!durationRadius && !durationLife) { Line("mine fuse left to the Duration upgrade (LineGunDurationRadius=0, LineGunDurationLife=0)"); return; }
    if (!Read(base + kFuseConstRva, &five, 4) || five != 5.0f) {
        Line("mine fuse NOT patched (constant 01AF2030 reads %.2f, expected 5)", five);
        durationRadius = durationLife = false;
        return;
    }
    mineFuse = five;
    static const unsigned char kLoad[] = {0xD9, 0x86, 0x48, 0x04, 0x00, 0x00};   // fld dword [esi+448h]
    unsigned patched = 0;
    for (uint32_t rva : kFuseCopyRvas) {
        unsigned char now[6]{};
        const uintptr_t site = base + rva;
        if (!Read(site, now, 6) || std::memcmp(now, kLoad, 6)) { Line("mine fuse copy at %08X differs: not patched", static_cast<unsigned>(0x400000 + rva)); continue; }
        DWORD old = 0;
        if (!VirtualProtect(reinterpret_cast<void*>(site), 6, PAGE_EXECUTE_READWRITE, &old)) continue;
        // 0.1.3.390: our own float (it starts at the constant's 5 s), so the Duration can lengthen it
        const uint32_t source = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&mineFuse));
        unsigned char load[6] = {0xD9, 0x05};   // fld dword [source]
        std::memcpy(load + 2, &source, 4);
        std::memcpy(reinterpret_cast<void*>(site), load, 6);
        VirtualProtect(reinterpret_cast<void*>(site), 6, old, &old);
        FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(site), 6);
        ++patched;
    }
    // Both copies or none: with one patched, a mine could get the game's shorter fuse from the other.
    fusePatched = patched == 2;
    if (!patched) durationRadius = durationLife = false;
    else if (!fusePatched) durationLife = false;
    Line("mine fuse: %u of 2 copies patched; %s%s", patched,
         durationLife ? "the Duration upgrade makes the mines last longer" : "every mine keeps 5 s",
         durationRadius ? ", and widens their reach" : "");
}
bool RefreshMines(uint32_t me, DWORD now) {
    if (!(enabled || pull) || !(rigSpecial::lineOwned || force) || !inLevel) return false;
    if (static_cast<LONG>(now - refreshAt) < 500) return mineCount > 0;
    refreshAt = now;
    UpdateRadiusScale(me);
    CollectMines(me);
    return mineCount > 0;
}
void RenderTick(DWORD now) {
    const uint32_t me = LocalCampaignPlayer();
    if (!fuseTried && inLevel) { fuseTried = true; PatchFuse(); }   // 0.1.3.377
    if (inLevel) UpdateLife(me, now);   // 0.1.3.390: before the bench Special's gate, the life is every Line Gun's
    if (!RefreshMines(me, now)) { if (enabled) ReleaseAll("off"); return; }
    if (!enabled) return;   // lasers off: mines are collected for the pull, no beams are built
    if (mineCount < 2) { ReleaseAll(mineVtableRva ? "fewer than two mines" : "the mine class is not known yet"); return; }

    // Re-plan only when the set of mines actually changed.
    uint32_t s = mineCount * 2654435761u;
    for (unsigned i = 0; i < mineCount; ++i) {
        const int q = int(mines[i].x * 8.0f), r = int(mines[i].y * 8.0f), t = int(mines[i].z * 8.0f);
        s ^= uint32_t(q) * 73856093u ^ uint32_t(r) * 19349663u ^ uint32_t(t) * 83492791u;
    }
    if (s != sig) { ReleaseAll("the mines moved"); sig = s; PlanBeams(); }

    // Create the dots, a few per tick so a fresh line cannot hitch.
    unsigned made = 0;
    while (builtIndex < dotCount && made < kBuildPerTick) {
        alignas(16) float m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, dotX[builtIndex], dotY[builtIndex], dotZ[builtIndex], 1 };
        uint32_t handle = 0;
        if (!turret::CreateRaw(&handle, beamGuid, m) || !handle)
            turret::CreateRaw(&handle, gadgets::kStasisHologram, m);   // stand-in when the glow is not resident now
        if (handle) { dots[builtIndex].handle = handle; ++made; }
        ++builtIndex;
    }
    if (builtIndex < dotCount && !made) sig = 0;   // nothing could be created: re-plan and re-pick the effect next refresh
}

// --- the damage (0.1.3.342, #11b): the beams cut ---
// Every living enemy of a known kind within laserRadius of any current segment takes laserDamage
// once per damageMs. The hits module's own SetHealth path runs the death, the drops and the door
// counters exactly as it would for a shot; a ghost copy on a machine that does not own the enemy
// is left alone, as the hit reports are. [Loadout] LineGunLaserDamage / LineGunLaserRadius /
// LineGunLaserTickMs; damage 0 turns the cutting off and keeps the show.
// 0.1.3.390: the segments are walls from the mines' base to the top of their lightning ball
// ([Loadout] LineGunFieldHeight) and three or more linked mines make a field ([Loadout] LineGunField);
// laserRadius is how far either side of a wall it cuts.
float laserDamage = 20.0f;
float laserRadius = 1.0f;
DWORD damageMs = 500;
DWORD damageAt = 0;
volatile LONG damageLines = 0;

void DamageTick(DWORD now) {
    if (!(laserDamage > 0.0f) || !(plan.wallCount || plan.triCount) || static_cast<LONG>(now - damageAt) < static_cast<LONG>(damageMs)) return;
    damageAt = now;
    // 0.1.3.390: the beams are walls now - from the mines' base up fieldHeight, laserRadius either
    // side - and three or more mines fill the floor between them (linegun_field::Hit). A body counts
    // 1.8 m up from its feet (its position), so a mine on a wall above the floor still catches it.
    linegun_field::Zone zone;
    zone.radius = laserRadius;
    zone.height = fieldHeight;
    // One pass over the sim's objects, the crawler riders' walk: each enemy is visited once, so a
    // crossing of several walls or a wall and a field still cuts once. Dead enemies and
    // hallucinations drop out; the hits module refuses anything without health anyway.
    EachObject([&](uint32_t o, uint32_t vt) {
        if (bot_sense::KindOf(vt) == coop_bot::EnemyKind::Unknown || IsPlayerOrNecroEntity(o) || phantom::Is(o)) return;
        uint32_t proxy = 0;
        if (Read(o + bot_sense::kEntityReflectable + hits::kReflectableProxy, &proxy, 4) && proxy && !hits::Authoritative(proxy)) return;
        float p[3]{};
        if (!ObjectPos(o, p)) return;
        const int part = linegun_field::Hit(plan, linegun_field::P3{p[0], p[1], p[2]}, zone);
        if (part < 0) return;
        hits::ApplyDamage(o, laserDamage);
        if (InterlockedIncrement(&damageLines) <= 20) {
            if (part >= static_cast<int>(linegun_field::kMax)) Line("field: %08X took %.0f inside a mine field (triangle %d)", o, laserDamage, part - static_cast<int>(linegun_field::kMax));
            else Line("field: %08X took %.0f from mine wall %d", o, laserDamage, part);
        }
    });
}

// --- the stuck bolas (0.1.3.453, the user: "the spinning one didnt damage enemys") ---
// DS3's ground bolas goes on cutting where it stuck (CMD_SetCuttingShapePersistOnStick, a command DS2
// does not have), and DS2's mine stops cutting once it sticks. So the plugin does it: a bolas
// (IsBolas) that stays where it was a tick ago is stuck, and every living enemy within reach of its
// arcs takes damage four times a second, as DS3's does. DS3: 3.75 a tick, here 10 for DS2's
// healthier enemies (120 over the 3 s). The reach is the 1 m arcs, DS3's 0.4 m cutting radius and
// some for the body, which counts 1.8 m up from its feet. Same ownership test as the mine walls above.
// 0.1.3.454 (the user: "the stick bola still does nothing"): the 453 log has 20 enemies' ticks landing,
// but the mine walls' path only lowers the health: no flinch, no limb lost. Now each tick is the
// game's own gun hit from the player (turret::SendHitRaw, the turret's shots), on the limb nearest
// the bolas. And when a stuck bolas is gone it has gone off: the same hit, 40, within DS3's 3 m (the
// user's tick: the blast hurt nobody).
// 0.1.3.455 (the user: "no visable bola anymore nor does the alt fire seem to do damage"): the log has no
// stuck bolas at all. The stream's two projectiles kept the Line Gun's parameter ids, which the game
// skips when another Line Gun has loaded them already, so this gun could fire that one's mine. They
// have ids of their own now, and every shot says here which projectile it was. The bolas is drawn
// twice as wide (ends 60 cm out), so it reaches 2 m.
constexpr DWORD kBolasTickMs = 250, kBolasIdleMs = 1000, kBolasSeenMs = 6000;
constexpr float kBolasBlastDamage = 40.0f, kBolasBlastReach = 3.0f;
constexpr float kBolasTickDamage = 10.0f, kBolasReach = 2.0f, kBolasStill = 0.05f, kBodyHeight = 1.8f;
constexpr unsigned kMaxBolas = 16;
Mine bolas[kMaxBolas];
unsigned bolasCount = 0;
DWORD bolasAt = 0, bolasSeen = 0;
LONG bolasLines = 0, bolasStuckLines = 0, bolasBlastLines = 0, bolasFaults = 0;
Mine bolasStuck[kMaxBolas];   // the last tick's stuck ones
unsigned bolasStuckCount = 0;

// The game's hit on the limb of `o` nearest `from`; the health path when its limbs are not known.
// The zone hit, -1 for the health path.
int BolasHit(uint32_t me, uint32_t o, const float (&feet)[3], const Mine& from, float damage) {
    coop_turret::Part parts[turret::kMaxJoints];
    const turret::V3 centre{from.x, from.y, from.z};
    const int n = turret::damageReady && bolasFaults < 3 ? turret::Joints(o, turret::V3{feet[0], feet[1], feet[2]}, parts, turret::kMaxJoints) : 0;
    int best = -1;
    for (int i = 0; i < n; ++i)
        if (best < 0 || coop_turret::Distance(parts[i].at, centre) < coop_turret::Distance(parts[best].at, centre)) best = i;
    if (best >= 0) {
        alignas(16) float at[4] = {parts[best].at.x, parts[best].at.y, parts[best].at.z, 1.0f}, start[4] = {from.x, from.y, from.z, 1.0f};
        if (coop_turret::Distance(parts[best].at, centre) < 0.05f) start[1] -= 0.1f;   // the push needs a direction
        if (!turret::SendHitRaw(o, me, damage, parts[best].bone, at, start)) return parts[best].zone;
        if (++bolasFaults == 3) gate::Event("linegun: bolas: three hits faulted, back to plain damage");
    }
    hits::ApplyDamage(o, damage);
    return -1;
}
// Every living enemy of ours within `reach` of one of these, once.
void BolasHurt(uint32_t me, const Mine* from, unsigned count, float reach, float damage, const char* what, LONG& lines) {
    struct Victim { uint32_t o; float p[3]; unsigned from; float d; };
    Victim victims[32];
    unsigned n = 0;
    EachObject([&](uint32_t o, uint32_t vt) {
        if (n >= 32 || bot_sense::KindOf(vt) == coop_bot::EnemyKind::Unknown || IsPlayerOrNecroEntity(o) || phantom::Is(o)) return;
        for (unsigned i = 0; i < n; ++i) if (victims[i].o == o) return;
        uint32_t proxy = 0;
        if (Read(o + bot_sense::kEntityReflectable + hits::kReflectableProxy, &proxy, 4) && proxy && !hits::Authoritative(proxy)) return;
        float p[3]{};
        if (!ObjectPos(o, p) || !(turret::Health(o) > 0.0f)) return;
        for (unsigned i = 0; i < count; ++i) {
            const float dx = p[0] - from[i].x, dz = p[2] - from[i].z, up = from[i].y - p[1];
            const float dy = up < 0.0f ? up : up > kBodyHeight ? up - kBodyHeight : 0.0f;
            const float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 > reach * reach) continue;
            victims[n++] = Victim{o, {p[0], p[1], p[2]}, i, std::sqrt(d2)};
            return;
        }
    });
    for (unsigned i = 0; i < n; ++i) {   // after the walk: a hit may change the list
        const Victim& v = victims[i];
        const float before = turret::Health(v.o);
        const int zone = BolasHit(me, v.o, v.p, from[v.from], damage);
        if (++lines <= 30) gate::Event("linegun: bolas: %08X (health %.0f) hit for %.0f by %s %.2f m away, %s %d", v.o, before, damage, what, v.d, zone < 0 ? "plain damage" : "zone", zone);
    }
}

// What the Bolas Gun fires, outside Line's 150 lines: 30 of its own.
void BolasSay(const char* format, ...) {
    static LONG lines = 0;
    if (++lines > 30) return;
    char buffer[240];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    gate::Event("linegun: bolas: %s", buffer);
}
void BolasShots(uint32_t me) {
    static uint32_t last = 0;
    static bool told = false;
    uint32_t ref = 0, fired = 0, spec = 0, fly[4]{};
    if (specials::Equipped(me) != 2 || !Read(me + bot::kActiveItem, &ref, 4) || ref <= 0x10010) return;
    if (!told) {
        told = true;
        const uint32_t inv = me + bot::kWeaponInventory;
        uint32_t entries = 0, size = 0, others = 0;
        if (Read(inv + bot::kInventoryEntries, &entries, 4) && entries && Read(inv + bot::kInventorySize, &size, 4))
            for (uint32_t i = 0; i < size && i < 8; ++i) {
                uint32_t item = 0, vt = 0;
                if (Read(entries + i * bot::kInventoryEntry + 4, &item, 4) && item > 0x10010 && Read(item - 0x10, &vt, 4) &&
                    vt == base + kLineGunVtableRva && specials::Variant(item - 0x10) != 2) ++others;
            }
        BolasSay("the Bolas Gun is in hand, %u other Line Gun(s) carried", others);
    }
    if (!Read(ref - 0x10 + kLineGunFired, &fired, 4) || fired == last) return;
    last = fired;
    if (fired <= 0x10010) return;
    if (!Read(fired - 0x10 + kObjectSpec, &spec, 4) || spec < 0x10000 || !Read(spec + kSpecFlyVfx, fly, 16)) return;
    BolasSay("a shot sent %08X, %s (flight effect %08X-%08X)", fired - 0x10, IsBolas(fired - 0x10) ? "a bolas" : "NOT a bolas", fly[0], fly[3]);
}

bool PlantedAt(uint32_t object, float (&p)[3]);   // 0.1.3.468, below: where the still weight of a spinning one is
void BolasTick(DWORD now) {
    if (!specials::available || !inLevel) { bolasCount = bolasStuckCount = 0; return; }
    const uint32_t me = LocalCampaignPlayer();
    if (!me) return;
    const bool busy = specials::Equipped(me) == 2 || (bolasSeen && now - bolasSeen < kBolasSeenMs);
    if (now - bolasAt < (busy ? kBolasTickMs : kBolasIdleMs)) return;
    bolasAt = now;
    BolasShots(me);
    Mine seen[kMaxBolas], stuck[kMaxBolas];
    unsigned seenCount = 0, stuckCount = 0;
    EachObject([&](uint32_t o, uint32_t) {
        if (seenCount >= kMaxBolas || !IsBolas(o)) return;
        for (unsigned i = 0; i < seenCount; ++i) if (seen[i].object == o) return;
        float p[3]{};
        if (!ObjectPos(o, p)) return;
        // 0.1.3.468: a stuck one circles its still weight, so its own place moves: it counts from that weight
        const bool planted = PlantedAt(o, p);
        seen[seenCount++] = Mine{o, p[0], p[1], p[2]};
        if (planted) { stuck[stuckCount++] = seen[seenCount - 1]; return; }
        bool before = false;
        for (unsigned i = 0; i < bolasCount; ++i) before = before || bolas[i].object == o;
        if (!before) BolasSay("%08X in flight at %.1f %.1f %.1f", o, p[0], p[1], p[2]);
        for (unsigned i = 0; i < bolasCount; ++i) {
            if (bolas[i].object != o) continue;
            const float dx = p[0] - bolas[i].x, dy = p[1] - bolas[i].y, dz = p[2] - bolas[i].z;
            if (dx * dx + dy * dy + dz * dz <= kBolasStill * kBolasStill) stuck[stuckCount++] = seen[seenCount - 1];
        }
    });
    std::memcpy(bolas, seen, sizeof(seen));
    bolasCount = seenCount;
    if (seenCount) bolasSeen = now ? now : 1;
    Mine gone[kMaxBolas];
    unsigned goneCount = 0;
    for (unsigned i = 0; i < bolasStuckCount; ++i) {
        bool there = false;
        for (unsigned k = 0; k < seenCount; ++k) there = there || seen[k].object == bolasStuck[i].object;
        if (!there) gone[goneCount++] = bolasStuck[i];
    }
    std::memcpy(bolasStuck, stuck, sizeof(stuck));
    bolasStuckCount = stuckCount;
    if (goneCount) BolasHurt(me, gone, goneCount, kBolasBlastReach, kBolasBlastDamage, "the blast", bolasBlastLines);
    if (!stuckCount) return;
    if (++bolasStuckLines <= 10) gate::Event("linegun: bolas: %u stuck, the first (%08X) at %.1f %.1f %.1f", stuckCount, stuck[0].object, stuck[0].x, stuck[0].y, stuck[0].z);
    BolasHurt(me, stuck, stuckCount, kBolasReach, kBolasTickDamage, "a stuck one", bolasLines);
}

// 0.1.3.457, .458, .466 (the user: "the bola alt fire when on the ground does not spin"): the
// projectile's update (0x00DDBE30, the mine class' +0x1F0) turns it by CMD_SetRotationSpeed only until
// it sticks (+0x2C0 bit 7). DS3 has a speed of its own for after that (PostBounceRotationSpeed, 1000
// deg/s, the same as in flight), which this game does not know.
// What it sticks to becomes its parent (0x00DDC44D: +0x6C the parent, +0x74 and +0x78 the joints, +0x7C
// the address of its own +0x510, its matrix in the parent's space), the floor too, and the game places
// it from that matrix again and again: 457 and 458 turned the object and its body, and the log showed
// every turn undone. So the turn goes into +0x510, and the game's own attachment update (vtable +0x84,
// 0x007D2AC0, what it calls after attaching) places the object.
// It sticks with its z, the line through both weights, out of the surface (0x00DBD2D0, ReorientOnStick).
// Laid flat the rows go round: y the old z (the surface's normal), z the old x, x the old y.
// 0.1.3.468 (the user: "one side of the bola should be stationary and the other side should spin"):
// it turns about the weight at z -0.6, which stays where the bolas hit; its middle goes round 0.6 m
// from there and the other weight 1.2 m. A touch of the same thing on the way round does not lay it again.
// 0.1.3.470 (the user: "the bola explosion should come from center"): the update that takes its age
// (+0x260) past its life (+0x248) sets it off there and then (0x00DDBE9E, 0x00DDCA90), the effect and the
// splash at the object's own place, its middle, which circles. On that update the middle goes to the
// still weight first, the centre of the circle.
constexpr uint32_t kProjectileAge = 0x260, kProjectileLife = 0x248;
constexpr uint32_t kProjectileUpdateRva = 0x9DBE30, kPlaceAttachedRva = 0x3D2AC0, kUpdateSecondsRva = 0x1C4D3E4;
constexpr uint32_t kProjectileFlags = 0x2C0, kProjectileStep = 0x84, kObjectMatrix = 0xD0, kSpecTurnSpeed = 0x14C;
constexpr uint32_t kParentRef = 0x6C, kOffsetPointer = 0x7C, kStuckOffset = 0x510;
constexpr uint32_t kFlagGuided = 1, kFlagStuck = 0x80, kFlagGone = 0x80000;
constexpr float kStuckLift = 0.3f;          // 0.1.3.469 (the user: "a foot off of the ground", as DS3 has it; was 0.06)
constexpr float kWeightOut = 0.6f;          // the weights are at z -0.6 and +0.6 (DS3-extracted/ds3_bolas.py)
constexpr uint32_t kParentJoint = 0x74;
constexpr DWORD kRetouchMs = 500;
safetyhook::InlineHook projectileUpdateHook;
volatile LONG bolasTurnFaults = 0;
struct Laid { uint32_t object = 0, parent = 0, joint = 0; DWORD at = 0; float flat[16]{}, set[16]{}, line[3]{}, planted[3]{}, angle = 0.0f; LONG updates = 0, lays = 0, kept = 0, retouched = 0; };
Laid laid[16];
unsigned laidNext = 0;
LONG laidLines = 0, looseLines = 0;
float Dot3(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
__declspec(noinline) bool PlaceRaw(uint32_t object, const float* offset) {
    __try {
        std::memcpy(reinterpret_cast<void*>(object + kStuckOffset), offset, 64);
        reinterpret_cast<void(__thiscall*)(uint32_t)>(base + kPlaceAttachedRva)(object);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
bool PlantedAt(uint32_t object, float (&p)[3]) {
    uint32_t flags = 0;
    for (const Laid& l : laid) {
        if (l.object != object || !l.updates) continue;
        if (!Read(object + kProjectileFlags, &flags, 4) || !(flags & kFlagStuck)) return false;
        std::memcpy(p, l.planted, sizeof(p));
        return true;
    }
    return false;
}
void TurnStuckBolas(uint32_t object) {
    Laid* e = nullptr;
    for (Laid& l : laid) if (l.object == object) e = &l;
    uint32_t flags = 0, spec = 0, vt = 0, place = 0, parent = 0, joint = 0, offset = 0;
    float step = 0.0f, unit = 0.0f, speed = 0.0f;
    if (!Read(object + kProjectileFlags, &flags, 4) || (flags & (kFlagGuided | kFlagStuck | kFlagGone)) != kFlagStuck) {
        if (e) e->object = 0;   // flying (a new one at an old one's address) or on its way out
        return;
    }
    if (bolasTurnFaults >= 3 || !IsBolas(object)) return;
    if (!Read(object, &vt, 4) || !Read(vt + 0x84, &place, 4) || !Read(object + kParentRef, &parent, 4) || !Read(object + kOffsetPointer, &offset, 4) ||
        !Read(object + kParentJoint, &joint, 4)) return;
    if (place != base + kPlaceAttachedRva || parent <= 0x10010 || offset != object + kStuckOffset) {
        if (++looseLines <= 5) gate::Event("linegun: bolas: %08X is stuck but not attached (parent %08X, offset %08X, call %08X): no spin", object, parent, offset, place);
        return;
    }
    if (!Read(object + kObjectSpec, &spec, 4) || !Read(spec + kSpecTurnSpeed, &speed, 4) || !Read(object + kProjectileStep, &step, 4) ||
        !Read(base + kUpdateSecondsRva, &unit, 4)) return;
    const float seconds = step * unit;   // the update's own sum (0x00DDBE7F)
    if (!(speed > 0.0f && speed < 100.0f) || !(seconds >= 0.0f && seconds < 0.5f)) return;
    float m[16]{};
    if (!Read(object + kStuckOffset, m, sizeof(m))) return;
    for (float v : m) if (!std::isfinite(v)) return;
    if (!e) {
        e = &laid[laidNext++ % std::size(laid)];
        *e = Laid{};
        e->object = object;
    }
    const DWORD now = GetTickCount();
    const bool ours = e->lays && !std::memcmp(m, e->set, sizeof(m));
    // not the matrix of the last turn: it stuck just now, or to something else, standing on end. The same
    // thing touched again on the way round: it stays planted where it was.
    const bool retouch = !ours && e->lays && e->parent == parent && e->joint == joint && now - e->at < kRetouchMs;
    if (retouch) ++e->retouched;
    if (!ours && !retouch) {
        ++e->lays;
        e->parent = parent;
        e->joint = joint;
        e->angle = 0.0f;
        std::memcpy(e->flat, m, sizeof(m));
        for (int i = 0; i < 3; ++i) {
            e->flat[i] = m[4 + i];
            e->flat[4 + i] = m[8 + i];
            e->flat[8 + i] = m[i];
            e->flat[12 + i] = m[12 + i] + m[8 + i] * kStuckLift;
        }
    } else if (ours) {
        float line[3]{};
        if (Read(object + kObjectMatrix + 0x20, line, sizeof(line)) && Dot3(line, e->line) > 0.999f) ++e->kept;
    }
    float age = 0.0f, life = 0.0f;
    const bool last = Read(object + kProjectileAge, &age, 4) && Read(object + kProjectileLife, &life, 4) && age + seconds > life;
    e->at = now;
    e->angle = std::fmod(e->angle + speed * seconds, 6.2831853f);
    const float c = std::cos(e->angle), n = std::sin(e->angle);
    std::memcpy(e->set, e->flat, sizeof(e->set));
    for (int i = 0; i < 3; ++i) {
        e->set[i] = c * e->flat[i] - n * e->flat[8 + i];
        e->set[8 + i] = c * e->flat[8 + i] + n * e->flat[i];
        e->set[12 + i] = e->flat[12 + i] + (last ? 0.0f : e->set[8 + i] * kWeightOut);   // the weight at -0.6 stays put
    }
    if (!PlaceRaw(object, e->set)) {
        InterlockedIncrement(&bolasTurnFaults);
        gate::Event("linegun: bolas: turning a stuck one faulted (%ld)", bolasTurnFaults);
        return;
    }
    float world[16]{};
    if (!Read(object + kObjectMatrix, world, sizeof(world))) return;
    if (last) {
        static LONG lines = 0;
        if (++lines <= 12) gate::Event("linegun: bolas: %08X goes off after %.2f s at %.2f %.2f %.2f, planted at %.2f %.2f %.2f", object, age + seconds, world[12], world[13], world[14],
                                       e->planted[0], e->planted[1], e->planted[2]);
        return;
    }
    std::memcpy(e->line, world + 8, sizeof(e->line));
    for (int i = 0; i < 3; ++i) e->planted[i] = world[12 + i] - world[8 + i] * kWeightOut;
    ++e->updates;
    if ((e->updates == 2 || e->updates == 30) && ++laidLines <= 24)
        gate::Event("linegun: bolas: %08X stuck to %08X, %ld updates: laid flat %ld time(s), %ld turns kept, %.0f deg/s (%.1f deg now), up %.2f %.2f %.2f, its line %.2f %.2f %.2f, planted at %.2f %.2f %.2f, its middle at %.2f %.2f %.2f, %ld touch(es) on the way",
                    object, parent - 0x10, e->updates, e->lays, e->kept, speed * 57.29578f, speed * seconds * 57.29578f, world[4], world[5], world[6],
                    world[8], world[9], world[10], e->planted[0], e->planted[1], e->planted[2], world[12], world[13], world[14], e->retouched);
}
void __fastcall OnProjectileUpdate(uint32_t object, void*) {
    TurnStuckBolas(object);
    projectileUpdateHook.thiscall<void>(object);
}
void InstallBolasSpin(FILE* log) {
    // the attachment update: push ebp / mov ebp,esp / and esp,-10h / sub esp,0C8h / push esi / push edi / mov edi,ecx / mov eax,[edi] / mov eax,[eax+88h]
    static const unsigned char kPlace[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x81, 0xEC, 0xC8, 0x00, 0x00, 0x00, 0x56, 0x57, 0x8B, 0xF9, 0x8B, 0x07, 0x8B, 0x80, 0x88, 0x00, 0x00, 0x00};
    // the update: push ebp / mov ebp,esp / and esp,-10h / sub esp,24h / push ebx / push esi / mov esi,ecx / mov eax,[esi+2C0h]
    static const unsigned char kSite[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC, 0x24, 0x53, 0x56, 0x8B, 0xF1, 0x8B, 0x86, 0xC0, 0x02, 0x00, 0x00};
    unsigned char now[sizeof(kPlace)]{};
    if (!Read(base + kPlaceAttachedRva, now, sizeof(now)) || std::memcmp(now, kPlace, sizeof(kPlace))) {
        std::fprintf(log, "DS3 Bolas Gun ground spin: the attachment update is not where expected: off\n");
        return;
    }
    hook_site::Install(log, "DS3 Bolas Gun ground spin", base + kProjectileUpdateRva, kSite, sizeof(kSite), reinterpret_cast<void*>(OnProjectileUpdate), projectileUpdateHook);
}

// --- the pull (0.1.3.347, the user: "special final linegun node upgrade makes it's mines pull
// enemys toward them"): the mines drag ---
// While the bench Special is filled (rigSpecial::lineOwned, or the TEST tab's force), every living
// enemy within LineGunPullRadius metres of a placed mine takes a kinesis-marked hit every
// LineGunPullMs milliseconds: the hit's direction (+0x70) points at that mine, its push (+0x7C) is
// LineGunPullForce and its amount is LineGunPullDamage (default 0 - it drags, it does not cut).
// The same machinery as Repellant (repel::Strike in runtime_coop_buffs.inc) with the direction
// reversed: the game's own knockback carries the enemy to the mine, the hit reaction with it.
// Ghost copies on machines that do not own the enemy are skipped, as the laser pass skips them.
// [Loadout] LineGunPull (0 = off, the lasers keep running) / LineGunPullRadius / LineGunPullForce /
// LineGunPullMs / LineGunPullDamage.
// 0.1.3.349 (the user: the mines' pull "never did" work): the first game log of 0.1.3.347 answered
// the backlog's open question - a 0-amount hit carries no push (the one hit taken came without a
// drag, the rest the game's gate refused). The drag is the body's own now, the way Repellant's
// throw is (bot::MoveEntity): the scan runs at 20 Hz and moves every living enemy in reach a step
// toward its nearest mine (LineGunPullForce/4 metres per second, stopping 0.45 m short of it).
// The kinesis-marked hit keeps its per-enemy pullMs throttle and rides along as the bonus it
// always was: the game's reaction when its gate takes it, and LineGunPullDamage's cut.
float pullRadius = 6.0f, pullForce = 12.0f, pullDamage = 0.0f;
bool pull = true;
float Reach() { return pullRadius * (durationRadius ? radiusScale : 1.0f); }   // 0.1.3.377
bool vacuumProbe = false;   // 0.1.3.357 (off by default since 0.1.3.437): [Debug] DecompressionProbe, the vacuum probe below
bool vacuum = true;        // 0.1.3.359: [Loadout] LineGunVacuum, the vacuum pull below
DWORD vacuumMs = 4000;     // 0.1.3.359: [Loadout] LineGunVacuumMs
bool pullItems = true;     // 0.1.3.363: [Loadout] LineGunPullItems, PullItem below
DWORD pullMs = 400, pullAt = 0;
DWORD jamFixMs = 2500;    // 0.1.3.396: [Loadout] LineGunJamFixMs - fire the shot the game skips (0 = diagnostics only)
volatile LONG pullLines = 0;
DWORD dragAt = 0;                 // 0.1.3.349: the drag's own 20 Hz gate
volatile LONG dragLines = 0;
// 0.1.3.369: why a known enemy is dropped before the drag/hit (the user: "some enemies are not
// affected by the kesis mines"); each capped at 24 in the session, greppable "linegun: pull":
volatile LONG diagGhost = 0, diagNoHealth = 0, diagDragFailed = 0;
constexpr unsigned kPullDdBytes = 0x100;         // hitmsg::kTemplateBytes, defined further down buffs.inc
constexpr uint32_t kPullInflictor = 0x40000;     // superk's kTkInflictor: the hit reads as kinesis
alignas(16) unsigned char pullDd[kPullDdBytes]{};
struct PullSeen { uint32_t e; DWORD at; };
PullSeen pulled[32]{};
// At most one pull per enemy per pullMs (the table is small and recycles stale slots, as PartTryDue's is).
// 0.1.3.356 (the user: the mine's kinesis "should initially stagger and stay connected with them
// within the radius of the mine's grab range"): the hit lands once, when an enemy is caught - in reach
// after 1.5 s or more out of it - and the kinesis look (tklook) stays on it for as long as it is in reach.
struct Caught { uint32_t e; DWORD seen; };
Caught caught[32]{};
bool FirstCatch(uint32_t e, DWORD now) {
    for (Caught& c : caught) if (c.e == e) { const bool again = now - c.seen > 1500; c.seen = now; return again; }
    Caught* s = nullptr;
    for (Caught& c : caught) if (!c.e || now - c.seen > 1500) { s = &c; break; }
    if (!s) { s = &caught[0]; for (Caught& c : caught) if (c.seen < s->seen) s = &c; }
    *s = Caught{e, now};
    return true;
}
bool PullDue(uint32_t e, DWORD now) {
    for (PullSeen& s : pulled) if (s.e == e) { if (static_cast<LONG>(now - s.at) < static_cast<LONG>(pullMs)) return false; s.at = now; return true; }
    for (PullSeen& s : pulled) if (!s.e || static_cast<LONG>(now - s.at) > 30000) { s = PullSeen{e, now}; return true; }
    return false;
}

// 0.1.3.467: [Loadout] LineGunMineLifeHalf (8) and LineGunMineLifeFull (12), 5-120 s each; a full life
// under the half counts as the half.
void ReadLives(const std::string& ini) {
    auto life = [&](const char* key, const char* def, float fallback) {
        char text[32] = "";
        GetPrivateProfileStringA("Loadout", key, def, text, sizeof(text), ini.c_str());
        const float v = static_cast<float>(std::atof(text));
        return std::isfinite(v) && v >= 5.0f ? (v > 120.0f ? 120.0f : v) : (std::isfinite(v) && v > 0.0f ? 5.0f : fallback);
    };
    lifeHalf = life("LineGunMineLifeHalf", "8", 8.0f);
    lifeFull = life("LineGunMineLifeFull", "12", 12.0f);
    if (lifeFull < lifeHalf) lifeFull = lifeHalf;
}

// 0.1.3.391: DS2United.ini saved while the game runs (the Extra page's Line Gun Mines rows, the
// configurator or an editor). LineGunMineLifeHalf/Full, LineGunField and LineGunFieldHeight apply to
// the next beams and fuses at once. LineGunDurationLife needs the fuse patch, which goes in at
// start only when wanted: off at start, it stays off until a restart. Returns false then.
bool ReloadMineSettings(const std::string& ini) {
    const bool lifeWanted = GetPrivateProfileIntA("Loadout", "LineGunDurationLife", 1, ini.c_str()) != 0;
    // 0.1.3.392: before the first level the fuse patch has not been tried yet (PatchFuse runs there):
    // a save at the main menu keeps the wish for it instead of switching the life off for the session.
    const bool patchMissing = fuseTried && !fusePatched;
    durationLife = lifeWanted && !patchMissing;
    // 0.1.3.392: switched off, the fuse goes back to the game's 5 s (UpdateLife no longer sets it)
    if (!durationLife && fusePatched) mineFuse = 5.0f;
    fieldsOn = GetPrivateProfileIntA("Loadout", "LineGunField", 1, ini.c_str()) != 0;
    char text[32] = "";
    ReadLives(ini);   // 0.1.3.467
    GetPrivateProfileStringA("Loadout", "LineGunFieldHeight", "1.5", text, sizeof(text), ini.c_str());
    const float fh = static_cast<float>(std::atof(text));
    fieldHeight = std::isfinite(fh) && fh >= 0.0f ? (fh > 5.0f ? 5.0f : fh) : 1.5f;
    lifeAt = 0;   // the next UpdateLife looks again
    Line("mine settings read again: life %s (5 s, half upgraded %.0f s, fully upgraded %.0f s); walls %.1f m high%s", durationLife ? "lengthened by the Duration nodes" : "5 s", lifeHalf, lifeFull, fieldHeight,
         fieldsOn ? ", three or more mines make a field" : ", walls only");
    return !(lifeWanted && patchMissing);
}

namespace aimfsm { void Install(); }
void Install(const std::string& ini) {
    aimfsm::Install();   // 0.1.3.373
    enabled = GetPrivateProfileIntA("Loadout", "LineGunMineLasers", 1, ini.c_str()) != 0;
    const size_t slash = ini.find_last_of("\\/");
    kindFile = (slash == std::string::npos ? std::string() : ini.substr(0, slash + 1)) + "DS2LineGunMine.txt";
    if (!kindFile.empty()) {
        FILE* f = nullptr;
        if (fopen_s(&f, kindFile.c_str(), "r") == 0 && f) {
            unsigned v = 0;
            if (std::fscanf(f, "v2 %x", &v) == 1 && v) mineVtableRva = v;   // untagged files are 0.1.3.329-331 guesses
            std::fclose(f);
        }
    }
    // 0.1.3.342: the cutting settings, read whether or not the lasers are on
    {
        char text[32] = "";
        GetPrivateProfileStringA("Loadout", "LineGunLaserDamage", "20", text, sizeof(text), ini.c_str());
        const float d = static_cast<float>(std::atof(text));
        laserDamage = std::isfinite(d) && d > 0.0f ? (d > 500.0f ? 500.0f : d) : 0.0f;
        GetPrivateProfileStringA("Loadout", "LineGunLaserRadius", "1", text, sizeof(text), ini.c_str());
        const float r = static_cast<float>(std::atof(text));
        laserRadius = std::isfinite(r) && r > 0.0f ? (r > 5.0f ? 5.0f : r) : 1.0f;
        const int ms = GetPrivateProfileIntA("Loadout", "LineGunLaserTickMs", 500, ini.c_str());
        damageMs = static_cast<DWORD>(ms < 100 ? 100 : (ms > 5000 ? 5000 : ms));
    }
    // 0.1.3.347: the pull settings, read whether or not the lasers are on
    pull = GetPrivateProfileIntA("Loadout", "LineGunPull", 1, ini.c_str()) != 0;
    durationRadius = GetPrivateProfileIntA("Loadout", "LineGunDurationRadius", 1, ini.c_str()) != 0;   // 0.1.3.377
    // 0.1.3.390: the mines' life and their walls and fields
    durationLife = GetPrivateProfileIntA("Loadout", "LineGunDurationLife", 1, ini.c_str()) != 0;
    fieldsOn = GetPrivateProfileIntA("Loadout", "LineGunField", 1, ini.c_str()) != 0;
    {
        char text[32] = "";
        ReadLives(ini);   // 0.1.3.467
        GetPrivateProfileStringA("Loadout", "LineGunFieldHeight", "1.5", text, sizeof(text), ini.c_str());
        const float fh = static_cast<float>(std::atof(text));
        fieldHeight = std::isfinite(fh) && fh >= 0.0f ? (fh > 5.0f ? 5.0f : fh) : 1.5f;
        Line("mine life: %s (5 s, half upgraded %.0f s, fully upgraded %.0f s); walls %.1f m high%s", durationLife ? "the Duration nodes lengthen it" : "off, 5 s", lifeHalf, lifeFull, fieldHeight,
             fieldsOn ? ", three or more mines make a field" : ", walls only (LineGunField=0)");
    }
    vacuumProbe = GetPrivateProfileIntA("Debug", "DecompressionProbe", 0, ini.c_str()) != 0;   // 0.1.3.357
    vacuum = GetPrivateProfileIntA("Loadout", "LineGunVacuum", 1, ini.c_str()) != 0;   // 0.1.3.359
    pullItems = GetPrivateProfileIntA("Loadout", "LineGunPullItems", 1, ini.c_str()) != 0;   // 0.1.3.363
    {
        const int vms = GetPrivateProfileIntA("Loadout", "LineGunVacuumMs", 4000, ini.c_str());
        vacuumMs = static_cast<DWORD>(vms < 500 ? 500 : (vms > 30000 ? 30000 : vms));
    }
    {
        char text[32] = "";
        GetPrivateProfileStringA("Loadout", "LineGunPullRadius", "6", text, sizeof(text), ini.c_str());
        const float pr = static_cast<float>(std::atof(text));
        pullRadius = std::isfinite(pr) && pr > 0.0f ? (pr > 50.0f ? 50.0f : pr) : 6.0f;
        GetPrivateProfileStringA("Loadout", "LineGunPullForce", "12", text, sizeof(text), ini.c_str());
        const float pf = static_cast<float>(std::atof(text));
        pullForce = std::isfinite(pf) && pf > 0.0f ? (pf > 200.0f ? 200.0f : pf) : 12.0f;
        GetPrivateProfileStringA("Loadout", "LineGunPullDamage", "0", text, sizeof(text), ini.c_str());
        const float pd = static_cast<float>(std::atof(text));
        pullDamage = std::isfinite(pd) && pd >= 0.0f ? (pd > 500.0f ? 500.0f : pd) : 0.0f;
        const int pms = GetPrivateProfileIntA("Loadout", "LineGunPullMs", 400, ini.c_str());
        pullMs = static_cast<DWORD>(pms < 100 ? 100 : (pms > 5000 ? 5000 : pms));
        const int jms = GetPrivateProfileIntA("Loadout", "LineGunJamFixMs", 2500, ini.c_str());
        jamFixMs = static_cast<DWORD>(jms < 0 ? 0 : (jms > 10000 ? 10000 : jms));
        if (pull) Line("pull: the mines drag within %.1f m at %.1f m/s (force %.0f), the hit every %u ms (damage %.0f)", pullRadius, pullForce * 0.25f, pullForce, pullMs, pullDamage);
    }
    if (!enabled) return;
    Line("lasers: %s (%s)", mineVtableRva ? "the mine class is known" : "watching for the mine class", kindFile.c_str());
    if (laserDamage > 0.0f) Line("lasers: the walls cut %.0f per %u ms within %.1f m of them", laserDamage, damageMs, laserRadius);
}

// --- the vacuum probe (0.1.3.357, the user: "make enemies affected by the kinesis mine play their
// 'being blown out into vacuum' animation") ---
// What the exe says (unpacked deadspace2.exe, 09.12.): an enemy's state table goes to
// "decompressionPulled" when flag 0x24 of its flag set (entity+0x298, bit 4 of +0x29C) is raised -
// the same set the game's death raises 0x25 ("dead") in (0x00EB55D5); the setter is 0x00EA52F0,
// thiscall(entity, id). The state's DecompressionReactSM (0x00B9D2E0) drives everything through the
// enemy's DecompressionReactComponent (component type byte 0x0209001A, looked up as 0x007CF080 does)
// and that component is given its pull source - the window's entity, vtable 0x01B43D98, handler
// 0x00BA8C00 - through its own vtable +0x20 before the flag goes up. Raising the flag without a
// source would run that machine on nothing, so nothing is raised yet: the first caught enemy of
// each kind logs its component and the component's vtable slots, which is what the trigger needs
// (what +0x20 reads from the source, so a mine can stand in for the window). Read-only.
// [Debug] DecompressionProbe (off by default since 0.1.3.437; also the campaign probe in runtime_coop_phasing.inc).
constexpr uint32_t kDecompTypeByteRva = 0x1C9001A, kCompMap = 0x44, kCompTable = 0x48, kFlagSet = 0x298;
uint32_t probedKinds[8]{};
unsigned probedCount = 0;
void VacuumProbe(uint32_t enemy, uint32_t vt) {
    if (!vacuumProbe || probedCount >= std::size(probedKinds)) return;
    for (unsigned i = 0; i < probedCount; ++i) if (probedKinds[i] == vt) return;
    probedKinds[probedCount++] = vt;
    const uint32_t kindRva = vt - static_cast<uint32_t>(base);
    uint32_t flags[2]{}, table = 0, map = 0, comp = 0, compVt = 0;
    unsigned char type = 0, index = 0xFF;
    Read(enemy + kFlagSet, flags, 8);
    const bool haveType = Read(base + kDecompTypeByteRva, &type, 1);
    if (haveType && Read(enemy + kCompTable, &table, 4) && table > 0x10000 && Read(enemy + kCompMap, &map, 4) && map > 0x10000 &&
        Read(map + type + 0xC, &index, 1) && index < 0x80)
        Read(table + index * 4u, &comp, 4);
    if (!comp || comp < 0x10000 || !Read(comp, &compVt, 4)) {
        gate::Event("linegun: vacuum probe: enemy %08X (class %08X, flags %08X %08X, decompressing %d): no DecompressionReactComponent (type %u, table %08X, map %08X, index %u)",
             enemy, kindRva, flags[0], flags[1], (flags[1] >> 4) & 1, type, table, map, index);
        return;
    }
    char slots[260];
    size_t used = 0;
    for (uint32_t off = 0x0; off <= 0x60 && used < sizeof(slots) - 16; off += 4) {
        uint32_t fn = 0;
        Read(compVt + off, &fn, 4);
        used += static_cast<size_t>(std::snprintf(slots + used, sizeof(slots) - used, " +%02X=%08X", off, fn));
    }
    uint32_t words[16]{};
    Read(comp, words, sizeof(words));
    char dump[200];
    size_t u2 = 0;
    for (uint32_t w : words) u2 += static_cast<size_t>(std::snprintf(dump + u2, sizeof(dump) - u2, " %08X", w));
    gate::Event("linegun: vacuum probe: enemy %08X (class %08X, flags %08X %08X, decompressing %d) DecompressionReactComponent %08X vtable %08X (type %u, index %u)",
         enemy, kindRva, flags[0], flags[1], (flags[1] >> 4) & 1, comp, compVt, type, index);
    gate::Event("linegun: vacuum probe: component vtable slots:%s", slots);
    gate::Event("linegun: vacuum probe: component words:%s", dump);
}

// --- the vacuum pull (0.1.3.359): the mine stands in for the broken window ---
// The 0.1.3.357 probe gave the component: DecompressionReactComponent vtable 0x01B41A68 on every
// kind caught (slasher, pack, leaper...). Its +0x20 (0x00B8F430) only links a weak reference to the
// source (comp+0x14 = source+0x10, the source's reference list head at source+0x14) and sets the
// component's state +0x1C to 1; +0x28 (0x00B8F480) unlinks it and sets 0. The pulled state's machine
// (0x00B9D3E0) then reads from the source only: +0x1A0/+0x1B0 (a segment; the pull goes to its point
// nearest the enemy, 0x0084EC10), +0x0C (an attribute block: +0x4C reach, +0x50/+0x54 weakest and
// strongest pull, m/s), +0xF0 (a direction it faces, normalised by 0x00450B80) and, in the
// component's +0x18, the bit 1 of +0x1C4 (left 0). So each caught enemy gets its own static stand-in
// with those fields: a 0.6 m upright segment through the mine, the reach LineGunPullRadius, pull
// LineGunPullForce/4 .. /2 m/s, facing out from the mine. Flag 0x24 (decompressionPulled) is then
// raised with the game's setter 0x00EA52F0 if the game has not raised it itself within 300 ms (the log
// says which). After LineGunVacuumMs, or once out of reach, the component's +0x28 unlinks it and the
// game's 0x00E942D0 lowers the flag. A stand-in is reused only once nothing is linked to it (the
// game's unlink walks that list). Every call is checked against the exe's bytes first.
// [Loadout] LineGunVacuum (1; 0 = the 0.1.3.356 drag and stagger) / LineGunVacuumMs (4000).
constexpr uint32_t kCompVtableRva = 0x1741A68, kSetFlagRva = 0xAA52F0, kClearFlagRva = 0xA942D0;
constexpr uint32_t kStartPullRva = 0x78F430, kClearPullRva = 0x78F480;
constexpr uint32_t kFlagPulled = 0x24;
bool vacuumOk = false;   // the exe's bytes matched (checked at the first pull: the image is unpacked by then)
bool vacuumChecked = false;
struct alignas(16) Stand {
    unsigned char obj[0x200];   // the stand-in "window": only +0x0C/+0x10/+0x14/+0xF0/+0x1A0/+0x1B0/+0x1C4 are read
    unsigned char attrs[0x80];  // its attribute block: +0x4C reach, +0x50 weakest, +0x54 strongest
    uint32_t enemy, comp;
    DWORD start, seen, released;
    bool active, flagChecked;
};
alignas(16) Stand stands[16]{};
volatile LONG vacStarts = 0, vacOwnFlag = 0, vacGameFlag = 0, vacReleases = 0, vacFaults = 0, vacLines = 0;

bool BytesAre(uint32_t va, const unsigned char* want, size_t n) {
    unsigned char got[16]{};
    return n <= sizeof(got) && Read(va, got, n) && std::memcmp(got, want, n) == 0;
}
// 0.1.3.362: the game's own bytes, or an inline hook's jump there (E9 rel32 into our own module or
// another hook: the laser diagnostics hook SetBehaviorFlag/ClearBehaviorFlag, and a hook runs the
// original). 0.1.3.359 wanted the bytes only, so with those hooks in the pull switched itself off.
const char* SiteState(uint32_t va, const unsigned char* want, size_t n) {
    if (BytesAre(va, want, n)) return "game bytes";
    unsigned char first = 0;
    return Read(va, &first, 1) && first == 0xE9 ? "hooked (a jump, called through it)" : nullptr;
}
void VacuumInstall() {
    static const unsigned char setFlag[] = {0x56, 0x57, 0x8B, 0x7C, 0x24, 0x0C, 0x8B, 0xF1};
    static const unsigned char clearFlag[] = {0x8B, 0xD1, 0x56, 0x8B, 0x74, 0x24, 0x08, 0x8B};
    static const unsigned char startPull[] = {0x8B, 0x44, 0x24, 0x04, 0x53, 0x56, 0x8B, 0xD9};
    static const unsigned char clearPull[] = {0x56, 0x57, 0x8B, 0xF9, 0x8B, 0x4F, 0x14, 0x8D};
    uint32_t s20 = 0, s28 = 0;
    const char* set = SiteState(base + kSetFlagRva, setFlag, 8);
    const char* clear = SiteState(base + kClearFlagRva, clearFlag, 8);
    const char* start = SiteState(base + kStartPullRva, startPull, 8);
    const char* stop = SiteState(base + kClearPullRva, clearPull, 8);
    const bool slots = Read(base + kCompVtableRva + 0x20, &s20, 4) && s20 == base + kStartPullRva && Read(base + kCompVtableRva + 0x28, &s28, 4) &&
                       s28 == base + kClearPullRva;
    vacuumOk = set && clear && start && stop && slots;
    gate::Event("linegun: vacuum: %s (LineGunVacuum=%d, %u ms per pull): set flag %s, clear flag %s, start pull %s, end pull %s, component slots %s",
                vacuumOk ? "ready" : "OFF", vacuum ? 1 : 0, vacuumMs, set ? set : "DIFFERENT", clear ? clear : "DIFFERENT", start ? start : "DIFFERENT",
                stop ? stop : "DIFFERENT", slots ? "match" : "DIFFERENT");
}
uint32_t DecompComponent(uint32_t enemy) {
    uint32_t table = 0, map = 0, comp = 0, vt = 0;
    unsigned char type = 0, index = 0xFF;
    if (!Read(base + kDecompTypeByteRva, &type, 1) || !Read(enemy + kCompTable, &table, 4) || table < 0x10000 || !Read(enemy + kCompMap, &map, 4) ||
        map < 0x10000 || !Read(map + type + 0xC, &index, 1) || index >= 0x80 || !Read(table + index * 4u, &comp, 4) || comp < 0x10000 || !Read(comp, &vt, 4))
        return 0;
    return vt == base + kCompVtableRva ? comp : 0;
}
bool Pulled(uint32_t enemy) {
    uint32_t w = 0;
    return Read(enemy + kFlagSet + 4, &w, 4) && ((w >> 4) & 1);
}
__declspec(noinline) bool CallStart(uint32_t comp, uint32_t source) {
    __try { reinterpret_cast<void(__thiscall*)(uint32_t, uint32_t)>(base + kStartPullRva)(comp, source); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
__declspec(noinline) bool CallClear(uint32_t comp) {
    __try { reinterpret_cast<void(__thiscall*)(uint32_t)>(base + kClearPullRva)(comp); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
__declspec(noinline) bool CallFlag(uint32_t enemy, bool on) {
    __try {
        if (on) reinterpret_cast<void(__thiscall*)(uint32_t, uint32_t)>(base + kSetFlagRva)(enemy, kFlagPulled);
        else reinterpret_cast<void(__thiscall*)(uint32_t, uint32_t)>(base + kClearFlagRva)(enemy, kFlagPulled);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
Stand* StandOf(uint32_t enemy) {
    for (Stand& s : stands) if (s.enemy == enemy) return &s;
    return nullptr;
}
void Fill(Stand& s, const Mine& m, const float* at) {
    std::memset(s.obj, 0, sizeof(s.obj));
    std::memset(s.attrs, 0, sizeof(s.attrs));
    const uint32_t attrs = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(s.attrs));
    std::memcpy(s.obj + 0x0C, &attrs, 4);
    const float reach = Reach(), weakest = pullForce * 0.25f, strongest = pullForce * 0.5f;
    std::memcpy(s.attrs + 0x4C, &reach, 4);
    std::memcpy(s.attrs + 0x50, &weakest, 4);
    std::memcpy(s.attrs + 0x54, &strongest, 4);
    float fx = at[0] - m.x, fz = at[2] - m.z;
    const float fl = std::sqrt(fx * fx + fz * fz);
    if (fl > 0.01f) { fx /= fl; fz /= fl; } else { fx = 1.0f; fz = 0.0f; }
    const float face[4] = {fx, 0.0f, fz, 0.0f}, a[4] = {m.x, m.y - 0.3f, m.z, 1.0f}, b[4] = {m.x, m.y + 0.3f, m.z, 1.0f};
    std::memcpy(s.obj + 0xF0, face, 16);
    std::memcpy(s.obj + 0x1A0, a, 16);
    std::memcpy(s.obj + 0x1B0, b, 16);
}
// A stand-in nothing links to any more (its list head at +0x14 is empty), free for another enemy.
bool Free(const Stand& s) {
    uint32_t head = 0;
    std::memcpy(&head, s.obj + 0x14, 4);
    return !s.active && head == 0;
}
void Release(Stand& s, DWORD now, const char* why) {
    if (!s.active) return;
    const bool a = CallClear(s.comp), b = CallFlag(s.enemy, false);
    if (!a || !b) InterlockedIncrement(&vacFaults);
    s.active = false;
    s.released = now;
    InterlockedIncrement(&vacReleases);
    if (InterlockedIncrement(&vacLines) <= 40)
        gate::Event("linegun: vacuum: %08X let go (%s, %u ms)%s", s.enemy, why, now - s.start, a && b ? "" : " FAULT");
}
// Called for each living enemy the scan sees: true while the game's pull has it (the drag and the
// stagger then stay off it).
bool VacuumTick(uint32_t enemy, const Mine* m, const float* at, DWORD now) {
    if (!vacuum) return false;
    if (!vacuumChecked) { vacuumChecked = true; VacuumInstall(); }
    if (!vacuumOk) return false;
    Stand* s = StandOf(enemy);
    if (s && s->active) {
        if (!m) { Release(*s, now, "out of reach"); return false; }
        s->seen = now;
        if (!s->flagChecked && now - s->start >= 300) {
            s->flagChecked = true;
            const bool byGame = Pulled(enemy);
            bool ours = false;
            if (byGame) InterlockedIncrement(&vacGameFlag);
            else if (CallFlag(enemy, true)) { ours = true; InterlockedIncrement(&vacOwnFlag); }
            else InterlockedIncrement(&vacFaults);
            uint32_t state = 0;
            Read(s->comp + 0x1C, &state, 4);
            if (InterlockedIncrement(&vacLines) <= 40)
                gate::Event("linegun: vacuum: %08X flag 0x24 %s; flag now %d, component state %u", enemy,
                            byGame ? "raised by the game itself" : ours ? "not raised by the game: raised it" : "FAULT raising it", Pulled(enemy) ? 1 : 0, state);
        }
        if (now - s->start >= vacuumMs) { Release(*s, now, "time"); return false; }
        return true;
    }
    if (!m) return false;
    if (s && now - s->released < 3000) return false;   // a moment's rest between pulls
    const uint32_t comp = DecompComponent(enemy);
    if (!comp) return false;
    if (!s || !Free(*s)) {
        s = nullptr;
        for (Stand& c : stands) if (Free(c) && (!c.enemy || now - c.released > 3000)) { s = &c; break; }
        if (!s) return false;
    }
    Fill(*s, *m, at);
    s->enemy = enemy;
    s->comp = comp;
    s->start = s->seen = now;
    s->flagChecked = false;
    if (!CallStart(comp, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(s->obj)))) { InterlockedIncrement(&vacFaults); return false; }
    s->active = true;
    InterlockedIncrement(&vacStarts);
    uint32_t state = 0;
    Read(comp + 0x1C, &state, 4);
    if (InterlockedIncrement(&vacLines) <= 40)
        gate::Event("linegun: vacuum: %08X pulled toward mine %08X (component %08X state %u, stand-in %08X)", enemy, m->object, comp, state,
                    static_cast<uint32_t>(reinterpret_cast<uintptr_t>(s->obj)));
    return true;
}
// Enemies no scan has seen for 2 s are gone: nothing is called on them. Their component unlinks itself
// from the stand-in when it goes (or never does: that stand-in is then never reused).
void VacuumForget(DWORD now) {
    for (Stand& s : stands)
        if (s.active && now - s.seen > 2000) { s.active = false; s.released = now; }
}
bool AnyActive() {
    for (const Stand& s : stands) if (s.active) return true;
    return false;
}
// The mines are gone (or the pull is off) in a level: let go of every enemy that is still in the sim.
void VacuumDropAll(DWORD now, const char* why) {
    if (!AnyActive()) return;
    EachObject([&](uint32_t o, uint32_t) {
        if (Stand* s = StandOf(o)) if (s->active) Release(*s, now, why);
    });
    VacuumForget(now);
}

// 0.1.3.363 (the user: "the mines should also draw in items from the environment"): loose pickups
// (an Item / PickupItem nobody carries, not hidden) and kinesis props (a kinesis component) in a mine's
// reach are drawn to it through their Havok bodies' velocity (tk::SetRagdollLinearVelocity: dynamic
// bodies only), at LineGunPullForce/2 m/s, slowing in the last metre and held 0.6 m short of the mine.
// [Loadout] LineGunPullItems=1. Logged: "pull: item ..." lines.
volatile LONG itemLines = 0, itemsDrawn = 0, itemsNoBody = 0;
void PullItem(uint32_t o, uint32_t vt) {
    if ((mineVtableRva && vt == base + mineVtableRva) || IsPlayerOrNecroEntity(o)) return;
    static const uint32_t kItemHash = gate::NameHash("Item"), kPickupHash = gate::NameHash("PickupItem");
    const bool item = gate::IsA(o, vt, kPickupHash) || gate::IsA(o, vt, kItemHash);
    if (item) {
        uint32_t owner = 0;
        unsigned char hidden = 0;
        if (!Read(o + bot_sense::kItemOwner, &owner, 4) || owner || !Read(o + bot_sense::kHiddenCount, &hidden, 1) || hidden) return;
    } else {
        unsigned char type = 0;
        if (!Read(base + bot::kTkTypeRva, &type, 1) || !type || !bot::TkComponentOf(o, type)) return;
    }
    if (turret::IsBody(o) || gadgets::IsBody(o)) return;
    float p[3]{};
    if (!ObjectPos(o, p)) return;
    int best = -1;
    const float reachNow = Reach();
    float bestD2 = reachNow * reachNow;
    for (unsigned i = 0; i < mineCount; ++i) {
        const float dx = mines[i].x - p[0], dy = mines[i].y - p[1], dz = mines[i].z - p[2];
        const float d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < bestD2) { bestD2 = d2; best = static_cast<int>(i); }
    }
    if (best < 0) return;
    const Mine& m = mines[best];
    const uint32_t comp = tk::HavokComponent(o);
    uint32_t bodies = 0, n = 0;
    unsigned moved = 0;
    if (comp && Read(comp + tk::kCompBodies, &bodies, 4) && Read(comp + tk::kCompBodyCount, &n, 4) && bodies && n && n <= tk::kMaxBodies) {
        for (uint32_t i = 0; i < n && i < 8; ++i) {
            uint32_t body = 0;
            float bp[3]{};
            if (!Read(bodies + i * 4, &body, 4) || !body || !Read(body + tk::kBodyPos, bp, 12) || !std::isfinite(bp[0]) || !std::isfinite(bp[1]) || !std::isfinite(bp[2])) continue;
            const float dx = m.x - bp[0], dy = m.y + 0.3f - bp[1], dz = m.z - bp[2];
            const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            float speed = pullForce * 0.5f;
            if (speed > (dist - 0.6f) * 3.0f) speed = (dist - 0.6f) * 3.0f;
            if (speed < 0.0f) speed = 0.0f;
            const float v[3] = {dist > 0.01f ? dx / dist * speed : 0.0f, dist > 0.01f ? dy / dist * speed : 0.0f, dist > 0.01f ? dz / dist * speed : 0.0f};
            if (tk::SetRagdollLinearVelocity(body, v)) ++moved;
        }
    }
    if (moved) {
        InterlockedIncrement(&itemsDrawn);
        if (InterlockedIncrement(&itemLines) <= 16)
            Line("pull: item %08X (%s, class %08X) drawn toward mine %08X (%.1f m, %u body(ies))", o, item ? "a pickup" : "a kinesis prop", vt - static_cast<uint32_t>(base), m.object,
                 std::sqrt(bestD2), moved);
    } else if (InterlockedIncrement(&itemsNoBody) <= 10) {
        Line("pull: item %08X (%s, class %08X) in a mine's reach has no movable body (Havok component %08X, %u bodies): not drawn", o, item ? "a pickup" : "a kinesis prop",
             vt - static_cast<uint32_t>(base), comp, n);
    }
}

void PullTick(DWORD now) {
    if (!inLevel) { for (Stand& s : stands) if (s.active) { s.active = false; s.released = now; } return; }   // 0.1.3.359: the level went: call nothing
    if (!pull || !(rigSpecial::lineOwned || force)) { VacuumDropAll(now, "the pull is off"); return; }   // 0.1.3.352: the pull no longer needs the lasers on
    // 0.1.3.349: the drag (20 Hz) and the hit (per-enemy, pullMs) run off their own gates now; the
    // hit's PullDue is only consulted on a hit gate so the throttle is not spent on drag scans.
    const bool dragNow = static_cast<LONG>(now - dragAt) >= 50;
    const bool hitNow = static_cast<LONG>(now - pullAt) >= static_cast<LONG>(pullMs);
    if (!dragNow && !hitNow) return;
    if (dragNow) dragAt = now;
    if (hitNow) pullAt = now;
    const uint32_t me = LocalCampaignPlayer();
    if (!me) return;
    if (!RefreshMines(me, now)) { VacuumDropAll(now, "no mine left"); return; }   // 0.1.3.352: collect the mines for the drag (works with the lasers off)
    if (dragNow) VacuumForget(now);   // 0.1.3.359
    const float r2 = Reach() * Reach();
    const float dragSpeed = pullForce * 0.25f;   // m/s: the default 12 drags at 3
    EachObject([&](uint32_t o, uint32_t vt) {
        if (bot_sense::KindOf(vt) == coop_bot::EnemyKind::Unknown) { if (dragNow && pullItems) PullItem(o, vt); return; }   // 0.1.3.363
        if (IsPlayerOrNecroEntity(o) || phantom::Is(o)) return;
        uint32_t proxy = 0;
        if (Read(o + bot_sense::kEntityReflectable + hits::kReflectableProxy, &proxy, 4) && proxy && !hits::Authoritative(proxy)) { if (InterlockedIncrement(&diagGhost) <= 24) Line("pull: %08X known enemy class %08X is a ghost here (not this machine's owner): skipped", o, vt - static_cast<uint32_t>(base)); return; }
        float p[3]{};
        if (!ObjectPos(o, p)) return;
        int best = -1; float bestD2 = r2;
        for (unsigned i = 0; i < mineCount; ++i) {
            const float dx = mines[i].x - p[0], dy = mines[i].y - p[1], dz = mines[i].z - p[2];
            const float d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < bestD2) { bestD2 = d2; best = static_cast<int>(i); }
        }
        const uint32_t hc = hits::FindHealthComponent(o);
        float health = 0.0f;
        const bool alive = hc && Read(hc + hits::kHealthCurrent, &health, 4) && health > 0.0f;
        if (best < 0 || !alive) {   // 0.1.3.359: out of reach (or dead): the game's pull lets go
            // 0.1.3.369: a known enemy within reach but with NO discoverable health component is
            // treated as dead here (the laser pass has no such gate) and never dragged or hit.
            if (dragNow && best >= 0 && !hc) { if (InterlockedIncrement(&diagNoHealth) <= 24) Line("pull: %08X known enemy class %08X within reach has NO health component: not dragged or hit", o, vt - static_cast<uint32_t>(base)); }
            if (dragNow) VacuumTick(o, nullptr, p, now);
            return;
        }
        const Mine& m = mines[best];
        fxlook::Keep(fxlook::kMineGrab, m.object, now);   // 0.1.3.363: effect 2 on the mine while it holds an enemy (was the kinesis look on the enemy)
        const bool caughtNow = FirstCatch(o, now);   // every scan: keeps it caught while in reach
        if (caughtNow) VacuumProbe(o, vt);   // 0.1.3.357: read-only, the first of each kind
        if (dragNow && VacuumTick(o, &m, p, now)) return;   // 0.1.3.359: the game's own decompression pull has it
        if (const Stand* st = StandOf(o)) if (st->active) return;   // ... also between the 20 Hz scans: no drag, no stagger
        // 0.1.3.349: the drag itself - a step toward the mine, stopping 0.45 m short of it
        if (dragNow) {
            const float dist = std::sqrt(bestD2);
            if (dist > 0.5f) {
                float step = dragSpeed * 0.05f;
                const float maxStep = dist - 0.45f;
                if (step > maxStep) step = maxStep;
                if (step > 0.001f) {
                    const float nx = p[0] + (m.x - p[0]) / dist * step;
                    const float ny = p[1] + (m.y - p[1]) / dist * step;
                    const float nz = p[2] + (m.z - p[2]) / dist * step;
                    const bool moved = bot::MoveEntity(o, coop_bot::Vec3{nx, ny, nz}, 0.0f);
                    if (moved && InterlockedIncrement(&dragLines) <= 12)
                        Line("pull: %08X dragged toward mine %08X (%.1f m, %.1f m/s, the body moved)", o, m.object, dist, dragSpeed);
                    else if (!moved && InterlockedIncrement(&diagDragFailed) <= 24)
                        Line("pull: %08X known enemy class %08X within reach: MoveEntity refused, body would not move", o, vt - static_cast<uint32_t>(base));
                }
            }
        }
        if (!caughtNow) return;   // 0.1.3.356: one stagger when caught (was a hit every LineGunPullMs)
        coop_bot::Vec3 at{p[0], p[1], p[2]}, dir = coop_bot::Sub(coop_bot::Vec3{m.x, m.y + 0.3f, m.z}, at);
        const float len = coop_bot::Length(dir);
        if (!(len > 0.05f)) return;
        dir = coop_bot::Scale(dir, 1.0f / len);
        std::memset(pullDd, 0, sizeof(pullDd));
        const unsigned char* tp = hitmsg::Template();
        for (unsigned off : {0x00u, 0x54u, 0x5Cu, 0x60u, 0x64u, 0x68u, 0x6Cu, 0x90u}) std::memcpy(pullDd + off, tp + off, 4);
        const float where[4] = {at.x, at.y + 1.0f, at.z, 1.0f};
        const float d[3] = {dir.x, dir.y, dir.z};
        const float amount = pullDamage >= 1.0f ? pullDamage : 1.0f;   // 0.1.3.356: at least 1, so the gate takes it and it staggers
        const float forceNow = pullForce;
        const int joint = superk::JointOf(o, 10);
        const uint32_t part = joint >= 0 ? static_cast<uint32_t>(joint) : 0u;
        const uint32_t attacker = me + 0x10;
        std::memcpy(pullDd + 0x40, where, 16);
        std::memcpy(pullDd + 0x50, &amount, 4);
        std::memcpy(pullDd + 0x58, &part, 4);
        std::memcpy(pullDd + 0x70, d, 12);
        std::memcpy(pullDd + 0x7C, &forceNow, 4);
        std::memcpy(pullDd + 0x80, &attacker, 4);
        std::memcpy(pullDd + 0x94, &kPullInflictor, 4);
        const int r = superk::CallHit(o, hc, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pullDd)));
        if (InterlockedIncrement(&pullLines) <= 20)
            Line("pull: %08X dragged toward mine %08X (%.1f m, force %.0f, damage %.0f, hit %s)", o, m.object,
                std::sqrt(bestD2), pullForce, pullDamage, r == 1 ? "taken" : r == 0 ? "refused" : "FAULT");
    });
}

// --- jam log (0.1.3.371; the user: "sometimes the linegun "jams" this is a base game bug", then "Add the jam log").
// 0.1.3.372: the user's clip shows the Line Gun's muzzle flash with no blade and the clip staying at 3.
// Gun::Shoot (0x00DC7D30, the Line Gun vtable's +0x2B0; runtime_detonator_mines.inc hooks it) calls
// +0x2F8 (0x00DDBB20, the blade) and then plays the muzzle effects whatever happened, so every Line Gun
// Shoot of the local Isaac is now checked: "linegun: shoot: no blade" when gun+0x374 (the fired object)
// did not change, "no ammo used" when the clip did not drop. 0.1.3.371's press watcher took the Line
// Gun's slow refire for jams (the shot came 1.3-2 s after the press); a press now counts as a jam only
// when no Gun::Shoot ran within 2.5 s while he still aimed, and the line says whether the game had
// thrown him out of aim (the gun's aim flag, +0x390 bit 3).
namespace jam {
constexpr uint32_t kLo = 0x2F0, kHi = 0x460, kWords = (kHi - kLo) / 4;
uint32_t good[kWords], gun = 0;
bool haveGood = false, wasFire = false;
DWORD pressAt = 0, lastShootAt = 0;
int clipAtPress = -1; DWORD completedAt = 0;   // 0.1.3.397: the clip at the press; when the reload finished under a held press
bool aimHeld = false; unsigned cancelLines = 0;   // 0.1.3.398: the pad's aim this frame (ShootWatch logs the game's out-of-aim shots against it); cancelled-press lines
int clipBefore = 0;
uint32_t firedBefore = 0;
volatile LONG shoots = 0, blades = 0, noBlade = 0, noAmmo = 0, jams = 0, fixes = 0;
LONG pressShoots = 0;
unsigned lines = 0, shootLines = 0;
void Diff(const uint32_t* now, char* out, size_t size) {
    size_t used = 0;
    out[0] = 0;
    if (!haveGood) { std::snprintf(out, size, " no shot seen yet"); return; }
    for (uint32_t i = 0; i < kWords && used + 24 < size; ++i)
        if (now[i] != good[i]) used += std::snprintf(out + used, size - used, " +%03X:%08X->%08X", kLo + i * 4, good[i], now[i]);
    if (!used) std::snprintf(out, size, " none");
}
bool Mine(uint32_t g) {   // the local Isaac's Line Gun
    uint32_t vt = 0, owner = 0;
    const uint32_t me = LocalCampaignPlayer();
    return me && Read(g, &vt, 4) && vt == base + kLineGunVtableRva && Read(g + 0x240, &owner, 4) && owner - 0x10 == me;
}
// Gun::Shoot, game thread: before (after = false) and after the game's own.
void ShootWatch(uint32_t g, bool after) {
    if (!Mine(g)) return;
    int clip = 0;
    uint32_t fired = 0, flags = 0;
    Read(g + 0x39C, &clip, 4);
    Read(g + kLineGunFired, &fired, 4);
    if (!after) { clipBefore = clip; firedBefore = fired; return; }
    Read(g + 0x390, &flags, 4);
    InterlockedIncrement(&shoots);
    ++pressShoots;
    laserdiag::firewin::MarkShot();   // 0.1.3.382
    lastShootAt = GetTickCount();
    // 0.1.3.398: the user reports the weapon firing when not aimed. Every Gun::Shoot the game
    // itself runs while the aim button is not held is logged here, so the next occurrence says
    // whether the game fired out of aim (the mod's own fix shots are gated on aim and log a
    // "jam fix:" line of their own, so they can never be confused with these).
    if (!aimHeld && shootLines < 60) { ++shootLines; Line("shoot: Gun::Shoot ran while the aim button was NOT held - an out-of-aim shot (the game's own)"); }
    const bool blade = fired && fired != firedBefore, spent = clip < clipBefore;
    if (blade) InterlockedIncrement(&blades); else InterlockedIncrement(&noBlade);
    if (!spent) InterlockedIncrement(&noAmmo);
    uint32_t words[kWords];
    const bool readWords = Read(g + kLo, words, sizeof(words));
    if ((!blade || !spent) && shootLines < 60) {
        ++shootLines;
        char diff[700];
        if (readWords) Diff(words, diff, sizeof(diff)); else std::snprintf(diff, sizeof(diff), " unreadable");
        Line("shoot: %s%s: clip %d -> %d, fired %08X -> %08X, flags %08X, held body %08X; differs from the last shot with a blade:%s",
             blade ? "" : "no blade", spent ? "" : (blade ? "no ammo used" : ", no ammo used"), clipBefore, clip, firedBefore, fired, flags,
             unsigned(tk::LocalHeldBody()), diff);
    } else if (shootLines < 8) {
        ++shootLines;
        Line("shoot: blade %08X, clip %d -> %d, flags %08X", fired, clipBefore, clip, flags);
    }
    if (blade && readWords) { std::memcpy(good, words, sizeof(good)); haveGood = true; }
}
// 0.1.3.396: Gun::Shoot (0x00DC7D30) on the Line Gun in his hands, game thread. The inline hook sits
// at the entry, so the call runs OnShoot -> ShootWatch like any shot of the game's: the shot gets its
// own "shoot:" line, and the jam fix's line says the mod asked for it.
bool CallFixShoot(uint32_t g) {
    __try {
        reinterpret_cast<void(__thiscall*)(void*, int)>(base + 0x9C7D30)(reinterpret_cast<void*>(g), 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
void Tick(DWORD now) {
    const uint32_t me = inLevel ? LocalCampaignPlayer() : 0;
    uint32_t ref = 0;
    if (!HoldingLineGun(me) || !Read(me + bot::kActiveItem, &ref, 4)) { wasFire = false; pressAt = 0; return; }
    const uint32_t g = ref - 0x10;
    if (g != gun) { gun = g; haveGood = false; pressAt = 0; }
    uint32_t controller = ~0u, dm = 0;
    uint16_t b = 0;
    if (!Read(me + 0x41C, &controller, 4) || controller >= 16 || !Read(base + bot::kDeviceManagerRva, &dm, 4) || !dm ||
        !Read(dm + bot::kPadBase + controller * bot::kPadSize + 0x10, &b, 2)) return;
    const bool fire = (b & bot::kFire) != 0, aim = (b & bot::kAim) != 0;
    if (fire && !wasFire && aim) {   // 0.1.3.397: a new press takes over a pending one; the clip at the press splits the two stories below
        pressAt = now; pressShoots = 0; completedAt = 0;
        clipAtPress = -1;
        Read(g + 0x39C, &clipAtPress, 4);
    }
    if (fire && !wasFire && aim) laserdiag::firewin::Open(now);   // 0.1.3.382
    wasFire = fire;
    aimHeld = aim;   // 0.1.3.398
    if (!pressAt) return;
    if (pressShoots) { pressAt = 0; return; }   // Gun::Shoot ran for this press (its own line says what it made)
    // 0.1.3.397: a press that fell inside an automatic reload is its own story (the user: held fire
    // during a reload fires when the reload finishes). The game owes nothing until the clip is back;
    // a release before the refill is no press at all (the 21:47:06 verdict was one of those), and a
    // completion shot the game swallows is fired by the mod 150 ms after the refill.
    if (clipAtPress <= 0) {
        int clip = 0;
        if (!Read(g + 0x39C, &clip, 4)) return;
        if (clip <= 0) {
            if (!fire || !aim || now - pressAt > 10000) pressAt = 0;   // released mid-reload, or too old to be anybody's
            return;
        }
        if (!fire || !aim) { pressAt = 0; return; }             // let go of fire or aim after the refill: nothing was owed (the user: never fire out of aim)
        if (!completedAt) completedAt = now;                   // the reload finished under a held press
        if (now - completedAt < 150) return;                   // the game's own completion shot gets its moment
        if (CallFixShoot(g)) {
            pressAt = 0;
            Line("jam fix: fire was held through the auto-reload and the game ran no Gun::Shoot when it finished - the mod called Gun::Shoot itself (fix #%u)", (unsigned)InterlockedIncrement(&fixes));
        }
        return;
    }
    // 0.1.3.398: the aim button released before the owed shot - cancel it. 0.1.3.396/397 fired the
    // owed shot at the window moment whatever the pad did after the press, so a press whose aim was
    // let go in the meantime still produced a shot out of aim (the user: "the weapon will fire when
    // not aimed"). A release now cancels the pending press; re-pressing starts a new one.
    if (!aim) {
        pressAt = 0;
        if (cancelLines < 20) { ++cancelLines; Line("jam fix: the aim button was released before the owed shot - cancelled, no shot fired"); }
        return;
    }
    // 0.1.3.396: the jam fix. The game plays the firing animation and never calls Gun::Shoot (the
    // 12.12 logs: item state 7 runs 766-953 ms, no blade, clip untouched). At jamFixMs after the
    // press - default 2500, the same moment the verdict below would fire - the mod calls Gun::Shoot
    // itself; the shot then runs through the game's own hook. Lower it with care: a legitimate slow
    // refire once came 1.3-2 s after the press, and a fix that beats the game's own late shot
    // would fire the gun twice.
    if (jamFixMs && now - pressAt >= jamFixMs) {
        int clip = 0;
        if (Read(g + 0x39C, &clip, 4) && clip > 0 && CallFixShoot(g)) {
            const DWORD pressed = pressAt;
            pressAt = 0;
            InterlockedIncrement(&fixes);
            Line("jam fix: a press %u ms ago with clip %d ran no Gun::Shoot - the mod called Gun::Shoot itself (fix #%u)", (unsigned)(now - pressed), clip, (unsigned)fixes);
            return;
        }
    }
    if (now - pressAt < 2500) return;
    pressAt = 0;
    int clip = 0, cap = 0;
    uint32_t flags = 0, fired = 0, words[kWords];
    Read(g + 0x39C, &clip, 4);
    Read(g + 0x3E4, &cap, 4);
    Read(g + 0x390, &flags, 4);
    Read(g + kLineGunFired, &fired, 4);
    if (clip <= 0) return;   // empty: the game reloads, not a jam
    InterlockedIncrement(&jams);
    if (lines >= 60) return;
    ++lines;
    char diff[700];
    if (Read(g + kLo, words, sizeof(words))) Diff(words, diff, sizeof(diff)); else std::snprintf(diff, sizeof(diff), " unreadable");
    Line("jam? a press while aiming ran no Gun::Shoot in 2.5 s (last Shoot %.1f s ago): clip %d/%d flags %08X (aim flag %s) pad now %04X%s, held body %08X; differs from the last shot with a blade:%s",
         lastShootAt ? (now - lastShootAt) / 1000.0f : -1.0f, clip, cap, flags, (flags & 8) ? "set" : "CLEAR", unsigned(b),
         aim ? "" : " (aim released)", unsigned(tk::LocalHeldBody()), diff);
    cutscene::padtrace::Dump("Line Gun jam", 3500);   // 0.1.3.381
    laserdiag::firewin::Dump("jam");   // 0.1.3.382
}
}  // namespace jam

// --- the aim state machine (0.1.3.373; the user's 0.1.3.372 log: Isaac was thrown out of aim 50 times in one
// session, often 50-150 ms after aiming, 39 of them after the debug jump to CH05; each time through the
// entry action 0x18 of the player's state machine (vtable 0x01B26740: 0x0087FC40, whose 0x18 path clears the
// aim flag at 0x0087FCAE). The machine's update (0x013E2CF0, shared by every state machine; the watchdog
// already hooks it, so it is left alone) tests the current state's transitions: a condition id through
// vtable +0xC (0x0087FD60, hooked here) or an event mask, then sets the new state (+0xC) and runs its entry
// actions (vtable +8, hooked here). The conditions that came back true in the same update are kept; when
// action 0x18 runs, "linegun: aim machine: thrown out of aim" names the state before and after and those
// conditions ("none": an event-mask transition), so the rule doing it is known.)
// 0.1.3.376: what drops Isaac's aim. The 0.1.3.374 log (12.12.) named the rule
// behind every forced drop: condition 11 of the aim machine, "bit 0 of the byte
// at Isaac+0x4D0 is clear" (0x0087FDAD). No instruction in the player code
// writes that byte directly, so a hardware write watch (debug register 0, on
// the game thread) catches every write to it and records the code that did it.
// Each time bit 0 drops the log names that code and its callers; the user's
// hits (staggers) drop it too, so the line also says whether the aim button was
// held. Separately, the aim entry action (0x17, 0x0087FCBF) sets aim and clears
// it again on the spot when the input query 0x0086EE10 or the check 0x0085E630
// says no (the 15 ms "aim then drop" of 12.12.): every entry that ends without
// aim while the aim button is held gets a line with those inputs.
namespace aimwatch {
constexpr uint32_t kFlagOffset = 0x4D0;
constexpr int kRing = 64;
struct Hit { uint32_t after, value, ret[6]; DWORD tick; uint32_t old; };
Hit ring[kRing];
LONG head = 0, tail = 0;               // both only touched on the game thread
volatile uint32_t target = 0;          // the byte watched (Isaac+0x4D0), 0 while unarmed
volatile DWORD gameThread = 0;
uint32_t lastSeen = 0, h0 = 0;   // 0.1.3.385: the clip, 4 bytes
volatile LONG traps = 0, armState = 0; // 0 idle, 1 arming, 2 armed, 3 refused/failed
volatile uint32_t armedFor = 0;
char armNote[96]{};
PVOID veh = nullptr;
int clearedLines = 0, setLines = 0, refusedLines = 0;

// The trap fires after the writing instruction, on the thread that wrote.
LONG CALLBACK OnTrap(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP) return EXCEPTION_CONTINUE_SEARCH;
    CONTEXT* c = e->ContextRecord;
    if (!(c->Dr6 & 1) || GetCurrentThreadId() != gameThread) return EXCEPTION_CONTINUE_SEARCH;
    c->Dr6 &= ~0xFul;
    InterlockedIncrement(&traps);
    const uint32_t t = target;
    if (!t) return EXCEPTION_CONTINUE_EXECUTION;
    const uint32_t v = *reinterpret_cast<volatile uint32_t*>(t);   // just written, so readable
    if (v == lastSeen) return EXCEPTION_CONTINUE_EXECUTION;
    h0 = lastSeen;
    lastSeen = v;
    if (head - tail >= kRing) return EXCEPTION_CONTINUE_EXECUTION;   // the log is behind: drop
    Hit& h = ring[head % kRing];
    h.after = c->Eip;
    h.value = v;
    h.old = h0;
    h.tick = GetTickCount();
    int n = 0;
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(c->Esp));
    for (int i = 0; i < 96 && n < 6; ++i) {
        uint32_t w = 0;
        if (!Read(reinterpret_cast<uintptr_t>(sp + i), &w, 4)) break;
        if (w >= base + 0x1000 && w < base + hits::kCodeEnd) h.ret[n++] = w;
    }
    while (n < 6) h.ret[n++] = 0;
    ++head;
    return EXCEPTION_CONTINUE_EXECUTION;
}

struct ArmJob { DWORD thread; uint32_t address; };
// Debug registers of another thread: suspend it, set DR0/DR7, resume. Runs on
// its own short thread because a thread cannot do this to itself.
DWORD WINAPI ArmThread(void* p) {
    const ArmJob job = *static_cast<ArmJob*>(p);
    delete static_cast<ArmJob*>(p);
    HANDLE th = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_SET_CONTEXT, FALSE, job.thread);
    if (!th) { std::snprintf(armNote, sizeof(armNote), "OpenThread error %lu", GetLastError()); InterlockedExchange(&armState, 3); return 0; }
    LONG result = 3;
    if (SuspendThread(th) != static_cast<DWORD>(-1)) {
        CONTEXT c{};
        c.ContextFlags = CONTEXT_DEBUG_REGISTERS;
        if (GetThreadContext(th, &c)) {
            const bool ours = c.Dr0 == armedFor;
            if ((c.Dr7 & 1) && !ours) {
                std::snprintf(armNote, sizeof(armNote), "DR0 is in use by something else (DR7 %08lX)", static_cast<unsigned long>(c.Dr7));
            } else {
                c.Dr0 = job.address;
                c.Dr7 = (c.Dr7 & ~0xF0003ul) | (job.address ? 1ul | (1ul << 16) | (3ul << 18) : 0ul);   // L0, write, 4 bytes (0.1.3.385)
                if (SetThreadContext(th, &c)) { result = job.address ? 2 : 0; armNote[0] = 0; }
                else std::snprintf(armNote, sizeof(armNote), "SetThreadContext error %lu", GetLastError());
            }
        } else {
            std::snprintf(armNote, sizeof(armNote), "GetThreadContext error %lu", GetLastError());
        }
        ResumeThread(th);
    } else {
        std::snprintf(armNote, sizeof(armNote), "SuspendThread error %lu", GetLastError());
    }
    CloseHandle(th);
    if (result == 2 || result == 0) armedFor = job.address;
    InterlockedExchange(&armState, result);
    return 0;
}

// Only called while no arming job runs (armState != 1).
void Arm(uint32_t address) {
    InterlockedExchange(&armState, 1);
    auto* job = new ArmJob{GetCurrentThreadId(), address};
    if (HANDLE t = CreateThread(nullptr, 0, ArmThread, job, 0, nullptr)) CloseHandle(t);
    else { delete job; InterlockedExchange(&armState, 3); }
}

bool Pad(uint32_t me, uint16_t& b) {
    uint32_t controller = ~0u, dm = 0;
    return Read(me + 0x41C, &controller, 4) && controller < 16 && Read(base + bot::kDeviceManagerRva, &dm, 4) && dm &&
           Read(dm + bot::kPadBase + controller * bot::kPadSize + 0x10, &b, 2);
}

void Event(int& count, int cap, const char* format, ...) {
    if (count >= cap) return;
    ++count;
    char buffer[400];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    gate::Event("linegun: %s", buffer);
}

void Tick(DWORD now) {
    const uint32_t me = inLevel ? LocalCampaignPlayer() : 0;
    if (!veh) {
        veh = AddVectoredExceptionHandler(1, OnTrap);
        gate::Event("linegun: aim flag watch: exception handler %s", veh ? "added" : "NOT added");
        if (!veh) veh = reinterpret_cast<PVOID>(1);   // don't retry every frame
    }
    gameThread = GetCurrentThreadId();
    // 0.1.3.385: the clip of the Line Gun in his hands (the jam: an automatic reload while aiming
    // refills it, the item machine stays in its empty state 6). Was Isaac+0x4D0 until then.
    uint32_t gunRef = 0;
    const uint32_t want = me && HoldingLineGun(me) && Read(me + bot::kActiveItem, &gunRef, 4) && gunRef > 0x10010 ? gunRef - 0x10 + 0x39C : 0;
    static LONG reported = -1;
    const LONG state = armState;
    if (state != 1 && want != armedFor) {
        if (want) Read(want, &lastSeen, 4);
        target = want;
        Arm(want);
    }
    if (state != reported && state != 1) {
        reported = state;
        if (state == 2) { static int armLines = 0; if (++armLines <= 5) gate::Event("linegun: clip watch: armed on the Line Gun clip %08X (now %u)", armedFor, lastSeen); }
        else if (state == 3) gate::Event("linegun: clip watch: NOT armed: %s", armNote);
    }
    while (tail < head) {
        const Hit& h = ring[tail % kRing];
        ++tail;
        uint16_t b = 0;
        const bool pad = me && Pad(me, b);
        uint32_t st = 0;
        if (laserdiag::firewin::lastSm) Read(laserdiag::firewin::lastSm + 0xC, &st, 4);
        const bool refill = h.old == 0 && h.value > 0;
        Event(refill ? clearedLines : setLines, refill ? 60 : 40,
              "clip watch: Line Gun clip %u -> %u%s by the code before %08X, callers %08X %08X %08X %08X %08X %08X; %u ms ago, item state now %u, pad %04X, last Shoot %ld ms ago",
              h.old, h.value, refill ? " (REFILL)" : "", h.after, h.ret[0], h.ret[1], h.ret[2], h.ret[3], h.ret[4], h.ret[5],
              static_cast<unsigned>(now - h.tick), st, b, jam::lastShootAt ? static_cast<long>(now - jam::lastShootAt) : -1L);
        (void)pad;
    }
}

// Called by aimfsm around the aim entry action (0x17).
// 0.1.3.378: the aim action (0x17, 0x0087FCBF) runs again while aiming and lets
// go of aim (Isaac+0x298 bit 7, cleared at 0x0087FD53) when either
//   the aim input query 0x0086EE10 says no and Isaac+0x29C bit 11 is clear, or
//   0x0086BEE0 finds no ready item: the held item's +0x310 bit 0 is clear.
// The 12.12. jam (0.1.3.376) went this way with no hit. Every drop by this action
// is logged with both answers and the raw pad, so the next jam shows which one.
void EntryLog(uint32_t owner, bool inputSaysAim, uint32_t flags29c, uint32_t item310, bool itemOk, uint32_t aimBefore, uint32_t aimAfter) {
    const uint32_t me = LocalCampaignPlayer();
    if (!me || owner != me || !(aimBefore & 0x80) || (aimAfter & 0x80)) return;   // only when this action dropped aim
    uint16_t b = 0;
    const bool pad = Pad(me, b);
    const bool held = pad && (b & bot::kAim);
    const char* why = !itemOk ? "the held item is not ready (+0x310 bit 0 clear)"
                    : !inputSaysAim ? "the aim input query says the button is up" : "unknown (both checks passed)";
    static int released = 0;   // 0.1.3.381: ordinary releases filled the 80 lines before the jam (12.12.)
    if (!held && ++released > 10) return;
    if (held) cutscene::padtrace::Dump("aim let go while held", 2000);
    Event(refusedLines, 80, "aim machine: aim let go by the aim action%s: %s; input query (0x0086EE10) %s, Isaac+0x29C bit 11 %s, "
          "item+0x310 %08X, pad %04X (%s), Line Gun %s, last Shoot %ld ms ago",
          held ? " WHILE THE AIM BUTTON IS HELD" : "", why, inputSaysAim ? "AIM" : "no aim", (flags29c >> 11) & 1 ? "set" : "clear",
          item310, b, pad ? (held ? "aim held" : "aim not held") : "unread", HoldingLineGun(me) ? "held" : "not held",
          jam::lastShootAt ? static_cast<long>(GetTickCount() - jam::lastShootAt) : -1L);
}

// 0.1.3.378: the held Line Gun's "ready" bit (+0x310 bit 0) over time.
int readyLines = 0;
void ReadyTick(DWORD now) {
    {   // 0.1.3.385: the item machine's state (+0xC) over time while the Line Gun is held
        static uint32_t lastState = ~0u;
        static DWORD stateSince = 0;
        static int stateLines = 0;
        const uint32_t me0 = inLevel ? LocalCampaignPlayer() : 0;
        uint32_t st = 0, ref0 = 0;
        int32_t clip0 = -1;
        const uint32_t sm = laserdiag::firewin::lastSm;
        if (me0 && sm && HoldingLineGun(me0) && Read(sm + 0xC, &st, 4)) {
            if (st != lastState) {
                if (lastState != ~0u && stateLines < 200) {
                    ++stateLines;
                    uint16_t b0 = 0;
                    Pad(me0, b0);
                    if (Read(me0 + bot::kActiveItem, &ref0, 4) && ref0 > 0x10010) Read(ref0 - 0x10 + 0x39C, &clip0, 4);
                    gate::Event("linegun: item state %u -> %u after %lu ms, clip %d, pad %04X, last Shoot %ld ms ago", lastState, st,
                                static_cast<unsigned long>(now - stateSince), clip0, b0, jam::lastShootAt ? static_cast<long>(now - jam::lastShootAt) : -1L);
                }
                lastState = st;
                stateSince = now;
            }
        } else {
            lastState = ~0u;
        }
    }
    static uint32_t lastItem = 0, lastBit = 2;
    static DWORD since = 0;
    const uint32_t me = inLevel ? LocalCampaignPlayer() : 0;
    uint32_t ref = 0, v = 0;
    if (!me || !HoldingLineGun(me) || !Read(me + bot::kActiveItem, &ref, 4) || ref < 0x10010 || !Read(ref - 0x10 + 0x310, &v, 4)) { lastItem = 0; return; }
    const uint32_t bit = v & 1;
    if (ref == lastItem && bit != lastBit) {
        uint16_t b = 0;
        const bool pad = Pad(me, b);
        Event(readyLines, 120, "Line Gun ready bit (+0x310 bit 0) %u -> %u after %lu ms (+0x310 %08X), pad %04X (%s), last Shoot %ld ms ago",
              lastBit, bit, static_cast<unsigned long>(now - since), v, b, pad ? ((b & bot::kAim) ? "aim held" : "aim not held") : "unread",
              jam::lastShootAt ? static_cast<long>(now - jam::lastShootAt) : -1L);
    }
    if (ref != lastItem || bit != lastBit) since = now;
    lastItem = ref;
    lastBit = bit;
}
}  // namespace aimwatch

namespace aimfsm {
constexpr uint32_t kVtableRva = 0x1726740, kCondRva = 0x47FD60, kActionRva = 0x47FC40;
safetyhook::InlineHook condHook, actionHook;
uint32_t condMachine = 0, condState = 0, trueIds[12], trueParams[12];
DWORD condAt = 0;
int trueCount = 0;
volatile LONG drops = 0;
unsigned lines = 0;
bool __fastcall OnCond(uint32_t m, void*, uint32_t a0, float a1, uint32_t id, uint32_t param) {
    const bool r = condHook.thiscall<bool>(reinterpret_cast<void*>(m), a0, a1, id, param);
    uint32_t state = 0;
    Read(m + 0xC, &state, 4);
    const DWORD now = GetTickCount();
    if (m != condMachine || state != condState || now != condAt) { condMachine = m; condState = state; condAt = now; trueCount = 0; }
    if (r && trueCount < 12) { trueIds[trueCount] = id; trueParams[trueCount] = param; ++trueCount; }
    return r;
}
bool inputQueryOk = false;
// 0.1.3.385: the item machine's condition evaluator (vtable 0x01B272F8 slot +0xC, 0x00888BE0,
// thiscall, id = 3rd argument, ids 0x0B..0x1C): each id's answer is noted in the trigger
// window when it differs from the last one noted for that id in the window.
safetyhook::InlineHook itemCondHook;
uint32_t condSeen = 0, condVal = 0;
DWORD condWindow = 0;
bool __fastcall OnItemCond(uint32_t sm, void*, uint32_t a0, uint32_t a1, uint32_t id, uint32_t a3) {
    const bool r = itemCondHook.thiscall<bool>(reinterpret_cast<void*>(sm), a0, a1, id, a3);
    if (laserdiag::firewin::Recording() && sm == laserdiag::firewin::lastSm && id >= 0xB && id < 0xB + 32) {
        if (condWindow != laserdiag::firewin::openedAt) { condWindow = laserdiag::firewin::openedAt; condSeen = condVal = 0; }
        const uint32_t bit = 1u << (id - 0xB);
        if (!(condSeen & bit) || ((condVal & bit) != 0) != r) {
            condSeen |= bit;
            condVal = r ? (condVal | bit) : (condVal & ~bit);
            uint32_t st = 0;
            Read(sm + 0xC, &st, 4);
            laserdiag::firewin::Note('c', id, st, st, r ? 1 : 0);
        }
    }
    return r;
}
bool __fastcall OnAction(uint32_t m, void*, uint32_t a0, float a1, uint32_t a2, uint32_t action, uint32_t param) {
    if (action == 0x17) {   // 0.1.3.376: aim entry; see aimwatch
        uint32_t owner = 0, f29c = 0;
        const uint32_t me = LocalCampaignPlayer();
        if (inputQueryOk && Read(m + 0x50, &owner, 4) && owner && owner == me) {
            Read(owner + 0x29C, &f29c, 4);
            using Query = bool (__cdecl*)(uint32_t);
            const bool input = reinterpret_cast<Query>(base + 0x46EE10)(owner);   // the same query the action makes next
            uint32_t ref = 0, i310 = 0, aimBefore = 0, aimAfter = 0;
            const bool itemOk = Read(owner + bot::kActiveItem, &ref, 4) && ref > 0x10010 && Read(ref - 0x10 + 0x310, &i310, 4) && (i310 & 1);
            Read(owner + 0x298, &aimBefore, 4);
            const bool r = actionHook.thiscall<bool>(reinterpret_cast<void*>(m), a0, a1, a2, action, param);
            Read(owner + 0x298, &aimAfter, 4);
            laserdiag::firewin::Note('a', action, aimBefore & 0x80, aimAfter & 0x80, r ? 1 : 0);   // 0.1.3.382 (aim flag, not state)
            aimwatch::EntryLog(owner, input, f29c, i310, itemOk, aimBefore, aimAfter);
            return r;
        }
    }
    if (laserdiag::firewin::Recording()) {   // 0.1.3.382: every aim machine action after a press of fire
        uint32_t owner = 0, st0 = 0, st1 = 0;
        if (action != 0x18 && Read(m + 0x50, &owner, 4) && owner && owner == LocalCampaignPlayer()) {
            Read(m + 0xC, &st0, 4);
            const bool r = actionHook.thiscall<bool>(reinterpret_cast<void*>(m), a0, a1, a2, action, param);
            Read(m + 0xC, &st1, 4);
            laserdiag::firewin::Note('a', action, st0, st1, r ? 1 : 0);
            return r;
        }
    }
    if (action == 0x18) {
        InterlockedIncrement(&drops);
        if (lines < 80) {
            ++lines;
            uint32_t to = 0, owner = 0;
            Read(m + 0xC, &to, 4);
            Read(m + 0x50, &owner, 4);
            const bool same = m == condMachine && GetTickCount() - condAt <= 1;
            char ids[200];
            size_t used = 0;
            ids[0] = 0;
            for (int i = 0; same && i < trueCount && used + 24 < sizeof(ids); ++i)
                used += std::snprintf(ids + used, sizeof(ids) - used, " %u(%08X)", trueIds[i], trueParams[i]);
            const uint32_t me = LocalCampaignPlayer();
            int clip = -1;
            uint32_t ref = 0, flags = 0;
            if (me && Read(me + bot::kActiveItem, &ref, 4) && ref > 0x10010) { Read(ref - 0x10 + 0x39C, &clip, 4); Read(ref - 0x10 + 0x390, &flags, 4); }
            Line("aim machine: thrown out of aim (#%ld): machine %08X state %ld -> %u, true conditions:%s; owner %08X (local Isaac %08X), Line Gun %s, clip %d, gun flags %08X, last Shoot %ld ms ago",
                 static_cast<long>(drops), m, same ? static_cast<long>(condState) : -1L, to, (same && trueCount) ? ids : " none (an event-mask transition)", owner, me,
                 HoldingLineGun(me) ? "held" : "not held", clip, flags, jam::lastShootAt ? static_cast<long>(GetTickCount() - jam::lastShootAt) : -1L);
        }
    }
    return actionHook.thiscall<bool>(reinterpret_cast<void*>(m), a0, a1, a2, action, param);
}
void Install() {
    static const unsigned char cond[] = {0x8B, 0x54, 0x24, 0x0C, 0x8B, 0xC2, 0x83, 0xE8, 0x0B};
    static const unsigned char act[] = {0x53, 0x56, 0x8B, 0xF1, 0x8B, 0x4C, 0x24, 0x18};
    unsigned char b[16]{};
    uint32_t vt2 = 0, vt3 = 0;
    const bool ok = Read(base + kCondRva, b, sizeof(cond)) && !std::memcmp(b, cond, sizeof(cond)) &&
                    Read(base + kActionRva, b, sizeof(act)) && !std::memcmp(b, act, sizeof(act)) &&
                    Read(base + kVtableRva + 8, &vt2, 4) && vt2 == base + kActionRva && Read(base + kVtableRva + 0xC, &vt3, 4) && vt3 == base + kCondRva;
    if (!ok) { gate::Event("linegun: aim machine: not hooked (the bytes or the vtable differ from the retail exe)"); return; }
    // 0.1.3.376: the aim input query (0x0086EE10) is called from the entry hook: mov ecx,[esp+4] / mov eax,[ecx+0x3C0]
    static const unsigned char query[] = {0x8B, 0x4C, 0x24, 0x04, 0x8B, 0x81, 0xC0, 0x03, 0x00, 0x00};
    inputQueryOk = Read(base + 0x46EE10, b, sizeof(query)) && !std::memcmp(b, query, sizeof(query));
    gate::Event("linegun: aim machine: aim entry watch %s", inputQueryOk ? "on" : "OFF (the input query's bytes differ)");
    {   // 0.1.3.385: push esi / mov esi,ecx / mov ecx,[esp+10h] / lea eax,[ecx-0Bh]
        static const unsigned char kItemCond[] = {0x56, 0x8B, 0xF1, 0x8B, 0x4C, 0x24, 0x10, 0x8D, 0x41, 0xF5};
        unsigned char now[sizeof(kItemCond)]{};
        if (Read(base + 0x488BE0, now, sizeof(now)) && !std::memcmp(now, kItemCond, sizeof(now)))
            itemCondHook = safetyhook::create_inline(reinterpret_cast<void*>(base + 0x488BE0), reinterpret_cast<void*>(OnItemCond));
        gate::Event("linegun: item machine conditions %s", itemCondHook ? "hooked" : "NOT hooked (bytes differ)");
    }
    condHook = safetyhook::create_inline(reinterpret_cast<void*>(base + kCondRva), reinterpret_cast<void*>(OnCond));
    actionHook = safetyhook::create_inline(reinterpret_cast<void*>(base + kActionRva), reinterpret_cast<void*>(OnAction));
    gate::Event("linegun: aim machine: conditions %s, actions %s", condHook ? "hooked" : "FAILED", actionHook ? "hooked" : "FAILED");
}
}  // namespace aimfsm


void Tick(DWORD now) {
    jam::Tick(now);   // 0.1.3.371
    aimwatch::Tick(now);   // 0.1.3.376
    aimwatch::ReadyTick(now);   // 0.1.3.378
    DiscoveryTick(now);
    RenderTick(now);
    DamageTick(now);   // 0.1.3.342: the segments planned by RenderTick cut whatever crosses them
    BolasTick(now);    // 0.1.3.453: a stuck bolas goes on hurting
    PullTick(now);     // 0.1.3.347: the mines drag whatever stands near them
}
}
