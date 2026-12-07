// Dead Space 2 United by Richard Hafer.
// Detonator mines (coop_plugin.cpp includes this after runtime_coop.inc; solo and co-op).
//
// The level's mines: one list of 64 entries of 12 bytes at 0x020976B8 (a ref to
// mine+0x10, a link, the game time it was added at +8), count at 0x020979B8.
//
// 1. No cap of five. DetonatorGun::OnMinePlanted (0x00DDA8E0, thiscall(mine))
//    adds the mine with AddMine (0x00DD3A40, cdecl(mine, cap)); the cap comes from
//    the gun's tuning [spec+0x5F0] (5). When the count equals it, the oldest mine
//    is switched off (state 3) and dropped. The compare at 0x00DD3A9B,
//    `cmp ecx,[esp+0x14]`, becomes `cmp ecx,64`: the 65th mine still retires the
//    oldest rather than writing past the list.
//
// 2. Alt fire lays a proximity mine. The detonator's alt fire is the player's
//    anim event 29 (0x00872F70, thiscall(player state), [state+0x50] the Player,
//    [Player+0xCEC] a ref to the gun held): it stamps the gun (0x00DA83C0,
//    gun+0x31C = now) and retires the newest mine (0x00DC6B40). It now shoots
//    the gun's primary instead, through the shared Gun::Shoot (0x00DC7D30,
//    thiscall(int), vtable +0x2B0: muzzle, Fire at +0x2F8, ammo through +0x2CC
//    by [spec+0x310], recoil, sound). DetonatorGun::Fire (0x00DE0380) launches the
//    projectile into the ref at gun+0x374 and gives it a planted delegate at
//    projectile+0x560 {gun, 0x00DDA8E0, adj, -, -, invoker 0x00DAC980}; the
//    invoker calls fn as thiscall(mine) on obj+adj. For this one shot fn becomes
//    OnProximityPlanted, which plants the mine the game's way and remembers it.
//
//    Mine (vtable 0x01B4C9A0): requested state +0x260, current +0x264
//    (0 placed, 1 armed, 2 triggered, 3 switched off, 4 gone), flags +0x268
//    (bit 0: armed). The game's own trigger is 0x00DA2DD0 (thiscall: if armed,
//    requested state 2); the laser and a moved mine use it. Each frame a
//    remembered mine that is armed is triggered once a live necromorph stands
//    within kRadius of it (it has no laser; see below).
//
//    The look is the primary shot's (0.1.3.332): the game's alt fire plays its
//    own "detonate" move. So while this machine's Isaac aims the Detonator, the
//    input filter (OnInputFilter, runtime_coop_cutscene.inc) turns his alt-fire
//    bit into the fire bit on his own pad (Player+0x41C controller, pad at
//    [0x01C1C0A8]+0x2C+n*0x44, buttons +0x10; the device layer writes the live
//    bits back each frame). The game then plays the primary fire, and the shot
//    that follows (Gun::Shoot, hooked) is tagged as above. Event 29 still covers
//    an alt fire that gets through (a bot's, or a press the filter missed).
//
//    A proximity mine stays shut and has no laser (0.1.3.332). The mine's frame
//    step (0x00DC68E0, from its update 0x00DE0220) waits for its animation to
//    end (0x0074D420) and then acts on the requested state: 0 plays the opening
//    move (spec+0x128) and asks for 1; 1 arms it (0x00DC66E0(1): flag bit 0, the
//    laser layout 0x00DAF780, the sensor 0x00DB9330, beam effects on through
//    0x00DA2F90(1)) and plays the armed loop (spec+0x12C); 2 triggered, 3 off,
//    4 gone. For a remembered mine the hooked step arms it at once with no
//    animation (requested 0 or 1) and leaves 2, 3 and 4 to the game. The laser
//    layout is skipped for it and its beam effects are only ever switched off,
//    so nothing sets it off but the 3 m check, its touch sensor and gunfire.
//
// 3. The bench's Special node (type 13, hash E72D58F9) makes the mines safe for
//    players instead of its own bonus. DetonatorGun's upgrade pass (0x00DC6AC0)
//    stores the tree's type-13 value at gun+0x420 and OnMinePlanted copies it to
//    mine+0x454, the factor of the blast's spread (0x00DDA800). The value is the
//    tree's base plus +0x30 of every bought node of that type (0x00B770D0: tree
//    entry +4 nodes, +0x170 count, node +0x2C == 1 bought, type from
//    0x00B76990(id)); the trees hang off [0x02021438]+0x18 (+0xC8 count) by
//    spec+0x2E8. A mine planted with a Special bought gets the bonus taken off
//    again and is remembered as player-safe. A player (any Isaac: ours, a
//    partner's ghost, a bot) then never sets it off:
//    - the beam (0x00DAFE90, one 0xA0 block per laser at mine+0x2??, edi mine,
//      esi the block, [esi-0x85] the ref it was anchored on, the raycast's
//      collider at [esp+0x80], its entity from 0x00844C80): a player in the beam,
//      or a beam anchored on a player that now hits no necromorph, goes on to the
//      next laser (0x00DB002C) instead of setting the mine off;
//    - the two contact callbacks that set it off directly (0x00DB0260 and
//      0x00DB0180: esi the entity touching, [edi+4] the mine) leave at their
//      own exits (0x00DB02B0, 0x00DB01D0) for a player.
//    Shooting a mine, or carrying it off with kinesis, still sets it off.
namespace detonator_mines {
constexpr uint32_t kCapCompareRva = 0x9D3A9B;
constexpr uint32_t kAltEventRva = 0x472F70, kStampRva = 0x9A83C0, kShootRva = 0x9C7D30, kPlantedRva = 0x9DA8E0, kTriggerRva = 0x9A2DD0;
constexpr uint32_t kDetonatorVtableRva = 0x1753100, kPlayerVtableRva = 0x17294D0;
constexpr uint32_t kMineListRva = 0x1C976B8, kMineCountRva = 0x1C979B8, kMineEntry = 12, kMineSlots = 64;
constexpr uint32_t kStatePlayer = 0x50, kPlayerGun = 0xCEC, kPlayerProxy = 0x68, kProxyFlags = 0x30, kProxyGhost = 2;
constexpr uint32_t kGunSpec = 0xC, kGunClip = 0x39C, kGunProjectile = 0x374, kSpecShotCost = 0x310;
constexpr uint32_t kProjDelegateObj = 0x560, kProjDelegateFn = 0x564;
constexpr uint32_t kMineCurrentState = 0x264, kMineFlags = 0x268, kEntityPos = 0xC0, kRefToEntity = 0x10;
constexpr uint32_t kReflectableListRva = 0x1C5B744, kEntityReflectable = 0x5C;
constexpr float kRadius = 3.0f;
constexpr DWORD kCheckMs = 50;
// The Special node (3.)
constexpr uint32_t kUpgradeManagerRva = 0x1C21438, kTreesOffset = 0x18, kTreeCount = 0xC8, kSpecTree = 0x2E8, kTreeNodes = 4, kTreeNodeCount = 0x170;
constexpr uint32_t kNodeBought = 0x2C, kNodeValue = 0x30, kNodeTypeRva = 0x776990, kSpecialType = 13, kMineSpecial = 0x454;
constexpr uint32_t kEntityFromColliderRva = 0x444C80;
constexpr uint32_t kBeamSiteRva = 0x9AFF86, kBeamNextRva = 0x9B002C, kBeamCollider = 0x80, kBeamAnchor = 0x85;
constexpr uint32_t kTouchSiteRva = 0x9B0296, kTouchLeaveRva = 0x9B02B0, kBodySiteRva = 0x9B01B6, kBodyLeaveRva = 0x9B01D0, kSensorMine = 4;

constexpr uint32_t kPlayerController = 0x41C;
constexpr DWORD kPendingMs = 900;   // a remapped press waits this long for its shot

constexpr uint32_t kMineStepRva = 0x9C68E0, kMineArmRva = 0x9C66E0, kLaserLayoutRva = 0x9AF780, kBeamFxRva = 0x9A2F90;
constexpr uint32_t kMineRequestedState = 0x260;

safetyhook::InlineHook altHook, plantedHook, shootHook, stepHook, layoutHook, beamFxHook;
safetyhook::MidHook beamHook, touchHook, bodyHook;
bool installed = false, safeInstalled = false;
uint32_t proximity[kMineSlots]{};   // game thread only: the alt-fire hook, the planted delegate, Tick
uint32_t playerSafe[kMineSlots]{};  // game thread only: planted with the Special bought
volatile LONG altShots = 0, altEmpty = 0, altGhost = 0, altFaults = 0, tagged = 0, untagged = 0, triggered = 0, dropped = 0, plantFaults = 0;
volatile LONG remapped = 0, primaryTagged = 0, shutArmed = 0, layoutsSkipped = 0, armFaults = 0;
uint32_t pendingGun = 0;            // game thread: the gun whose next shot is a proximity mine
DWORD pendingUntil = 0;
volatile LONG safeMines = 0, safeFull = 0, playersIgnored = 0, beamIgnored = 0, touchIgnored = 0, bodyIgnored = 0;

bool RemoveCap(FILE* log) {
    constexpr unsigned char expected[] = {0x3B, 0x4C, 0x24, 0x14, 0x75, 0x42};   // cmp ecx,[esp+14h] / jne
    constexpr unsigned char patched[] = {0x83, 0xF9, 0x40, 0x90};                 // cmp ecx,40h / nop
    unsigned char actual[sizeof(expected)]{};
    const uintptr_t at = base + kCapCompareRva;
    if (!Read(at, actual, sizeof(actual))) return false;
    if (!std::memcmp(actual, patched, sizeof(patched)) && actual[4] == 0x75) return true;
    if (std::memcmp(actual, expected, sizeof(expected))) {
        std::fprintf(log, "detonator_mines signature mismatch at %08X; game cap kept\n", static_cast<unsigned>(at));
        return false;
    }
    const bool ok = WriteBytes(at, patched, sizeof(patched));
    if (ok) FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), sizeof(patched));
    std::fprintf(log, "detonator_mines cap %s (up to 64 in the level)\n", ok ? "removed" : "write FAILED; game cap kept");
    return ok;
}

