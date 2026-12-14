// Dead Space 2 United by Richard Hafer.
// The debug menu ([Debug] in DS2United.ini): our own, drawn on the shop's overlay.
// Insert opens and closes it; A/D change the tab, W/S the row, Q/E jump a
// chapter in LEVELS, Space uses the row; the mouse selects, clicks and scrolls
// (runtime_coop_panelinput.inc). While it is open the game sees no keyboard,
// mouse or pad (focusrate::PanelHolds) and the numpad belongs to it
// (shop::foreignPanel): bot orders, turret and gadgets wait. The game keeps
// running.
// - LEVELS: every campaign checkpoint of the game's map.txt (generated_checkpoints.h,
//   guid names decoded and checked against the catalog). A second press loads it:
//   in a level the level script's own chapter change (level::RequestChange:
//   SetOverrideCheckpoint, ClearPersistent, StoreLevel, RequestLevelChange),
//   in the main menu the new game launch with the checkpoint override that the
//   arenas use, plus the chapter's start suit (map.txt /UNIFORM) and the plasma
//   cutter. With HoldSaves=1 saves and restart points are held until the main
//   menu: a jump never writes over the campaign save.
// - WEAPONS, SUPPLIES, SUITS: the supply terminal's own deliveries at price 0
//   (shop::BuyGun, BuySupply, BuySupplyDrop, BuySuit), so they need [Shop] Enabled=1.
// - CHEATS: god mode (HealthComponent::HandleDamage skipped for the local Isaac,
//   hooked on first use), infinite stasis, full health, stasis refill, credits,
//   power nodes, zero G.
namespace gamemode { int RequestRestart(); }   // runtime_coop_gamemode.inc
namespace browser { void CloseForOther(const char* why); }   // runtime_coop_browser.inc: one panel at a time on the overlay
namespace spawnedit { void CloseForOther(const char* why); bool OpenFromDebug(); bool Available(); }   // 0.1.3.409: runtime_coop_spawnedit.inc
namespace debugmenu {
bool enabled = true, installed = false, holdSaves = true;
FILE* logOut = nullptr;   // the plugin log, kept open for the session
int key = VK_INSERT;
bool padHold = true;   // [Debug] PadHold: held Y on a controller opens it
// [Debug] PadBlockScreens: the game's settings screens (Flash screen ids), where the holds stay off
constexpr const char* kPadBlockDefault = "PC05,PC06,PC07,PC08,PC09,PC11,PC12,PC13,PC14,PC15,SP01,SP02,SP04,SP07";
int32_t creditStep = 10000, nodeStep = 5;
constexpr uint32_t kConfirmMs = 3000, kStatusMs = 4000;
constexpr int kRowsShown = 10;

bool open = false, published = false;
coop_debug::Cursor cursor;
coop_debug::Confirm confirm;
coop_shop::Edge toggleEdge;
panelinput::Reader input;
coop_shop::View lastView{};
char status[96] = "";
uint8_t statusKind = coop_shop::kStatusInfo;
DWORD statusAt = 0, openedAt = 0, stasisAt = 0;
bool drawCheckDone = true;
LONG drawHooksAtOpen = 0, drawFramesAtOpen = 0, drawOffscreenAtOpen = 0;
volatile LONG notDrawn = 0, strayHolds = 0;
bool god = false, infiniteStasis = false;
volatile LONG godPlayer = 0;
// the kit after a launch from the main menu, and the save hold of a jump
struct Kit { bool armed = false; unsigned chapter = 0; uint32_t isaac = 0; DWORD seenAt = 0; };
Kit kit;
bool holdLevelSeen = false;
volatile LONG opens = 0, jumps = 0, jumpsFromMenu = 0, jumpsRefused = 0, gunsAsked = 0, suppliesAsked = 0, suitsAsked = 0, cheatsUsed = 0, godHits = 0,
              stasisRefills = 0, kitsGiven = 0, holdsReleased = 0, faults = 0, lines = 0;

void Line(const char* format, ...) {
    if (InterlockedIncrement(&lines) > 400) return;
    char text[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    gate::Event("debug %s", text);
}
void SetStatus(uint8_t kind, const char* format, ...) {
    va_list args;
    va_start(args, format);
    std::vsnprintf(status, sizeof(status), format, args);
    va_end(args);
    statusKind = kind;
    statusAt = GetTickCount();
}

// --- 0.1.3.343 (the user: "add a setting to the top of each debug tab that allows the host the
// ability to give access to other players either certian player that are toggled by selecting them
// or by selecting the all option"): the host decides who may use this menu. One ALL row plus one
// row per partner sits on top of every tab; the host toggles them with Space, the grants go to
// every machine over the side channel the way the machine-lock claims do, and each client refuses
// to open the menu until the host granted it (and closes it when the grant is taken away). The
// host always has access; solo play never shows the rows.
namespace access {
constexpr uint32_t kMagic = 0x54524744;   // 'DGRT'
constexpr uint8_t kVersion = 1;
constexpr unsigned kMaxEntries = coop_peers::kMaxPeers;
#pragma pack(push, 1)
struct Packet {
    uint32_t magic;
    uint8_t version, all, count, pad;
    uint32_t seq, sender;
    struct Entry { uint32_t token; uint8_t granted; uint8_t pad[3]; } entries[kMaxEntries];
};
#pragma pack(pop)
static_assert(sizeof(Packet) == 80, "debug access packet size");
// the host's grants, by its own peer slot
bool allOut = false;
bool slotOut[coop_peers::kMaxPeers]{};
bool slotHad[coop_peers::kMaxPeers]{};
uint32_t seqOut = 0, lastBeat = 0;
unsigned lastPeerCount = 0;
// the host's last word, as this machine received it
bool allIn = false;
uint32_t inTokens[kMaxEntries]{};
bool inGranted[kMaxEntries]{};
unsigned inCount = 0;
volatile LONG grantsSent = 0, grantsIn = 0, refusals = 0;
bool warned = false;
DWORD warnedAt = 0;

struct Ref { unsigned slot; uint32_t token; };
unsigned PeerList(Ref* out) {
    unsigned n = 0;
    for (unsigned s = 0; s < coop_peers::kMaxPeers && n < kMaxEntries; ++s) {
        const coop_peers::Peer& peer = peerTable.peers[s];
        if (!peer.used || !peer.token) continue;
        out[n].slot = s;
        out[n].token = peer.token;
        ++n;
    }
    return n;
}
const char* PeerName(const Ref& ref, char* out, size_t size) {
    const coop_peers::Peer& peer = peerTable.peers[ref.slot];
    if (peer.machine <= 255 && nameplate::names[peer.machine][0]) {
        std::snprintf(out, size, "%s", nameplate::names[peer.machine]);
        return out;
    }
    std::snprintf(out, size, "PARTNER %u", ref.slot + 1);
    return out;
}
// The rows on top of every tab: ALL, then one per partner. The host only; a client's menu is
// either granted (and the rows would only confuse) or refused before it opens.
int RowCount() {
    if (!IsHost() || !network || !peerTable.Count()) return 0;
    Ref refs[kMaxEntries];
    return 1 + static_cast<int>(PeerList(refs));
}
bool Allowed() {
    if (NetRole() != 2) return true;                     // solo or the host
    if (!network || !peerTable.Count()) return true;     // no session to grant in
    if (allIn) return true;
    const uint32_t mine = peerReadiness.token;
    for (unsigned i = 0; i < inCount; ++i)
        if (inTokens[i] == mine && inGranted[i]) return true;
    return false;
}
void Send() {
    if (!IsHost() || !network) return;
    Ref refs[kMaxEntries];
    const unsigned n = PeerList(refs);
    bool seen[coop_peers::kMaxPeers]{};
    for (unsigned i = 0; i < n; ++i) {
        const unsigned s = refs[i].slot;
        if (!slotHad[s]) slotOut[s] = false;   // a new partner starts denied
        slotHad[s] = true;
        seen[s] = true;
    }
    for (unsigned s = 0; s < coop_peers::kMaxPeers; ++s)
        if (!seen[s]) { slotHad[s] = false; slotOut[s] = false; }
    Packet p{};
    p.magic = kMagic;
    p.version = kVersion;
    p.all = allOut ? 1 : 0;
    p.count = static_cast<uint8_t>(n);
    p.seq = ++seqOut;
    p.sender = peerReadiness.token;
    for (unsigned i = 0; i < n; ++i) {
        p.entries[i].token = refs[i].token;
        p.entries[i].granted = (allOut || slotOut[refs[i].slot]) ? 1 : 0;
    }
    if (SendToPeers(&p, sizeof(p)) > 0) InterlockedIncrement(&grantsSent);
}
// Once a second while the host has partners, and at once when the partner list changed.
void Beat(DWORD now) {
    if (!IsHost() || !network || !peerTable.Count()) return;
    if (peerTable.Count() != lastPeerCount) { lastPeerCount = peerTable.Count(); lastBeat = now - 1000; }
    if (now - lastBeat < 1000) return;
    lastBeat = now;
    Send();
}
void Use(int row, uint32_t player, DWORD now) {
    (void)player; (void)now;
    if (!IsHost()) return;
    Ref refs[kMaxEntries];
    const unsigned n = PeerList(refs);
    if (row == 0) {
        allOut = !allOut;
        Line("debug access: ALL %s", allOut ? "granted" : "revoked");
        Send();
        return;
    }
    if (row - 1 < static_cast<int>(n)) {
        const Ref& ref = refs[row - 1];
        char name[24];
        PeerName(ref, name, sizeof(name));
        if (allOut) {
            // "everyone except this one": ALL off, every partner granted, the selected one denied
            allOut = false;
            for (unsigned k = 0; k < coop_peers::kMaxPeers; ++k) slotOut[k] = true;
            slotOut[ref.slot] = false;
            Line("debug access: ALL off, %s denied", name);
        } else {
            slotOut[ref.slot] = !slotOut[ref.slot];
            Line("debug access: %s %s", name, slotOut[ref.slot] ? "granted" : "revoked");
        }
        Send();
    }
}
void RowText(int row, coop_shop::Row& r, char* detail, size_t detailSize) {
    Ref refs[kMaxEntries];
    const unsigned n = PeerList(refs);
    r.style = coop_shop::kRowNormal;
    r.right[0] = 0;
    detail[0] = 0;
    if (row == 0) {
        std::snprintf(r.label, sizeof(r.label), "DEBUG ACCESS: ALL");
        std::snprintf(r.right, sizeof(r.right), "%s", allOut ? "GRANTED" : "REVOKED");
        std::snprintf(detail, detailSize, "Space grants every partner, new ones too; the rows below then follow it");
        return;
    }
    if (row - 1 < static_cast<int>(n)) {
        const Ref& ref = refs[row - 1];
        char name[24];
        PeerName(ref, name, sizeof(name));
        std::snprintf(r.label, sizeof(r.label), "ACCESS: %s", name);
        std::snprintf(r.right, sizeof(r.right), "%s", (allOut || slotOut[ref.slot]) ? "GRANTED" : "REVOKED");
        std::snprintf(detail, detailSize, "Space toggles this partner's access to the debug menu on their machine");
        return;
    }
    std::snprintf(r.label, sizeof(r.label), "?");
}
// From the side channel's receive loop; only the host's word counts. True when it was ours.
bool OnBytes(const void* data, int size, bool fromHost) {
    if (size != static_cast<int>(sizeof(Packet))) return false;
    Packet p{};
    std::memcpy(&p, data, sizeof(p));
    if (p.magic != kMagic || p.version != kVersion || p.count > kMaxEntries || !p.sender) return false;
    if (IsHost()) return true;            // the host is the source; it never needs its own grants
    if (!fromHost) return false;
    allIn = p.all != 0;
    inCount = p.count;
    for (unsigned i = 0; i < p.count; ++i) {
        inTokens[i] = p.entries[i].token;
        inGranted[i] = p.entries[i].granted != 0;
    }
    InterlockedIncrement(&grantsIn);
    return true;
}
}  // namespace access

// --- god mode: HealthComponent::HandleDamage (0x00F74D60, thiscall(component, damage),
// ret 4; both health component kinds end here, the bots' health floor sits on it too).
// Hooked when god mode is first switched on, so the retail bytes stay as long as
// nobody asks for it.
constexpr uint32_t kHandleDamageRva = 0xB74D60;
safetyhook::InlineHook damageHook;
bool damageHooked = false, damageTried = false;
void __fastcall OnHandleDamage(void* component, void*, const void* damage) {
    if (god) {
        const uint32_t c = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(component));
        uint32_t owner = 0;
        const uint32_t isaac = static_cast<uint32_t>(InterlockedCompareExchange(&godPlayer, 0, 0));
        if (isaac && Read(c + hits::kComponentOwner, &owner, 4) && owner == isaac) { InterlockedIncrement(&godHits); return; }
    }
    // Power-ups (runtime_coop_buffs.inc): Invulnerable shields this machine's own Isaac.
    // The menu's tick may be off ([Debug] Enabled=0), so slot 0 is asked when it has no Isaac.
    if (buffs::Shielded()) {
        const uint32_t c = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(component));
        uint32_t owner = 0, isaac = static_cast<uint32_t>(InterlockedCompareExchange(&godPlayer, 0, 0));
        if (!isaac) isaac = LocalSlotZeroEntity();
        if (isaac && Read(c + hits::kComponentOwner, &owner, 4) && owner == isaac) { InterlockedIncrement(&buffs::shieldHits); return; }
    }
    damageHook.thiscall<void>(component, damage);
}
bool HookDamage() {
    if (damageTried) return damageHooked;
    damageTried = true;
    // push ebp / mov ebp,esp / and esp,-16 / xorps xmm2,xmm2 / sub esp,74h / push ebx / push esi / mov esi,ecx
    static const unsigned char kSig[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x0F, 0x57, 0xD2, 0x83, 0xEC, 0x74, 0x53, 0x56, 0x8B, 0xF1};
    damageHooked = logOut && hook_site::Install(logOut,"debug HealthComponent::HandleDamage (god mode)", base + kHandleDamageRva, kSig, sizeof(kSig),
                                      reinterpret_cast<void*>(OnHandleDamage), damageHook);
    Line("god mode damage hook %s", damageHooked ? "installed" : "NOT installed");
    return damageHooked;
}

// --- zero G: CharacterMovementComponent::UpdateGravity (0x00F72E30) asks the map's gravity fields
// for the vector at +0x120 and sets flags +0x144 bit 1 (zero-G) or bit 0 from its length. The mid hook
// at 0x00F72EB3, past the query on both paths, replaces the vector of the local Isaac alone; the game's
// own zero-G and landing machines do the rest. +0x14 bit 3 skips the query, so a vector we wrote may
// still stand there the next time: the field's own is kept and put back with AUTO.
constexpr uint32_t kGravitySiteRva = 0xB72EB3, kCmcBits = 0x14, kCmcGravity = 0x120;
safetyhook::MidHook gravityHook;
bool gravityHooked = false, gravityTried = false;
volatile LONG zeroG = coop_debug::kZeroGAuto, zeroGCmc = 0, zeroGForced = 0, zeroGRestored = 0, zeroGFaults = 0;
uint32_t zeroGPlayer = 0;
float zeroGField[3]{}, zeroGWritten[3]{}, zeroGWeight[3] = {0.0f, -9.8f, 0.0f};
bool zeroGHaveField = false, zeroGWrote = false, zeroGHeld = false;
void ApplyGravity(uint32_t cmc) {
    float* v = reinterpret_cast<float*>(static_cast<uintptr_t>(cmc) + kCmcGravity);
    const bool held = (*reinterpret_cast<uint32_t*>(static_cast<uintptr_t>(cmc) + kCmcBits) & 8) != 0;
    const bool stale = zeroGWrote && held && zeroGHeld && std::memcmp(v, zeroGWritten, sizeof(zeroGWritten)) == 0;
    zeroGHeld = held;
    if (!stale) { std::memcpy(zeroGField, v, sizeof(zeroGField)); zeroGHaveField = true; }
    const float length = std::sqrt(zeroGField[0] * zeroGField[0] + zeroGField[1] * zeroGField[1] + zeroGField[2] * zeroGField[2]);
    if (length > 0.1f && std::isfinite(length)) std::memcpy(zeroGWeight, zeroGField, sizeof(zeroGWeight));
    const int mode = scenekind::local != scenekind::kNone ? coop_debug::kZeroGAuto : static_cast<int>(InterlockedCompareExchange(&zeroG, 0, 0));
    const coop_debug::ZeroGAction action = coop_debug::ZeroGFor(mode, length);
    if (action == coop_debug::kZeroGLeave) {
        if (stale) { std::memcpy(v, zeroGField, sizeof(zeroGField)); InterlockedIncrement(&zeroGRestored); }
        zeroGWrote = false;
        return;
    }
    static const float kNone[3]{};
    std::memcpy(v, action == coop_debug::kZeroGClear ? kNone : zeroGWeight, sizeof(zeroGWritten));
    std::memcpy(zeroGWritten, v, sizeof(zeroGWritten));
    zeroGWrote = true;
    InterlockedIncrement(&zeroGForced);
}
void OnGravity(safetyhook::Context& ctx) {
    const uint32_t cmc = static_cast<uint32_t>(InterlockedCompareExchange(&zeroGCmc, 0, 0));
    if (!cmc || ctx.esi != cmc) return;
    __try { ApplyGravity(cmc); }
    __except (EXCEPTION_EXECUTE_HANDLER) { InterlockedIncrement(&zeroGFaults); }
}
bool HookGravity() {
    if (gravityTried) return gravityHooked;
    gravityTried = true;
    // movss xmm2,[esi+124h] / movss xmm1,[esi+128h]
    static const unsigned char kSig[] = {0xF3, 0x0F, 0x10, 0x96, 0x24, 0x01, 0x00, 0x00, 0xF3, 0x0F, 0x10, 0x8E, 0x28, 0x01, 0x00, 0x00};
    unsigned char code[sizeof(kSig)]{};
    if (Read(base + kGravitySiteRva, code, sizeof(code)) && std::memcmp(code, kSig, sizeof(kSig)) == 0) {
        gravityHook = safetyhook::create_mid(reinterpret_cast<void*>(base + kGravitySiteRva), OnGravity);
        gravityHooked = static_cast<bool>(gravityHook);
    }
    Line("zero G hook at %08X %s (bytes %02X %02X %02X %02X)", static_cast<unsigned>(base + kGravitySiteRva), gravityHooked ? "installed" : "NOT installed", code[0],
         code[1], code[2], code[3]);
    return gravityHooked;
}
// A new Isaac (level, checkpoint, respawn) starts in the map's own gravity.
void ZeroGTick(uint32_t player) {
    if (player != zeroGPlayer) {
        if (zeroG != coop_debug::kZeroGAuto) Line("zero G back to AUTO: Isaac %08X -> %08X", zeroGPlayer, player);
        InterlockedExchange(&zeroGCmc, 0);
        InterlockedExchange(&zeroG, coop_debug::kZeroGAuto);
        zeroGPlayer = player;
        zeroGWrote = zeroGHeld = zeroGHaveField = false;
    }
    if (!gravityHooked || !player) return;
    if (!zeroGCmc) InterlockedExchange(&zeroGCmc, static_cast<LONG>(necro::FindCmc(player)));
    static uint32_t lastFlags = 0xFFFFFFFFu;
    uint32_t flags = 0;
    if (zeroGCmc && Read(static_cast<uint32_t>(zeroGCmc) + mpmap::kCmcFlagsOffset, &flags, 4) && (flags & 3) != (lastFlags & 3)) {
        lastFlags = flags;
        Line("zero G %s: Isaac's movement now %s (flags %X, field %.2f %.2f %.2f, forced %ld restored %ld)", coop_debug::ZeroGName(static_cast<int>(zeroG)),
             flags & 2 ? "in zero-G" : flags & 1 ? "in gravity" : "neither", flags, zeroGField[0], zeroGField[1], zeroGField[2], zeroGForced, zeroGRestored);
    }
}