uint32_t Deref(uint32_t ref) { return ref >= 0x10000 + kRefToEntity ? ref - kRefToEntity : 0; }

bool InList(uint32_t mine) {
    uint32_t count = 0;
    if (!Read(base + kMineCountRva, &count, 4) || count > kMineSlots) return false;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t ref = 0;
        if (Read(base + kMineListRva + i * kMineEntry, &ref, 4) && Deref(ref) == mine) return true;
    }
    return false;
}

// 0.1.3.339 (the user: "change the line gun mines to stop them from exploding for at least 10
// seconds"): the arm hold. The game's trigger (kTriggerRva; the laser and a moved mine ask it)
// sets the requested state 2 and the frame acts on it. Hooked here: a mine planted within the
// last kArmHoldMs is not triggered at all. The born table says when each mine on the level's
// list first stood (the Tick's scan every kCheckMs) and when a planted delegate tagged it;
// game thread only, like proximity[]. An address gone from the list loses its entry.
constexpr DWORD kArmHoldMs = 10000;
struct Born { uint32_t obj; DWORD at; };
Born bornTab[kMineSlots]{};
volatile LONG armHeld = 0, armLet = 0;
safetyhook::InlineHook triggerHook;
void MarkBorn(uint32_t mine, DWORD now) {
    if (!mine) return;
    for (int i = 0; i < static_cast<int>(kMineSlots); ++i) if (bornTab[i].obj == mine) return;
    for (int i = 0; i < static_cast<int>(kMineSlots); ++i) if (!bornTab[i].obj) { bornTab[i] = Born{mine, now}; return; }
}
void ScanBorn(DWORD now) {
    uint32_t count = 0;
    if (!Read(base + kMineCountRva, &count, 4) || count > kMineSlots) return;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t ref = 0;
        if (!Read(base + kMineListRva + i * kMineEntry, &ref, 4)) continue;
        MarkBorn(Deref(ref), now);
    }
    bool seen[kMineSlots]{};
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t ref = 0;
        if (!Read(base + kMineListRva + i * kMineEntry, &ref, 4)) continue;
        const uint32_t o = Deref(ref);
        for (int k = 0; k < static_cast<int>(kMineSlots); ++k) if (bornTab[k].obj == o) { seen[k] = true; break; }
    }
    for (int k = 0; k < static_cast<int>(kMineSlots); ++k) if (bornTab[k].obj && !seen[k]) bornTab[k] = Born{};
}
void __fastcall OnMineTrigger(uint32_t mine, void*) {
    const DWORD now = GetTickCount();
    for (int i = 0; i < static_cast<int>(kMineSlots); ++i)
        if (bornTab[i].obj == mine) {
            if (now - bornTab[i].at < kArmHoldMs) { InterlockedIncrement(&armHeld); return; }   // held: no state 2
            break;
        }
    InterlockedIncrement(&armLet);
    triggerHook.thiscall<void>(reinterpret_cast<void*>(mine));
}
void Remember(uint32_t mine) {
    MarkBorn(mine, GetTickCount());
    for (uint32_t& m : proximity) if (m == mine) return;
    for (uint32_t& m : proximity) if (!m) { m = mine; InterlockedIncrement(&tagged); return; }
    InterlockedIncrement(&dropped);   // 64 already: an ordinary mine
}