// --- cheats ---
bool RefillStasis(uint32_t player) {
    const uint32_t hc = mpmap::HealthComponent(player);
    float energy = 0.0f, max = 0.0f;
    if (!hc || !Read(hc + mpmap::kDhcEnergy, &energy, 4) || !Read(hc + mpmap::kDhcEnergyMax, &max, 4) || !std::isfinite(energy) || !(max > 0.0f) || max > 10000.0f)
        return false;
    if (energy >= max) return true;
    return mpmap::Have(mpmap::sAddEnergy) && mpmap::AddEnergyRaw(hc, max - energy);
}
bool FullHealth(uint32_t player, float& before, float& max) {
    const uint32_t hc = hits::FindHealthComponent(player);
    before = max = 0.0f;
    if (!hc || !Read(hc + hits::kHealthCurrent, &before, 4) || !Read(hc + hits::kHealthMax, &max, 4) || !(max > 0.0f) || !std::isfinite(max)) return false;
    return WriteBytes(hc + hits::kHealthCurrent, &max, 4);
}
namespace modelscale { void Use(uint32_t player); }   // below: the Model scale row
}  // namespace debugmenu
namespace rigcolor { extern volatile bool dumpOn; extern volatile LONG dumpCount; const char* DumpToggle(char* out, size_t size); }   // runtime_coop_rigcolor.inc (0.204)
namespace buffs { namespace curseicons { extern bool running, wanted, storeTest; const char* Start(char* out, size_t size); const char* StoreToggle(char* out, size_t size); } }
namespace buffs { namespace ghostair { extern bool running; const char* Start(char* out, size_t size); } }
namespace buffs { namespace limbbomb { extern bool on; const char* Toggle(char* out, size_t size); } }
namespace buffs { namespace pick { bool ProbeReady(); bool ProbeActive(); bool ToggleProbe(); } }
namespace buffs { namespace rider { extern int pose; const char* PoseName(int p); const char* NextPose(char* out, size_t size); } }   // runtime_coop_buffs.inc: the riders' pose (0.1.3.257)   // runtime_coop_buffs.inc: limb bombs (0.1.3.248)
namespace buffs { namespace cystmine { bool Ready(); bool Running(); const char* Stick(char* out, size_t size); extern int podMode; const char* PodModeName(int m); const char* Pods(char* out, size_t size); } }   // runtime_coop_buffs.inc: the cyst mine test (0.1.3.240)
namespace buffs { namespace fxlook { extern int beamPick; int BeamCount(); const char* BeamNext(char* out, size_t size); } }   // 0.1.3.367
namespace buffs { namespace fxtest { extern int pick; int Count(); const char* Next(char* out, size_t size); const char* NextColour(char* out, size_t size); const char* ColourName(); } }   // runtime_coop_buffs.inc: the effect test
namespace rivet { extern volatile LONG force; }   // runtime_coop_rivet.inc: Rivet Gun full-auto forced on from the TEST tab (0.1.3.330)
namespace buffs { namespace lineLasers { extern volatile LONG force; extern uint32_t mineVtableRva; } }   // runtime_coop_linegun.inc: Line Gun mine lasers forced on from the TEST tab (0.1.3.330)
extern volatile LONG storeCampaignForce;   // runtime_coop_shop.inc: the RIG store forced open in Campaign from the TEST tab (0.1.3.339)
namespace debugmenu {
void AskDirector(int command, int value, const char* what);   // below: the director through DS2Survival_Admin
extern int familyCount;   // below: the director's enemy families (the crawler rider looks for the crawler)
extern char familyNames[24][24];
static_assert(coop_debug::CheatBuff(coop_debug::kPowerMaxAmmo) == survival_buffs::kMaxAmmo && coop_debug::CheatBuff(coop_debug::kPowerNuke) == survival_buffs::kNuke &&
                  coop_debug::CheatBuff(coop_debug::kPowerDoublePoints) == survival_buffs::kDoublePoints &&
                  coop_debug::CheatBuff(coop_debug::kPowerInvulnerable) == survival_buffs::kInvulnerable &&
                  coop_debug::CheatBuff(coop_debug::kPowerHandCannon) == survival_buffs::kHandCannon &&
                  coop_debug::CheatBuff(coop_debug::kPowerBerserk) == survival_buffs::kBerserk &&
                  coop_debug::CheatBuff(coop_debug::kPowerSuperKinesis) == survival_buffs::kSuperKinesis &&
                  coop_debug::CheatBuff(coop_debug::kPowerChaos) == survival_buffs::kChaos &&
                  coop_debug::CheatBuff(coop_debug::kPowerCloak) == survival_buffs::kCloak,
              "the cheat menu's power-up rows follow survival_buffs.h");
bool twitchyCheat = false;   // the director's TWITCHY forced on (the host's)
}  // namespace debugmenu
namespace buffs { namespace scriptfx { const char* Toggle(char* out, size_t size); const char* State(); } }   // runtime_coop_buffs.inc: the Unitology script test (0.1.3.431)
namespace buffs { namespace hunterlook { const char* Press(char* out, size_t size); const char* State(); } }   // 0.1.3.281
namespace buffs { namespace superk { extern int zoneCheat; } namespace limbglow { extern int pick; const char* Next(char* out, size_t size); } namespace rider { bool Toggle(int crawlerFamily, char* out, size_t size); extern int riders; extern bool on; } }   // runtime_coop_buffs.inc: the zone Super Kinesis rips (-1: its own pick)
namespace debugmenu {
// The game's text icons (deadspace2.exe's table at [ARW_RIGHT] .. [LSBottom]) and its action names,
// four a page in the tutorial box, each after its name ("Icon test" row, 27.11. (10), (13))
static const char* const kIconTokens[] = {
    "[LDUp]", "[LDRight]", "[LDDown]", "[LDLeft]", "[RDUp]", "[RDRight]", "[RDDown]", "[RDLeft]",
    "[LSTop]", "[LSBottom]", "[RSTop]", "[RSBottom]", "[LStick]", "[RStick]", "[Start]", "[Select]",
    "[Mouse]", "[MOUSE]", "[MOUSE_LEFT]", "[MOUSE_RIGHT]", "[MOUSE_UP]", "[MOUSE_DOWN]", "[MOUSE_SCRLUP]", "[MOUSE_SCRLDN]",
    "[LMB]", "[RMB]", "[MMB]", "[MB4]", "[MB5]", "[MB6]", "[MB7]", "[MB8]",
    "[ARW_UP]", "[ARW_DOWN]", "[ARW_LEFT]", "[ARW_RIGHT]", "[ARW_LT_RT]", "[ARW_UP_DN]", "[ARW_ALL]", "[RStick]+[RStick]",
    "[Kinesis]", "[Stasis]", "[Fire]", "[Reload]", "[Aim_Mode]", "[Run]", "[Stomp]", "[Punch]",
    "[Quick_Health]", "[Quick_Stasis]", "[Switch_Weapon]", "[Activate]", "[Store]", "[RIG_Toggle]", "[Breadcrumbs]", "[Secondary]",
    "[Look]", "[Movement]", "[ZeroG_Jump]", "[ZeroG_Realign]", "[QuickTurn]", "[Use]", "[Back]", "[Continue]",
    "[Select]", "[Navigate]", "[Exit_Rig]", "[RIG_Left]", "[RIG_Right]", "[MapZoomIn]", "[MapZoomOut]", "[Pickup_Activate]",
};
constexpr int kIconPer = 4;
int IconPages() { return (static_cast<int>(sizeof(kIconTokens) / sizeof(kIconTokens[0])) + kIconPer - 1) / kIconPer; }
int iconPage = -1;   // the page showing (the run on), -1 off
DWORD iconAt = 0;
void ShowIconPage(int page) {
    const int count = static_cast<int>(sizeof(kIconTokens) / sizeof(kIconTokens[0]));
    char body[192] = "";
    size_t used = 0;
    for (int i = page * kIconPer; i < count && i < (page + 1) * kIconPer && used < sizeof(body); ++i) {
        char name[24];
        std::snprintf(name, sizeof(name), "%s", kIconTokens[i] + 1);
        if (char* end = std::strchr(name, ']')) *end = 0;
        used += static_cast<size_t>(std::snprintf(body + used, sizeof(body) - used, "%s%s %s", i % kIconPer == 0 ? "" : "   ", name, kIconTokens[i]));
    }
    char footer[48];
    std::snprintf(footer, sizeof(footer), "Icon test %d of %d", page + 1, IconPages());
    buffs::ShowBox("ICONS", body, footer, 5800);
    Line("icon test page %d: %s", page + 1, body);
}
void IconTick(DWORD now) {
    if (iconPage < 0 || (iconAt && now - iconAt < 6000)) return;
    if (iconPage >= IconPages()) { iconPage = -1; SetStatus(coop_shop::kStatusGood, "Icon test done"); return; }
    ShowIconPage(iconPage++);
    iconAt = now;
}
bool chaosCheat = false, cloakCheat = false;   // Chaos, See No Evil held on in the director
void UseCheat(int row, uint32_t player) {
    InterlockedIncrement(&cheatsUsed);
    progress::Taint("a debug cheat");
    if (const int buff = coop_debug::CheatBuff(row)) {
        // a switch on this machine (the others: one-shot from the director; Chaos is the director's: one-shot)
        if (survival_buffs::Timed(buff) && buff != survival_buffs::kChaos && buff != survival_buffs::kCloak) {
            const bool on = buffs::CheatToggle(buff);
            SetStatus(coop_shop::kStatusGood, "%s %s", survival_buffs::Name(buff), on ? "ON (until switched off)" : "OFF");
            Line("power-up %s %s (cheat switch)", survival_buffs::Name(buff), on ? "on" : "off");
            return;
        }
        // Chaos and See No Evil act in the host's director: a switch there (held on until switched off)
        if (buff == survival_buffs::kChaos || buff == survival_buffs::kCloak) {
            if (buff == survival_buffs::kChaos && NetRole() == 2) { SetStatus(coop_shop::kStatusBad, "Only the host switches CHAOS (the host's director moves the enemies)"); return; }
            bool& held = buff == survival_buffs::kChaos ? chaosCheat : cloakCheat;
            held = buff == survival_buffs::kChaos ? !held : buffs::CheatToggle(buff);   // See No Evil: this machine's Isaac hides
            char what[48];
            std::snprintf(what, sizeof(what), "%s %s", survival_buffs::Name(buff), held ? "ON" : "OFF");
            if (buff == survival_buffs::kChaos) AskDirector(coop_debug::kAdminBuffHold, buff + (held ? 100 : 0), what);   // the infighting
            else SetStatus(coop_shop::kStatusGood, "%s", what);
            Line("power-up %s (director switch)", what);
            return;
        }
        if (NetRole() == 2) { SetStatus(coop_shop::kStatusBad, "Only the host gives power-ups (the host's director decides)"); return; }
        AskDirector(coop_debug::kAdminBuff, buff, coop_debug::CheatName(row));
        return;
    }
    switch (row) {
    case coop_debug::kGodMode:
        if (!god && !HookDamage()) { SetStatus(coop_shop::kStatusBad, "God mode: the damage hook did not go in"); return; }
        god = !god;
        SetStatus(coop_shop::kStatusGood, "God mode %s", god ? "ON" : "OFF");
        Line("god mode %s", god ? "on" : "off");
        return;
    case coop_debug::kEndlessStasis:   // 0.1.3.244
        if (!bot::stasisEntityHook) { SetStatus(coop_shop::kStatusBad, "Endless stasis: the stasis hook is not in (see the log: stasis_hook=)"); return; }
        bot::endlessStasis = !bot::endlessStasis;
        SetStatus(coop_shop::kStatusGood, "Endless stasis %s", bot::endlessStasis ? "ON: enemies stay in stasis for an hour" : "OFF");
        Line("endless stasis %s", bot::endlessStasis ? "on" : "off");
        return;
    case coop_debug::kInfiniteStasis:
        infiniteStasis = !infiniteStasis;
        SetStatus(coop_shop::kStatusGood, "Infinite stasis %s", infiniteStasis ? "ON" : "OFF");
        Line("infinite stasis %s", infiniteStasis ? "on" : "off");
        return;
    case coop_debug::kShowEnemies: {
        const bool on = !InterlockedCompareExchange(&marks::showAll, 0, 0);
        InterlockedExchange(&marks::showAll, on ? 1 : 0);
        SetStatus(coop_shop::kStatusGood, "All enemies on the screen %s", on ? "ON" : "OFF");
        Line("show all enemies %s", on ? "on" : "off");
        return;
    }
    case coop_debug::kModelScale:
        modelscale::Use(player);
        return;
    case coop_debug::kSuperKinesisZone: {
        // 27.11. (10): each press the next damage zone, then Super Kinesis's own pick again; with a zone
        // set, a press at any enemy rips that zone (and nothing else) and the torn piece goes into the
        // kinesis, so the sacs and limbs of each kind can be found mid game
        int& z = buffs::superk::zoneCheat;
        z = z + 1 > 10 ? -1 : z + 1;
        static const char* const kZoneNames[11] = {"head", "front limb 1", "front limb 2", "back limb 1", "back limb 2", "tail", "sac", "other 7", "other 8", "other 9", "torso"};
        if (z < 0) SetStatus(coop_shop::kStatusGood, "Super Kinesis picks the part itself again");
        else SetStatus(coop_shop::kStatusGood, "Super Kinesis rips zone %d (%s) from any enemy", z, kZoneNames[z]);
        Line("super kinesis zone forced: %d", z);
        return;
    }
    case coop_debug::kTwitchyEnemies:
        if (NetRole() == 2) { SetStatus(coop_shop::kStatusBad, "Only the host forces Twitchy (the host's director moves the enemies)"); return; }
        twitchyCheat = !twitchyCheat;
        AskDirector(coop_debug::kAdminTwitchy, twitchyCheat ? 1 : 0, twitchyCheat ? "Twitchy enemies ON" : "Twitchy enemies OFF");
        Line("twitchy enemies %s", twitchyCheat ? "on" : "off");
        return;
    case coop_debug::kPhasingEnemies:
        phasing::cheat = !phasing::cheat;
        SetStatus(coop_shop::kStatusGood, "Phasing enemies %s (here only)", phasing::cheat ? "ON" : "OFF");
        Line("phasing enemies %s", phasing::cheat ? "on" : "off");
        return;
    default:
        break;
    }
    if (!player) { SetStatus(coop_shop::kStatusBad, "No Isaac here"); return; }
    if (row == coop_debug::kZeroG) {
        if (necro::LocalRole() != 0) { SetStatus(coop_shop::kStatusBad, "Zero G is for Isaac only"); return; }
        if (!HookGravity()) { SetStatus(coop_shop::kStatusBad, "Zero G: the gravity hook did not go in"); return; }
        const int next = coop_debug::NextZeroG(static_cast<int>(zeroG));
        ZeroGTick(player);
        InterlockedExchange(&zeroG, next);
        SetStatus(zeroGCmc ? coop_shop::kStatusGood : coop_shop::kStatusBad, zeroGCmc ? "Zero G %s" : "Zero G %s: no movement component", coop_debug::ZeroGName(next));
        Line("zero G %s (cmc %08X)", coop_debug::ZeroGName(next), static_cast<unsigned>(zeroGCmc));
        return;
    }
    if (row == coop_debug::kFullHealth) {
        float before = 0.0f, max = 0.0f;
        const bool ok = FullHealth(player, before, max);
        SetStatus(ok ? coop_shop::kStatusGood : coop_shop::kStatusBad, ok ? "Health %.0f -> %.0f" : "Health not readable", before, max);
        Line("full health: %.0f -> %.0f %s", before, max, ok ? "ok" : "FAILED");
    } else if (row == coop_debug::kRefillStasis) {
        const bool ok = RefillStasis(player);
        SetStatus(ok ? coop_shop::kStatusGood : coop_shop::kStatusBad, ok ? "Stasis full" : "Stasis could not be refilled");
    } else if (row == coop_debug::kAddCredits) {
        const int32_t before = shop::Credits(player);
        const int32_t after = before < 0 ? -1 : static_cast<int32_t>(std::min<int64_t>(int64_t(before) + creditStep, 99999999));
        const bool ok = after >= 0 && WriteBytes(player + shop::kCredits, &after, 4);
        // not a credits find: the bots' share watch moves on with it
        if (ok && bot::leaderCreditsSeen >= 0) bot::leaderCreditsSeen += after - before;
        SetStatus(ok ? coop_shop::kStatusGood : coop_shop::kStatusBad, ok ? "Credits %d -> %d" : "Credits not readable", before, after);
        Line("credits %d -> %d %s", before, after, ok ? "ok" : "FAILED");
    } else if (row == coop_debug::kAddNodes) {
        int32_t before = -1;
        const bool read = Read(player + bot::kPlayerNodes, &before, 4) && before >= 0 && before < 10000;
        const int32_t after = read ? before + nodeStep : -1;
        const bool ok = read && WriteBytes(player + bot::kPlayerNodes, &after, 4);
        SetStatus(ok ? coop_shop::kStatusGood : coop_shop::kStatusBad, ok ? "Power nodes %d -> %d" : "Power nodes not readable", before, after);
        Line("power nodes %d -> %d %s", before, after, ok ? "ok" : "FAILED");
    }
}

// --- the HOST tab ---
// The director's tools go to the randomizer half (DS2Survival_Admin, run on its tick);
// the player tools are applied here and sent to every partner (SVNT kind 12), who
// apply them to their own Isaac. A client sees the tab but cannot use it.
using AdminFn = int(__cdecl*)(int, int);
using AdminInfoFn = int(__cdecl*)(char*, int, char*, int);
using AdminFamilyFn = int(__cdecl*)(int, char*, int);
AdminFn adminFn = nullptr;
AdminInfoFn adminInfoFn = nullptr;
DWORD adminLookAt = 0, adminInfoAt = 0;
int familyCount = 0, adminSeq = -1;
char familyNames[24][24]{};
char directorInfo[96] = "";
coop_debug::HostValues hostValues;
bool godAll = false;
volatile LONG hostTools = 0, hostRefused = 0, everyoneSent = 0, everyoneApplied = 0, killAllRuns = 0, killAllKilled = 0;
void LookUpDirector(DWORD now) {
    if ((adminFn && familyCount > 0) || now - adminLookAt < 3000) return;   // 0.1.3.275: again while the kinds are missing (POP!'s riders)
    adminLookAt = now;
    const HMODULE module = ds2coop::PartnerModule("DS2RandomizerObserver.asi");
    if (!module) return;
    adminFn = reinterpret_cast<AdminFn>(GetProcAddress(module, "DS2Survival_Admin"));
    adminInfoFn = reinterpret_cast<AdminInfoFn>(GetProcAddress(module, "DS2Survival_AdminInfo"));
    const auto familyFn = reinterpret_cast<AdminFamilyFn>(GetProcAddress(module, "DS2Survival_AdminFamily"));
    if (familyFn) {
        familyCount = std::min(familyFn(-1, nullptr, 0), static_cast<int>(std::size(familyNames)));
        for (int i = 0; i < familyCount; ++i) familyFn(i, familyNames[i], sizeof(familyNames[i]));
    }
    Line("host tools: director exports %s (info %s, %d kinds)", adminFn ? "found" : "MISSING", adminInfoFn ? "found" : "MISSING", familyCount);
}
// The director's line and its newest result, four times a second while the tab is up.
void PollDirector(DWORD now) {
    if (!adminInfoFn || now - adminInfoAt < 250) return;
    adminInfoAt = now;
    char result[96] = "";
    const int seq = adminInfoFn(directorInfo, sizeof(directorInfo), result, sizeof(result));
    if (adminSeq >= 0 && seq != adminSeq && result[0])
        SetStatus(result[0] == '!' ? coop_shop::kStatusBad : coop_shop::kStatusGood, "%s", result[0] == '!' ? result + 1 : result);
    adminSeq = seq;
}
void AskDirector(int command, int value, const char* what) {
    InterlockedIncrement(&hostTools);
    if (!adminFn) { InterlockedIncrement(&hostRefused); SetStatus(coop_shop::kStatusBad, "The director's tools are missing (randomizer half)"); return; }
    const bool queued = adminFn(command, value) == 1;
    if (!queued) InterlockedIncrement(&hostRefused);
    SetStatus(queued ? coop_shop::kStatusInfo : coop_shop::kStatusBad, queued ? "%s ..." : "%s: the director did not take it", what);
    Line("host tool %s (command %d value %d): %s", what, command, value, queued ? "asked" : "REFUSED");
}

// Every hostile NPC of the level, bosses and the Ubermorph aside: health to 0 through
// the verified SetHealth slot. The host owns the enemies; their deaths reach the partners.
unsigned KillAllEnemies(unsigned& seen) {
    uint32_t sim = 0;
    unsigned killed = 0;
    seen = 0;
    if (!Read(base + 0x1C1C0A0, &sim, 4) || !sim) return 0;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vtable = 0;
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vtable, 4)) {
                const auto kind = bot_sense::KindOf(vtable);
                if (kind != coop_bot::EnemyKind::Unknown && kind != coop_bot::EnemyKind::Boss && kind != coop_bot::EnemyKind::Hunter &&
                    !IsPlayerOrNecroEntity(object) && !phantom::Is(object)) {
                    ++seen;
                    const uint32_t hc = hits::FindHealthComponent(object);
                    float health = 0.0f;
                    if (hc && Read(hc + hits::kHealthCurrent, &health, 4) && health > 0.0f && hits::CallSetHealth(hc, 0.0f)) ++killed;
                }
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
    return killed;
}

void GiveSupply(int row, uint32_t player);   // below
void Load(int row, bool fromHost);   // below
namespace spawntest { void MarkerRelease(const char* why); }   // below: the title screen's Marker given back
volatile LONG jumpsSent = 0, jumpsFollowed = 0, jumpsMismatched = 0, clientJumpsRefused = 0;
// One machine's share of a host tool for everyone: its own Isaac (and its bots).
void ApplyEveryone(int command, int value, const float* hostPos, bool fromHost) {
    InterlockedIncrement(&everyoneApplied);
    const uint32_t player = LocalCampaignPlayer();
    const char* who = fromHost ? "the host" : "you";
    switch (command) {
    case coop_debug::kCmdJump: {
        if (!fromHost) return;   // the host loads it himself
        uint32_t guid[3]{};
        if (hostPos) std::memcpy(guid, hostPos, sizeof(guid));
        const bool known = value >= 0 && value < static_cast<int>(std::size(coop_debug::kCheckpoints)) &&
                           std::memcmp(coop_debug::kCheckpoints[value].guid, guid, sizeof(guid)) == 0;
        if (!known) {
            InterlockedIncrement(&jumpsMismatched);
            Line("host jump to checkpoint row %d (%08X-%08X-%08X) NOT followed: this build has another checkpoint there", value, guid[0], guid[1], guid[2]);
            return;
        }
        InterlockedIncrement(&jumpsFollowed);
        Line("host jump to checkpoint row %d: followed here", value);
        Load(value, true);
        return;
    }
    case coop_debug::kCmdHeal: {
        float before = 0.0f, max = 0.0f;
        const bool ok = player && FullHealth(player, before, max);
        unsigned bots = 0;
        for (const uint32_t b : botEntities) { float bb = 0.0f, bm = 0.0f; if (b && FullHealth(b, bb, bm)) ++bots; }
        Line("host tool heal (from %s): Isaac %08X %.0f -> %.0f %s, %u bot(s)", who, player, before, max, ok ? "ok" : "FAILED", bots);
        notice::Show("HEALED BY THE HOST");
        return;
    }
    case coop_debug::kCmdRevive: {
        const DWORD t = GetTickCount();
        InterlockedExchange(&respawn::reviveAskedAt, static_cast<LONG>(t ? t : 1));
    }
        Line("host tool revive (from %s): asked, respawn stage %d", who, respawn::stage);
        return;
    case coop_debug::kCmdSupply: {
        const bool stasis = player && RefillStasis(player);
        if (player && shop::installed && shop::deliveryOk) GiveSupply(coop_shop::kGunCount + 4, player);
        Line("host tool supply drop (from %s): stasis %s, drop %s", who, stasis ? "full" : "not refilled",
             player && shop::installed && shop::deliveryOk ? "asked" : "not possible (no Isaac or no shop)");
        notice::Show("SUPPLIES FROM THE HOST");
        return;
    }
    case coop_debug::kCmdCredits: {
        const int32_t before = player ? shop::Credits(player) : -1;
        const int32_t after = before < 0 ? -1 : static_cast<int32_t>(std::min<int64_t>(int64_t(before) + (value > 0 ? value : 0), 99999999));
        const bool ok = after >= 0 && WriteBytes(player + shop::kCredits, &after, 4);
        if (ok && bot::leaderCreditsSeen >= 0) bot::leaderCreditsSeen += after - before;
        Line("host tool credits +%d (from %s): %d -> %d %s", value, who, before, after, ok ? "ok" : "FAILED");
        if (ok) notice::Show("CREDITS FROM THE HOST");
        return;
    }
    case coop_debug::kCmdGather:
        if (!fromHost || !hostPos) return;   // the host stays where he is
        Line("host tool gather: to (%.1f %.1f %.1f) %s", hostPos[0], hostPos[1], hostPos[2], catchup::PullTo(hostPos, "the host's gather") ? "pulled" : "FAILED");
        return;
    case coop_debug::kCmdGod:
        if (value && !HookDamage()) { Line("host tool god mode: the damage hook did not go in"); return; }
        god = value != 0;
        Line("host tool god mode %s (from %s)", god ? "on" : "off", who);
        notice::Show(god ? "GOD MODE ON (HOST)" : "GOD MODE OFF (HOST)");
        return;
    default:
        Line("host tool: unknown command %d", command);
        return;
    }
}
// A partner's copy, from the side channel's thread: applied on the next tick.
struct AdminAsk { int command, value; float pos[3]; };
SRWLOCK adminLock = SRWLOCK_INIT;
AdminAsk adminAsks[8]{};
unsigned adminAskCount = 0;
void OnAdmin(int command, int value, const float* pos) {
    progress::Taint("a host tool");
    AcquireSRWLockExclusive(&adminLock);
    if (adminAskCount < std::size(adminAsks)) {
        AdminAsk& a = adminAsks[adminAskCount++];
        a = AdminAsk{command, value, {}};
        if (pos) std::memcpy(a.pos, pos, sizeof(a.pos));
    }
    ReleaseSRWLockExclusive(&adminLock);
}
void DrainAdmin() {
    AdminAsk asks[8];
    unsigned n = 0;
    AcquireSRWLockExclusive(&adminLock);
    n = adminAskCount;
    std::copy_n(adminAsks, n, asks);
    adminAskCount = 0;
    ReleaseSRWLockExclusive(&adminLock);
    for (unsigned i = 0; i < n; ++i) ApplyEveryone(asks[i].command, asks[i].value, asks[i].pos, true);
}
void UseHost(int row, uint32_t player, DWORD now) {
    using namespace coop_debug;
    if (NetRole() == 2) { SetStatus(coop_shop::kStatusBad, "Only the host can use these"); return; }
    if (HostRowNeedsConfirm(row) && !confirm.Press(kHost, row, now, kConfirmMs)) {
        SetStatus(coop_shop::kStatusInfo, "Space or click again: %s", HostRowName(row));
        return;
    }
    if (row != kStartRun && row != kRestartRun && row != kRestartCheckpoint) progress::Taint("a host tool");
    switch (row) {
    case kStartRun: AskDirector(1, 0, "Start the run"); return;
    case kJumpWave: { char what[32]; std::snprintf(what, sizeof(what), "Jump to wave %d", hostValues.wave); AskDirector(2, hostValues.wave, what); return; }
    case kEndWave: AskDirector(3, 0, "End the wave"); return;
    case kSpawnEnemy:
    case kSpawnCount: {
        char what[48];
        std::snprintf(what, sizeof(what), "Spawn %d x %s", hostValues.count, hostValues.family < familyCount ? familyNames[hostValues.family] : "?");
        AskDirector(4, coop_debug::SpawnValue(hostValues.family, hostValues.count), what);
        return;
    }
    case kHoldDirector: AskDirector(5, std::strstr(directorInfo, "HOLD") ? 0 : 1, "Director hold"); return;
    case kMaxAlive: AskDirector(6, hostValues.maxAlive, "Max alive"); return;
    case kRestartRun: AskDirector(7, 0, "Restart the run"); return;
    case kKillAll: {
        InterlockedIncrement(&hostTools);
        InterlockedIncrement(&killAllRuns);
        unsigned seen = 0;
        const unsigned killed = KillAllEnemies(seen);
        InterlockedExchangeAdd(&killAllKilled, static_cast<LONG>(killed));
        SetStatus(killed ? coop_shop::kStatusGood : coop_shop::kStatusInfo, "Killed %u of %u enemies", killed, seen);
        Line("host tool kill all: %u of %u hostile NPCs set to 0 health (bosses and the Ubermorph left)", killed, seen);
        return;
    }
    case kRestartCheckpoint: {
        InterlockedIncrement(&hostTools);
        const bool ok = gamemode::RequestRestart() == 1;
        SetStatus(ok ? coop_shop::kStatusGood : coop_shop::kStatusBad, ok ? "Checkpoint restart asked; the partners follow" : "The restart site did not verify");
        Line("host tool checkpoint restart: %s", ok ? "asked" : "REFUSED (site not verified)");
        return;
    }
    default:
        break;
    }
    const int command = EveryoneCommandFor(row);
    if (!command) return;
    InterlockedIncrement(&hostTools);
    float pos[3]{};
    if (player) Read(player + placement::kPlayerPosition, pos, 12);
    const int value = row == kCreditsAll ? creditStep : row == kGodAll ? (godAll ? 0 : 1) : 0;
    if (row == kGodAll) godAll = value != 0;
    ApplyEveryone(command, value, pos, false);
    const unsigned partners = peerTable.Count();
    if (network && partners) { survnet::QueueAdmin(command, value, pos); InterlockedIncrement(&everyoneSent); }
    SetStatus(coop_shop::kStatusGood, "%s: you%s", HostRowName(row), partners ? " and every partner" : " (no partners)");
}
void HostRowText(int row, DWORD now, coop_shop::Row& r, char* detail, size_t detailSize) {
    using namespace coop_debug;
    std::snprintf(r.label, sizeof(r.label), "%s", HostRowName(row));
    const bool armed = HostRowNeedsConfirm(row) && confirm.Armed(kHost, row, now, kConfirmMs);
    switch (row) {
    case kJumpWave: std::snprintf(r.right, sizeof(r.right), armed ? "AGAIN: WAVE %d" : "WAVE %d", hostValues.wave); break;
    case kSpawnEnemy: std::snprintf(r.right, sizeof(r.right), "%s", hostValues.family < familyCount ? familyNames[hostValues.family] : "?"); break;
    case kSpawnCount: std::snprintf(r.right, sizeof(r.right), "%d", hostValues.count); break;
    case kHoldDirector: std::snprintf(r.right, sizeof(r.right), "%s", std::strstr(directorInfo, "HOLD") ? "ON" : "OFF"); break;
    case kMaxAlive:
        if (hostValues.maxAlive) std::snprintf(r.right, sizeof(r.right), "SET %d", hostValues.maxAlive);
        else std::snprintf(r.right, sizeof(r.right), "SET AUTO");
        break;
    case kCreditsAll: std::snprintf(r.right, sizeof(r.right), "+%d", creditStep); break;
    case kGodAll: std::snprintf(r.right, sizeof(r.right), "%s", godAll ? "ON" : "OFF"); break;
    default: std::snprintf(r.right, sizeof(r.right), "%s", armed ? "AGAIN" : "USE"); break;
    }
    static const char* const kDetails[kHostRowCount] = {
        "Skips the start delay of the armed run",
        "Q/E change the wave (Shift: 5); this wave's enemies die, no rewards, no record",
        "In a wave: its enemies die, rewards drop. In the break: the next wave now",
        "Q/E pick the kind, Space spawns: now (a run's break, Mercenaries, Objective, Zone) or next in a wave",
        "Q/E how many (1 to 10, Shift: 5); Space spawns them as the row above",
        "Survival waves: no spawns, the start delay, wave timer and break stand still",
        "Q/E change, Space sets it; AUTO = the INI's (max 10 without the larger NavPower pool)",
        "Ends this run, the next one arms at once",
        "Every necromorph in the level except bosses and the Ubermorph",
        "Every player and bot to full health",
        "MP maps: whoever waits for a respawn comes back now",
        "Ammo for every gun at each player's feet and full stasis",
        "Added to every player's credits",
        "Every partner is put where you stand",
        "No damage reaches any player's health (scripted deaths still kill)",
        "The pause menu's checkpoint restart; the partners follow"};
    std::snprintf(detail, detailSize, "%s", kDetails[row]);
    if (NetRole() == 2) { r.style = coop_shop::kRowUnavailable; std::snprintf(r.right, sizeof(r.right), "HOST ONLY"); return; }
    if (HostRowIsDirector(row) && !adminFn) { r.style = coop_shop::kRowUnavailable; std::snprintf(r.right, sizeof(r.right), "N/A"); }
}

// --- deliveries through the supply terminal ---
coop_shop::Item Free(coop_shop::Kind kind, int ref, const char* label) {
    coop_shop::Item it;
    it.kind = kind;
    it.ref = ref;
    it.price = 0;
    it.available = true;
    std::snprintf(it.label, sizeof(it.label), "%s", label);
    return it;
}
const char* ShopMissing(bool what) {
    if (!shop::installed) return "Needs [Shop] Enabled=1";
    return what ? nullptr : "A shop function did not match";
}
void GiveGun(int idx, uint32_t player) {
    if (idx>=coop_shop::kGunCount) {
        const int slot=idx-coop_shop::kGunCount+1;
        if (slot>2) return;
        if (const char* why=shop::SpecialBlock(player,slot)) { SetStatus(coop_shop::kStatusBad,"%s",why); return; }
        progress::Taint("a free gun");
        shop::BuyGun(Free(coop_shop::Kind::SpecialWeapon,slot,specials::Name(slot)),player,shop::Credits(player));
        const bool ordered=shop::pendingGun.special==slot;
        SetStatus(ordered ? coop_shop::kStatusGood : coop_shop::kStatusBad,
                  "%s: %s",specials::Name(slot),ordered ? "ordered" : "order failed");
        return;
    }
    InterlockedIncrement(&gunsAsked);
    progress::Taint("a free gun");
    if (const char* why = ShopMissing(shop::gunsOk)) { SetStatus(coop_shop::kStatusBad, "%s", why); return; }
    if (shop::pendingGun.idx >= 0) { SetStatus(coop_shop::kStatusBad, "Still waiting for the %s", coop_shop::kGuns[shop::pendingGun.idx].name); return; }
    shop::BuyGun(Free(coop_shop::Kind::Gun, idx, coop_shop::kGuns[idx].name), player, shop::Credits(player));
}
// SUPPLIES rows: ammo for every gun, then three med packs, a stasis pack and a supply drop.
constexpr int kSupplyExtras = 5;
int SupplyCount() { return coop_shop::kGunCount + kSupplyExtras; }
void SupplyLabel(int row, char* out, size_t size) {
    static const char* const kExtras[kSupplyExtras] = {"Small med pack", "Medium med pack", "Large med pack", "Stasis pack", "Supply drop (ammo for every gun)"};
    if (row < coop_shop::kGunCount && row != coop_shop::kRivetGun && !coop_shop::HasAmmo(coop_shop::kGuns[row])) std::snprintf(out, size, "%s (needs no ammo)", coop_shop::kGuns[row].name);
    else if (row < coop_shop::kGunCount) std::snprintf(out, size, "%s ammo", coop_shop::kGuns[row].name);
    else std::snprintf(out, size, "%s", kExtras[row - coop_shop::kGunCount]);
}
void GiveSupply(int row, uint32_t player) {
    InterlockedIncrement(&suppliesAsked);
    progress::Taint("free supplies");
    if (const char* why = ShopMissing(shop::deliveryOk)) { SetStatus(coop_shop::kStatusBad, "%s", why); return; }
    char label[48];
    SupplyLabel(row, label, sizeof(label));
    // 0.1.3.333: the Rivet Gun's pack comes from its Quartermaster entry (shop::AmmoGuid)
    if (row < coop_shop::kGunCount && row != coop_shop::kRivetGun && !coop_shop::HasAmmo(coop_shop::kGuns[row])) { SetStatus(coop_shop::kStatusInfo, "%s", label); return; }
    if (row < coop_shop::kGunCount) { shop::BuySupply(Free(coop_shop::Kind::Ammo, row, label), player, shop::Credits(player)); return; }
    static const coop_shop::Kind kKinds[kSupplyExtras] = {coop_shop::Kind::MedSmall, coop_shop::Kind::MedMedium, coop_shop::Kind::MedLarge,
                                                          coop_shop::Kind::StasisPack, coop_shop::Kind::SupplyDrop};
    const coop_shop::Kind kind = kKinds[row - coop_shop::kGunCount];
    if (kind == coop_shop::Kind::SupplyDrop) shop::BuySupplyDrop(Free(kind, -1, label), player, shop::Credits(player));
    else shop::BuySupply(Free(kind, -1, label), player, shop::Credits(player));
}
void GiveSuit(int idx, uint32_t player) {
    InterlockedIncrement(&suitsAsked);
    progress::Taint("a free suit");
    if (const char* why = ShopMissing(shop::suitsOk)) { SetStatus(coop_shop::kStatusBad, "%s", why); return; }
    shop::BuySuit(Free(coop_shop::Kind::Suit, idx, bot::kSuits[idx].name), player, shop::Credits(player));
}