// SEH and C++ objects do not share a frame, so each engine call lives alone.
__declspec(noinline) bool CallPlanted(uint32_t gun, uint32_t mine) {
    __try {
        reinterpret_cast<void(__thiscall*)(void*, uint32_t)>(base + kPlantedRva)(reinterpret_cast<void*>(gun), mine);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
__declspec(noinline) bool CallShoot(uint32_t gun) {
    __try {
        reinterpret_cast<void(__thiscall*)(void*)>(base + kStampRva)(reinterpret_cast<void*>(gun));
        reinterpret_cast<void(__thiscall*)(void*, int)>(base + kShootRva)(reinterpret_cast<void*>(gun), 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
__declspec(noinline) bool CallTrigger(uint32_t mine) {
    __try {
        reinterpret_cast<void(__thiscall*)(void*)>(base + kTriggerRva)(reinterpret_cast<void*>(mine));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// --- 3. the Special node: player-safe mines ---
__declspec(noinline) bool NodeType(uint32_t id, uint32_t& type) {
    __try {
        type = reinterpret_cast<uint32_t(__cdecl*)(uint32_t)>(base + kNodeTypeRva)(id);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
__declspec(noinline) uint32_t EntityFromCollider(uint32_t collider) {
    __try {
        return reinterpret_cast<uint32_t(__cdecl*)(uint32_t)>(base + kEntityFromColliderRva)(collider);
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}
// Whether this gun's tree has a Special node bought, and what the bought ones add.
bool SpecialBought(uint32_t gun, float& bonus) {
    bonus = 0.0f;
    uint32_t spec = 0, tree = 0, manager = 0, count = 0, entry = 0;
    if (!Read(gun + kGunSpec, &spec, 4) || !spec || !Read(spec + kSpecTree, &tree, 4) || !Read(base + kUpgradeManagerRva, &manager, 4) || !manager)
        return false;
    const uint32_t trees = manager + kTreesOffset;
    if (!Read(trees + kTreeCount, &count, 4) || count > 64) return false;
    for (uint32_t i = 0; i < count && !entry; ++i) {
        uint32_t e = 0, id = 0;
        if (Read(trees + 4 * i, &e, 4) && e && Read(e, &id, 4) && id == tree) entry = e;
    }
    uint32_t nodes = 0;
    if (!entry || !Read(entry + kTreeNodeCount, &nodes, 4) || nodes > 256) return false;
    bool bought = false;
    for (uint32_t k = 0; k < nodes; ++k) {
        uint32_t node = 0, id = 0, type = 0, state = 0;
        float value = 0.0f;
        if (!Read(entry + kTreeNodes + 4 * k, &node, 4) || !node || !Read(node, &id, 4) || !NodeType(id, type) || type != kSpecialType) continue;
        if (!Read(node + kNodeBought, &state, 4) || state != 1) continue;
        bought = true;
        if (Read(node + kNodeValue, &value, 4) && std::isfinite(value)) bonus += value;
    }
    return bought;
}
bool IsSafe(uint32_t mine) {
    if (!mine) return false;
    for (uint32_t m : playerSafe) if (m == mine) return true;
    return false;
}
void RememberSafe(uint32_t mine) {
    if (IsSafe(mine)) return;
    for (int pass = 0; pass < 2; ++pass) {
        for (uint32_t& m : playerSafe) if (!m) { m = mine; InterlockedIncrement(&safeMines); return; }
        for (uint32_t& m : playerSafe) if (m && !InList(m)) m = 0;   // full: forget the gone ones
    }
    InterlockedIncrement(&safeFull);
}
bool IsPlayer(uint32_t entity) {
    uint32_t vtable = 0;
    return entity >= 0x10000 && Read(entity, &vtable, 4) && vtable == base + kPlayerVtableRva;
}
bool IsNpc(uint32_t entity) { return entity >= 0x10000 && coop::npcs::IsNpcReflectable(entity + kEntityReflectable); }

// Every mine, primary or alt (the alt delegate calls the game's function, so it comes here too).
void __fastcall OnPlanted(uint32_t gun, void*, uint32_t mine) {
    plantedHook.thiscall<void>(reinterpret_cast<void*>(gun), mine);
    float bonus = 0.0f, factor = 0.0f;
    if (!mine || !SpecialBought(gun, bonus) || !InList(mine)) return;
    if (bonus != 0.0f && Read(mine + kMineSpecial, &factor, 4)) {   // the old Special's spread factor, as without it
        factor -= bonus;
        WriteBytes(mine + kMineSpecial, &factor, 4);
    }
    RememberSafe(mine);
}
void OnBeam(SafetyHookContext& ctx) {
    const uint32_t mine = static_cast<uint32_t>(ctx.edi);
    if (!IsSafe(mine)) return;
    uint32_t collider = 0, anchorRef = 0;
    Read(static_cast<uint32_t>(ctx.esp) + kBeamCollider, &collider, 4);
    Read(static_cast<uint32_t>(ctx.esi) - kBeamAnchor, &anchorRef, 4);
    const uint32_t hit = collider ? EntityFromCollider(collider) : 0;
    if (IsPlayer(hit) || (IsPlayer(Deref(anchorRef)) && !IsNpc(hit))) {
        InterlockedIncrement(&beamIgnored);
        ctx.eip = base + kBeamNextRva;   // the next laser, this one untouched
    }
}
void OnTouch(SafetyHookContext& ctx) {
    uint32_t mine = 0;
    if (Read(static_cast<uint32_t>(ctx.edi) + kSensorMine, &mine, 4) && IsSafe(mine) && IsPlayer(static_cast<uint32_t>(ctx.esi))) {
        InterlockedIncrement(&touchIgnored);
        ctx.eip = base + kTouchLeaveRva;
    }
}
void OnBody(SafetyHookContext& ctx) {
    uint32_t mine = 0;
    if (Read(static_cast<uint32_t>(ctx.edi) + kSensorMine, &mine, 4) && IsSafe(mine) && IsPlayer(static_cast<uint32_t>(ctx.esi))) {
        InterlockedIncrement(&bodyIgnored);
        ctx.eip = base + kBodyLeaveRva;
    }
}

bool InstallPlayerSafe(FILE* log) {
    static const unsigned char plantedExpected[] = {0x56, 0x57, 0x8B, 0xF9, 0x8B, 0x4C, 0x24, 0x0C};
    static const unsigned char typeExpected[] = {0x8B, 0x44, 0x24, 0x04, 0x3D, 0x34, 0xCB, 0x15, 0x7A};
    static const unsigned char colliderExpected[] = {0x8B, 0x54, 0x24, 0x04, 0x83, 0xEC, 0x08};
    static const unsigned char beamExpected[] = {0x8B, 0x86, 0x7B, 0xFF, 0xFF, 0xFF, 0x85, 0xC0};
    static const unsigned char sensorExpected[] = {0x8B, 0x47, 0x04, 0x3B, 0xF0, 0x74};   // mov eax,[edi+4] / cmp esi,eax / je
    static const unsigned char beamNext[] = {0x8B, 0x44, 0x24, 0x10, 0x8B, 0x4C, 0x24, 0x14};
    static const unsigned char leave[] = {0x5E, 0x5F, 0x83, 0xC4};                          // pop esi / pop edi / add esp,..
    struct Site { const char* name; uint32_t rva; const unsigned char* bytes; size_t size; };
    const Site sites[] = {{"mine planted", kPlantedRva, plantedExpected, sizeof(plantedExpected)},
                          {"node type", kNodeTypeRva, typeExpected, sizeof(typeExpected)},
                          {"entity of collider", kEntityFromColliderRva, colliderExpected, sizeof(colliderExpected)},
                          {"beam check", kBeamSiteRva, beamExpected, sizeof(beamExpected)},
                          {"beam next", kBeamNextRva, beamNext, sizeof(beamNext)},
                          {"touch check", kTouchSiteRva, sensorExpected, sizeof(sensorExpected)},
                          {"touch exit", kTouchLeaveRva, leave, 2},
                          {"body check", kBodySiteRva, sensorExpected, sizeof(sensorExpected)},
                          {"body exit", kBodyLeaveRva, leave, sizeof(leave)}};
    for (const Site& s : sites) {
        unsigned char actual[16]{};
        if (!Read(base + s.rva, actual, s.size) || std::memcmp(actual, s.bytes, s.size)) {
            std::fprintf(log, "detonator_mines %s signature mismatch at %08X; the Special node stays the game's\n", s.name,
                         static_cast<unsigned>(base + s.rva));
            return false;
        }
    }
    plantedHook = safetyhook::create_inline(reinterpret_cast<void*>(base + kPlantedRva), reinterpret_cast<void*>(OnPlanted));
    if (!plantedHook) { std::fprintf(log, "detonator_mines planted hook FAILED; the Special node stays the game's\n"); return false; }
    auto beam = safetyhook::MidHook::create(reinterpret_cast<void*>(base + kBeamSiteRva), OnBeam);
    auto touch = safetyhook::MidHook::create(reinterpret_cast<void*>(base + kTouchSiteRva), OnTouch);
    auto body = safetyhook::MidHook::create(reinterpret_cast<void*>(base + kBodySiteRva), OnBody);
    if (beam) beamHook = std::move(*beam);
    if (touch) touchHook = std::move(*touch);
    if (body) bodyHook = std::move(*body);
    safeInstalled = beam && touch && body;
    std::fprintf(log, "detonator_mines Special node: %s (beam %s, touch %s, body %s)\n",
                 safeInstalled ? "players never set off the mines" : "PARTLY installed, players can still set some off", beam ? "ok" : "FAILED",
                 touch ? "ok" : "FAILED", body ? "ok" : "FAILED");
    return safeInstalled;
}

bool IsProximity(uint32_t mine) {
    if (!mine) return false;
    for (uint32_t m : proximity) if (m == mine) return true;
    return false;
}
__declspec(noinline) bool CallArm(uint32_t mine) {
    __try {
        reinterpret_cast<void(__thiscall*)(void*, int)>(base + kMineArmRva)(reinterpret_cast<void*>(mine), 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// The mine's frame step: a proximity mine arms shut, with no opening or armed move.
void __fastcall OnMineStep(uint32_t mine, void*) {
    uint32_t requested = 0, flags = 0;
    if (!IsProximity(mine) || !Read(mine + kMineRequestedState, &requested, 4) || requested >= 2) {
        stepHook.thiscall<void>(reinterpret_cast<void*>(mine));
        return;
    }
    if (Read(mine + kMineFlags, &flags, 4) && (flags & 1)) return;   // armed already: nothing to play
    const uint32_t one = 1;
    WriteBytes(mine + kMineRequestedState, &one, 4);
    WriteBytes(mine + kMineCurrentState, &one, 4);
    if (CallArm(mine)) InterlockedIncrement(&shutArmed);
    else InterlockedIncrement(&armFaults);
}
void __fastcall OnLaserLayout(uint32_t mine, void*) {
    if (IsProximity(mine)) { InterlockedIncrement(&layoutsSkipped); return; }
    layoutHook.thiscall<void>(reinterpret_cast<void*>(mine));
}
void __fastcall OnBeamFx(uint32_t mine, void*, int on) {
    beamFxHook.thiscall<void>(reinterpret_cast<void*>(mine), IsProximity(mine) ? 0 : on);
}

// The planted delegate of an alt-fired projectile (called as thiscall(gun, mine)).
void __fastcall OnProximityPlanted(uint32_t gun, void*, uint32_t mine) {
    if (!CallPlanted(gun, mine)) { InterlockedIncrement(&plantFaults); return; }
    if (mine && InList(mine)) Remember(mine);
}

// The detonator in the hands of this machine's own Isaac (a bot's too), else 0.
// A partner's ghost on this machine gets 0 with ghost set.
uint32_t OwnDetonator(uint32_t state, bool& ghost) {
    ghost = false;
    uint32_t player = 0, vtable = 0, ref = 0, gun = 0, proxy = 0, flags = 0;
    if (!Read(state + kStatePlayer, &player, 4) || !player || !Read(player, &vtable, 4) || vtable != base + kPlayerVtableRva) return 0;
    if (!Read(player + kPlayerGun, &ref, 4) || !(gun = Deref(ref)) || !Read(gun, &vtable, 4) || vtable != base + kDetonatorVtableRva) return 0;
    if (Read(player + kPlayerProxy, &proxy, 4) && proxy && (!Read(proxy + kProxyFlags, &flags, 4) || (flags & kProxyGhost))) {
        ghost = true;
        return 0;
    }
    return gun;
}

// Gives the projectile the gun just fired the proximity delegate; false if it is not a fresh mine shot.
bool TagProjectile(uint32_t gun, uint32_t before) {
    uint32_t ref = 0, obj = 0, fn = 0;
    const uint32_t projectile = Read(gun + kGunProjectile, &ref, 4) ? Deref(ref) : 0;
    if (!projectile || projectile == before) return false;
    if (Read(projectile + kProjDelegateObj, &obj, 4) && obj == gun && Read(projectile + kProjDelegateFn, &fn, 4) && fn == base + kPlantedRva) {
        const uint32_t ours = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&OnProximityPlanted));
        return WriteBytes(projectile + kProjDelegateFn, &ours, 4);
    }
    return false;
}

// Called after every Gun::Shoot (runtime_rivet_shotgun.inc hangs its charged shot here).
void (*afterShoot)(uint32_t gun) = nullptr;

// Gun::Shoot for every gun: a pending Detonator's shot becomes a proximity mine.
void __fastcall OnShoot(uint32_t gun, void*, int arg) {
    const bool mine = pendingGun && gun == pendingGun && static_cast<LONG>(GetTickCount() - pendingUntil) < 0;
    uint32_t ref = 0;
    const uint32_t before = mine && Read(gun + kGunProjectile, &ref, 4) ? Deref(ref) : 0;
    shootHook.thiscall<void>(reinterpret_cast<void*>(gun), arg);
    if (afterShoot) afterShoot(gun);
    if (!mine) return;
    pendingGun = 0;
    InterlockedIncrement(&altShots);
    if (TagProjectile(gun, before)) InterlockedIncrement(&primaryTagged);
    else InterlockedIncrement(&untagged);
}

// The input filter runs several times a frame and, after the first, reads back our own write
// (alt cleared, fire set): the live buttons are only read once per frame (coop::padFrame, or
// every 50 ms when the frame tick could not be hooked); the other calls re-apply the same change.
bool NewPadFrame(LONG& lastFrame, DWORD& lastAt) {
    const LONG f = InterlockedCompareExchange(&coop::padFrame, 0, 0);
    const DWORD now = GetTickCount();
    if (f == lastFrame && now - lastAt < 50) return false;
    lastFrame = f;
    lastAt = now;
    return true;
}

// Input filter, game thread: while our Isaac aims the Detonator, alt fire is pressed as fire.
void PadTick() {
    static bool prevAlt = false, prevFire = false, remapNow = false;
    static LONG lastFrame = -1;
    static DWORD lastAt = 0;
    const uint32_t me = coop::LocalCampaignPlayer();
    uint32_t ref = 0, gun = 0, vtable = 0, controller = ~0u, dm = 0, proxy = 0, flags = 0;
    uint16_t b = 0;
    uint32_t slot = 0;
    const bool ok = me && Read(me + kPlayerGun, &ref, 4) && (gun = Deref(ref)) && Read(gun, &vtable, 4) && vtable == base + kDetonatorVtableRva &&
                    !(Read(me + kPlayerProxy, &proxy, 4) && proxy && Read(proxy + kProxyFlags, &flags, 4) && (flags & kProxyGhost)) &&
                    Read(me + kPlayerController, &controller, 4) && controller < 16 && Read(base + coop::bot::kDeviceManagerRva, &dm, 4) && dm &&
                    Read((slot = dm + coop::bot::kPadBase + controller * coop::bot::kPadSize) + 0x10, &b, 2);
    if (!ok) { prevAlt = prevFire = remapNow = false; return; }
    if (NewPadFrame(lastFrame, lastAt)) {   // the live buttons
        const bool aim = (b & coop::bot::kAim) != 0, alt = aim && (b & coop::bot::kAltFire), fire = (b & coop::bot::kFire) != 0;
        const DWORD now = GetTickCount();
        if (fire && !prevFire && !alt) pendingGun = 0;   // a real primary press: an ordinary mine
        prevFire = fire && !alt;
        remapNow = alt;
        if (alt) {
            if (!prevAlt && !fire) InterlockedIncrement(&remapped);
            if (!fire) { pendingGun = gun; pendingUntil = now + kPendingMs; }   // held alt keeps its shots proximity
        }
        prevAlt = alt;
    }
    if (!remapNow) return;
    const uint16_t pressed = static_cast<uint16_t>((b & ~coop::bot::kAltFire) | coop::bot::kFire);
    if (pressed != b) WriteBytes(slot + 0x10, &pressed, 2);
}

void __fastcall OnAltEvent(uint32_t state, void*) {
    bool ghost = false;
    const uint32_t gun = OwnDetonator(state, ghost);
    if (ghost) { InterlockedIncrement(&altGhost); return; }   // its owner lays the mine; no mine is retired here either
    if (!gun) { altHook.thiscall<void>(reinterpret_cast<void*>(state)); return; }
    uint32_t spec = 0, cost = 1, clip = 0;
    if (Read(gun + kGunSpec, &spec, 4) && spec) Read(spec + kSpecShotCost, &cost, 4);
    if (!Read(gun + kGunClip, &clip, 4) || clip < (cost ? cost : 1)) { InterlockedIncrement(&altEmpty); return; }
    pendingGun = 0;   // this shot is tagged below, not by OnShoot
    if (!CallShoot(gun)) { InterlockedIncrement(&altFaults); return; }
    InterlockedIncrement(&altShots);
    if (!TagProjectile(gun, 0)) InterlockedIncrement(&untagged);   // the shot went out as an ordinary mine
}

// Live necromorphs' positions, read once per check.
int Enemies(float (*at)[3], int most) {
    uint32_t node = 0;
    int n = 0;
    if (!Read(base + kReflectableListRva, &node, 4)) return 0;
    for (unsigned steps = 0; node && steps < 8192 && n < most; ++steps) {
        const uint32_t entity = node - kEntityReflectable;
        uint32_t next = 0;
        const bool more = Read(node + 4, &next, 4) && next != node;
        if (coop::npcs::IsNpcReflectable(node) && !coop::IsPlayerOrNecroEntity(entity) && !coop::bot_sense::Hidden(entity)) {
            const uint32_t health = coop::hits::FindHealthComponent(entity);
            float hp = 0.0f, p[3]{};
            if (health && Read(health + coop::hits::kHealthCurrent, &hp, 4) && hp > 0.0f && Read(entity + kEntityPos, p, 12) &&
                std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2])) {
                at[n][0] = p[0]; at[n][1] = p[1]; at[n][2] = p[2];
                ++n;
            }
        }
        if (!more) break;
        node = next;
    }
    return n;
}

// Game thread (the plugin's frame tick).
void Tick() {
    if (!installed) return;
    static DWORD last = 0;
    const DWORD now = GetTickCount();
    if (now - last < kCheckMs) return;
    last = now;
    ScanBorn(now);
    uint32_t armed[kMineSlots]{};
    float where[kMineSlots][3]{};
    int count = 0;
    for (uint32_t& m : proximity) {
        if (!m) continue;
        uint32_t state = 0, flags = 0;
        if (!InList(m) || !Read(m + kMineCurrentState, &state, 4) || state >= 2) { m = 0; continue; }   // triggered, off or gone
        if (state == 1 && Read(m + kMineFlags, &flags, 4) && (flags & 1) && Read(m + kEntityPos, where[count], 12)) armed[count++] = m;
    }
    if (!count) return;
    static float enemies[256][3];
    const int found = Enemies(enemies, 256);
    for (int i = 0; i < count; ++i) {
        for (int e = 0; e < found; ++e) {
            const float dx = enemies[e][0] - where[i][0], dy = enemies[e][1] - where[i][1], dz = enemies[e][2] - where[i][2];
            if (dx * dx + dy * dy + dz * dz > kRadius * kRadius) continue;
            if (CallTrigger(armed[i])) InterlockedIncrement(&triggered);
            for (uint32_t& m : proximity) if (m == armed[i]) m = 0;
            break;
        }
    }
}

bool InstallAltFire(FILE* log) {
    static const unsigned char altExpected[] = {0x51, 0x8B, 0x49, 0x50, 0x8B, 0x81, 0xEC, 0x0C, 0x00, 0x00};
    static const unsigned char shootExpected[] = {0x83, 0xEC, 0x10, 0x0F, 0x57, 0xC0, 0x55, 0x56, 0x8B, 0xF1};
    static const unsigned char stampExpected[] = {0xA1, 0xC0, 0xD3, 0x04, 0x02, 0x89, 0x81, 0x1C, 0x03, 0x00, 0x00, 0xC3};
    static const unsigned char plantedExpected[] = {0x56, 0x57, 0x8B, 0xF9, 0x8B, 0x4C, 0x24, 0x0C, 0x85, 0xC9};
    static const unsigned char triggerExpected[] = {0xF6, 0x81, 0x68, 0x02, 0x00, 0x00, 0x01, 0x74, 0x0A, 0xC7, 0x81, 0x60, 0x02, 0x00, 0x00, 0x02};
    struct Site { const char* name; uint32_t rva; const unsigned char* bytes; size_t size; };
    const Site sites[] = {{"alt fire event", kAltEventRva, altExpected, sizeof(altExpected)},
                          {"Gun::Shoot", kShootRva, shootExpected, sizeof(shootExpected)},
                          {"gun stamp", kStampRva, stampExpected, sizeof(stampExpected)},
                          {"mine planted", kPlantedRva, plantedExpected, sizeof(plantedExpected)},
                          {"mine trigger", kTriggerRva, triggerExpected, sizeof(triggerExpected)}};
    for (const Site& s : sites) {
        unsigned char actual[16]{};
        if (!Read(base + s.rva, actual, s.size) || std::memcmp(actual, s.bytes, s.size)) {
            std::fprintf(log, "detonator_mines %s signature mismatch at %08X; alt fire stays the game's\n", s.name, static_cast<unsigned>(base + s.rva));
            return false;
        }
    }
    altHook = safetyhook::create_inline(reinterpret_cast<void*>(base + kAltEventRva), reinterpret_cast<void*>(OnAltEvent));
    installed = static_cast<bool>(altHook);
    std::fprintf(log, "detonator_mines alt fire %s at %08X (proximity mine, %.1f m)\n", installed ? "lays a proximity mine" : "hook FAILED",
                 static_cast<unsigned>(base + kAltEventRva), kRadius);
    if (!installed) return false;
    // 0.1.3.339: the arm hold gate; the bytes at kTriggerRva are the ones the sites check above
    triggerHook = safetyhook::create_inline(reinterpret_cast<void*>(base + kTriggerRva), reinterpret_cast<void*>(OnMineTrigger));
    std::fprintf(log, "detonator_mines arm hold %s at %08X (%u s)\n", triggerHook ? "installed" : "FAILED",
                 static_cast<unsigned>(base + kTriggerRva), static_cast<unsigned>(kArmHoldMs / 1000u));
    shootHook = safetyhook::create_inline(reinterpret_cast<void*>(base + kShootRva), reinterpret_cast<void*>(OnShoot));
    // A proximity mine stays shut and has no laser.
    static const unsigned char stepExpected[] = {0x56, 0x8B, 0xF1, 0xE8};
    static const unsigned char armExpected[] = {0x80, 0x7C, 0x24, 0x04, 0x00, 0x56, 0x8B, 0xF1};
    static const unsigned char layoutExpected[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x81, 0xEC, 0xC4, 0x01, 0x00, 0x00};
    static const unsigned char fxExpected[] = {0x55, 0x8B, 0x6C, 0x24, 0x08, 0x56, 0x8B, 0xF1};
    const Site shut[] = {{"mine step", kMineStepRva, stepExpected, sizeof(stepExpected)},
                         {"mine arm", kMineArmRva, armExpected, sizeof(armExpected)},
                         {"laser layout", kLaserLayoutRva, layoutExpected, sizeof(layoutExpected)},
                         {"beam effects", kBeamFxRva, fxExpected, sizeof(fxExpected)}};
    bool shutOk = true;
    for (const Site& s : shut) {
        unsigned char actual[16]{};
        if (!Read(base + s.rva, actual, s.size) || std::memcmp(actual, s.bytes, s.size)) {
            std::fprintf(log, "detonator_mines %s signature mismatch at %08X; proximity mines open and show a laser\n", s.name,
                         static_cast<unsigned>(base + s.rva));
            shutOk = false;
            break;
        }
    }
    if (shutOk) {
        layoutHook = safetyhook::create_inline(reinterpret_cast<void*>(base + kLaserLayoutRva), reinterpret_cast<void*>(OnLaserLayout));
        beamFxHook = safetyhook::create_inline(reinterpret_cast<void*>(base + kBeamFxRva), reinterpret_cast<void*>(OnBeamFx));
        if (layoutHook && beamFxHook) stepHook = safetyhook::create_inline(reinterpret_cast<void*>(base + kMineStepRva), reinterpret_cast<void*>(OnMineStep));
        std::fprintf(log, "detonator_mines proximity mines: %s (step %s, laser layout %s, beam effects %s)\n",
                     stepHook ? "stay shut, no laser" : "hooks FAILED, they open and show a laser", stepHook ? "ok" : "FAILED",
                     layoutHook ? "ok" : "FAILED", beamFxHook ? "ok" : "FAILED");
    }
    if (shootHook) coop::detonatorPad = PadTick;
    std::fprintf(log, "detonator_mines alt fire look: %s\n", shootHook ? "the primary shot's (aimed alt fire pressed as fire)"
                                                                        : "Gun::Shoot hook FAILED, the game's alt-fire move");
    return installed;
}
// The alt-fire checks read OnMinePlanted's own bytes: before the Special's hook goes on it.
void Install(FILE* log) {
    RemoveCap(log);
    InstallAltFire(log);
    InstallPlayerSafe(log);
}

void WriteDiagnostics(FILE* log) {
    if (!installed && !safeInstalled) return;
    static LONG last = -1;
    const LONG sum = remapped + primaryTagged + altShots + altEmpty + altGhost + altFaults + tagged + untagged + triggered + dropped + plantFaults + safeMines + safeFull +
                     beamIgnored + touchIgnored + bodyIgnored + shutArmed + layoutsSkipped + armFaults;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "detonator_mines remapped_presses=%ld primary_tagged=%ld alt_shots=%ld empty=%ld ghost=%ld faults=%ld tagged=%ld untagged=%ld triggered=%ld over_64=%ld plant_faults=%ld "
                      "player_safe=%ld safe_full=%ld players_ignored beam=%ld touch=%ld body=%ld | shut_armed=%ld lasers_skipped=%ld arm_faults=%ld\n",
                 remapped, primaryTagged, altShots, altEmpty, altGhost, altFaults, tagged, untagged, triggered, dropped, plantFaults, safeMines, safeFull, beamIgnored, touchIgnored,
                 bodyIgnored, shutArmed, layoutsSkipped, armFaults);
}
}  // namespace detonator_mines