// --- checkpoint jumps ---
bool InMainMenu() {
    char map[64] = "", stream[64] = "";
    return !level::CurrentMap(map, sizeof(map), stream, sizeof(stream)) || _strnicmp(map, "frontend", 8) == 0;
}
void ArmJacketGuard(const char* chapter, const char* name, uint32_t isaacNow);   // below
// The whole campaign is one map (ds_2), so the level follow never takes a jump within it:
// the host's jump goes to every partner as a host tool, and a connected client's own
// jump is refused (user, 19.10.: both had to jump by hand).
void Load(int row, bool fromHost) {
    spawntest::MarkerRelease("a checkpoint load");   // 0.181: never into a level change with the title screen's package held
    const auto& cp = coop_debug::kCheckpoints[row];
    const auto& ch = coop_debug::kChapters[cp.chapter];
    char label[64];
    coop_debug::CheckpointLabel(static_cast<unsigned>(row), label, sizeof(label));
    const bool menu = InMainMenu();
    const bool connectedClient = NetRole() == 2 && peerTable.Count();
    const char* refusal = mpmap::InVisit() ? "On an MP map visit: go back first"
                        : LevelChangePending() ? "A level change is already pending"
                        : connectedClient && !fromHost ? "Only the host jumps; the partners follow"
                        : nullptr;
    if (connectedClient && !fromHost) InterlockedIncrement(&clientJumpsRefused);
    if (refusal) {
        InterlockedIncrement(&jumpsRefused);
        SetStatus(coop_shop::kStatusBad, "%s", refusal);
        Line("jump to %s REFUSED: %s", label, refusal);
        return;
    }
    if (arena::state != arena::State::Off) arena::End("a debug menu checkpoint jump");
    bool ok = false;
    if (menu) {
        ok = mpmap::StartCampaignFromMenu("ds_2", ch.stream, cp.guid);
        if (ok) kit = Kit{true, cp.chapter, 0, 0};
    } else {
        level::Packet p{};
        std::snprintf(p.map, sizeof(p.map), "ds_2");
        std::snprintf(p.stream, sizeof(p.stream), "%s", ch.stream);
        std::memcpy(p.checkpoint, cp.guid, 16);
        if (holdSaves) mpmap::InstallHooks();
        ok = level::RequestChange(p);
    }
    if (ok && holdSaves) { mpmap::debugHold = true; holdLevelSeen = false; }
    if (ok) ArmJacketGuard(ch.key, cp.name, menu ? 0 : LocalCampaignPlayer());
    InterlockedIncrement(ok ? (menu ? &jumpsFromMenu : &jumps) : &jumpsRefused);
    Line("jump to %s (%s, checkpoint %08X-%08X-%08X-%08X%s) from the %s: %s; saves %s", label, ch.key, cp.guid[0], cp.guid[1], cp.guid[2], cp.guid[3],
         cp.inCatalog ? "" : ", not in the catalog", menu ? "main menu (new game launch)" : "level (the script's chapter change)", ok ? "requested" : "FAILED",
         ok && holdSaves ? "held until the main menu" : "not held");
    if (!ok) { SetStatus(coop_shop::kStatusBad, "The load was refused"); return; }
    if (!fromHost && NetRole() == 1 && peerTable.Count()) {
        float words[3]{};
        std::memcpy(words, cp.guid, sizeof(words));
        survnet::QueueAdmin(coop_debug::kCmdJump, row, words);
        InterlockedIncrement(&jumpsSent);
        InterlockedIncrement(&everyoneSent);
        Line("jump to %s sent to %u partner(s)", label, peerTable.Count());
    }
    SetStatus(coop_shop::kStatusGood, "Loading %s", label);
    char text[96];
    std::snprintf(text, sizeof(text), "LOADING %s", label);
    for (char* c = text; *c; ++c) *c = static_cast<char>(std::toupper(static_cast<unsigned char>(*c)));
    notice::Show(text);
}
// --- the straitjacket after a jump ---
// PLAYERSTATE_STRAIT_JACKET (case 2 of PlayerChangeState::Activate 0x00864380) is player flag 0x26
// in the bit set at Player+0x3DC. The debug starts of chapter 1's straitjacket rooms set it, the
// script that ends it runs between those rooms, and the flag outlives a level load: after a jump
// onward Isaac and the bots stayed in the straitjacket run (17.10.: the storage suit room, then
// chapter 2). After a jump to any other checkpoint ClearPlayerFlag 0x0085F790 (thiscall(flag),
// ret 4, the call the game's own "stop" makes) clears it on every player, for 15 s from the new
// level's start, so bots that spawn later are covered too.
constexpr uint32_t kClearPlayerFlagRva = 0x45F790, kPlayerFlags = 0x3DC, kStraitJacketFlag = 0x26;
// mov edx,ecx / push esi / mov esi,[esp+8] / mov ecx,esi / and ecx,1Fh / mov eax,1
const unsigned char kClearPlayerFlagBytes[] = {0x8B, 0xD1, 0x56, 0x8B, 0x74, 0x24, 0x08, 0x8B, 0xCE, 0x83, 0xE1, 0x1F, 0xB8, 0x01, 0x00, 0x00, 0x00};
struct JacketGuard { bool armed = false, sawLoad = false; uint32_t isaac = 0; DWORD since = 0; };
JacketGuard jacket;
int jacketSite = -1;   // -1 unchecked, 0 bytes differ, 1 verified
volatile LONG jacketJumps = 0, jacketKept = 0, jacketCleared = 0, jacketFaults = 0;
bool StraitJacketCheckpoint(const char* chapter, const char* name) {
    // the checkpoints whose debug start sends msg_start_strait_jacket_mode (ch01_hos MultiManagers)
    static const char* const kRooms[] = {"initial", "psych_hall", "saferoom", "observation_hall"};
    static const char* const kScenes[] = {"igc_01_01", "igc_01_02", "horror_hallway_ses", "igc_01_03", "se_01_01", "se_01_02", "vm_01_01"};
    if (_stricmp(chapter, "ch01_hos") == 0) {
        for (const char* r : kRooms) if (_stricmp(name, r) == 0) return true;
    } else if (_stricmp(chapter, "Ch01_SE_Checkpoints") == 0) {
        for (const char* r : kScenes) if (_stricmp(name, r) == 0) return true;
    }
    return false;
}
void ArmJacketGuard(const char* chapter, const char* name, uint32_t isaacNow) {
    InterlockedIncrement(&jacketJumps);
    if (StraitJacketCheckpoint(chapter, name)) {
        InterlockedIncrement(&jacketKept);
        jacket = JacketGuard{};
        Line("straitjacket: %s %s is a straitjacket checkpoint, the flag is the level's", chapter, name);
        return;
    }
    jacket = JacketGuard{true, false, isaacNow, 0};
}
__declspec(noinline) bool ClearJacketFlag(uint32_t player) {
    __try {
        reinterpret_cast<void(__thiscall*)(void*, uint32_t)>(base + kClearPlayerFlagRva)(reinterpret_cast<void*>(static_cast<uintptr_t>(player)), kStraitJacketFlag);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void JacketTick(DWORD now, uint32_t player, bool running) {
    if (!jacket.armed) return;
    if (!running || !player) { jacket.sawLoad = true; return; }   // the old level goes first
    if (!jacket.sawLoad && player == jacket.isaac) return;
    if (player != jacket.isaac || !jacket.since) { jacket.isaac = player; jacket.since = now; }
    if (now - jacket.since > 15000) { jacket.armed = false; return; }
    static DWORD checkedAt = 0;
    if (now - checkedAt < 500) return;
    checkedAt = now;
    if (jacketSite < 0) {
        unsigned char bytes[sizeof(kClearPlayerFlagBytes)]{};
        jacketSite = Read(base + kClearPlayerFlagRva, bytes, sizeof(bytes)) && std::memcmp(bytes, kClearPlayerFlagBytes, sizeof(bytes)) == 0 ? 1 : 0;
        if (!jacketSite) Line("straitjacket: ClearPlayerFlag at %08X does not match, the flag is left alone", base + kClearPlayerFlagRva);
    }
    if (jacketSite != 1) { jacket.armed = false; return; }
    uint32_t manager = 0, slots = 0, capacity = 0;
    if (!Read(base + kPlayerManagerRva, &manager, 4) || !manager || !Read(manager + 4, &slots, 4) || !slots || !Read(manager + 8, &capacity, 4) ||
        !capacity || capacity > 8)
        return;
    const uint32_t word = kPlayerFlags + 4 * (kStraitJacketFlag >> 5), bit = 1u << (kStraitJacketFlag & 31);
    for (uint32_t i = 0; i < capacity; ++i) {
        uint32_t bp = 0, vtable = 0, flags = 0;
        if (!Read(slots + 4 * i, &bp, 4) || bp < 0x103C0) continue;
        const uint32_t entity = bp - 0x3C0;
        if (!Read(entity, &vtable, 4) || vtable != base + placement::kPlayerPrimaryVtableRva || IsGhostPlayer(entity)) continue;
        if (!Read(entity + word, &flags, 4) || !(flags & bit)) continue;
        const bool ok = ClearJacketFlag(entity);
        InterlockedIncrement(ok ? &jacketCleared : &jacketFaults);
        Line("straitjacket: player %08X (slot %u) %s after the jump", entity, i, ok ? "taken out of the straitjacket mode" : "FAULTED clearing the flag");
    }
}
// After a launch from the main menu Isaac starts as a new game: the chapter's
// start suit (none for chapter 1), the plasma cutter, stasis and kinesis.
void KitTick(DWORD now, uint32_t player, bool running) {
    if (!kit.armed || !running || !player) return;
    if (player != kit.isaac) { kit.isaac = player; kit.seenAt = now; return; }
    if (now - kit.seenAt < 2000) return;
    kit.armed = false;
    InterlockedIncrement(&kitsGiven);
    const auto& ch = coop_debug::kChapters[kit.chapter];
    const int worn = bot::WornSuitIndex(player);
    const bool bare = worn < 0 || worn == bot::PatientSuit();
    const bool dressed = ch.hasUniform && bare && coop_uniform::BotDress(player, ch.uniform);
    Line("kit for Isaac %08X in %s: wears the %s; %s", player, ch.key, worn >= 0 ? bot::SuitName(worn) : "(no registered suit)",
         !ch.hasUniform ? "the chapter has no start suit" : !bare ? "suit kept" : dressed ? "changes into the chapter's suit" : "suit change FAILED");
    mpmap::GiveLoadout(player);
    mpmap::EnableModules(player);
}
void HoldTick(bool running) {
    if (!mpmap::debugHold) return;
    if (running && !InMainMenu()) { holdLevelSeen = true; return; }
    if (holdLevelSeen && InMainMenu()) {
        mpmap::debugHold = false;
        holdLevelSeen = false;
        InterlockedIncrement(&holdsReleased);
        Line("back in the main menu: saves released");
        mpmap::ClearOverride("debug menu jump over, back in the main menu");
    }
}

// 0.178: "can models be scaled": the enemy nearest the crosshair point (or nearest Isaac) gets the
// next size of 50, 75, 150, 200 and back to 100%: the AnimView's uniform scale (actor+0x194 -> view
// +0x40; scale at +0x108, its inverse at +0x10C), the randomizer variants' visual-only size: the
// hit capsule keeps its size.
namespace modelscale {
constexpr int kSizes[] = {50, 75, 150, 200, 100};
int next = 0;
uint32_t AimedEnemy(uint32_t player, float& away) {
    coop_bot::Vec3 me{}, cp{};
    bot_sense::Pos(player, me);
    uint32_t cpa = 0;
    float p[3]{};
    const bool cpOk = Read(base + bot::kCenterPointRva, &cpa, 4) && cpa && Read(cpa + bot::kCenterPoint, p, 12) && std::isfinite(p[0]);
    if (cpOk) cp = {p[0], p[1], p[2]};
    uint32_t best = 0;
    float bestD = 1e9f;
    uint32_t sim = 0;
    if (!Read(base + 0x1C1C0A0, &sim, 4) || !sim) return 0;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t e = 0, vt = 0;
            coop_bot::Vec3 at{};
            if (Read(node + 0x40, &e, 4) && e && Read(e, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown && !IsPlayerOrNecroEntity(e) &&
                bot_sense::Pos(e, at)) {
                const float d = coop_bot::Distance(at, cpOk ? cp : me);
                if (d < bestD) { bestD = d; best = e; }
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
    away = bestD;
    return best;
}
void Use(uint32_t player) {
    if (!player) { SetStatus(coop_shop::kStatusBad, "No Isaac here"); return; }
    float away = 0.0f;
    const uint32_t enemy = AimedEnemy(player, away);
    if (!enemy) { SetStatus(coop_shop::kStatusBad, "No enemy around"); return; }
    uint32_t inner = 0;
    float was = 0.0f;
    if (!Read(enemy + 0x194, &inner, 4) || !inner || !Read(inner + 0x108, &was, 4)) {
        SetStatus(coop_shop::kStatusBad, "Enemy %08X has no animation view to scale", enemy);
        Line("model scale: enemy %08X: no AnimView at +0x194", enemy);
        return;
    }
    const int size = kSizes[next++ % static_cast<int>(sizeof(kSizes) / sizeof(kSizes[0]))];
    const float scale = static_cast<float>(size) / 100.0f, inv = 1.0f / scale;
    const bool ok = WriteBytes(inner + 0x108, &scale, 4) && WriteBytes(inner + 0x10C, &inv, 4);
    uint32_t vt = 0;
    Read(enemy, &vt, 4);
    SetStatus(ok ? coop_shop::kStatusGood : coop_shop::kStatusBad, "%s %08X: %d%% (was %.0f%%)", ok ? "Scaled" : "Could not scale", enemy, size, was * 100.0f);
    Line("model scale: enemy %08X (vtable %08X, kind %d, %.1f m from the aim) %.2f -> %.2f: %s", enemy, vt - static_cast<uint32_t>(base),
         static_cast<int>(bot_sense::KindOf(vt)), away, was, scale, ok ? "written" : "FAILED");
}
}  // namespace modelscale
// --- the TEST tab (0.177): spawn the objects that are loaded ---
// The user: "add a test tab with the ability to spawn all objects that are always loaded".
// Opening the tab (or its SCAN row) walks the SimManager's object table (the one GetSpawnInfo
// looks templates up in) and keeps one entry per object type: world items (pickups, Item::Drop in
// their vtable) and kinesis objects (a kinesis component, not an enemy). Enemies stay with the
// HOST tab's director spawns (a bare SpawnEntity gives no AI).
// Spawning: an item through GetGlobalPickupItem (0x00DE7560) and Item::Drop in front of Isaac; a
// kinesis object through GetSpawnInfo/SpawnEntity (as the ghost guns), then moved there. The copy
// must have the source's vtable, or it is deleted and the next GUID tried (the object's own,
// +0x24, then its template's, [+0xC]+0xC).
// "Always loaded": every scan is written to plugins\DS2LoadedObjects.txt with the map; a type
// seen on every map scanned so far (two or more) is marked ALWAYS and goes first.
namespace spawntest {
constexpr int kMax = 160;
constexpr uint32_t kItemDropRva = 0x9D7660, kItemDropSlot = 0x1F0, kItemOwner = 0x240, kBaseDeleteRva = 0x3568B0;
constexpr uint32_t kRdataLo = 0x16A1000, kRdataHi = 0x1880000;
enum Cat : unsigned char { kItem = 1, kProp = 2 };
struct Type { uint32_t vtable = 0, sample = 0; uint32_t guid[2][4]{}; int good = -1; Cat cat = kItem; unsigned count = 0; bool always = false; char label[48]{}; };
Type types[kMax]{};
int typeCount = 0;
bool scanned = false;
std::string file;   // plugins\DS2LoadedObjects.txt
char mapNow[64] = "";
char mapKey[160] = "";   // 0.181: the map and its stream ("ds_2" alone was every campaign level)
bool TitleScreen() { return !mapNow[0] || _strnicmp(mapNow, "frontend", 8) == 0 || InMainMenu(); }
volatile LONG spawned = 0, failed = 0, faults = 0;
int queue[kMax]{};   // "spawn all": one a tick
int queueHead = 0, queueTail = 0;
unsigned ring = 0;
bool IsItem(uint32_t vtable) {
    uint32_t slot = 0;
    return Read(vtable + kItemDropSlot, &slot, 4) && slot == base + kItemDropRva;
}
bool IsProp(uint32_t object) {
    unsigned char type = 0;
    return Read(base + bot::kTkTypeRva, &type, 1) && type && bot::TkComponentOf(object, type) != 0;
}
// The maps a type was seen on, from the record file: a line per map scan, "map vtableRVA ...".
bool SeenOnEveryMap(uint32_t vtableRva, int& maps) {
    maps = 0;
    FILE* f = nullptr;
    if (file.empty() || fopen_s(&f, file.c_str(), "r") != 0 || !f) return false;
    char line[4096];
    char lastMap[160] = "";
    bool all = true;
    char key[16];
    std::snprintf(key, sizeof(key), " %08X", vtableRva);
    while (std::fgets(line, sizeof(line), f)) {
        char map[160] = "";
        if (std::sscanf(line, "%159s", map) != 1 || map[0] == ';') continue;
        if (_strnicmp(map, "frontend", 8) == 0 || std::strchr(map, '|') == nullptr) continue;   // the title screen, and the pre-0.181 lines (no stream: every level was "ds_2")
        if (std::strcmp(map, lastMap) == 0) continue;   // one line per map counts
        std::snprintf(lastMap, sizeof(lastMap), "%s", map);
        ++maps;
        if (!std::strstr(line, key)) all = false;
    }
    std::fclose(f);
    return all && maps >= 2;
}
void Record() {
    // the title screen (the frontend map) is never recorded: it would make nothing "always loaded"
    if (file.empty() || !mapNow[0] || !typeCount || _strnicmp(mapNow, "frontend", 8) == 0 || InMainMenu()) return;
    // one line per map: the newest scan of a map replaces nothing, it is appended once per session
    static char recorded[16][160]{};
    for (auto& r : recorded) if (std::strcmp(r, mapKey) == 0) return;
    for (auto& r : recorded) if (!r[0]) { std::snprintf(r, sizeof(r), "%s", mapKey); break; }
    FILE* f = nullptr;
    if (fopen_s(&f, file.c_str(), "a") != 0 || !f) return;
    std::fprintf(f, "%s", mapKey);
    for (int i = 0; i < typeCount; ++i) std::fprintf(f, " %08X", types[i].vtable - static_cast<uint32_t>(base));
    std::fprintf(f, "\n");
    std::fclose(f);
}
// 0.179: the main menu's Marker. It is no model package of its own (no stream name in any log
// names it): it is a part of the title screen's scene (frontend\frontend.str). On the title screen
// the scan writes every object there to plugins\DS2TitleObjects.txt (and the log): its vtable,
// its own GUID (+0x24), its template's ([+0xC]+0xC), its position and whether it has an animation
// view, so the Marker can be told by where it stands. Its GUID then goes to [Debug] MarkerGuid.
void DumpTitleObjects() {
    uint32_t sim = 0;
    if (!Read(base + 0x1C1C0A0, &sim, 4) || !sim) return;
    const std::string out = file.empty() ? std::string() : file.substr(0, file.find_last_of("\\/") + 1) + "DS2TitleObjects.txt";
    FILE* f = nullptr;
    if (!out.empty()) fopen_s(&f, out.c_str(), "w");
    if (f) std::fprintf(f, "; the title screen's objects (0.179): object vtableRVA guid template position animview\n");
    unsigned n = 0;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vt = 0, attrs = 0, view = 0;
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && vt >= base + kRdataLo && vt < base + kRdataHi) {
                uint32_t g[4]{}, t[4]{};
                float pos[3]{};
                Read(object + 0x24, g, 16);
                if (Read(object + 0xC, &attrs, 4) && attrs) Read(attrs + 0xC, t, 16);
                const bool havePos = Read(object + 0xC0, pos, 12) && std::isfinite(pos[0]) && std::isfinite(pos[1]) && std::isfinite(pos[2]);
                Read(object + 0x194, &view, 4);
                char line[200];
                std::snprintf(line, sizeof(line), "%08X %08X %08X-%08X-%08X-%08X %08X-%08X-%08X-%08X %s%.1f %.1f %.1f %s", object, vt - static_cast<uint32_t>(base), g[0], g[1], g[2],
                              g[3], t[0], t[1], t[2], t[3], havePos ? "" : "nopos ", havePos ? pos[0] : 0.0f, havePos ? pos[1] : 0.0f, havePos ? pos[2] : 0.0f,
                              view >= 0x10000 ? "anim" : "-");
                if (f) std::fprintf(f, "%s\n", line);
                if (n < 300) Line("title object: %s", line);
                ++n;
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
    if (f) std::fclose(f);
    Line("title objects: %u written to %s", n, out.c_str());
    SetStatus(coop_shop::kStatusGood, "Title screen: %u objects written to DS2TitleObjects.txt", n);
}
void Scan() {
    typeCount = 0;
    scanned = true;
    char stream[64] = "";
    mapNow[0] = 0;
    level::CurrentMap(mapNow, sizeof(mapNow), stream, sizeof(stream));
    std::snprintf(mapKey, sizeof(mapKey), "%s|%s", mapNow, stream);
    for (char* c = mapKey; *c; ++c) if (*c == ' ' || *c == '\t') *c = '_';
    uint32_t sim = 0;
    if (_strnicmp(mapNow, "frontend", 8) == 0 || InMainMenu()) { Line("spawn test: the title screen is not scanned for spawning"); return; }
    if (!Read(base + 0x1C1C0A0, &sim, 4) || !sim) return;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vt = 0;
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && vt >= base + kRdataLo && vt < base + kRdataHi &&
                bot_sense::KindOf(vt) == coop_bot::EnemyKind::Unknown && !IsPlayerOrNecroEntity(object)) {
                const bool item = IsItem(vt);
                if (item || IsProp(object)) {
                    int t = 0;
                    while (t < typeCount && types[t].vtable != vt) ++t;
                    if (t == typeCount && typeCount < kMax) {
                        Type& n = types[typeCount++];
                        n = Type{};
                        n.vtable = vt;
                        n.sample = object;
                        n.cat = item ? kItem : kProp;
                        Read(object + 0x24, n.guid[0], 16);
                        uint32_t attrs = 0;
                        if (Read(object + 0xC, &attrs, 4) && attrs) Read(attrs + 0xC, n.guid[1], 16);
                    }
                    if (t < typeCount) ++types[t].count;
                }
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
    Record();
    for (int i = 0; i < typeCount; ++i) {
        Type& t = types[i];
        int maps = 0;
        t.always = SeenOnEveryMap(t.vtable - static_cast<uint32_t>(base), maps);
        std::snprintf(t.label, sizeof(t.label), "%s %08X (%u here)", t.cat == kItem ? "Item" : "Kinesis object", t.vtable - static_cast<uint32_t>(base), t.count);
    }
    // ALWAYS first, then items, then kinesis objects
    std::stable_sort(types, types + typeCount, [](const Type& a, const Type& b) {
        if (a.always != b.always) return a.always;
        return a.cat < b.cat;
    });
    Line("spawn test: %d object type(s) loaded on %s (%s)", typeCount, mapNow[0] ? mapNow : "?", file.c_str());
    for (int i = 0; i < typeCount; ++i)
        Line("spawn test: %s%s, guid %08X-%08X / template %08X-%08X", types[i].label, types[i].always ? " ALWAYS" : "", types[i].guid[0][0], types[i].guid[0][1],
             types[i].guid[1][0], types[i].guid[1][1]);
}
__declspec(noinline) bool DeleteRaw(uint32_t object) {
    __try {
        reinterpret_cast<void(__cdecl*)(uint32_t)>(base + kBaseDeleteRva)(object);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
        return false;
    }
}
__declspec(noinline) bool DropRaw(uint32_t item, const float* pos) {
    __try {
        reinterpret_cast<void(__thiscall*)(void*, const float*)>(base + kItemDropRva)(reinterpret_cast<void*>(static_cast<uintptr_t>(item)), pos);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
        return false;
    }
}
__declspec(noinline) uint32_t SpawnEntityRaw(const uint32_t* guid) {
    uint32_t sim = 0, filterOwner = 0;
    if (!Read(base + 0x1C1C0A0, &sim, 4) || !sim || !Read(base + 0x1C21300, &filterOwner, 4) || !filterOwner) return 0;
    unsigned char filterWas = 1;
    const unsigned char filterOff = 0;
    Read(filterOwner + 0x28, &filterWas, 1);
    uint32_t made = 0;
    __try {
        alignas(16) unsigned char info[0x40]{};
        WriteBytes(filterOwner + 0x28, &filterOff, 1);
        using GetSpawnInfo = void* (__thiscall*)(void*, void*, const uint32_t*, bool);
        using SpawnEntity = uint32_t (__thiscall*)(void*, void*, uint32_t);
        reinterpret_cast<GetSpawnInfo>(base + 0x376440)(reinterpret_cast<void*>(static_cast<uintptr_t>(sim)), info, guid, false);
        uint32_t packet = 0;
        std::memcpy(&packet, info + 0x10, 4);
        if (packet) made = reinterpret_cast<SpawnEntity>(base + 0x376480)(reinterpret_cast<void*>(static_cast<uintptr_t>(sim)), info, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
        made = 0;
    }
    WriteBytes(filterOwner + 0x28, &filterWas, 1);
    return made;
}
// A spot around Isaac: a ring 2 to 4 m out, 1 m up.
coop_bot::Vec3 Spot(uint32_t player) {
    coop_bot::Vec3 me{};
    bot_sense::Pos(player, me);
    const float a = static_cast<float>(ring) * 0.7f, r = 2.0f + static_cast<float>(ring % 3);
    ++ring;
    return {me.x + std::sin(a) * r, me.y + 1.0f, me.z + std::cos(a) * r};
}
bool SpawnOne(int index, uint32_t player) {
    if (index < 0 || index >= typeCount || !player) return false;
    Type& t = types[index];
    const coop_bot::Vec3 at = Spot(player);
    for (int g = 0; g < 2; ++g) {
        const int pick = t.good >= 0 ? t.good : g;
        const uint32_t* guid = t.guid[pick];
        if (!(guid[0] | guid[1] | guid[2] | guid[3])) { if (t.good >= 0) break; continue; }
        const uint32_t made = t.cat == kItem ? bot::SpawnPickupRaw(reinterpret_cast<const unsigned char*>(guid)) : SpawnEntityRaw(guid);
        uint32_t vt = 0;
        if (made && Read(made, &vt, 4) && vt == t.vtable && made != t.sample) {
            bool placed;
            if (t.cat == kItem) {
                alignas(16) float pos[4] = {at.x, at.y, at.z, 1.0f};
                placed = DropRaw(made, pos);
            } else {
                placed = bot::MoveEntity(made, at, 0.0f);
            }
            if (!placed) { DeleteRaw(made); break; }
            t.good = pick;
            InterlockedIncrement(&spawned);
            Line("spawn test: %s spawned %08X from GUID %08X-%08X (%s)", t.label, made, guid[0], guid[1], pick ? "its template's" : "its own");
            return true;
        }
        if (made) {
            Line("spawn test: %s: GUID %08X-%08X gave %08X (vtable %08X), not this type: deleted", t.label, guid[0], guid[1], made, vt ? vt - static_cast<uint32_t>(base) : 0u);
            DeleteRaw(made);
        }
        if (t.good >= 0) break;
    }
    InterlockedIncrement(&failed);
    Line("spawn test: %s could not be spawned", t.label);
    return false;
}
// A new map (the tab open, checked once a second): scanned again by itself.
void ScanIfNew() {
    static DWORD checkedAt = 0;
    const DWORD now = GetTickCount();
    if (scanned && now - checkedAt < 1000) return;
    checkedAt = now;
    char map[64] = "", stream[64] = "";
    level::CurrentMap(map, sizeof(map), stream, sizeof(stream));
    if (!scanned || std::strcmp(map, mapNow) != 0) Scan();
}
// The menu Marker in a level ([Debug] MarkerStream, MarkerGuid): the stream asked for by name as the
// randomizer asks for its skins (0x0074BDD0 load, 0x0074AC80 lock, 0x0040DAA0 status), kept, and the
// GUID spawned in front of Isaac once the stream is in (status 3).
std::string markerStream = "randomizer\\ds2coop_marker";   // 0.183: the Marker alone (tools/build_marker_package.py)
// 0.182: off unless [Debug] MarkerTitleScene=1: frontend\\frontend is the whole title screen (428
// objects: its scripts, effects and lighting ran in the level; the game stayed fullbright after the
// Marker was removed, and going back to the main menu crashed with the scene still held)
bool markerSceneAllowed = false;
uint32_t markerGuid[4]{};
uint32_t markerHandle = 0, markerObject = 0;
bool markerLocked = false, markerWanted = false;
DWORD markerAskedAt = 0;
uint32_t StreamManager() {
    uint32_t m = 0;
    return Read(base + 0x1C1C098, &m, 4) ? m : 0;
}
__declspec(noinline) int MarkerStatus() {
    const uint32_t m = StreamManager();
    if (!m || !markerHandle) return -1;
    __try {
        return reinterpret_cast<int(__thiscall*)(void*, uint32_t)>(base + 0xDAA0)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), markerHandle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
        return -1;
    }
}
__declspec(noinline) bool MarkerRequest() {
    const uint32_t m = StreamManager();
    if (!m) return false;
    __try {
        using Load = uint32_t(__thiscall*)(void*, const char*, float, unsigned, const void*, const char*);
        using Lock = bool(__thiscall*)(void*, uint32_t);
        markerHandle = reinterpret_cast<Load>(base + 0x34BDD0)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), markerStream.c_str(), 0.0f, 2, nullptr, nullptr);
        if (markerHandle) markerLocked = reinterpret_cast<Lock>(base + 0x34AC80)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), markerHandle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
        return false;
    }
    Line("menu marker: stream %s asked for: handle %08X, %s", markerStream.c_str(), markerHandle, markerLocked ? "held" : "NOT held");
    return markerHandle != 0;
}
// 0.181: the title screen's package and the Marker are given back before the level goes (the user,
// 0.180: "loading another map via debug crashed"): the Marker deleted, then the package unlocked
// (0x0074ACB0, as the randomizer gives back its skins), at a debug jump, when the level stops running
// and with the row "Remove the Marker". The game unloads the package with the level.
__declspec(noinline) bool MarkerUnlock() {
    const uint32_t m = StreamManager();
    if (!m || !markerHandle || !markerLocked) return true;
    __try {
        return reinterpret_cast<bool(__thiscall*)(void*, uint32_t)>(base + 0x34ACB0)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), markerHandle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
        return false;
    }
}
void MarkerRelease(const char* why) {
    if (!markerHandle && !markerObject) return;
    bool deleted = false;
    uint32_t vt = 0;
    if (markerObject && Read(markerObject, &vt, 4) && vt == base + 0x175B268) deleted = DeleteRaw(markerObject);
    const bool unlocked = MarkerUnlock();
    Line("menu marker: given back (%s): the Marker %08X %s, the stream %08X %s", why, markerObject, deleted ? "deleted" : "not deleted (gone already)", markerHandle,
         unlocked ? "unlocked" : "NOT unlocked");
    markerObject = 0;
    markerHandle = 0;
    markerLocked = false;
    markerWanted = false;
}
// 0.181: what else came with the title screen's package (the user: the game went fullbright): the
// objects in the world before the load are noted, and every object that is new once the package is
// in is logged with its vtable and GUID (the menu's lights and scene settings, if they came along).
uint32_t beforeObjects[16384]{};   // 0.184: 4096 was fewer than a level holds (its own objects were logged as new)
unsigned beforeCount = 0;
template <typename F> void EachObject(F f) {
    uint32_t sim = 0;
    if (!Read(base + 0x1C1C0A0, &sim, 4) || !sim) return;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vt = 0;
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && vt >= base + kRdataLo && vt < base + kRdataHi) f(object, vt);
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
}
void NoteBefore() {
    beforeCount = 0;
    EachObject([&](uint32_t o, uint32_t) { if (beforeCount < 16384) beforeObjects[beforeCount++] = o; });
}
void LogNew() {
    unsigned n = 0;
    EachObject([&](uint32_t o, uint32_t vt) {
        for (unsigned i = 0; i < beforeCount; ++i) if (beforeObjects[i] == o) return;
        uint32_t g[4]{};
        Read(o + 0x24, g, 16);
        if (++n <= 80) Line("menu marker: new with the package: %08X vtable %08X guid %08X-%08X-%08X-%08X", o, vt - static_cast<uint32_t>(base), g[0], g[1], g[2], g[3]);
    });
    Line("menu marker: %u object(s) new with the title screen's package (%u before)", n, beforeCount);
}
bool MarkerGuidSet() { return (markerGuid[0] | markerGuid[1] | markerGuid[2] | markerGuid[3]) != 0; }
void MarkerTick(uint32_t player) {
    if (!markerWanted) return;
    if (!player) { markerWanted = false; return; }
    const int status = MarkerStatus();
    if (status != 3) {
        if (GetTickCount() - markerAskedAt > 30000) {
            markerWanted = false;
            SetStatus(coop_shop::kStatusBad, "The Marker's stream did not load in 30 s (status %d)", status);
            Line("menu marker: stream %s status %d after 30 s: given up", markerStream.c_str(), status);
        }
        return;
    }
    markerWanted = false;
    LogNew();
    // 0.180: the GUID is a placed object's own (the title screen's ScriptableProp): with its stream in,
    // the object may already stand in the world (where the title screen had it): that one is moved
    {
        const uint32_t placed = mirror::ObjectByGuid(markerGuid);
        uint32_t pvt = 0;
        if (placed && Read(placed, &pvt, 4)) {
            coop_bot::Vec3 me{};
            bot_sense::Pos(player, me);
            const coop_bot::Vec3 at{me.x + 4.0f, me.y, me.z + 4.0f};
            const bool moved = bot::MoveEntity(placed, at, 0.0f);
            markerObject = placed;
            SetStatus(coop_shop::kStatusGood, "The menu Marker (placed) %08X %s", placed, moved ? "moved by Isaac" : "found, not moved");
            Line("menu marker: the placed object %08X (vtable %08X) found by its GUID; %s to (%.1f %.1f %.1f)", placed, pvt - static_cast<uint32_t>(base),
                 moved ? "moved" : "NOT moved", at.x, at.y, at.z);
            return;
        }
        Line("menu marker: no placed object with GUID %08X-%08X after the stream came in: spawning it", markerGuid[0], markerGuid[1]);
    }
    const uint32_t made = SpawnEntityRaw(markerGuid);
    uint32_t vt = 0;
    if (!made || !Read(made, &vt, 4)) {
        SetStatus(coop_shop::kStatusBad, "Stream in, but GUID %08X-%08X spawned nothing", markerGuid[0], markerGuid[1]);
        Line("menu marker: GUID %08X-%08X-%08X-%08X spawned nothing (the stream is in)", markerGuid[0], markerGuid[1], markerGuid[2], markerGuid[3]);
        return;
    }
    coop_bot::Vec3 me{};
    bot_sense::Pos(player, me);
    const coop_bot::Vec3 at{me.x + 4.0f, me.y, me.z + 4.0f};
    const bool moved = bot::MoveEntity(made, at, 0.0f);
    markerObject = made;
    SetStatus(coop_shop::kStatusGood, "The menu Marker: %08X %s", made, moved ? "placed by Isaac" : "spawned (not moved)");
    Line("menu marker: spawned %08X (vtable %08X) %s at (%.1f %.1f %.1f)", made, vt - static_cast<uint32_t>(base), moved ? "placed" : "NOT moved", at.x, at.y, at.z);
}
void MarkerUse(uint32_t player) {
    if (markerObject || markerHandle) {   // a second press: the Marker and its package go again
        MarkerRelease("removed from the menu");
        SetStatus(coop_shop::kStatusGood, "The Marker removed, the title screen's package given back");
        return;
    }
    if (!MarkerGuidSet()) { SetStatus(coop_shop::kStatusBad, "Set [Debug] MarkerGuid first (from DS2TitleObjects.txt)"); return; }
    if (!markerSceneAllowed && _stricmp(markerStream.c_str(), "frontend\\frontend") == 0) {
        SetStatus(coop_shop::kStatusBad, "Off: it loads the whole title screen (fullbright, crash). Needs a Marker-only package");
        return;
    }
    if (!player) { SetStatus(coop_shop::kStatusBad, "No Isaac here"); return; }
    if (!markerHandle) NoteBefore();
    if (!markerHandle && !MarkerRequest()) { SetStatus(coop_shop::kStatusBad, "The stream %s could not be asked for", markerStream.c_str()); return; }
    markerWanted = true;
    markerAskedAt = GetTickCount();
    SetStatus(coop_shop::kStatusInfo, "Loading %s for the Marker...", markerStream.c_str());
}
// Rows: SCAN, MENU MARKER, SPAWN ALL ALWAYS, SPAWN ALL, EFFECT TEST, EFFECT COLOUR, then one per type.
constexpr int kLagRow = 19;
constexpr int kLiveKinesisRow = 20;
constexpr int kRivetAutoRow = 21;   // 0.1.3.330: Rivet Gun full-auto without waiting for the setting
constexpr int kLineLaserRow = 22;   // 0.1.3.330: Line Gun mine lasers without the bench Special
constexpr int kBeamTestRow = 24;   // 0.1.3.367: the Detonator mine beam through every effect
constexpr int kStoreCampaignRow = 23;   // 0.1.3.339: the RIG store (and the whole shop) open on a campaign map
constexpr int kSpawnEditorRow = 25;   // 0.1.3.409: the Spawn Editor for those with no numpad
constexpr int kScriptRow = 26;   // 0.1.3.431: the Unitology script test (the electrocution effect on Isaac)
constexpr int kFixedRows = 27;
// 0.1.3.415 (the user: "disable these options from the test tab"): rows the TEST tab no longer
// shows (scan, the menu's Marker, spawning the loaded items, the air timer, the curse icons, the
// texture dump, the tutorial box and icon tests, the live Kinesis grab probe, Rivet Gun full
// auto). Their code stays; the per-type item rows after kFixedRows go with the spawning.
constexpr int kHiddenRows[] = {0, 1, 2, 3, 6, 7, 8, 9, 13, 14, kLiveKinesisRow, kRivetAutoRow};
bool Hidden(int row) {
    for (const int hidden : kHiddenRows) if (row == hidden) return true;
    return false;
}
int Rows() {
    int n = 0;
    for (int row = 0; row < kFixedRows; ++row) n += Hidden(row) ? 0 : 1;
    return n;
}
// The row behind shown row `shown`; -1 past the end.
int RowAt(int shown) {
    for (int row = 0; row < kFixedRows; ++row)
        if (!Hidden(row) && shown-- == 0) return row;
    return -1;
}
void QueueAll(bool alwaysOnly) {
    queueHead = queueTail = 0;
    for (int i = 0; i < typeCount; ++i)
        if (!alwaysOnly || types[i].always) queue[queueTail++] = i;
}
void Tick(uint32_t player) {
    if (queueHead >= queueTail) return;
    if (!player) { queueHead = queueTail = 0; return; }
    SpawnOne(queue[queueHead++], player);
    if (queueHead >= queueTail) SetStatus(coop_shop::kStatusGood, "Spawn test: done (%ld spawned, %ld failed)", spawned, failed);
}
int Alwayses() {
    int n = 0;
    for (int i = 0; i < typeCount; ++i) n += types[i].always ? 1 : 0;
    return n;
}
void RowText(int row, uint32_t player, coop_shop::Row& r, char* detail, size_t detailSize) {
    if (row == kScriptRow) {   // 0.1.3.431
        std::snprintf(r.label, sizeof(r.label), "%s", "Unitology script on Isaac (test)");
        std::snprintf(r.right, sizeof(r.right), "%s", buffs::scriptfx::State());
        if (!player) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", "Each press: the next effect on Isaac every 2 s (stock stasis shell, its copies a-d, electrocution), then off; the log gets its textures");
        return;
    }
    if (row == kSpawnEditorRow) {   // 0.1.3.409
        std::snprintf(r.label, sizeof(r.label), "%s", "Spawn editor (More Enemies points)");
        std::snprintf(r.right, sizeof(r.right), "%s", spawnedit::Available() ? "OPEN" : "UNAVAILABLE");
        if (!spawnedit::Available()) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", "Place extra enemies where you stand: chains, random enemies, a seeded chance. Also on [SpawnEditor] Key (Numpad /)");
        return;
    }
    if (row == kLiveKinesisRow) {
        const bool ready = buffs::pick::ProbeReady();
        std::snprintf(r.label, sizeof(r.label), "Live Kinesis grab probe");
        std::snprintf(r.right, sizeof(r.right), "%s", !ready ? "UNAVAILABLE" : buffs::pick::ProbeActive() ? "ARMED" : "ARM");
        if (!ready || !player) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "Arm for 30 s, close Debug, then aim and grab a living Pack member or Crawler. Check DS2United.log for 'kinesis live probe'.");
        return;
    }
    if (row == kRivetAutoRow) {   // 0.1.3.330: try the Rivet Gun's full-auto without the INI or the bench
        std::snprintf(r.label, sizeof(r.label), "Rivet Gun full auto");
        std::snprintf(r.right, sizeof(r.right), "%s", rivet::force ? "FORCED" : "AUTO");
        if (!player) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "Hold the Rivet Gun trigger: a fresh press every [Loadout] RivetFullAutoMs (120). Press to force it on even with the setting off; again to go back to the setting.");
        return;
    }
    if (row == kLineLaserRow) {   // 0.1.3.330: try the Line Gun mine lasers without the bench Special
        std::snprintf(r.label, sizeof(r.label), "Line Gun mine lasers");
        std::snprintf(r.right, sizeof(r.right), "%s", !buffs::lineLasers::mineVtableRva ? "LEARNING" : buffs::lineLasers::force ? "FORCED" : "AUTO");
        if (!player) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "Place two Line Gun mines: glowing dots link them. The first alt fire with the Line Gun learns the mine class (log 'linegun', file DS2LineGunMine.txt). Press to show them without the bench Special.");
        return;
    }
    if (row == kStoreCampaignRow) {   // 0.1.3.339: the user: "a setting to the test tab that enables the rig store in campaign"
        std::snprintf(r.label, sizeof(r.label), "RIG store in Campaign");
        std::snprintf(r.right, sizeof(r.right), "%s", storeCampaignForce ? "FORCED" : "OFF");
        std::snprintf(detail, detailSize, "Press: the store (guns, upgrades, the RIG, suits, gadgets) opens with its key on a campaign map too; again: back to the [Shop] Campaign setting.");
        return;
    }
    if (row == kLagRow) {
        std::snprintf(r.label, sizeof(r.label), "Co-op packet delay");
        if (testlag::delayMs) std::snprintf(r.right, sizeof(r.right), "%u MS", testlag::delayMs);
        else std::snprintf(r.right, sizeof(r.right), "OFF");
        std::snprintf(detail, detailSize, "Page Up/Down: adjust incoming sync delay by 25 ms (0-1000). Select: toggle 200 ms / off.");
        return;
    }
    if (row == 0) {
        std::snprintf(r.label, sizeof(r.label), "%s", TitleScreen() ? "Title screen: list every object (the Marker hunt)" : "Scan the loaded objects");
        std::snprintf(r.right, sizeof(r.right), "%d TYPES", typeCount);
        std::snprintf(detail, detailSize, "Items and kinesis objects on %s; every scan goes to DS2LoadedObjects.txt (never the title screen)", mapNow[0] ? mapNow : "this map");
        return;
    }
    if (row == 1) {
        std::snprintf(r.label, sizeof(r.label), "%s", "The main menu's Marker");
        std::snprintf(r.right, sizeof(r.right), "%s", !MarkerGuidSet() ? "NO GUID" : markerWanted ? "LOADING" : (markerObject || markerHandle) ? "REMOVE" : "LOAD");
        if (!player || !MarkerGuidSet()) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "Loads %s and spawns the Marker by Isaac; again: removes it (also before any map change)", markerStream.c_str());
        return;
    }
    if (row == 2 || row == 3) {
        const int n = row == 2 ? Alwayses() : typeCount;
        std::snprintf(r.label, sizeof(r.label), "%s", row == 2 ? "Spawn all always-loaded" : "Spawn all loaded now");
        std::snprintf(r.right, sizeof(r.right), "%s", queueHead < queueTail ? "RUNNING" : n ? "SPAWN" : "NONE");
        if (!player || !n) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", row == 2 ? "ALWAYS: seen on every map scanned so far (scan two or more maps first)" : "One of every type, around Isaac");
        return;
    }
    if (row == kBeamTestRow) {   // 0.1.3.367
        std::snprintf(r.label, sizeof(r.label), "%s", "Detonator mine beam: every effect");
        if (buffs::fxlook::beamPick) std::snprintf(r.right, sizeof(r.right), "EFFECT %d/%d", buffs::fxlook::beamPick, buffs::fxlook::BeamCount());
        else std::snprintf(r.right, sizeof(r.right), "%s", "START");
        if (!player) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", "Place Detonator mines. Each press: the next effect from each mine to Isaac's left hand (and from the hand to the mine); the last: back to normal");
        return;
    }
    if (row == 4) {
        std::snprintf(r.label, sizeof(r.label), "%s", "Effect test: enemy limbs, Isaac, Markers");
        if (buffs::fxtest::pick) std::snprintf(r.right, sizeof(r.right), "EFFECT %d/%d", buffs::fxtest::pick, buffs::fxtest::Count());
        else std::snprintf(r.right, sizeof(r.right), "%s", "START");
        if (!player) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", "Each press: the next effect on every enemy limb, Isaac and every Marker; the last press: off");
        return;
    }
    if (row == 18) {   // 0.1.3.281
        std::snprintf(r.label, sizeof(r.label), "%s", "Hunter (unused zombiehunter)");
        std::snprintf(r.right, sizeof(r.right), "%s", buffs::hunterlook::State());
        if (!player) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", "Loads the unused Hunter's stream and spawns it 5 m ahead through a level spawner (its AI); again: removed. Send the log");
        return;
    }
    if (row == 17) {
        std::snprintf(r.label, sizeof(r.label), "%s", "Crawler rider pose");
        std::snprintf(r.right, sizeof(r.right), "%d %s", buffs::rider::pose, buffs::rider::PoseName(buffs::rider::pose));
        std::snprintf(detail, detailSize, "%s", "Each press: the next way the riders sit in the limb (upright, growing out, lying along, deep, head first)");
        return;
    }
    if (row == 16) {
        std::snprintf(r.label, sizeof(r.label), "%s", "Crawler riders");
        std::snprintf(r.right, sizeof(r.right), "%s", NetRole() == 2 ? "HOST ONLY" : buffs::rider::on ? "ON" : "OFF");
        if (!player || NetRole() == 2) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", "Every enemy gets a crawler frozen on a limb, not colliding with it (spawned by the host); shoot the crawlers");
        return;
    }
    if (row == 12) {
        std::snprintf(r.label, sizeof(r.label), "%s", "Voice test");
        std::snprintf(r.right, sizeof(r.right), "%s", voices::installed ? "PLAY" : "OFF");
        if (!voices::installed) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", "Everybody says a test line from his voice pack, in 3D, one after the other");
        return;
    }
    if (row == 13) {
        std::snprintf(r.label, sizeof(r.label), "%s", "Tutorial box test");
        std::snprintf(r.right, sizeof(r.right), "%s", "SHOW");
        std::snprintf(detail, detailSize, "%s", "Shows the game's own tutorial box with the mod's text ([Buffs] TutorialBox)");
        return;
    }
    if (row == 14) {
        std::snprintf(r.label, sizeof(r.label), "%s", "Icon test");
        std::snprintf(r.right, sizeof(r.right), "%s", iconPage >= 0 ? "RUNNING" : "START");
        std::snprintf(detail, detailSize, "%s", "Shows the game's text icons four at a time in its tutorial box, a new page every 6 s (press again to stop)");
        return;
    }
    if (row == 15) {
        std::snprintf(r.label, sizeof(r.label), "%s", "Limb glow test");
        if (buffs::limbglow::pick) std::snprintf(r.right, sizeof(r.right), "EFFECT %d", buffs::limbglow::pick);
        else std::snprintf(r.right, sizeof(r.right), "%s", "OFF");
        if (!player) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", "Each press: the next effect on one limb of every enemy, in yellow, then off (their IDs in the log)");
        return;
    }
    if (row == 11) {
        std::snprintf(r.label, sizeof(r.label), "%s", "Limb bombs");
        std::snprintf(r.right, sizeof(r.right), "%s", buffs::limbbomb::on ? "ON" : "OFF");
        if (!player) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", "A lit limb on every enemy; hit that limb and it blows up (4 m, enemies only; this machine only)");
        return;
    }
    if (row == 10) {
        // 0.1.3.430: the cyst pod test (runtime_coop_buffs.inc, cystmine::Pods)
        std::snprintf(r.label, sizeof(r.label), "%s", "Cyst pods on enemies (test)");
        std::snprintf(r.right, sizeof(r.right), "%d %s", buffs::cystmine::podMode, buffs::cystmine::PodModeName(buffs::cystmine::podMode));
        if (!player) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", "Each press: a cyst pod on 6 nearest enemies, held the next way (1 pinned, 2 pinned + frozen, 3 left alone), then off");
        return;
    }
    if (row == 9) {
        std::snprintf(r.label, sizeof(r.label), "%s", "Texture dump (plugins\\texdump)");
        if (rigcolor::dumpOn) std::snprintf(r.right, sizeof(r.right), "ON %ld", rigcolor::dumpCount);
        else std::snprintf(r.right, sizeof(r.right), "%s", "OFF");
        std::snprintf(detail, detailSize, "%s", "Every small texture the game loads while on is saved; turn on, open the RIG store, turn off");
        return;
    }
    if (row == 8) {
        std::snprintf(r.label, sizeof(r.label), "%s", "Curse icons in the RIG store");
        std::snprintf(r.right, sizeof(r.right), "%s", buffs::curseicons::storeTest ? "ON" : "OFF");
        std::snprintf(detail, detailSize, "%s", "Preview all 13 curse icons while the RIG store is open");
        return;
    }
    if (row == 7) {
        std::snprintf(r.label, sizeof(r.label), "%s", "Curse icons");
        std::snprintf(r.right, sizeof(r.right), "%s", buffs::curseicons::running ? "SHOWN" : "SHOW");
        if (!player) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", "Show all 13 curse icons for 20 seconds");
        return;
    }
    if (row == 6) {
        std::snprintf(r.label, sizeof(r.label), "%s", "Air timer on partners and bots");
        std::snprintf(r.right, sizeof(r.right), "%s", buffs::ghostair::running ? "RUNNING" : "START");
        if (!player) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", "20 s: the power-up box on every other Isaac here (partners, bots); look at their backs, send the log");
        return;
    }
    if (row == 5) {
        std::snprintf(r.label, sizeof(r.label), "%s", "Effect colour");
        std::snprintf(r.right, sizeof(r.right), "%s", buffs::fxtest::ColourName());
        std::snprintf(detail, detailSize, "%s", "Each press: the next colour for the effect test (OWN: the effect's own colours)");
        return;
    }
    const Type& t = types[row - kFixedRows];
    std::snprintf(r.label, sizeof(r.label), "%s", t.label);
    std::snprintf(r.right, sizeof(r.right), "%s", !player ? "NO ISAAC" : t.always ? "ALWAYS" : "SPAWN");
    if (!player) r.style = coop_shop::kRowUnavailable;
    std::snprintf(detail, detailSize, "GUID %08X-%08X-%08X-%08X", t.guid[0][0], t.guid[0][1], t.guid[0][2], t.guid[0][3]);
}
void Use(int row, uint32_t player) {
    if (row == kScriptRow) {   // 0.1.3.431
        if (!player) { SetStatus(coop_shop::kStatusBad, "No Isaac here"); return; }
        char line[96];
        buffs::scriptfx::Toggle(line, sizeof(line));
        SetStatus(coop_shop::kStatusInfo, "%s", line);
        return;
    }
    if (row == kSpawnEditorRow) {   // 0.1.3.409: it takes the overlay over from the debug menu
        if (!spawnedit::OpenFromDebug()) SetStatus(coop_shop::kStatusBad, "The spawn editor is off ([SpawnEditor] Enabled=0, or the overlay did not install)");
        return;
    }
    if (row == kLiveKinesisRow) {
        if (!player || TitleScreen() || !buffs::pick::ProbeReady()) {
            SetStatus(coop_shop::kStatusBad, "Live Kinesis probe requires a loaded game and working Kinesis hooks");
            return;
        }
        const bool armed = buffs::pick::ToggleProbe();
        SetStatus(coop_shop::kStatusGood, armed ? "Armed for 30 s. Aim and grab a living enemy." : "Live Kinesis probe off");
        return;
    }
    if (row == kRivetAutoRow) {   // 0.1.3.330: force the Rivet Gun's full-auto for testing
        const bool on = rivet::force == 0;
        InterlockedExchange(&rivet::force, on ? 1 : 0);
        SetStatus(on ? coop_shop::kStatusGood : coop_shop::kStatusInfo, on ? "Rivet full auto forced on: hold the trigger" : "Rivet full auto back to [Loadout] RivetFullAuto");
        Line("debug: rivet full auto %s", on ? "forced on" : "back to setting");
        return;
    }
    if (row == kLineLaserRow) {   // 0.1.3.330: force the mine lasers without the bench Special filled
        const bool on = buffs::lineLasers::force == 0;
        InterlockedExchange(&buffs::lineLasers::force, on ? 1 : 0);
        SetStatus(on ? coop_shop::kStatusGood : coop_shop::kStatusInfo, on ? "Line Gun mine lasers forced on: place two mines" : "Line Gun mine lasers back to the bench Special");
        Line("debug: line gun mine lasers %s", on ? "forced on" : "back to bench Special");
        return;
    }
    if (row == kStoreCampaignRow) {   // 0.1.3.339: force the shop open in Campaign
        const bool on = storeCampaignForce == 0;
        InterlockedExchange(&storeCampaignForce, on ? 1 : 0);
        SetStatus(on ? coop_shop::kStatusGood : coop_shop::kStatusInfo, on ? "RIG store forced open in Campaign: press the store key" : "RIG store back to the [Shop] Campaign setting");
        Line("debug: RIG store in campaign %s", on ? "forced on" : "back to setting");
        return;
    }
    if (row == kLagRow) {
        testlag::Set(testlag::delayMs ? 0 : 200);
        return;
    }
    // 0.1.3.252: the tests moved from CHEATS (any machine, the title screen too; no cheat taint)
    if (row == 12) {
        if (!voices::installed) { SetStatus(coop_shop::kStatusBad, "Voices are off or have no pack (see the log)"); return; }
        const unsigned n = voices::TestAll();
        SetStatus(n ? coop_shop::kStatusGood : coop_shop::kStatusBad, n ? "%u character(s) speak, one after the other" : "Nobody here to speak", n);
        Line("voice test: %u character(s)", n);
        return;
    }
    if (row == 13) {
        buffs::ShowBox("DS2 UNITED", "This is the game's own tutorial box with the mod's text.", "It goes in 8 seconds.", 8000);
        SetStatus(coop_shop::kStatusGood, "Tutorial box asked for (see the log: tutorial box ...)");
        Line("tutorial box test");
        return;
    }
    if (row == 14) {   // 27.11. (13): one press starts the pages, a new one every 6 s; a press while it runs stops it
        if (iconPage >= 0) { iconPage = -1; SetStatus(coop_shop::kStatusGood, "Icon test stopped"); return; }
        iconPage = 0;
        iconAt = 0;
        SetStatus(coop_shop::kStatusGood, "Icon test: %d pages, 6 s each (press again to stop)", IconPages());
        return;
    }
    if (row == 18) {   // 0.1.3.281: the unused Hunter
        char line[96];
        buffs::hunterlook::Press(line, sizeof(line));
        SetStatus(coop_shop::kStatusInfo, "%s", line);
        Line("hunter test: %s", line);
        return;
    }
    if (row == 17) {   // 0.1.3.257: the pose the host places its riders in
        char line[96];
        buffs::rider::NextPose(line, sizeof(line));
        SetStatus(coop_shop::kStatusGood, "%s", line);
        return;
    }
    if (row == 15) {   // 28.11. (2): each press the next effect on one limb of every enemy, then off
        char line[96];
        buffs::limbglow::Next(line, sizeof(line));
        SetStatus(coop_shop::kStatusGood, "%s", line);
        buffs::ShowBox("LIMB GLOW", line, "Each press: the next effect", 4000);
        Line("limb glow test: %s", line);
        return;
    }
    if (NetRole() == 2) { SetStatus(coop_shop::kStatusBad, "Only the host spawns"); return; }
    if (row == 16) {   // 28.11.: crawlers pinned, frozen, to a limb of every enemy (runtime_coop_buffs.inc rider); 0.1.3.253: from CHEATS
        int family = -1;
        for (int i = 0; i < familyCount && family < 0; ++i)
            if (std::strstr(familyNames[i], "TubeBeetle") || std::strstr(familyNames[i], "Crawler") || std::strstr(familyNames[i], "crawler")) family = i;
        if (family < 0) { SetStatus(coop_shop::kStatusBad, "No crawler in the director's list (%d families)", familyCount); return; }
        char line[96];
        buffs::rider::Toggle(family, line, sizeof(line));
        SetStatus(coop_shop::kStatusGood, "%s", line);
        Line("crawler rider: %s (family %d %s)", line, family, familyNames[family]);
        return;
    }
    if (TitleScreen() && row == 0) { Scan(); DumpTitleObjects(); return; }   // the Marker hunt: every title-screen object listed
    if (TitleScreen()) { SetStatus(coop_shop::kStatusBad, "Not on the title screen: load a map first"); return; }
    if (row == 0) { Scan(); SetStatus(coop_shop::kStatusGood, "%d object type(s) loaded, %d always", typeCount, Alwayses()); return; }
    if (!player) { SetStatus(coop_shop::kStatusBad, "No Isaac here"); return; }
    if (row == 1) { MarkerUse(player); return; }
    if (row == 2 || row == 3) {
        QueueAll(row == 2);
        SetStatus(coop_shop::kStatusInfo, "Spawning %d object(s), one a frame", queueTail);
        return;
    }
    if (row == kBeamTestRow) {   // 0.1.3.367
        char line[96];
        buffs::fxlook::BeamNext(line, sizeof(line));
        SetStatus(coop_shop::kStatusGood, "%s", line);
        return;
    }
    if (row == 4) {
        char line[96];
        buffs::fxtest::Next(line, sizeof(line));
        SetStatus(coop_shop::kStatusGood, "%s", line);
        Line("effect test: %s", line);
        return;
    }
    if (row == 11) {
        char line[96];
        buffs::limbbomb::Toggle(line, sizeof(line));
        SetStatus(coop_shop::kStatusGood, "%s", line);
        Line("%s", line);
        return;
    }
    if (row == 10) {
        char line[96];
        buffs::cystmine::Pods(line, sizeof(line));   // 0.1.3.430
        SetStatus(coop_shop::kStatusInfo, "%s", line);
        return;
    }
    if (row == 9) {
        char line[96];
        rigcolor::DumpToggle(line, sizeof(line));
        SetStatus(coop_shop::kStatusInfo, "%s", line);
        return;
    }
    if (row == 8) {
        char line[96];
        buffs::curseicons::StoreToggle(line, sizeof(line));
        SetStatus(coop_shop::kStatusInfo, "%s", line);
        return;
    }
    if (row == 7) {
        char line[96];
        buffs::curseicons::Start(line, sizeof(line));
        SetStatus(coop_shop::kStatusInfo, "%s", line);
        return;
    }
    if (row == 6) {
        char line[96];
        buffs::ghostair::Start(line, sizeof(line));
        SetStatus(coop_shop::kStatusGood, "%s", line);
        return;
    }
    if (row == 5) {
        char line[96];
        buffs::fxtest::NextColour(line, sizeof(line));
        SetStatus(coop_shop::kStatusGood, "%s", line);
        return;
    }
    const bool ok = SpawnOne(row - kFixedRows, player);
    SetStatus(ok ? coop_shop::kStatusGood : coop_shop::kStatusBad, "%s %s", types[row - kFixedRows].label, ok ? "spawned" : "could not be spawned (see the log)");
}
}  // namespace spawntest

// 0.1.3.272: the GAMEPLAY tab: each curse's level (escalation::curselevel; the director's too)
static_assert(coop_debug::kCurseLevelOff == survival_curses::kLevelOff && coop_debug::kCurseRows == static_cast<int>(survival_curses::kCurseCount), "the GAMEPLAY tab follows survival_curses.h");
void CurseLevelText(int curse, int level, char* out, size_t size) {
    if (!level) std::snprintf(out, size, "%s", "AUTO");
    else if (level >= coop_debug::kCurseLevelOff) std::snprintf(out, size, "%s", "OFF");
    else if (curse == survival_curses::kHunted) std::snprintf(out, size, "LV%d", level);
    else std::snprintf(out, size, "LV%d %u%%", level, escalation::curselevel::Percent(curse));
}
void StepCurseLevel(int curse, int d) {
    if (NetRole() == 2) { SetStatus(coop_shop::kStatusBad, "Only the host sets the curse levels (everyone gets the host's)"); return; }
    const int level = coop_debug::NextCurseLevel(static_cast<int>(escalation::curselevel::Get(curse)), d);
    escalation::curselevel::Set(curse, level);
    char lv[24], text[64];
    CurseLevelText(curse, level, lv, sizeof(lv));
    std::snprintf(text, sizeof(text), "%s: %s", survival_curses::Name(curse), lv);
    AskDirector(coop_debug::kAdminCurseLevel, coop_debug::CurseLevelValue(curse, level), text);
    SetStatus(coop_shop::kStatusGood, "%s", text);
    Line("curse level %s -> %s", survival_curses::Name(curse), lv);
}
// --- the panel ---
int RowCount(int tab) {
    int n = 0;
    switch (tab) {
    case coop_debug::kLevels: n = static_cast<int>(coop_debug::kCheckpointCount); break;
    case coop_debug::kWeapons: n = coop_shop::kGunCount + 2; break;
    case coop_debug::kSupplies: n = SupplyCount(); break;
    case coop_debug::kSuits: n = bot::kSuitKinds; break;
    case coop_debug::kCheats: n = coop_debug::kCheatTabShownCount; break;   // 0.1.3.284: the power-ups are on GAMEPLAY; 0.1.3.415: four rows hidden
    case coop_debug::kGameplay: n = coop_debug::kCurseRows + coop_debug::kPowerRows; break;   // 0.1.3.284: + the power-ups
    case coop_debug::kHost: n = coop_debug::kHostRowCount; break;
    case coop_debug::kTest: spawntest::ScanIfNew(); n = spawntest::Rows(); break;
    default: break;
    }
    return n + access::RowCount();   // 0.1.3.343: the host's grant rows sit on top of every tab
}
// 0.1.3.415: RowText's tab for a cheat by its number (the GAMEPLAY tab's power-ups), not by its CHEATS row
constexpr int kCheatById = coop_debug::kTabCount;
void RowText(int tab, int row, uint32_t player, DWORD now, coop_shop::Row& r, char* detail, size_t detailSize) {
    r.style = coop_shop::kRowNormal;
    r.right[0] = 0;
    detail[0] = 0;
    if (row >= 0 && row < access::RowCount()) { access::RowText(row, r, detail, detailSize); return; }   // 0.1.3.343
    row -= access::RowCount();
    switch (tab) {
    case coop_debug::kLevels: {
        const auto& cp = coop_debug::kCheckpoints[row];
        coop_debug::CheckpointLabel(static_cast<unsigned>(row), r.label, sizeof(r.label));
        std::snprintf(r.right, sizeof(r.right), "%s", confirm.Armed(tab, row, now, kConfirmMs) ? "AGAIN TO LOAD" : cp.inCatalog ? "LOAD" : "LOAD (?)");
        std::snprintf(detail, detailSize, "%s %08X-%08X%s", coop_debug::kChapters[cp.chapter].key, cp.guid[0], cp.guid[1],
                      holdSaves ? ", saves held until the main menu" : ", saves NOT held");
        return;
    }
    case coop_debug::kWeapons: {
        if (row>=coop_shop::kGunCount) {
            const int slot=row-coop_shop::kGunCount+1;
            const char* reason=shop::SpecialBlock(player,slot);
            std::snprintf(r.label,sizeof(r.label),"%s",specials::Name(slot));
            std::snprintf(r.right,sizeof(r.right),"%s",reason ? "LOCKED" : "GIVE");
            std::snprintf(detail,detailSize,"%s",reason ? reason : "Give to a free inventory slot. Equip and press K for special fire.");
            if (reason) r.style=coop_shop::kRowUnavailable;
            return;
        }
        int kinds[8];
        const int n = player ? shop::CarriedKinds(player, kinds, nullptr) : 0;
        bool carried = false;
        for (int k = 0; k < n; ++k) carried = carried || kinds[k] == row;
        std::snprintf(r.label, sizeof(r.label), "%s", coop_shop::kGuns[row].name);
        std::snprintf(r.right, sizeof(r.right), "%s", !player ? "NO ISAAC" : carried ? "CARRIED" : "GIVE");
        if (!player || !shop::installed || !shop::gunsOk) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "Into a free weapon slot; its stream loads first if it is not in");
        return;
    }
    case coop_debug::kSupplies:
        SupplyLabel(row, r.label, sizeof(r.label));
        std::snprintf(r.right, sizeof(r.right), "%s", player ? "GIVE" : "NO ISAAC");
        if (!player || !shop::installed || !shop::deliveryOk) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "Into the RIG inventory, or at your feet when it is full");
        return;
    case coop_debug::kSuits: {
        bool registered = false;
        shop::SuitHere(bot::kSuits[row].guid, registered);
        const bool worn = player && bot::WornSuitIndex(player) == row;
        std::snprintf(r.label, sizeof(r.label), "%s", bot::kSuits[row].name);
        std::snprintf(r.right, sizeof(r.right), "%s", worn ? "WORN" : !registered ? "N/A" : player ? "WEAR" : "NO ISAAC");
        if (!player || !registered || !shop::installed || !shop::suitsOk) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", registered ? "ChangeToUniform; the bots follow out of the patient suit" : "Not registered in this build of the game");
        return;
    }
    case coop_debug::kCheats:
        row = coop_debug::CheatOnTab(row);   // 0.1.3.415
        [[fallthrough]];
    case kCheatById:
        std::snprintf(r.label, sizeof(r.label), "%s", coop_debug::CheatName(row));
        if (row == coop_debug::kGodMode) std::snprintf(r.right, sizeof(r.right), "%s", god ? "ON" : "OFF");
        else if (row == coop_debug::kInfiniteStasis) std::snprintf(r.right, sizeof(r.right), "%s", infiniteStasis ? "ON" : "OFF");
        else if (row == coop_debug::kEndlessStasis) std::snprintf(r.right, sizeof(r.right), "%s", bot::endlessStasis ? "ON" : "OFF");
        else if (row == coop_debug::kShowEnemies) std::snprintf(r.right, sizeof(r.right), "%s", InterlockedCompareExchange(&marks::showAll, 0, 0) ? "ON" : "OFF");
        else if (row == coop_debug::kZeroG) std::snprintf(r.right, sizeof(r.right), "%s", coop_debug::ZeroGName(static_cast<int>(zeroG)));
        else if (row == coop_debug::kPhasingEnemies) std::snprintf(r.right, sizeof(r.right), "%s", phasing::cheat ? "ON" : "OFF");
        else if (row == coop_debug::kTwitchyEnemies) std::snprintf(r.right, sizeof(r.right), "%s", NetRole() == 2 ? "HOST ONLY" : twitchyCheat ? "ON" : "OFF");
        else if (row == coop_debug::kModelScale) std::snprintf(r.right, sizeof(r.right), "NEXT %d%%", modelscale::kSizes[modelscale::next % 5]);
        else if (row == coop_debug::kSuperKinesisZone) {
            if (buffs::superk::zoneCheat < 0) std::snprintf(r.right, sizeof(r.right), "%s", "AUTO");
            else std::snprintf(r.right, sizeof(r.right), "ZONE %d", buffs::superk::zoneCheat);
        }
        else if (const int cb = coop_debug::CheatBuff(row); cb && survival_buffs::Timed(cb)) std::snprintf(r.right, sizeof(r.right), "%s", cb == survival_buffs::kChaos ? (chaosCheat ? "ON" : "OFF") : cb == survival_buffs::kCloak ? (cloakCheat ? "ON" : "OFF") : buffs::CheatHeld(cb) ? "ON" : "OFF");
        else if (row == coop_debug::kAddCredits) std::snprintf(r.right, sizeof(r.right), "+%d", creditStep);
        else if (row == coop_debug::kAddNodes) std::snprintf(r.right, sizeof(r.right), "+%d", nodeStep);
        else if (coop_debug::CheatBuff(row)) std::snprintf(r.right, sizeof(r.right), "%s", NetRole() == 2 ? "HOST ONLY" : "GIVE");
        else std::snprintf(r.right, sizeof(r.right), "USE");
        if (!player && !coop_debug::CheatNeedsNoIsaac(row)) r.style = coop_shop::kRowUnavailable;
        std::snprintf(detail, detailSize, "%s", row == coop_debug::kGodMode ? "No damage reaches Isaac's health (scripted deaths still kill)"
                                              : row == coop_debug::kInfiniteStasis ? "The stasis module is refilled twice a second"
                                              : row == coop_debug::kEndlessStasis ? "Stasis on an enemy lasts an hour (any stasis: yours, a bot's, Super Stasis); players keep theirs"
                                              : row == coop_debug::kShowEnemies ? "Every living enemy of the level: kind, health, distance (nearest 60)"
                                              : row == coop_debug::kZeroG ? "You only. AUTO: as the map says, ON: zero-G anywhere, OFF: gravity in zero-G rooms"
                                              : row == coop_debug::kPhasingEnemies ? "The enemies flicker in and out of sight (the curse PHANTOM), on this machine"
                                              : row == coop_debug::kTwitchyEnemies ? "The run's enemies lunge in sudden bursts of speed (the curse TWITCHY), every wave"
                                              : row == coop_debug::kSuperKinesisZone ? "Each press: the next zone (0 head, 1-4 limbs, 5 tail, 6 sac, 7-9 other, 10 torso) Super Kinesis rips, then AUTO"
                                              : row == coop_debug::kPowerMaxAmmo ? "Ammo for every gun each player carries, at his feet"
                                              : row == coop_debug::kPowerNuke ? "Every enemy frozen in stasis for 20 s, no spawns, the store opens"
                                              : row == coop_debug::kPowerDoublePoints ? "Kills pay twice for [Buffs] DurationSeconds"
                                              : row == coop_debug::kPowerInvulnerable ? "Nothing hurts any player's Isaac for [Buffs] DurationSeconds"
                                              : row == coop_debug::kPowerHandCannon ? "The Hand Cannon for you, for [Buffs] HandCannonSeconds (needs [Shop] Enabled=1)"
                                              : row == coop_debug::kPowerBerserk ? "Your melee hits harder ([Buffs] BerserkMeleeDamage) for DurationSeconds"
                                              : row == coop_debug::kPowerSuperKinesis ? "What you throw by kinesis hits harder ([Buffs] SuperKinesisDamage) for DurationSeconds"
                                              : "Applied at once");
        return;
    case coop_debug::kGameplay: {
        if (row >= coop_debug::kCurseRows) {   // 0.1.3.284: a power-up row, as it was on CHEATS
            RowText(kCheatById, coop_debug::kPowerMaxAmmo + (row - coop_debug::kCurseRows) + access::RowCount(), player, now, r, detail, detailSize);
            return;
        }
        const int curse = row + 1;
        char lv[24];
        CurseLevelText(curse, static_cast<int>(escalation::curselevel::Get(curse)), lv, sizeof(lv));
        std::snprintf(r.label, sizeof(r.label), "Curse: %s", survival_curses::Name(curse));
        if (NetRole() == 2) { std::snprintf(r.right, sizeof(r.right), "HOST: %s", lv); r.style = coop_shop::kRowUnavailable; }
        else std::snprintf(r.right, sizeof(r.right), "%s", lv);
        std::snprintf(detail, detailSize, "%s%s", survival_curses::Line(curse), coop_debug::CurseSurvivalOnly(curse) ? " (survival waves only)" : " (survival and campaign)");
        return;
    }
    case coop_debug::kHost:
        HostRowText(row, now, r, detail, detailSize);
        return;
    case coop_debug::kTest:
        spawntest::RowText(spawntest::RowAt(row), player, r, detail, detailSize);   // 0.1.3.415: rows hidden
        return;
    default:
        return;
    }
}
void Publish(uint32_t player, DWORD now) {
    coop_shop::View v;
    std::memset(&v, 0, sizeof(v));
    std::snprintf(v.title, sizeof(v.title), "DEBUG  v%s", DS2UNITED_VERSION);   // the mod version in the title
    const int32_t credits = player ? shop::Credits(player) : -1;
    int32_t nodes = -1;
    if (player) Read(player + bot::kPlayerNodes, &nodes, 4);
    char number[24];
    coop_shop::FormatCredits(number, sizeof(number), credits < 0 ? 0 : credits);
    std::snprintf(v.credits, sizeof(v.credits), "CR %s  N %d", number, nodes < 0 ? 0 : nodes);
    char map[64] = "", stream[64] = "";
    level::CurrentMap(map, sizeof(map), stream, sizeof(stream));
    std::snprintf(v.wave, sizeof(v.wave), "%s%s%s%s%s", map[0] ? map : "?", zeroG == coop_debug::kZeroGOn ? "  ZERO G" : zeroG == coop_debug::kZeroGOff ? "  GRAVITY" : "", god ? "  GOD" : "", infiniteStasis ? "  STASIS" : "", mpmap::debugHold ? "  SAVES HELD" : "");
    if (cursor.tab == coop_debug::kHost)
        std::snprintf(v.wave, sizeof(v.wave), "%s", NetRole() == 2 ? "CLIENT: THE HOST'S TOOLS" : directorInfo[0] ? directorInfo : "NO DIRECTOR");
    v.tabCount = coop_debug::kTabCount;
    for (int t = 0; t < coop_debug::kTabCount; ++t) std::snprintf(v.tabNames[t], sizeof(v.tabNames[t]), "%s", coop_debug::TabName(t));
    v.tab = cursor.tab;
    const int count = RowCount(cursor.tab);
    coop_debug::Fit(cursor, count, kRowsShown);
    const int top = cursor.top[cursor.tab], sel = cursor.row[cursor.tab];
    v.rowCapacity = kRowsShown;
    for (int i = top; i < count && v.rowCount < kRowsShown; ++i) {
        coop_shop::Row& r = v.rows[v.rowCount++];
        char detail[96];
        RowText(cursor.tab, i, player, now, r, detail, sizeof(detail));
        if (i == sel) { r.style |= coop_shop::kRowSelected; std::snprintf(v.detail, sizeof(v.detail), "%s", detail); }
    }
    v.above = top > 0;
    v.below = top + v.rowCount < count;
    // the newer of our own status and the supply terminal's (its deliveries report there)
    const bool shopNewer = shop::statusAt > statusAt && now - shop::statusAt < kStatusMs;
    if (shopNewer) { std::snprintf(v.status, sizeof(v.status), "%s", shop::status); v.statusKind = shop::statusKind; }
    else if (status[0] && (static_cast<LONG>(now - statusAt) <= 0 || now - statusAt < kStatusMs)) { std::snprintf(v.status, sizeof(v.status), "%s", status); v.statusKind = statusKind; }
    char keyName[16];
    std::snprintf(v.hint, sizeof(v.hint), "A/D TAB  W/S ROW  Q/E %s  SPACE OR CLICK USE  %s CLOSE",
                  cursor.tab == coop_debug::kLevels ? "CHAPTER" : cursor.tab == coop_debug::kHost ? "VALUE" : cursor.tab == coop_debug::kGameplay ? "LEVEL" : "PAGE", coop_shop::KeyName(key, keyName));
    if (input.padLast)
        std::snprintf(v.hint, sizeof(v.hint), "LB/RB TAB  D-PAD ROW  LEFT/RIGHT %s  A USE  B CLOSE",
                      cursor.tab == coop_debug::kLevels ? "CHAPTER" : cursor.tab == coop_debug::kHost ? "VALUE" : cursor.tab == coop_debug::kGameplay ? "LEVEL" : "PAGE");
    if (published && std::memcmp(&v, &lastView, sizeof(v)) == 0) return;
    lastView = v;
    published = true;
    overlay::Publish(v);
}
void Close(const char* why) {
    open = false;
    published = false;
    overlay::Hide();
    overlay::SetPointer(false, 0, 0);
    for (int vk = 0x60; vk <= 0x6F; ++vk)
        if (GetAsyncKeyState(vk) & 0x8000) shop::swallow.Take(vk);
    InterlockedExchange(&shop::foreignPanel, 0);
    focusrate::PanelHolds(2, false);
    focusrate::padhold::SwallowHeld();   // the button that closed it never reaches the game
    Line("closed (%s) after %lu s", why, static_cast<unsigned long>((GetTickCount() - openedAt) / 1000));
}
void Open(DWORD now, uint32_t player, bool menu) {
    if (shop::open) shop::Close("the debug menu opened", coop_shop::GateOut::Open, false);
    browser::CloseForOther("the debug menu opened");
    spawnedit::CloseForOther("the debug menu opened");
    open = true;
    openedAt = now;
    published = false;
    input.Reset();
    InterlockedExchange(&shop::foreignPanel, 1);
    focusrate::PanelHolds(2, true);
    InterlockedIncrement(&opens);
    drawCheckDone = false;
    drawHooksAtOpen = InterlockedCompareExchange(&overlay::hookCalls, 0, 0);
    drawFramesAtOpen = InterlockedCompareExchange(&overlay::panelFrames, 0, 0);
    drawOffscreenAtOpen = InterlockedCompareExchange(&overlay::offscreenFrames, 0, 0);
    Line("opened (tab %s, overlay %s, %s, Isaac %08X)", coop_debug::TabName(cursor.tab), overlay::ready ? "ready" : "NOT READY",
         menu ? "main menu" : "in a level", player);
}
// 17.10.: after a level the menu opened in the main menu but nothing showed. One second after
// an open: were frames drawn, and if not, why (no render hook calls, disabled, camera hidden).
bool CheckDrawn(DWORD now) {
    if (drawCheckDone || now - openedAt < 1000) return false;
    drawCheckDone = true;
    const LONG hooks = InterlockedCompareExchange(&overlay::hookCalls, 0, 0) - drawHooksAtOpen;
    const LONG frames = InterlockedCompareExchange(&overlay::panelFrames, 0, 0) - drawFramesAtOpen;
    const LONG offscreen = InterlockedCompareExchange(&overlay::offscreenFrames, 0, 0) - drawOffscreenAtOpen;
    if (frames > 0) {
        const overlay::HitMap h = overlay::Hits();
        Line("open for 1 s: panel drawn in %ld frame(s) at (%d %d)-(%d %d) of %dx%d, %ld frame(s) ended offscreen (back buffer draws %ld, failures %ld), "
             "foreground %s",
             frames, h.panelX0, h.panelY0, h.panelX1, h.panelY1, h.w, h.h, offscreen, InterlockedCompareExchange(&overlay::backBufferDraws, 0, 0),
             InterlockedCompareExchange(&overlay::backBufferFailures, 0, 0), necro::GameWindowFocused() ? "this game" : "ANOTHER window");
        return false;
    }
    InterlockedIncrement(&notDrawn);
    Line("open for 1 s but NOT DRAWN: render hook calls +%ld, frames drawn +%ld, visible=%ld disabled=%ld camera_hidden=%ld draw_faults=%ld%s", hooks, frames,
         InterlockedCompareExchange(&overlay::visible, 0, 0), InterlockedCompareExchange(&overlay::disabled, 0, 0),
         InterlockedCompareExchange(&overlay::cameraHidden, 0, 0), InterlockedCompareExchange(&overlay::drawFaults, 0, 0),
         hooks == 0 ? " (the game's frame end is not reached: the frontend renders another way)" : "");
    // An open panel mutes the game's input (focusrate::PanelHolds): unseen, that is a frozen menu.
    Close("nothing drawn: the input goes back to the game");
    return true;
}
void Use(uint32_t player, DWORD now) {
    const int tab = cursor.tab;
    int row = cursor.row[tab];
    if (row < 0 || row >= RowCount(tab)) return;
    if (row < access::RowCount()) { access::Use(row, player, now); return; }   // 0.1.3.343: a grant row
    row -= access::RowCount();
    switch (tab) {
    case coop_debug::kLevels:
        if (!confirm.Press(tab, row, now, kConfirmMs)) {
            char label[64];
            coop_debug::CheckpointLabel(static_cast<unsigned>(row), label, sizeof(label));
            SetStatus(coop_shop::kStatusInfo, "Space or click again to load %s", label);
            return;
        }
        Load(row, false);
        return;
    case coop_debug::kWeapons:
        if (player) GiveGun(row, player); else SetStatus(coop_shop::kStatusBad, "No Isaac here");
        return;
    case coop_debug::kSupplies:
        if (player) GiveSupply(row, player); else SetStatus(coop_shop::kStatusBad, "No Isaac here");
        return;
    case coop_debug::kSuits:
        if (player) GiveSuit(row, player); else SetStatus(coop_shop::kStatusBad, "No Isaac here");
        return;
    case coop_debug::kCheats:
        if (coop_debug::CheatOnTab(row) >= 0) UseCheat(coop_debug::CheatOnTab(row), player);   // 0.1.3.415: rows hidden
        return;
    case coop_debug::kGameplay:
        if (row >= coop_debug::kCurseRows) UseCheat(coop_debug::kPowerMaxAmmo + (row - coop_debug::kCurseRows), player);   // 0.1.3.284: a power-up
        else StepCurseLevel(row + 1, 1);
        return;
    case coop_debug::kHost:
        UseHost(row, player, now);
        return;
    case coop_debug::kTest:
        if (spawntest::RowAt(row) >= 0) spawntest::Use(spawntest::RowAt(row), player);   // 0.1.3.415: rows hidden
        return;
    default:
        return;
    }
}

// The controller's holds (Y here, X the server browser): not while the game plays (in a level
// with the game time running and no loading screen up) and not in the settings screens
// ([Debug] PadBlockScreens); the title screen, the main menu, the pause menu and the loading
// screens are fine.
bool padAllowed = false;
focusrate::padhold::Hold padYHold;
volatile LONG padStateChanges = 0;
bool PadAllowed(DWORD now, bool menu, bool running) {
    static uint32_t lastSim = 0;
    static DWORD stillSince = 0;
    const uint32_t sim = turret::SimMs();
    if (sim != lastSim) { lastSim = sim; stillSince = now; }
    const bool timeStands = now - stillSince > 300;
    const bool blockedScreen = focusrate::padhold::TopBlocked();
    const bool loading = focusrate::padhold::TopIs("SP99");
    const bool ok = !blockedScreen && (menu || !running || loading || timeStands);
    static int last = -1;
    if (last != (ok ? 1 : 0)) {
        last = ok ? 1 : 0;
        char top[5];
        focusrate::padhold::TopName(top);
        if (InterlockedIncrement(&padStateChanges) <= 80)
            Line("controller holds %s (top screen %s, %s, %s, game time %s)", ok ? "ON" : "off", top[0] ? top : "none",
                 menu ? "main menu" : "not the main menu", running ? "level running" : "no level running", timeStands ? "stands" : "runs");
    }
    return ok;
}
void TickInner() {
    const DWORD now = GetTickCount();
    const bool running = mpmap::LmState(nullptr) == coop_mpmap::kRunning;
    // Back in the main menu the player manager still holds the old Isaac for a
    // while (09.10.): no Isaac there, whatever slot 0 says.
    static bool menuNow = true;
    static DWORD menuReadAt = 0;
    if (now - menuReadAt >= 250) { menuReadAt = now; menuNow = InMainMenu(); }
    const uint32_t player = running && !menuNow ? LocalCampaignPlayer() : 0;
    InterlockedExchange(&godPlayer, static_cast<LONG>(player));
    ZeroGTick(player);
    KitTick(now, player, running);
    IconTick(now);
    JacketTick(now, player, running);
    spawntest::Tick(player);
    spawntest::MarkerTick(player);
    {
        static bool wasRunning = false;
        if (wasRunning && !running) spawntest::MarkerRelease("the level stopped running");
        if (menuNow) spawntest::MarkerRelease("the main menu");   // 0.183: never held into the title screen
        wasRunning = running;
    }
    HoldTick(running);
    LookUpDirector(now);
    if (infiniteStasis && player && running && now - stasisAt >= 500) {
        stasisAt = now;
        if (RefillStasis(player)) InterlockedIncrement(&stasisRefills);
    }
    const bool focused = necro::GameWindowFocused();
    auto down = [&](int vk) { return focused && vk && (GetAsyncKeyState(vk) & 0x8000) != 0; };
    // held Y on a controller opens and closes it too ([Debug] PadHold), whenever the panels may
    // open (PadAllowed); the server browser's X asks the same
    padAllowed = PadAllowed(now, menuNow, running);
    focusrate::padhold::Want(focusrate::padhold::kDebugButton, padHold && (padAllowed || open));
    const bool padToggle = padHold && padYHold.Fired(focusrate::padhold::kDebugButton, padAllowed || open) && focused;
    if (padToggle) input.padLast = true;
    const bool toggle = toggleEdge.Pressed(down(key)) || padToggle;
    access::Beat(now);   // 0.1.3.343: the host's grants go out about once a second
    if (toggle) {
        if (open) Close(padToggle ? "held Y" : "its key");
        else if (!access::Allowed()) {
            // 0.1.3.343: a client without the host's grant cannot use this menu
            InterlockedIncrement(&access::refusals);
            if (!access::warned || now - access::warnedAt >= 3000) {
                access::warned = true;
                access::warnedAt = now;
                notice::Show("THE HOST HAS NOT GRANTED DEBUG ACCESS");
            }
            Line("menu refused: the host has not granted this machine debug access");
        } else Open(now, player, menuNow);
    }
    if (open && !access::Allowed()) Close("the host took debug access away");   // 0.1.3.343
    if (!open) {
        // a closed menu never keeps the game's input muted
        if (InterlockedCompareExchange(&focusrate::panelHolds, 0, 0) & 2) {
            focusrate::PanelHolds(2, false);
            if (InterlockedIncrement(&strayHolds) <= 3) Line("its input hold was still set while closed: released");
        }
        return;
    }
    if (CheckDrawn(now)) return;
    if (cursor.tab == coop_debug::kHost) PollDirector(now);
    // Escape is not a close key: it also opens the game's pause menu. The panel stays
    // up in the pause menu and in the main menu; the first build hid it whenever the
    // game time stood still, and with a stale Isaac that was the whole main menu.
    const panelinput::Frame f = input.Read(now, focused);
    if (f.back) { Close("the pad's B"); return; }
    if (f.tab >= 0 && f.tab < coop_debug::kTabCount) cursor.tab = f.tab;
    if (f.left) coop_debug::StepTab(cursor, -1);
    if (f.right) coop_debug::StepTab(cursor, 1);
    const int tab = cursor.tab, count = RowCount(tab);
    if (f.up) coop_debug::StepRow(cursor, -1, count);
    if (f.down) coop_debug::StepRow(cursor, 1, count);
    if (f.scroll) coop_debug::StepRow(cursor, f.scroll, count);
    // 0.1.3.343: the grant rows sit on top, so the rows below them are cursor.row - acc
    const int acc = access::RowCount();
    if ((f.pageUp || f.pageDown) && tab == coop_debug::kLevels) {
        const int base = coop_debug::ChapterJump(static_cast<unsigned>(cursor.row[tab] - acc), f.pageDown ? 1 : -1);
        cursor.row[tab] = acc + base;
    }
    else if ((f.pageUp || f.pageDown) && tab == coop_debug::kHost && cursor.row[tab] >= acc && coop_debug::HostRowHasValue(cursor.row[tab] - acc))
        coop_debug::StepHostValue(hostValues, cursor.row[tab] - acc, (f.pageDown ? 1 : -1) * ((GetAsyncKeyState(VK_SHIFT) & 0x8000) ? 5 : 1), familyCount);
    else if ((f.pageUp || f.pageDown) && tab == coop_debug::kGameplay && cursor.row[tab] >= acc && cursor.row[tab] - acc < coop_debug::kCurseRows) StepCurseLevel(cursor.row[tab] - acc + 1, f.pageDown ? 1 : -1);   // 0.1.3.272
    else if ((f.pageUp || f.pageDown) && tab == coop_debug::kTest && spawntest::RowAt(cursor.row[tab] - acc) == spawntest::kLagRow) {
        const int step = static_cast<int>(testlag::kStepMs);
        const int ms = static_cast<int>(testlag::delayMs) + (f.pageDown ? step : -step);
        testlag::Set(static_cast<unsigned>(std::clamp(ms, 0, static_cast<int>(testlag::kMaxMs))));
    }
    else if (f.pageUp || f.pageDown) coop_debug::StepRow(cursor, f.pageDown ? kRowsShown : -kRowsShown, count);
    // The view's rows start at the tab's top row.
    if (f.hoverRow >= 0 && cursor.top[tab] + f.hoverRow < count) cursor.row[tab] = cursor.top[tab] + f.hoverRow;
    bool use = f.use;
    if (f.clickRow >= 0 && cursor.top[tab] + f.clickRow < count) {
        const int row = cursor.top[tab] + f.clickRow;
        if (row == cursor.row[tab]) use = true;
        else cursor.row[tab] = row;
    }
    if (use) Use(player, now);
    if (!open) return;   // 0.1.3.409: the TEST tab's spawn editor row hands the overlay on
    Publish(player, now);
}
int TickFilter(unsigned code) {
    InterlockedIncrement(&faults);
    gate::Event("debug FAULT tick code %08X", code);
    return EXCEPTION_EXECUTE_HANDLER;
}
// Game thread, from coop::Poll.
void Tick() {
    // The host's tools reach a partner whatever his own menu does ([Debug] Enabled=0 too).
    __try {
        DrainAdmin();
    } __except (TickFilter(GetExceptionCode())) {
    }
    if (!installed) return;
    __try {
        TickInner();
    } __except (TickFilter(GetExceptionCode())) {
        if (InterlockedCompareExchange(&faults, 0, 0) >= 5) {
            installed = false;
            open = false;
            overlay::Hide();
            overlay::SetPointer(false, 0, 0);
            InterlockedExchange(&shop::foreignPanel, 0);
            focusrate::PanelHolds(2, false);
            focusrate::panelKey[key & 0xFF] = false;
            gate::Event("debug: five faulted ticks, switched off for the session");
        }
    }
}

void Install(FILE* log, const std::string& ini) {
    enabled = GetPrivateProfileIntA("Debug", "Enabled", 1, ini.c_str()) != 0;
    logOut = log;   // the host's god mode hooks through it even with the menu off
    {
        const size_t slash = ini.find_last_of("\\/");
        spawntest::file = (slash == std::string::npos ? std::string() : ini.substr(0, slash + 1)) + "DS2LoadedObjects.txt";
        char text[128] = "";
        GetPrivateProfileStringA("Debug", "MarkerStream", "randomizer\\ds2coop_marker", text, sizeof(text), ini.c_str());
        if (text[0]) spawntest::markerStream = text;
        spawntest::markerSceneAllowed = GetPrivateProfileIntA("Debug", "MarkerTitleScene", 0, ini.c_str()) != 0;
        GetPrivateProfileStringA("Debug", "MarkerGuid", "58CB6A5A-054D0F28-324E4559-314B524D", text, sizeof(text), ini.c_str());
        unsigned g[4]{};
        if (std::sscanf(text, "%8x-%8x-%8x-%8x", &g[0], &g[1], &g[2], &g[3]) == 4) for (int i = 0; i < 4; ++i) spawntest::markerGuid[i] = g[i];
    }
    // the controller's holds (the server browser's X too, with the menu off)
    padHold = GetPrivateProfileIntA("Debug", "PadHold", 1, ini.c_str()) != 0;
    {
        const int ms = static_cast<int>(GetPrivateProfileIntA("Debug", "PadHoldMs", 700, ini.c_str()));
        focusrate::padhold::holdMs = static_cast<DWORD>(ms < 200 ? 200 : ms > 3000 ? 3000 : ms);
        char screens[256] = "";
        GetPrivateProfileStringA("Debug", "PadBlockScreens", kPadBlockDefault, screens, sizeof(screens), ini.c_str());
        focusrate::padhold::SetBlocked(screens);
        std::fprintf(log, "debug menu controller: hold Y %s, hold time %lu ms, not in the screens %s\n", padHold ? "on" : "off",
                     static_cast<unsigned long>(focusrate::padhold::holdMs), screens);
    }
    if (!enabled) { std::fprintf(log, "debug menu off ([Debug] Enabled=0)\n"); return; }
    logOut = log;
    key =GetPrivateProfileIntA("Debug", "Key", VK_INSERT, ini.c_str());
    if (key <= 0 || key > 255) key = VK_INSERT;
    holdSaves = GetPrivateProfileIntA("Debug", "HoldSaves", 1, ini.c_str()) != 0;
    creditStep = GetPrivateProfileIntA("Debug", "Credits", 10000, ini.c_str());
    nodeStep = GetPrivateProfileIntA("Debug", "PowerNodes", 5, ini.c_str());
    if (creditStep < 1 || creditStep > 1000000) creditStep = 10000;
    if (nodeStep < 1 || nodeStep > 100) nodeStep = 5;
    if (!overlay::ready) overlay::Install(log, ini);
    installed = overlay::ready;
    if (installed) focusrate::HideKeyFromGame(key);   // its key is ours whenever the menu is in
    std::fprintf(log, "debug menu %s: key %d, %u checkpoints in %u chapters from map.txt, saves %s on a jump, credits +%d, power nodes +%d; "
                      "deliveries %s (shop installed=%d guns=%d supplies=%d suits=%d)\n",
                 installed ? "on" : "OFF (the overlay did not install)", key, coop_debug::kCheckpointCount, coop_debug::kChapterCount,
                 holdSaves ? "held until the main menu" : "NOT held", creditStep, nodeStep, shop::installed ? "through the supply terminal" : "OFF ([Shop] Enabled=0)",
                 shop::installed ? 1 : 0, shop::gunsOk ? 1 : 0, shop::deliveryOk ? 1 : 0, shop::suitsOk ? 1 : 0);
}
void WriteDiagnostics(FILE* log) {
    if (!installed) return;
    const LONG values[] = {open ? 1 : 0, god ? 1 : 0, infiniteStasis ? 1 : 0, mpmap::debugHold ? 1 : 0, opens, jumps, jumpsFromMenu, jumpsRefused, gunsAsked,
                           suppliesAsked, suitsAsked, cheatsUsed, godHits, stasisRefills, kitsGiven, holdsReleased, faults, hostTools, hostRefused,
                           everyoneSent, everyoneApplied, killAllRuns, killAllKilled, respawn::revivesForced, survnet::adminSent, survnet::adminReceived};
    static LONG last[sizeof(values) / sizeof(values[0])] = {-1};
    if (std::memcmp(last, values, sizeof(values)) == 0) return;
    std::memcpy(last, values, sizeof(values));
    std::fprintf(log, "debug menu open=%ld god=%ld infinite_stasis=%ld saves_held=%ld opens=%ld jumps=%ld jumps_from_menu=%ld jumps_refused=%ld guns=%ld supplies=%ld "
                      "suits=%ld cheats=%ld god_hits=%ld stasis_refills=%ld kits=%ld holds_released=%ld faults=%ld damage_hook=%d | host tools=%ld refused=%ld "
                      "everyone sent=%ld applied=%ld kill_all runs=%ld killed=%ld revives_forced=%ld wire sent=%ld received=%ld director=%s\n",
                 values[0], values[1], values[2], values[3], values[4], values[5], values[6], values[7], values[8], values[9], values[10], values[11], values[12],
                 values[13], values[14], values[15], values[16], damageHooked ? 1 : 0, values[17], values[18], values[19], values[20], values[21],
                 values[22], values[23], values[24], values[25], adminFn ? "found" : "not found");
    static LONG lastZeroG = -1;
    if (gravityTried && zeroGForced + zeroGRestored * 3 + zeroGFaults * 5 + zeroG * 7 != lastZeroG) {
        lastZeroG = zeroGForced + zeroGRestored * 3 + zeroGFaults * 5 + zeroG * 7;
        std::fprintf(log, "debug zero_g=%s hook=%d cmc=%08lX forced=%ld restored=%ld faults=%ld\n", coop_debug::ZeroGName(static_cast<int>(zeroG)), gravityHooked ? 1 : 0,
                     static_cast<unsigned long>(zeroGCmc), zeroGForced, zeroGRestored, zeroGFaults);
    }
    static LONG lastJacket = -1;
    const LONG jacketNow = jacketJumps + jacketKept * 7 + jacketCleared * 13 + jacketFaults * 17;
    if (jacketNow != lastJacket) {
        lastJacket = jacketNow;
        std::fprintf(log, "debug straitjacket jumps=%ld kept=%ld cleared=%ld faults=%ld site=%d\n", jacketJumps, jacketKept, jacketCleared, jacketFaults, jacketSite);
    }
    static LONG lastSync = -1;
    const LONG syncNow = jumpsSent + jumpsFollowed * 7 + jumpsMismatched * 13 + clientJumpsRefused * 17;
    if (syncNow != lastSync) {
        lastSync = syncNow;
        std::fprintf(log, "debug jump_sync sent=%ld followed=%ld mismatched=%ld client_jumps_refused=%ld\n", jumpsSent, jumpsFollowed, jumpsMismatched,
                     clientJumpsRefused);
    }
}
}  // namespace debugmenu
