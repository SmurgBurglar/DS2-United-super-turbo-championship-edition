// Dead Space 2 United by Richard Hafer.
// Power-up drops, the co-op half ([Buffs] in DS2Survival.ini; survival_buffs.h has the rules).
// The host's (or a solo) director rolls and holds the drops and decides who took one. Here:
// - the beacons: the director's list (DS2Coop_SurvivalBuffMarks) or, on a partner, the host's
//   (survnet kind 15), drawn by the overlay as person-tall glowing beacons (kMarkBuff);
// - the activation (DS2Coop_SurvivalBuff on the host, survnet kind 16 on a partner): the banner,
//   the timed buffs every machine runs for its own Isaac, and Max Ammo's ask, which this
//   machine's director answers at its own Isaac's feet (DS2Coop_BuffAmmoAsks);
// - Invulnerable: the debug menu's damage hook lets nothing through to the local Isaac
//   (debugmenu::OnHandleDamage asks Shielded).
// - Berserk (only the taker): his melee hits do [Buffs] BerserkMeleeDamage times the damage
//   (the health hook asks MeleeDamageFactor); his melee kills get no MeleeDropBoost.
namespace buffs {
survival_buffs::Active active;
survival_buffs::MarksWire marksNow;
DWORD marksAt = 0;
// 0.1.3.339 (the user: "make the buff markers flash before dissapeering"): every machine keeps the
// time each beacon has stood (first seen, by position + kind); once the drop's life ([Buffs]
// LifeSeconds, the director's own setting, default 30 s) minus [Buffs] BeaconFlashSeconds has run,
// the beacon flashes (the drawn mark's colour and the Marker's glow). The wire is untouched, so an
// old partner simply never sees the flash.
DWORD markLifeMs = 30000, markFlashMs = 5000;
struct MarkSeen { float pos[3]; uint8_t buff; DWORD first; bool used; };
MarkSeen markSeen[survival_buffs::kMaxDrops]{};
void TrackSeen(const survival_buffs::MarksWire& w, DWORD now) {
    MarkSeen next[survival_buffs::kMaxDrops]{};
    int n = 0;
    for (unsigned i = 0; i < w.count && n < static_cast<int>(survival_buffs::kMaxDrops); ++i) {
        float pos[3];
        std::memcpy(pos, w.items[i].pos, sizeof(pos));
        const uint8_t buff = w.items[i].buff;
        bool keep = false;
        for (const MarkSeen& s : markSeen)
            if (s.used && s.buff == buff && std::fabs(s.pos[0] - pos[0]) < 0.05f && std::fabs(s.pos[1] - pos[1]) < 0.05f && std::fabs(s.pos[2] - pos[2]) < 0.05f) {
                next[n++] = MarkSeen{ {pos[0], pos[1], pos[2]}, buff, s.first, true };
                keep = true;
                break;
            }
        if (!keep) next[n++] = MarkSeen{ {pos[0], pos[1], pos[2]}, buff, now, true };
    }
    for (int i = 0; i < static_cast<int>(survival_buffs::kMaxDrops); ++i) markSeen[i] = i < n ? next[i] : MarkSeen{};
}
bool SeenExpiring(const float* xyz, uint8_t buff, DWORD now) {
    if (!markLifeMs || markFlashMs >= markLifeMs || !xyz) return false;
    for (const MarkSeen& s : markSeen)
        if (s.used && s.buff == buff && std::fabs(s.pos[0] - xyz[0]) < 0.05f && std::fabs(s.pos[1] - xyz[1]) < 0.05f && std::fabs(s.pos[2] - xyz[2]) < 0.05f)
            return now - s.first + markFlashMs >= markLifeMs;
    return false;
}
SRWLOCK lock = SRWLOCK_INIT;
volatile LONG ammoAsks = 0, activations = 0, remoteActivations = 0, marksSets = 0, remoteMarks = 0, shieldHits = 0, aimMuted = 0, hookMissing = 0;
bool endShown[survival_buffs::kBuffEnd]{};
constexpr DWORD kMarksFreshMs = 1500;

// 0.1.3.355: kinesis look on what Repellant pushes and Line Gun mines pull (tklook, before skcolor)
namespace tklook { void Touch(uint32_t enemy, DWORD now); void Tick(DWORD now); void NoteSpawn(uint32_t ret, const uint32_t* guid); void NoteSound(uint32_t hash); }
// 0.1.3.363: the effects the user picked from the effect test, kept on mines, pushed enemies and buff
// markers (below, after fxtest). Game thread only.
namespace fxlook {
enum Look : int { kMineLight, kMineGrab, kRepel, kBuffFloor, kLookCount };
void Keep(int look, uint32_t entity, DWORD now, int buff = -1);
void Tick(DWORD now);
bool QuietSound(uint32_t hash);
bool On(int look);
void Configure(bool mine, bool floor, bool link, bool beam);
}
namespace rigSpecial {}  // runtime_rig_special.inc defines this at global scope
#include "runtime_rig_special.inc"
#include "runtime_coop_linegun.inc"   // buffs::lineLasers: the Line Gun bench Special's mine lasers (0.1.3.329)
bool On(int b) {
    if (b == survival_buffs::kSuperKinesis && rigSpecial::owned && NetRole()==0) return true;
    AcquireSRWLockShared(&lock);
    const bool on = active.On(b, GetTickCount());
    ReleaseSRWLockShared(&lock);
    return on;
}
bool Shielded() { return On(survival_buffs::kInvulnerable); }
bool AimBlocked() { return false; }   // the old Berserk (no aiming) is gone: Berserk is melee damage now
// Berserk: this Isaac's melee hits (his own body is the attacker, no gun named) do
// [Buffs] BerserkMeleeDamage times the damage while it runs (the health hook, runtime_coop_hits.inc).
float berserkMelee = 8.0f;
uint32_t berserkKillMs = 2000;   // [Buffs] BerserkKillSeconds: a melee kill adds this to Berserk
// Whose hit: this Isaac himself (the Player, or its +0x10 base: the SafePtr holds that), or a gun
// he holds (a swing with it: the attacker is the gun, its owner +0x240 this Isaac). Only a known
// gun's owner is read: an enemy's +0x240 means something else.
bool MineRaw(uint32_t raw, uint32_t me) {
    if (!me || raw < 0x10010) return false;
    for (const uint32_t who : {raw, raw - 0x10}) {
        if (who == me) return true;
        uint32_t vtable = 0, owner = 0;
        if (Read(who, &vtable, 4) && coop_shop::GunByVtableRva(vtable - static_cast<uint32_t>(base)) >= 0 && Read(who + turret::kItemOwner, &owner, 4) &&
            owner && (owner == me || owner - 0x10 == me))
            return true;
    }
    return false;
}
// A character's hit (another player, a bot, an enemy): never a throw of ours.
bool CharacterRaw(uint32_t raw, uint32_t me) {
    if (raw < 0x10010) return false;
    for (const uint32_t who : {raw, raw - 0x10}) {
        uint32_t vtable = 0;
        if (who == me || !Read(who, &vtable, 4)) continue;
        if (vtable == base + placement::kPlayerPrimaryVtableRva || npcs::LocalByVtable(vtable) || npcs::LocalNeutral(vtable)) return true;
    }
    return false;
}
// A melee hit of this Isaac: a punch or a stomp (his body, no gun named), or a swing with his gun
// (the hit names HAND_TO_HAND, whatever gun bit comes with it).
constexpr uint32_t kHandToHand = 0x1;
bool LocalMelee(const void* damage) {
    uint32_t attacker = 0, inflictor = 0;
    Read(reinterpret_cast<uintptr_t>(damage) + 0x80, &attacker, 4);
    Read(reinterpret_cast<uintptr_t>(damage) + 0x94, &inflictor, 4);
    const uint32_t me = LocalCampaignPlayer();
    if (!MineRaw(attacker, me)) return false;
    return (inflictor & kHandToHand) || survival_buffs::MeleeHit(true, inflictor);
}
volatile LONG berserkHits = 0;
// Super Kinesis: this Isaac's kinesis throws (the hit flags INFLICTOR_TK_DAMAGE, DamageData+0x94
// bit 0x40000: Player code 0x00889D60 sets it on a thrown object's impact) do [Buffs]
// SuperKinesisDamage times the damage. The thrower: anything but a character (the attacker is
// this Isaac, the object itself, or none).
constexpr uint32_t kTkInflictor = 0x40000;
// 28.11.: a Super Kinesis tear's hit (superk::HitZone) is underway: no Berserk factor on it (it names
// Isaac's body and no gun, so it read as his melee: x8, brutes died of a pulled arm under Berserk)
bool tearHitNow = false;
float superKinesis = 8.0f;
volatile LONG kinesisHits = 0, buffHitLines = 0;
// 26.11. (2): small things (an ammo box) hit for next to nothing, and eight times nothing showed no
// damage: a Super Kinesis throw's hit counts at least [Buffs] SuperKinesisMinDamage before the factor.
float superKinesisMin = 20.0f;
float KinesisFactor(const void* damage, uint32_t attacker, uint32_t inflictor, uint32_t me) {
    if (!On(survival_buffs::kSuperKinesis) || !(inflictor & kTkInflictor) || CharacterRaw(attacker, me)) return 1.0f;
    InterlockedIncrement(&kinesisHits);
    float amount = 0.0f;
    Read(reinterpret_cast<uintptr_t>(damage) + 0x50, &amount, 4);
    if (amount > 0.0f && amount < superKinesisMin) return superKinesis * superKinesisMin / amount;
    return superKinesis;
}
float MeleeDamageFactor(const void* damage) {
    if (!damage || tearHitNow) return 1.0f;
    const bool berserk = On(survival_buffs::kBerserk), kinesis = On(survival_buffs::kSuperKinesis);
    if (!berserk && !kinesis) return 1.0f;
    uint32_t attacker = 0, inflictor = 0;
    float amount = 0.0f;
    Read(reinterpret_cast<uintptr_t>(damage) + 0x80, &attacker, 4);
    Read(reinterpret_cast<uintptr_t>(damage) + 0x94, &inflictor, 4);
    Read(reinterpret_cast<uintptr_t>(damage) + 0x50, &amount, 4);
    const uint32_t me = LocalCampaignPlayer();
    float factor = kinesis ? KinesisFactor(damage, attacker, inflictor, me) : 1.0f;
    const bool melee = berserk && LocalMelee(damage);
    if (melee) {
        InterlockedIncrement(&berserkHits);
        factor *= berserkMelee;
    }
    // while one runs: this Isaac's hits and every kinesis hit, logged (what they named, what we did)
    if ((MineRaw(attacker, me) || (inflictor & kTkInflictor) || attacker < 0x10010) && InterlockedIncrement(&buffHitLines) <= 60)
        gate::Event("buffs: hit under %s%s%s: attacker %08X (this Isaac %08X), inflictor %08X, amount %.1f -> x%.1f", berserk ? "BERSERK" : "",
                    berserk && kinesis ? "+" : "", kinesis ? "SUPER KINESIS" : "", attacker, me, inflictor, amount, factor);
    return factor;
}

// The stagger probe (25.11.: Berserk should keep Isaac from staggering and stagger the enemies at
// every hit; which DamageData fields carry the pain and the knockback is not known yet): while
// Berserk runs, the first hits on this Isaac and his first melee hits on enemies are dumped,
// 0xC0 bytes of the DamageData each, to find them.
volatile LONG probeOnIsaac = 0, probeByIsaac = 0;
void ProbeHit(const void* damage, uint32_t component) {
    if (!damage || !On(survival_buffs::kBerserk)) return;
    uint32_t victim = 0;
    Read(component + hits::kComponentOwner, &victim, 4);
    const uint32_t me = LocalCampaignPlayer();
    const bool onMe = me && victim == me;
    const bool byMe = !onMe && LocalMelee(damage);
    if (!onMe && !byMe) return;
    if (InterlockedIncrement(onMe ? &probeOnIsaac : &probeByIsaac) > 12) return;
    uint32_t d[0x30]{};
    Read(reinterpret_cast<uintptr_t>(damage), d, sizeof(d));
    gate::Event("buffs: stagger probe: %s, victim %08X, DamageData %08X:", onMe ? "a hit ON this Isaac" : "this Isaac's melee hit on an enemy", victim,
                static_cast<uint32_t>(reinterpret_cast<uintptr_t>(damage)));
    for (int row = 0; row < 4; ++row)
        gate::Event("    +%02X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X %08X", row * 0x30, d[row * 12], d[row * 12 + 1], d[row * 12 + 2],
                    d[row * 12 + 3], d[row * 12 + 4], d[row * 12 + 5], d[row * 12 + 6], d[row * 12 + 7], d[row * 12 + 8], d[row * 12 + 9], d[row * 12 + 10],
                    d[row * 12 + 11]);
}

// The beacons standing now (fresh only); how many.
int MarksNow(float (*xyz)[3], uint8_t* kinds, int max) {
    AcquireSRWLockShared(&lock);
    const survival_buffs::MarksWire w = marksNow;
    const DWORD at = marksAt;
    ReleaseSRWLockShared(&lock);
    if (!at || GetTickCount() - at >= kMarksFreshMs) return 0;
    int n = 0;
    for (unsigned i = 0; i < w.count && n < max; ++i, ++n) {
        std::memcpy(xyz[n], &w.items[i].pos, sizeof(xyz[n]));
        kinds[n] = w.items[i].buff;
    }
    return n;
}
void StoreMarks(const survival_buffs::MarksWire& w) {
    AcquireSRWLockExclusive(&lock);
    marksNow = w;
    marksAt = Stamp(GetTickCount());
    TrackSeen(w, GetTickCount());   // 0.1.3.339: the flash-before-expiry ages
    ReleaseSRWLockExclusive(&lock);
}
// The host's or a solo director, every tick: its drops. Shown here and sent to the partners.
void SetLocalMarks(const float* xyz, const int* kinds, int count) {
    survival_buffs::MarksWire w;
    if (count < 0 || !xyz || !kinds) count = 0;
    for (int i = 0; i < count && w.count < survival_buffs::kMaxDrops; ++i) {
        if (!survival_buffs::Valid(kinds[i])) continue;
        auto& item = w.items[w.count++];
        std::memcpy(&item.pos, xyz + i * 3, sizeof(item.pos));
        item.buff = static_cast<uint8_t>(kinds[i]);
    }
    if (!survival_buffs::Valid(w)) return;
    StoreMarks(w);
    InterlockedIncrement(&marksSets);
    survnet::QueueBuffMarks(w);
}
// A partner: the host's beacons.
void OnRemoteMarks(const survival_buffs::MarksWire& w) {
    if (!survival_buffs::Valid(w)) return;
    StoreMarks(w);
    InterlockedIncrement(&remoteMarks);
}

// Every machine, game thread or the director's: a buff was taken.
// The Hand Cannon (a personal buff): this machine's Isaac gets it on the game thread (Tick), from
// the supply terminal's own delivery for free, and it goes to his safe when the time is up.
// Only a Hand Cannon this buff gave is taken back: one he carried already stays his.
volatile LONG cannonWanted = 0;
bool cannonGiven = false, cannonOwned = false;
DWORD cannonAskedAt = 0;
volatile LONG cannonsGiven = 0, cannonsTaken = 0, cannonFailures = 0;
// [Buffs] Notice: where a power-up is announced. 1 the top right corner above its timer, 2 the
// band across the middle of the screen, 0 nowhere (the timer still shows).
int noticePlace = 0;
// [Buffs] NameCard: the power-up's name and what it does on a tutorial card when it is taken (1).
bool nameCard = true;
void Notice(int buff, const char* title, const char* line, DWORD ms) {
    if (noticePlace == 2) overlay::ShowBanner(title, line, ms);
    else if (noticePlace == 1) overlay::ShowCornerNotice(title, line, survival_buffs::Color(buff), ms);
}
void Activate(int buff, int ms, bool remote, int target) {
    if (!survival_buffs::Valid(buff)) return;
    InterlockedIncrement(remote ? &remoteActivations : &activations);
    const DWORD now = GetTickCount();
    // a personal buff that went to somebody else: only who got it
    // a power node: no message (it counts in the store), the others not told either
    if (buff == survival_buffs::kPowerNode && !survival_buffs::AppliesHere(buff, target, static_cast<int>(machineIndex))) return;
    if (!survival_buffs::AppliesHere(buff, target, static_cast<int>(machineIndex))) {
        char title[64];
        if (target == 0) std::snprintf(title, sizeof(title), "THE HOST GOT THE %s", survival_buffs::Name(buff));
        else if (target > 0 && target < 256 && nameplate::names[target][0]) std::snprintf(title, sizeof(title), "%s GOT THE %s", nameplate::names[target], survival_buffs::Name(buff));
        else std::snprintf(title, sizeof(title), "PLAYER %d GOT THE %s", target + 1, survival_buffs::Name(buff));
        Notice(buff, title, "Stay out of the line of fire", 3000);
        gate::Event("buffs: %s went to machine %d (we are %u)", survival_buffs::Name(buff), target, machineIndex);
        return;
    }
    if (buff == survival_buffs::kBerserk || buff == survival_buffs::kSuperKinesis) InterlockedExchange(&buffHitLines, 0);   // its hits logged afresh
    if (buff == survival_buffs::kBerserk) { InterlockedExchange(&probeOnIsaac, 0); InterlockedExchange(&probeByIsaac, 0); }
    if (buff == survival_buffs::kHandCannon) {
        InterlockedExchange(&cannonWanted, 1);   // the gun itself on the game thread
        cannonAskedAt = now;
    }
    if (survival_buffs::Timed(buff)) {
        AcquireSRWLockExclusive(&lock);
        active.Start(buff, now, static_cast<uint32_t>(ms > 0 ? ms : 30000));
        endShown[buff] = false;
        ReleaseSRWLockExclusive(&lock);
        // the damage hook goes in on the first shield (it stays out until somebody needs it)
        if ((survival_buffs::Shields(buff) || buff == survival_buffs::kBerserk) && !debugmenu::HookDamage()) {
            InterlockedIncrement(&hookMissing);
            gate::Event("buffs: %s taken but the damage hook did not go in: no shield on this machine", survival_buffs::Name(buff));
        }
        if (buff == survival_buffs::kBerserk && !focusrate::panelGate)
            gate::Event("buffs: BERSERK taken but the input gate is not installed: the aim stays (see the coop_focus line)");
    }
    // kMaxAmmo is Endless Mag now (ClipTick): no ammo at the feet any more
    if (buff == survival_buffs::kPowerNode) {   // one power node more: a weapon upgrade at the store
        const uint32_t player = LocalCampaignPlayer();
        const int32_t had = shop::NodesOf(player), now = had + 1;
        const bool ok = player && WriteBytes(player + bot::kPlayerNodes, &now, 4);
        shop::dirty = true;
        gate::Event("buffs: POWER NODE: power nodes %d -> %d%s", had, ok ? now : had, ok ? "" : " (NOT written: no Isaac)");
    }
    char line[96];
    if (survival_buffs::Timed(buff)) std::snprintf(line, sizeof(line), "%s  -  %d S", survival_buffs::Line(buff), (ms > 0 ? ms : 30000) / 1000);
    else std::snprintf(line, sizeof(line), "%s", survival_buffs::Line(buff));
    if (buff != survival_buffs::kPowerNode) Notice(buff, survival_buffs::Name(buff), line, 3500);
    if (nameCard && buff != survival_buffs::kPowerNode) {
        char footer[48] = "";
        if (survival_buffs::Timed(buff)) std::snprintf(footer, sizeof(footer), "%d seconds: the timer is in the air meter", (ms > 0 ? ms : 30000) / 1000);
        ShowBox(survival_buffs::Name(buff), survival_buffs::Line(buff), footer, 5000);
    }
    gate::Event("buffs: %s %s (%d ms)", survival_buffs::Name(buff), remote ? "from the host" : "taken", ms);
}
// The cheat menu's timed power-ups are switches (26.11.): on, it runs on this machine until switched
// off (its end kept a minute away every tick); off, it ends the usual way (the Hand Cannon given back).
bool cheatHeld[survival_buffs::kBuffEnd]{};
bool CheatHeld(int b) { return b > 0 && b < survival_buffs::kBuffEnd && cheatHeld[b]; }
bool CheatToggle(int b) {
    if (!survival_buffs::Timed(b)) return false;
    if (cheatHeld[b]) {
        cheatHeld[b] = false;
        const DWORD now = GetTickCount();
        AcquireSRWLockExclusive(&lock);
        if (active.On(b, now)) active.until[b] = now - 1;
        ReleaseSRWLockExclusive(&lock);
        gate::Event("buffs: %s switched off (cheat menu)", survival_buffs::Name(b));
        return false;
    }
    cheatHeld[b] = true;
    Activate(b, 60000, false, static_cast<int>(machineIndex));
    gate::Event("buffs: %s switched on (cheat menu): it runs until switched off", survival_buffs::Name(b));
    return true;
}
// 0.1.3.239 (the user: "I lost SK at the start of the next round", a cheat-held one): it ended
// about 60 s after it was switched on, so this hold had stopped renewing it, and nothing in the log
// says why. A held buff is now put back whatever ended it, logged with how long ago it ended.
volatile LONG cheatRevivals = 0;
void CheatHoldTick(DWORD now) {
    int revived = -1;
    DWORD endedAgo = 0, until = 0;
    AcquireSRWLockExclusive(&lock);
    for (int b = 1; b < survival_buffs::kBuffEnd; ++b) {
        if (!cheatHeld[b]) continue;
        if (!active.On(b, now) && revived < 0) { revived = b; until = active.until[b]; endedAgo = now - active.until[b]; }
        active.until[b] = (now + 60000) | 1u;
        if (!active.total[b]) active.total[b] = 60000;
        endShown[b] = false;
    }
    ReleaseSRWLockExclusive(&lock);
    if (revived >= 0 && InterlockedIncrement(&cheatRevivals) <= 20)
        gate::Event("buffs: cheat hold: %s had ended (its end %08X, %lu ms ago, now %08X): put back, it runs until switched off", survival_buffs::Name(revived), until,
                    static_cast<unsigned long>(endedAgo), now);
}
// The host's or a solo director: everyone gets it (a personal one only `target`, the others are told).
void HostActivate(int buff, int ms, int target) {
    if (!survival_buffs::Personal(buff)) target = -1;
    else if (target < 0) return;   // a personal buff needs its taker
    Activate(buff, ms, false, target);
    survnet::QueueBuff(buff, ms, target);
}

// Game thread: the Hand Cannon in and out of this Isaac's hands.
// The weapon inventory itself, as the shop's delivery check reads it: bot::GunsOf only lists the
// guns the bots' gun table knows, and the Hand Cannon (class Gun, the base vtable) is not one of
// them (log 24.11.: it arrived, and its time up found "none to take back").
uint32_t CannonOf(uint32_t player) {
    uint32_t entries = 0, size = 0;
    if (!player || !Read(player + bot::kWeaponInventory + bot::kInventoryEntries, &entries, 4) || !entries ||
        !Read(player + bot::kWeaponInventory + bot::kInventorySize, &size, 4))
        return 0;
    const uint32_t want = static_cast<uint32_t>(base) + coop_shop::kGuns[coop_shop::kHandCannon].vtableRva;
    for (uint32_t i = 0; i < size && i < 8; ++i) {
        uint32_t ref = 0, vtable = 0;
        if (Read(entries + i * bot::kInventoryEntry + 4, &ref, 4) && ref >= 0x10010 && Read(ref - 0x10, &vtable, 4) && vtable == want) return ref - 0x10;
    }
    return 0;
}
// The weapon in Isaac's hands (player +0xCEC, the item +0x10) and whether an item is still in his
// weapon inventory.
uint32_t HeldItem(uint32_t player) {
    uint32_t ref = 0;
    return player && Read(player + bot::kActiveItem, &ref, 4) && ref >= 0x10010 ? ref - 0x10 : 0;
}
bool Carries(uint32_t player, uint32_t item) {
    uint32_t entries = 0, size = 0;
    if (!item || !player || !Read(player + bot::kWeaponInventory + bot::kInventoryEntries, &entries, 4) || !entries ||
        !Read(player + bot::kWeaponInventory + bot::kInventorySize, &size, 4))
        return false;
    for (uint32_t i = 0; i < size && i < 8; ++i) {
        uint32_t ref = 0;
        if (Read(entries + i * bot::kInventoryEntry + 4, &ref, 4) && ref == item + 0x10) return true;
    }
    return false;
}
// [Buffs] CannonInHand: the Hand Cannon goes into Isaac's hands while the power-up runs and the gun
// he held comes back when it ends (Player::SetDesiredItem, as the bots switch guns: the game plays
// the change itself; never asked for the gun already in hand). Asked again every 1.5 s, 6 times.
bool cannonInHand = true;
bool cannonRun = false;          // a Hand Cannon power-up is running here (given or already carried)
bool cannonEquipWanted = false, cannonBackWanted = false, cannonEndStarted = false;
uint32_t cannonPrev = 0;         // the gun in hand before
DWORD cannonAskAt = 0, cannonBackSince = 0;
int cannonAsks = 0;
volatile LONG cannonEquips = 0, cannonBacks = 0;
void CannonHands(uint32_t player, DWORD now) {
    if (!cannonInHand || !player) return;
    if (cannonEquipWanted && On(survival_buffs::kHandCannon)) {
        const uint32_t gun = CannonOf(player), held = HeldItem(player);
        if (!gun) return;   // not here yet
        if (held == gun) {
            cannonEquipWanted = false;
            InterlockedIncrement(&cannonEquips);
            gate::Event("buffs: HAND CANNON in hand (before: %08X)", cannonPrev);
            return;
        }
        if (now - cannonAskAt < 1500) return;
        if (++cannonAsks > 6) { cannonEquipWanted = false; gate::Event("buffs: HAND CANNON: the switch to it never happened, left as it is"); return; }
        if (!cannonPrev) cannonPrev = held;
        cannonAskAt = now;
        bot::WishRaw(player, gun);
    }
}
// At the end: the gun from before back in hand first (true while that is still under way).
bool CannonBack(uint32_t player, DWORD now) {
    if (!cannonBackWanted) return false;
    const uint32_t gun = CannonOf(player), held = HeldItem(player);
    if (!cannonInHand || !player || !gun || held != gun || !cannonPrev || !Carries(player, cannonPrev) || now - cannonBackSince > 4000) {
        if (held != gun && cannonPrev && held == cannonPrev) InterlockedIncrement(&cannonBacks);
        cannonBackWanted = false;
        return false;
    }
    if (now - cannonAskAt >= 1500) {
        cannonAskAt = now;
        bot::WishRaw(player, cannonPrev);
    }
    return true;   // wait for the change before the cannon goes
}
// Empty hands (26.11.: a wave began with no gun drawn, the plasma cutter on D-pad up but not in
// hand: an arena's kit puts it in the inventory only): at a wave's start and for a new Isaac (an
// arena start, a respawn), while nothing is in his hands, the gun in his first weapon slot is
// drawn (Player::SetDesiredItem, as the Hand Cannon switch does), asked every 1.5 s for a while.
bool drawWanted = false;
DWORD drawUntil = 0, drawAskAt = 0;
uint32_t drawIsaac = 0;
volatile LONG drawsAsked = 0, drawsDone = 0;
void WantDraw(DWORD now, DWORD forMs) {
    drawWanted = true;
    drawUntil = now + forMs;
    drawAskAt = 0;
}
uint32_t FirstGun(uint32_t player) {
    uint32_t entries = 0, size = 0;
    if (!player || !Read(player + bot::kWeaponInventory + bot::kInventoryEntries, &entries, 4) || !entries ||
        !Read(player + bot::kWeaponInventory + bot::kInventorySize, &size, 4))
        return 0;
    for (uint32_t i = 0; i < size && i < 8; ++i) {
        uint32_t ref = 0, vtable = 0;
        if (Read(entries + i * bot::kInventoryEntry + 4, &ref, 4) && ref >= 0x10010 && Read(ref - 0x10, &vtable, 4) && vtable) return ref - 0x10;
    }
    return 0;
}
// 26.11. (2): a game's start still began with empty hands: the first draw happened, and then the
// survival kit came and took the inventory over, the drawn gun with it, while the watch had ended
// at the first gun in hand. Now the watch lasts its whole window and draws again whenever the hands
// are empty, or hold an item no longer in his inventory.
volatile LONG drawLines = 0;
void DrawTick(uint32_t player, DWORD now) {
    if (player != drawIsaac) {   // a new Isaac: his kit comes a moment later
        drawIsaac = player;
        if (player) WantDraw(now, 30000);
    }
    if (!drawWanted || !player) return;
    if (static_cast<LONG>(now - drawUntil) > 0) { drawWanted = false; return; }
    const uint32_t held = HeldItem(player);
    if (held && Carries(player, held)) {   // a gun of his in his hands: fine (the watch goes on)
        if (drawAskAt) {
            InterlockedIncrement(&drawsDone);
            if (InterlockedIncrement(&drawLines) <= 40) gate::Event("buffs: a gun drawn into empty hands (%08X)", held);
            drawAskAt = 0;
        }
        return;
    }
    if (cannonEquipWanted || cannonBackWanted || (drawAskAt && now - drawAskAt < 1500)) return;
    const uint32_t gun = FirstGun(player);
    if (!gun) return;   // the kit not here yet
    drawAskAt = now;
    InterlockedIncrement(&drawsAsked);
    if (InterlockedIncrement(&drawLines) <= 40)
        gate::Event("buffs: empty hands (held %08X%s): drawing the first gun %08X", held, held ? ", not in his inventory" : "", gun);
    bot::WishRaw(player, gun);
}
void RoundStartHands() { WantDraw(GetTickCount(), 15000); }
void CannonTick(DWORD now) {
    const uint32_t player = LocalCampaignPlayer();
    DrawTick(player, now);
    CannonHands(player, now);
    if (InterlockedCompareExchange(&cannonWanted, 0, 0)) {
        if (!player) {
            if (now - cannonAskedAt > 10000) { InterlockedExchange(&cannonWanted, 0); InterlockedIncrement(&cannonFailures); gate::Event("buffs: HAND CANNON: no Isaac for 10 s, given up"); }
            return;
        }
        if (CannonOf(player)) {   // carried already: it stays his, nothing to take back later
            InterlockedExchange(&cannonWanted, 0);
            cannonOwned = true;
            cannonRun = true;
            cannonEquipWanted = true;
            cannonEndStarted = false;
            cannonPrev = 0;
            cannonAsks = 0;
            gate::Event("buffs: HAND CANNON: already carried");
            return;
        }
        if (!shop::installed || !shop::gunsOk) {
            InterlockedExchange(&cannonWanted, 0);
            InterlockedIncrement(&cannonFailures);
            notice::Enqueue("HAND CANNON: NEEDS THE SUPPLY TERMINAL ([SHOP] ENABLED=1)");
            gate::Event("buffs: HAND CANNON: the supply terminal's delivery is not installed");
            return;
        }
        if (shop::pendingGun.idx >= 0) return;   // a gun on its way: after it
        InterlockedExchange(&cannonWanted, 0);
        shop::BuyGun(debugmenu::Free(coop_shop::Kind::Gun, coop_shop::kHandCannon, coop_shop::kGuns[coop_shop::kHandCannon].name), player, shop::Credits(player));
        cannonGiven = true;
        cannonOwned = false;
        cannonRun = true;
        cannonEquipWanted = true;
        cannonEndStarted = false;
        cannonPrev = 0;
        cannonAsks = 0;
        InterlockedIncrement(&cannonsGiven);
        gate::Event("buffs: HAND CANNON ordered for %08X (it arrives from the quartermaster like a bought gun)", player);
        return;
    }
    if (!cannonRun || On(survival_buffs::kHandCannon)) return;
    // time is up: the gun from before back in hand, then the cannon into the safe once it has
    // arrived (a delivery still on its way is waited for)
    if (!cannonEndStarted) {
        cannonEndStarted = true;
        cannonEquipWanted = false;
        const uint32_t gun = CannonOf(player);
        if (gun && HeldItem(player) == gun) { cannonBackWanted = true; cannonBackSince = now; cannonAskAt = 0; }
    }
    if (CannonBack(player, now)) return;
    if (!cannonGiven) { cannonRun = false; return; }
    if (shop::pendingGun.idx == coop_shop::kHandCannon) return;
    cannonGiven = false;
    cannonRun = false;
    const uint32_t gun = player ? CannonOf(player) : 0;
    uint32_t vtable = 0, fn = 0;
    const bool slotRead = gun && Read(gun, &vtable, 4) && Read(vtable + bot::kMoveToSafeSlot, &fn, 4);
    if (slotRead && fn == base + bot::kMoveToSafeRva && bot::ThisVoid0(base + bot::kMoveToSafeRva, gun)) {
        InterlockedIncrement(&cannonsTaken);
        notice::Enqueue("THE HAND CANNON IS GONE");
        gate::Event("buffs: HAND CANNON %08X moved to the safe: its time is up (still carried after: %s)", gun, CannonOf(player) ? "YES" : "no");
    } else if (gun) {
        InterlockedIncrement(&cannonFailures);
        gate::Event("buffs: HAND CANNON %08X time up but not moved: its move-to-safe slot is %08X (RVA %08X, expected %08X)%s", gun, fn,
                    fn ? fn - static_cast<uint32_t>(base) : 0u, static_cast<uint32_t>(bot::kMoveToSafeRva), slotRead ? "" : ", unreadable");
    } else {
        gate::Event("buffs: HAND CANNON time up, but none to take back (dropped, died, or never arrived)");
    }
}

// [Buffs] MeleeOnly: the melee kills (survival_buffs::MeleeHit) of the last seconds, noted by the
// health hook (runtime_coop_hits.inc) and asked by the director (DS2Coop_MeleeKill). The first
// kills are logged with what decided, so a kind of hit counted wrongly shows in DS2United.log.
survival_buffs::MeleeKills meleeKills, berserkKills;
// [Buffs] BerserkKillHealPercent (27.11. (7)): a berserker's melee kill gives back this much of his
// health (25: a small med pack); the kill is seen inside the health hook, the heal follows in Tick
unsigned berserkKillHeal = 25;
volatile LONG berserkHealsDue = 0, berserkHeals = 0;
SRWLOCK meleeLock = SRWLOCK_INIT;
volatile LONG meleeSeen = 0, otherKillsSeen = 0, killLines = 0;
// --- kill statistics (coop_killstats.h): this machine's player's kills, the wave's and the run's ---
// A kill is this player's when its attacker is his body or a gun he holds (MineRaw), or a thrown
// object or a laid mine nobody else's (no character named). At the wave's end the tally goes on the
// wave card and into plugins\DS2KillStats.txt; at the run's end the run's (escalation::Tick sees both).
namespace killstats {
SRWLOCK lock = SRWLOCK_INIT;
coop_killstats::Tally wave, run;
LONG runWave = 0;
std::string file;   // plugins\DS2KillStats.txt
volatile LONG counted = 0;
// This Isaac's recent hits on enemies (26.11.: a POP! wave counted no kills: an exploder dies by
// its own sac's blast, a crawler by its own burst, the blast the attacker): an enemy that dies
// within 4 s of his hit, or by the blast of one he hit within 4 s, is his kill, by what he hit with.
struct MyHit { uint32_t victim; DWORD at; int way; };
MyHit myHits[32]{};
unsigned myHitAt = 0;
volatile LONG creditedLater = 0;
void NoteMyHit(uint32_t victim, int way) {
    AcquireSRWLockExclusive(&lock);
    for (MyHit& h : myHits)
        if (h.victim == victim) { h.at = GetTickCount(); h.way = way; ReleaseSRWLockExclusive(&lock); return; }
    myHits[myHitAt++ % 32] = MyHit{victim, GetTickCount(), way};
    ReleaseSRWLockExclusive(&lock);
}
bool MyRecentHit(uint32_t entity, int& way) {
    if (entity < 0x10010) return false;
    const DWORD now = GetTickCount();
    bool found = false;
    AcquireSRWLockShared(&lock);
    for (const MyHit& h : myHits)
        if ((h.victim == entity || h.victim == entity - 0x10) && now - h.at < 4000) { way = h.way; found = true; break; }
    ReleaseSRWLockShared(&lock);
    return found;
}
// Accuracy (26.11.): this Isaac's gun shots against his gun hits; kinesis and melee are no part of
// it. A shot is a drop of the clip of the gun in his hands (gun +0x39C; a reload, a new gun or
// Endless Mag putting it back is only read again): kinesis and melee never take from it. A hit
// is one of his gun's hits on anything living but a player (SeeHit: melee, kinesis and Super
// Kinesis pulls are left out); it takes one open shot of the last 0.6 s, and the hits within 50 ms
// after it (a Line Gun through three, the Force Gun's spread) belong to that same shot.
namespace accuracy {
struct Count { unsigned shots = 0, hits = 0; };
Count wave, run;
uint32_t gun = 0;
int32_t lastClip = -1;
unsigned open = 0;          // shots without a hit yet
DWORD shotAt = 0, hitAt = 0;
constexpr DWORD kWindowMs = 600, kSameShotMs = 50;
void Shots(DWORD now) {     // buffs::Tick, before ClipTick (Endless Mag)
    const uint32_t me = LocalCampaignPlayer();
    const uint32_t held = me ? HeldItem(me) : 0;
    int32_t clip = -1;
    if (!held || !Read(held + bot::kGunClip, &clip, 4) || clip < 0 || clip > 1000) { gun = 0; lastClip = -1; return; }
    if (held != gun) { gun = held; lastClip = clip; return; }
    if (clip < lastClip) {
        const unsigned fired = static_cast<unsigned>(lastClip - clip);
        AcquireSRWLockExclusive(&lock);
        wave.shots += fired;
        run.shots += fired;
        open = (now - shotAt < kWindowMs ? open : 0) + fired;
        if (open > 16) open = 16;
        shotAt = now;
        ReleaseSRWLockExclusive(&lock);
    }
    lastClip = clip;
}
void Hit(DWORD now) {
    AcquireSRWLockExclusive(&lock);
    if (open && now - shotAt < kWindowMs && now - hitAt >= kSameShotMs) {
        --open;
        ++wave.hits;
        ++run.hits;
        hitAt = now;
    } else if (now - hitAt < kSameShotMs) {
        hitAt = now;   // the same shot's next hit: it stays one
    }
    ReleaseSRWLockExclusive(&lock);
}
// " | accuracy 63% (42 of 67 shots)", or nothing without a shot
void Text(const Count& c, char* out, size_t size) {
    if (!out || !size) return;
    out[0] = 0;
    if (!c.shots) return;
    const unsigned hits = c.hits > c.shots ? c.shots : c.hits;
    std::snprintf(out, size, "accuracy %u%% (%u of %u shots)", (hits * 100u + c.shots / 2u) / c.shots, hits, c.shots);
}
}  // namespace accuracy
// Every hit (buffs::OnHit): his own on an enemy are remembered.
bool PulledNow(uint32_t victim);   // superk, below: a Super Kinesis pull's hit on it just now
void SeeHit(uint32_t victim, uint32_t attacker, uint32_t inflictor) {
    const uint32_t me = LocalCampaignPlayer();
    if (!me || !victim || victim == me || !MineRaw(attacker, me)) return;
    int way = PulledNow(victim) ? coop_killstats::kKinesis : coop_killstats::Classify(inflictor, true);
    if (way >= 0) {
        const uint32_t cannon = CannonOf(me);
        if (cannon && HeldItem(me) == cannon) way = coop_killstats::kHandCannon;
    }
    NoteMyHit(victim, way);
    uint32_t vt = 0;
    if (way >= 0 && Read(victim, &vt, 4) && vt != base + placement::kPlayerPrimaryVtableRva) accuracy::Hit(GetTickCount());   // a gun's hit, not on a player
}
void Note(uint32_t attacker, uint32_t inflictor, uint32_t victim = 0) {
    const uint32_t me = LocalCampaignPlayer();
    if (!me) return;
    const bool own = MineRaw(attacker, me);
    const bool thrown = (inflictor & (coop_killstats::kTk | coop_killstats::kDetonatorDeployed)) && !CharacterRaw(attacker, me);
    int earlier = 0;
    const bool later = !own && !thrown && (MyRecentHit(victim, earlier) || MyRecentHit(attacker, earlier));
    if (!own && !thrown && !later) return;
    if (later) InterlockedIncrement(&creditedLater);
    int way = later ? earlier : PulledNow(victim) ? coop_killstats::kKinesis : coop_killstats::Classify(inflictor, own);
    // a chain reaction: killed by something he hit and did not kill himself (an exploder's sac, a
    // canister, a body his chain blew up); the victim counts as his hit in turn, so a blast it
    // sets off goes on the same chain. Chain kills 1.5 s apart or less are one chain.
    int ignored = 0;
    const bool chained = later && attacker && attacker != victim && attacker != victim + 0x10 && MyRecentHit(attacker, ignored);
    unsigned chainLength = 0;
    if (chained) {
        static DWORD chainAt = 0;
        static unsigned chainRun = 0;
        const DWORD now = GetTickCount();
        chainRun = chainAt && now - chainAt <= 1500 ? chainRun + 1 : 1;
        chainAt = now;
        chainLength = chainRun;
        if (victim) NoteMyHit(victim, way);
    }
    // the Hand Cannon's shots carry the Contact Beam's flag: a gun kill with it in hand is its own
    if (own && !later && way >= 0) {
        const uint32_t cannon = CannonOf(me);
        if (cannon && HeldItem(me) == cannon) way = coop_killstats::kHandCannon;
    }
    AcquireSRWLockExclusive(&lock);
    wave.Add(way);
    run.Add(way);
    if (chained) { wave.Chain(chainLength); run.Chain(chainLength); }
    ReleaseSRWLockExclusive(&lock);
    InterlockedIncrement(&counted);
    if (chained && chainLength >= 2) gate::Event("kills: a chain reaction of %u", chainLength);
}
void Append(const char* line) {
    if (file.empty()) return;
    if (FILE* f = std::fopen(file.c_str(), "a")) {
        SYSTEMTIME st{};
        GetLocalTime(&st);
        std::fprintf(f, "%04u-%02u-%02u %02u:%02u  %s\n", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, line);
        std::fclose(f);
    }
}
// A wave starts: its tally anew; wave 1 (or a lower wave than before: a new run) the run's too.
void WaveStart(LONG w) {
    AcquireSRWLockExclusive(&lock);
    if (w <= 1 || w < runWave) { run.Clear(); accuracy::run = {}; }
    wave.Clear();
    accuracy::wave = {};
    runWave = w;
    ReleaseSRWLockExclusive(&lock);
}
// The wave's end: its summary into `out` (the wave card) and the file.
void WaveEnd(LONG w, char* out, size_t size) {
    AcquireSRWLockShared(&lock);
    const coop_killstats::Tally t = wave;
    const accuracy::Count a = accuracy::wave;
    ReleaseSRWLockShared(&lock);
    coop_killstats::Summary(t, out, size);
    char full[300], line[400], acc[64];
    coop_killstats::Summary(t, full, sizeof(full), 20);
    accuracy::Text(a, acc, sizeof(acc));
    std::snprintf(line, sizeof(line), "wave %ld: %s%s%s", static_cast<long>(w), full, acc[0] ? " | " : "", acc);
    gate::Event("kills: %s", line);
    Append(line);
}
// The run's end: its summary into `out` (the card) and the file.
void RunEnd(LONG w, char* out, size_t size) {
    AcquireSRWLockShared(&lock);
    const coop_killstats::Tally t = run;
    const accuracy::Count a = accuracy::run;
    ReleaseSRWLockShared(&lock);
    coop_killstats::Summary(t, out, size);
    char full[300], line[420], acc[64];
    coop_killstats::Summary(t, full, sizeof(full), 20);
    accuracy::Text(a, acc, sizeof(acc));
    if (acc[0] && out && size) {   // the run's card: its accuracy under the kills
        const size_t used = std::strlen(out);
        if (used + 4 < size) std::snprintf(out + used, size - used, "  %c%s", acc[0] - 32, acc + 1);
    }
    std::snprintf(line, sizeof(line), "RUN OVER at wave %ld: %s%s%s", static_cast<long>(w), full, acc[0] ? " | " : "", acc);
    gate::Event("kills: %s", line);
    Append(line);
}
}  // namespace killstats
// --- the wave's stats from every player: one line of them on the wave-end box ---
// Each machine sends its player's wave tally and damage taken at the wave's end (StatsPacket,
// to every peer; the host passes a partner's on); 1.5 s later the box shows one stat picked by
// the wave number (every machine the same one) among all the players' that arrived.
namespace wavestats {
SRWLOCK lock = SRWLOCK_INIT;
float damage = 0.0f;   // health this player lost in the wave
float runDamage = 0.0f;   // and in the run (the mission page's scoreboard)
coop_killstats::StatsPacket got[8]{};
int gotCount = 0;
LONG showWave = 0;
DWORD showAt = 0, resendAt = 0;
coop_killstats::StatsPacket mine{};
volatile LONG sent = 0, received = 0;
void Store(const coop_killstats::StatsPacket& p) {
    AcquireSRWLockExclusive(&lock);
    int at = -1;
    for (int i = 0; i < gotCount; ++i) if (got[i].token == p.token) at = i;
    if (at < 0 && gotCount < 8) at = gotCount++;
    if (at >= 0) got[at] = p;
    ReleaseSRWLockExclusive(&lock);
}
}  // namespace wavestats
// Hits (hits::AfterHits): health this Isaac lost.
void NoteLoss(uint32_t component, float loss) {
    if (!(loss > 0.0f) || !std::isfinite(loss)) return;
    uint32_t owner = 0;
    const uint32_t me = LocalCampaignPlayer();
    if (!me || !Read(component + hits::kComponentOwner, &owner, 4) || owner != me) return;
    AcquireSRWLockExclusive(&wavestats::lock);
    wavestats::damage += loss;
    wavestats::runDamage += loss;
    ReleaseSRWLockExclusive(&wavestats::lock);
}
// A partner's stats (the receive loop, runtime_coop.inc).
void OnStats(const coop_killstats::StatsPacket& p) {
    if (!coop_killstats::Valid(p)) return;
    InterlockedIncrement(&wavestats::received);
    wavestats::Store(p);
}
// The wave's end: this player's stats out, the box in 1.5 s.
void WaveStatsEnd(LONG w) {
    AcquireSRWLockShared(&killstats::lock);
    const coop_killstats::Tally t = killstats::wave;
    ReleaseSRWLockShared(&killstats::lock);
    AcquireSRWLockExclusive(&wavestats::lock);
    const float lost = wavestats::damage;
    // a new wave's stats: the old ones go
    int keep = 0;
    for (int i = 0; i < wavestats::gotCount; ++i)
        if (wavestats::got[i].wave == static_cast<uint32_t>(w)) wavestats::got[keep++] = wavestats::got[i];
    wavestats::gotCount = keep;
    ReleaseSRWLockExclusive(&wavestats::lock);
    char nameBuf[24];
    wavestats::mine = coop_killstats::MakeStats(peerReadiness.token ? peerReadiness.token : 1u, static_cast<uint32_t>(w), nameplate::OwnName(nameBuf), t, lost);
    wavestats::Store(wavestats::mine);
    if (network) { SendToPeers(&wavestats::mine, sizeof(wavestats::mine)); InterlockedIncrement(&wavestats::sent); }
    const DWORD now = GetTickCount();
    wavestats::showWave = w;
    wavestats::showAt = now + 1500;
    wavestats::resendAt = now + 400;   // once more, in case the first was lost
}
void WaveStatsTick(DWORD now) {
    if (wavestats::resendAt && static_cast<LONG>(now - wavestats::resendAt) >= 0) {
        wavestats::resendAt = 0;
        if (network) SendToPeers(&wavestats::mine, sizeof(wavestats::mine));
    }
    // four stats after a round (26.11.), 2.5 s each, one after the other in the box
    static char lines[4][64];
    static int lineCount = 0, lineAt = 0;
    static DWORD nextAt = 0;
    static char title[32];
    if (lineAt < lineCount && static_cast<LONG>(now - nextAt) >= 0) {
        ShowBox(title, lines[lineAt], "", lineAt + 1 < lineCount ? 2600 : 2500);
        ++lineAt;
        nextAt = now + 2500;
    }
    if (!wavestats::showAt || static_cast<LONG>(now - wavestats::showAt) < 0) return;
    wavestats::showAt = 0;
    coop_killstats::StatsPacket list[8];
    int n = 0;
    AcquireSRWLockShared(&wavestats::lock);
    for (int i = 0; i < wavestats::gotCount; ++i)
        if (wavestats::got[i].wave == static_cast<uint32_t>(wavestats::showWave)) list[n++] = wavestats::got[i];
    ReleaseSRWLockShared(&wavestats::lock);
    std::snprintf(title, sizeof(title), "WAVE %ld CLEARED", static_cast<long>(wavestats::showWave));
    lineCount = coop_killstats::PickStats(list, n, lines, 4);
    if (!lineCount) { std::snprintf(lines[0], sizeof(lines[0]), "%s", n ? "NO KILLS THIS WAVE" : "WELL DONE"); lineCount = 1; }
    lineAt = 0;
    nextAt = now;
    for (int i = 0; i < lineCount; ++i)
        gate::Event("wave stats: wave %ld, %d player(s), %d of %d: \"%s\"", static_cast<long>(wavestats::showWave), n, i + 1, lineCount, lines[i]);
    ShowBox(title, lines[0], "", lineCount > 1 ? 2600 : 2500);
    lineAt = 1;
    nextAt = now + 2500;
}
void KillWaveStart(LONG w) {
    const bool newRun = w <= 1 || w < killstats::runWave;   // as WaveStart decides
    killstats::WaveStart(w);
    AcquireSRWLockExclusive(&wavestats::lock);
    wavestats::damage = 0.0f;
    if (newRun) wavestats::runDamage = 0.0f;
    ReleaseSRWLockExclusive(&wavestats::lock);
}
void KillWaveEnd(LONG w, char* out, size_t size) { killstats::WaveEnd(w, out, size); }
void KillRunEnd(LONG w, char* out, size_t size) { killstats::RunEnd(w, out, size); }
namespace superk { void Burst(uint32_t victim); }   // below: a Super Kinesis throw's kill bursts
namespace rider { bool Shot(uint32_t victim); bool Release(uint32_t crawler); void QueueKill(uint32_t crawler); }   // below: the crawler riders
namespace rider { bool LimbPoint(uint32_t host, int& joint, coop_bot::Vec3& at, const char** how, int slot); bool Place(uint32_t crawler, uint32_t host, int joint, const coop_bot::Vec3& at); }   // below: the cyst pod test (0.1.3.430) places its pods as the riders are
// [Buffs] CrawlerOneShot (28.11., the user: "I shot a crawler's arm and it didn't sever or explode;
// could lethal damage be applied to it and then SK'd"): any hit of this Isaac's on a living crawler
// kills it (on the next tick, not inside the health hook); its body stays for Super Kinesis to take
bool crawlerOneShot = true;
volatile LONG crawlerOneShots = 0;
void OnHit(const void* damage, uint32_t component, float before, float after) {
    if (damage) {
        uint32_t hitOwner = 0, hitVt = 0, hitAttacker = 0;
        // 28.11.: a rider crawler hit is let go and dies of it (rider::Tick)
        if (Read(component + hits::kComponentOwner, &hitOwner, 4) && rider::Shot(hitOwner)) return;
        const uint32_t me = LocalCampaignPlayer();
        if (crawlerOneShot && me && after > 0.0f && Read(hitOwner, &hitVt, 4) && bot_sense::KindOf(hitVt) == coop_bot::EnemyKind::TubeBeetle &&
            Read(reinterpret_cast<uintptr_t>(damage) + 0x80, &hitAttacker, 4) && MineRaw(hitAttacker, me)) {
            rider::QueueKill(hitOwner);
            if (InterlockedIncrement(&crawlerOneShots) <= 20) gate::Event("buffs: crawler %08X hit by this Isaac (%.1f -> %.1f): killed", hitOwner, before, after);
        }
    }
    if (damage && before > 0.0f && after < before) {   // every hit of his on a living one: remembered (killstats)
        uint32_t hitVictim = 0, hitAttacker = 0, hitInflictor = 0;
        if (Read(component + hits::kComponentOwner, &hitVictim, 4) && Read(reinterpret_cast<uintptr_t>(damage) + 0x80, &hitAttacker, 4) &&
            Read(reinterpret_cast<uintptr_t>(damage) + 0x94, &hitInflictor, 4))
            killstats::SeeHit(hitVictim, hitAttacker, hitInflictor);
    }
    if (!damage || !(before > 0.0f) || after > 0.0f) return;
    uint32_t victim = 0, vtable = 0;
    if (!Read(component + hits::kComponentOwner, &victim, 4) || !victim || !Read(victim, &vtable, 4)) return;
    if (vtable == base + placement::kPlayerPrimaryVtableRva) return;   // a player is no kill
    uint32_t attacker = 0, inflictor = 0;
    int32_t type = -1;
    Read(reinterpret_cast<uintptr_t>(damage) + 0x80, &attacker, 4);
    Read(reinterpret_cast<uintptr_t>(damage) + 0x94, &inflictor, 4);
    Read(reinterpret_cast<uintptr_t>(damage) + 0x54, &type, 4);
    // the attacker is a human's own body: the Player itself (or its +0x10 base), never a bot
    bool body = false;
    for (const uint32_t who : {attacker, attacker - 0x10}) {
        uint32_t whoVtable = 0;
        if (attacker >= 0x10010 && !IsBotEntity(who) && Read(who, &whoVtable, 4) && whoVtable == base + placement::kPlayerPrimaryVtableRva) body = true;
    }
    const bool melee = survival_buffs::MeleeHit(body, inflictor);
    // a Super Kinesis throw's kill bursts the body apart (as the Contact Beam's and the Hand Cannon's do)
    if ((inflictor & kTkInflictor) && On(survival_buffs::kSuperKinesis)) {
        const uint32_t me = LocalCampaignPlayer();
        if (me && (MineRaw(attacker, me) || !CharacterRaw(attacker, me))) superk::Burst(victim);
    }
    if (melee) {
        // a berserker's melee kill does not raise the drop chance ([Buffs] MeleeDropBoost)
        const bool berserker = On(survival_buffs::kBerserk) && LocalMelee(damage);
        AcquireSRWLockExclusive(&meleeLock);
        meleeKills.Note(victim, GetTickCount());
        if (berserker) berserkKills.Note(victim, GetTickCount());
        ReleaseSRWLockExclusive(&meleeLock);
        // [Buffs] BerserkKillSeconds: a berserker's melee kill keeps it going longer
        if (berserker && berserkKillMs) {
            const DWORD now = GetTickCount();
            AcquireSRWLockExclusive(&lock);
            survival_buffs::Extend(active.until[survival_buffs::kBerserk], active.total[survival_buffs::kBerserk], now, berserkKillMs);
            const uint32_t left = active.LeftMs(survival_buffs::kBerserk, now);
            ReleaseSRWLockExclusive(&lock);
            gate::Event("buffs: BERSERK melee kill: +%u ms, %u ms left", berserkKillMs, left);
        }
        // 27.11. (7): a berserker's melee kill heals him a small med pack's worth (BerserkHealTick)
        if (berserker && berserkKillHeal > 0) InterlockedIncrement(&berserkHealsDue);
        InterlockedIncrement(&meleeSeen);
    } else {
        InterlockedIncrement(&otherKillsSeen);
    }
    killstats::Note(attacker, inflictor, victim);
    if (InterlockedIncrement(&killLines) <= 40)
        gate::Event("buffs: kill of %08X: attacker %08X %s, inflictor %08X, damage type %d -> %s", victim, attacker,
                    body ? "is a human's body" : "is not a human's body (a shot, a throw, a blast or a bot)", inflictor, type, melee ? "MELEE" : "not melee");
}
// 0 no melee kill, 1 a melee kill, 2 a melee kill by this machine's berserker.
int WasMeleeKill(uint32_t entity) {
    AcquireSRWLockShared(&meleeLock);
    const int was = meleeKills.Was(entity, GetTickCount()) ? (berserkKills.Was(entity, GetTickCount()) ? 2 : 1) : 0;
    ReleaseSRWLockShared(&meleeLock);
    return was;
}
// Game thread: a timed buff that just ran out says so once.
// [Buffs] TimerBars: the timers on the screen (overlay::DrawBuffTimers). AirTimer (experimental):
// the longest one on the game's own vacuum air counter too (coop_buff_air.h says how, and why
// it is safe); the HUD may or may not show a counter that no vacuum started: the log says what
// the game did with it.
bool timerBars = true, airTimer = false;
int airMode = 3;
// [Buffs] AirTimerBox: which of the counter's boxes the AirTimer=3 timer shows in. 1 (default): the
// refill box (the meter data's +0x10, what the game shows while the air comes back): the countdown
// box (+0x00) beeps every second by itself (25.11.), the refill box is not known to. 0: countdown.
int ownBoxKind = 0;
// [Buffs] AirTimerFlashSeconds / AirTimerFlashColours: the timer box's last seconds flash between its
// own colour (the power-up's, or white) and these colours, faster toward zero (OwnFlash, below).
unsigned flashMs = 5000;
uint32_t flashColours[8] = {0xFFFFFFFFu};
unsigned flashColourCount = 1;
uint32_t ownTint = 0;   // the box's tint now (0: none set by us yet)
// [Buffs] AirTimerMuteSounds (OnSoundStart, below)
uint32_t muteFirst[8] = {0x257A472Fu, 0xD205CAE6u};
unsigned muteFirstCount = 2;
volatile bool ownShowing = false;
volatile LONG soundsMutedFirst = 0;
bool airMute = true;                 // [Buffs] AirTimerMute: the countdown box's beep muted (OnSoundStart, below)
bool InstallBeepMute(FILE* log);     // below   // 1 tried 25.11.: the refill box came up (shows=1) and was never seen
// [Buffs] AirTimerLabel: 1 (default) the power-up's name before the seconds ("BERSERK 12.3"),
// 0 the seconds alone. The label goes only into the text object: the meter's own digit buffer
// (+0x74) holds 16 bytes and is followed by its warned flag and its PlayerAir reference.
bool ownLabel = false;   // 25.11.: the name goes on a card (NameCard), the box keeps the seconds
// [Buffs] AirTimerTextScale: the box's text at this percent of the game's size (60): the text
// object keeps a 1.0 at +0x24 next to its colour (+0x10..+0x1C, 0x008837AA), taken for its scale.
// The box itself is the game's 3D piece and keeps its size (25.11.: "SUPER KINESIS" ran out of it).
int ownTextScale = 100;   // 25.11.: the game's own size again
// [Buffs] AirTimerLabel=1: the power-up's name alone for the first AirTimerNameSeconds (5) of it,
// then the seconds alone (30 s: the name until 25 s are left).
unsigned ownNameMs = 5000;
const char* ShortName(int buff) {
    switch (buff) {
    case survival_buffs::kDoublePoints: return "2X PTS";
    case survival_buffs::kInvulnerable: return "SHIELD";
    case survival_buffs::kBerserk: return "BERSERK";
    case survival_buffs::kHandCannon: return "CANNON";
    case survival_buffs::kSuperKinesis: return "KINESIS";
    case survival_buffs::kRepellant: return "REPEL";
    default: return survival_buffs::Name(buff);
    }
}   // [Buffs] AirTimer: 1 as a vacuum (SetHasAir), 2 the counter alone (no vacuum: no gasps, no helmet)
bool airColour = true, airQuietEnd = false;   // [Buffs] AirTimerColour, AirTimerQuietEnd (see TintMeter, QuietEnd)
// ---- [Buffs] AirProbe: research, what makes the HUD's air counter show (plugins\DS2AirProbe.log).
// It watches the local Isaac's PlayerAir (0x200 bytes) and the objects it points to, the player
// object around a change of the air flags, every AirMeter it can reach from them, and every message
// sent to a PlayerAir or an AirMeter or named like the vacuum's (player_air, player_no_air and their
// sounds). Read only: nothing is written to the game.
namespace probe {
volatile LONG on = 0;
FILE* out = nullptr;
constexpr uint32_t kAirMeterVtableRva = 0x1727170, kPlayerAirVtableRva = 0x172708C;   // tools/vt2n.json, less the 0x400000 image base
constexpr uint32_t kAirBytes = 0x200, kPlayerBytes = 0x1400, kLinkedBytes = 0x80;
constexpr unsigned kMaxLinked = 12, kMaxLines = 6000;
volatile LONG lines = 0, messages = 0;
SRWLOCK fileLock = SRWLOCK_INIT;
void Out(const char* format, ...) {
    if (!out || InterlockedIncrement(&lines) > static_cast<LONG>(kMaxLines)) return;
    char text[300];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    AcquireSRWLockExclusive(&fileLock);
    std::fprintf(out, "%8lu %s\n", static_cast<unsigned long>(GetTickCount()), text);
    std::fflush(out);
    ReleaseSRWLockExclusive(&fileLock);
}
const char* ClassName(uint32_t vtable) {
    const uint32_t rva = vtable - static_cast<uint32_t>(base);
    return rva == kAirMeterVtableRva ? "AirMeter" : rva == kPlayerAirVtableRva ? "PlayerAir" : "";
}
bool Vtable(uint32_t object, uint32_t& vtable) {
    return object >= 0x10000 && Read(object, &vtable, 4) && vtable >= static_cast<uint32_t>(base) + 0x1000000 && vtable < static_cast<uint32_t>(base) + 0x1A00000;
}
// Every message the engine sends to an object (ghosttrigger's SendMessageTo hook), any thread.
void Message(uint32_t hash, uint32_t target) {
    if (!InterlockedCompareExchange(&on, 0, 0)) return;
    const char* name = coop_names::Name(hash);
    uint32_t vtable = 0;
    const bool classOk = Vtable(target, vtable);
    const char* cls = classOk ? ClassName(vtable) : "";
    const bool airName = name[0] && (std::strstr(name, "player_air") || std::strstr(name, "player_no_air") || std::strstr(name, "airless") ||
                                     std::strstr(name, "decompress") || std::strstr(name, "vacuum"));
    if (!cls[0] && !airName) return;
    InterlockedIncrement(&messages);
    Out("MSG %08X '%s' -> %08X vtable RVA %08X %s", hash, name, target, classOk ? vtable - static_cast<uint32_t>(base) : 0u, cls);
}
struct Snap { uint32_t object = 0; uint32_t bytes = 0; uint32_t data[kPlayerBytes / 4]{}; uint8_t noisy[kPlayerBytes / 4]{}; };
Snap air, player, linked[kMaxLinked];
uint32_t linkedFrom[kMaxLinked]{};
uint8_t flagsSeen = 0xFF;
DWORD at = 0, flagsChangedAt = 0;
// Read `bytes` of `object`; the first time the whole thing goes to the file, after that what changed.
void Watch(Snap& s, uint32_t object, uint32_t bytes, const char* tag, bool reportChanges, bool learnNoise) {
    uint32_t now[kPlayerBytes / 4];
    if (!object || !Read(object, now, bytes)) return;
    const unsigned words = bytes / 4;
    if (s.object != object) {
        s = Snap{};
        s.object = object;
        s.bytes = bytes;
        std::memcpy(s.data, now, bytes);
        uint32_t vtable = 0;
        Out("NEW %s at %08X (vtable RVA %08X %s), %u bytes:", tag, object, Vtable(object, vtable) ? vtable - static_cast<uint32_t>(base) : 0u,
            Vtable(object, vtable) ? ClassName(vtable) : "", bytes);
        if (bytes <= kAirBytes)
            for (unsigned i = 0; i < words; i += 8)
                Out("  %s+%03X: %08X %08X %08X %08X %08X %08X %08X %08X", tag, i * 4, now[i], now[i + 1], now[i + 2], now[i + 3], now[i + 4], now[i + 5],
                    now[i + 6], now[i + 7]);
        return;
    }
    for (unsigned i = 0; i < words; ++i) {
        if (now[i] == s.data[i]) continue;
        if (learnNoise) s.noisy[i] = 1;
        else if (reportChanges && !s.noisy[i]) {
            float a = 0, b = 0;
            std::memcpy(&a, &s.data[i], 4);
            std::memcpy(&b, &now[i], 4);
            Out("  %s+%03X: %08X -> %08X (%d -> %d, %g -> %g)", tag, i * 4, s.data[i], now[i], static_cast<int32_t>(s.data[i]), static_cast<int32_t>(now[i]), a, b);
        }
        s.data[i] = now[i];
    }
}
// The objects a PlayerAir (or the player) points to: an AirMeter is named when found.
void Links(const uint32_t* words, unsigned count, const char* from, bool around) {
    for (unsigned i = 0; i < count; ++i) {
        uint32_t vtable = 0;
        const uint32_t p = words[i];
        if (!Vtable(p, vtable)) continue;
        const char* cls = ClassName(vtable);
        unsigned slot = kMaxLinked;
        for (unsigned k = 0; k < kMaxLinked; ++k) if (linked[k].object == p) slot = k;
        if (slot == kMaxLinked) {
            // a new object: AirMeters always, others while there is room
            for (unsigned k = 0; k < kMaxLinked && slot == kMaxLinked; ++k) if (!linked[k].object) slot = k;
            if (slot == kMaxLinked) continue;
            if (cls[0] && std::strcmp(cls, "AirMeter") == 0) Out("FOUND AirMeter %08X at %s+%03X", p, from, i * 4);
            else if (std::strcmp(from, "air") != 0) continue;   // from the player only AirMeters are followed
            linkedFrom[slot] = i * 4;
        }
        char tag[24];
        std::snprintf(tag, sizeof(tag), "%s+%03X->", from, linkedFrom[slot]);
        // an AirMeter always; anything else only around a change of the air flags (its noise learnt before)
        const bool meter = cls[0] && std::strcmp(cls, "AirMeter") == 0;
        Watch(linked[slot], p, kLinkedBytes, tag, meter || around, !(meter || around));
    }
}
void Tick(DWORD now) {
    if (!InterlockedCompareExchange(&on, 0, 0) || now - at < 200) return;
    at = now;
    const uint32_t isaac = LocalCampaignPlayer();
    uint32_t ref = 0;
    if (!isaac || !Read(isaac + bot::kPlayerAirRef, &ref, 4) || ref < 0x10010) return;
    const uint32_t airObject = ref - 0x10;
    if (air.object != airObject) {
        Out("---- Isaac %08X, PlayerAir %08X (a new level, or he died)", isaac, airObject);
        for (auto& l : linked) l = Snap{};
        flagsSeen = 0xFF;
    }
    Watch(air, airObject, kAirBytes, "air", true, false);
    uint8_t flags = 0;
    float values[2]{};
    Read(airObject + bot::kAirMax, values, sizeof(values));
    Read(airObject + bot::kAirFlags, &flags, 1);
    if (flags != flagsSeen) {
        Out("FLAGS %02X -> %02X (max %.1f, left %.1f): the player's changes from here for 3 s", flagsSeen, flags, values[0], values[1]);
        flagsSeen = flags;
        flagsChangedAt = now;
    }
    // the player: what changes while nothing happens is noise; around a change of the air flags,
    // the rest is reported (a vacuum or HUD state on the player itself)
    const bool around = flagsChangedAt && now - flagsChangedAt < 3000;
    Links(air.data, kAirBytes / 4, "air", around);
    Watch(player, isaac, kPlayerBytes, "player", around, !around);
    static DWORD linksAt = 0;
    if (now - linksAt > 2000) { linksAt = now; Links(player.data, kPlayerBytes / 4, "player", around); }
}
void Install(const std::string& folder, bool want) {
    if (!want) return;
    const std::string path = folder + "DS2AirProbe.log";
    out = _fsopen(path.c_str(), "w", _SH_DENYWR);
    if (!out) return;
    InterlockedExchange(&on, 1);
    Out("DS2 United air probe ([Buffs] AirProbe=1): walk into a vacuum and out again, then send this file.");
}
}  // namespace probe
// The UI probe ([Buffs] UiProbe, 1 in this test build): the game's own help and tutorial boxes are
// Flash panels the game drives by function name through one dispatcher (0x005C9FC0, cdecl(name,
// ...): createPCHelpText, removeAllPCHelpBtns, ...). Every name it is called with is logged once
// (up to 300), with its next arguments, to find the one that opens a tutorial box and what it takes.
safetyhook::MidHook uiHook;
constexpr uint32_t kUiCallRva = 0x1C9FC0;
// sub esp,98h / cmp dword ptr [0202F7C8],0
const unsigned char kUiCallHead[] = {0x81, 0xEC, 0x98, 0x00, 0x00, 0x00, 0x83, 0x3D, 0xC8, 0xF7, 0x02, 0x02};
uint32_t uiSeen[300]{};
volatile LONG uiSeenCount = 0, uiCalls = 0;
bool uiLog = false;   // UiProbe: the calls are logged (the hook is always in: the controller holds follow the screens)
void OnUiCallInner(safetyhook::Context& ctx) {
    InterlockedIncrement(&uiCalls);
    uint32_t args[6]{};
    if (!Read(static_cast<uint32_t>(ctx.esp) + 4, args, sizeof(args))) return;
    char name[64]{};
    if (!args[0] || !Read(args[0], name, sizeof(name) - 1)) return;
    name[sizeof(name) - 1] = 0;
    // once per name AND screen (26.11.: by name alone, a tutorial box calling a name already seen
    // on another screen, ShowInfo on the loading screen SP99, would never have shown)
    char screen[8]{};
    if (args[2] >= 0x10000) Read(args[2], screen, 4);
    focusrate::padhold::NoteScreen(name, screen);   // which screen is up (runtime_coop_focus.inc)
    if (!uiLog) return;
    uint32_t h = 2166136261u;
    for (const char* p = name; *p; ++p) h = (h ^ static_cast<unsigned char>(*p)) * 16777619u;
    for (int i = 0; i < 4; ++i) h = (h ^ static_cast<unsigned char>(screen[i])) * 16777619u;
    const LONG n = InterlockedCompareExchange(&uiSeenCount, 0, 0);
    for (LONG i = 0; i < n && i < 300; ++i) if (uiSeen[i] == h) return;
    if (n >= 300) return;
    uiSeen[n] = h;
    InterlockedIncrement(&uiSeenCount);
    char text[4][48]{};
    for (int i = 0; i < 4; ++i) {
        const uint32_t a = args[2 + i];
        if (a >= 0x10000 && Read(a, text[i], sizeof(text[i]) - 1)) {
            text[i][sizeof(text[i]) - 1] = 0;
            for (char* c = text[i]; *c; ++c) if (static_cast<unsigned char>(*c) < 32 || static_cast<unsigned char>(*c) > 126) { *c = 0; break; }
        }
    }
    gate::Event("ui probe (call %ld): \"%s\" args %08X %08X %08X %08X %08X | as text: \"%s\" \"%s\" \"%s\" \"%s\"", static_cast<long>(InterlockedCompareExchange(&uiCalls, 0, 0)), name, args[1], args[2], args[3], args[4], args[5], text[0], text[1],
                text[2], text[3]);
}
void OnUiCall(safetyhook::Context& ctx) {
    __try {
        OnUiCallInner(ctx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
// The text probe (with UiProbe): every localised string the game looks up, once per string id (up
// to 600), with its text and who asked: LocaleManager::GetLocalizedTextStatic (0x01371280,
// cdecl(hash), 176 callers) and the method it wraps (0x01370B60, thiscall(manager, hash), the
// other callers). 26.11.: the tutorial boxes of chapter 1 passed neither the Flash dispatcher nor
// the text objects' copy (0x006F4230); their text must still be looked up by id.
safetyhook::InlineHook locStaticHook, locHook;
bool uiProbeOn = false;   // [Buffs] UiProbe: the lookups are logged
uint32_t locSeen[600]{};
volatile LONG locSeenCount = 0, locLookups = 0;
void LocLog(uint32_t hash, const char* text, uint32_t caller, const char* how) {
    InterlockedIncrement(&locLookups);
    const LONG n = InterlockedCompareExchange(&locSeenCount, 0, 0);
    for (LONG i = 0; i < n && i < 600; ++i) if (locSeen[i] == hash) return;
    if (n >= 600) return;
    locSeen[n] = hash;
    InterlockedIncrement(&locSeenCount);
    char t[140]{};
    if (text && !Read(reinterpret_cast<uintptr_t>(text), t, sizeof(t) - 1)) t[0] = 0;
    t[sizeof(t) - 1] = 0;
    for (char* c = t; *c; ++c) if (static_cast<unsigned char>(*c) < 32) *c = ' ';
    gate::Event("ui probe string %08X (%s, from %08X): %s%s%s", hash, how, caller, text ? "\"" : "(none)", t, text ? "\"" : "");
}
// --- the game's own tutorial box for the mod's messages ([Buffs] TutorialBox) ---
// docs/DS2_UI_NOTES.md section 2: a tutorial box is a 3D UI element the tutorial message shows
// (0x010CE790 -> 0x01089F10 -> 0x00B94010) parented to Isaac at (-0.8, 0.9, 1.3); its two text
// elements look their strings up by hash. Here the RUN tutorial's box (effect 2126A34C-...-26103FA5)
// is spawned the same way into a slot of ours and, while it is up, its title ("RUN", 223ABCE2) and
// body ("Hold [Run]", A9631CEE) hashes are answered with our text in the localised lookup. It goes
// again by releasing the slot (0x0069DF60), as the tutorial does. When the box cannot come up (its
// effect not loaded on this map) the message goes to the overlay's card instead.
namespace tbox {
bool enabled = false;
constexpr uint32_t kGuid[4] = {0x2126A34Cu, 0x2126A34Cu, 0x2126A34Cu, 0x26103FA5u};
constexpr uint32_t kTitleHash = 0x223ABCE2u, kBodyHash = 0xA9631CEEu;
constexpr uint32_t kSpawnRva = 0x794010, kReleaseRva = 0x29DF60;
SRWLOCK lock = SRWLOCK_INIT;
struct Ask { char title[64]; char body[192]; char footer[96]; DWORD ms; bool pending; };
Ask ask{};
char title[64] = "", body[192] = "";   // what the lookup answers while the box is up
volatile LONG up = 0;
uint32_t slot = 0;
DWORD until = 0;
int works = -1;   // -1 untried, 1 the box came up before, 0 it did not on this map
volatile LONG shown = 0, fellBack = 0;
const char* Answer(uint32_t hash) {
    if (!InterlockedCompareExchange(&up, 0, 0)) return nullptr;
    if (hash == kTitleHash) return title;
    if (hash == kBodyHash) return body;
    return nullptr;
}
}  // namespace tbox
// Marker script ([Dementia] MarkerText, 26.11.): while the Dementia meter is up, the game's text
// (every localised string it asks for: menus, objectives, subtitles, item names, the mod's
// boxes) has some of its letters turned into the Markers' glyphs: 5 % at stage 1, 15 %, 30 %
// and 50 % at stage 4. The glyphs are plain ASCII shapes every font of the game has (no box for
// a missing character); markup (<...>, [...], {...}) and anything that is not a plain letter
// stays. Which letters change rolls anew every quarter second, so text the game asks for again
// flickers between the two. A changed string is a copy in a ring of 64: the game's own stays.
namespace marker {
bool on = true;
constexpr unsigned kRing = 64, kMax = 1024;
char ring[kRing][kMax];
volatile LONG ringAt = 0, scrambled = 0;
int Percent() {
    if (!on || !dementia::installed || !dementia::activeNow) return 0;
    static const int kByStage[5] = {0, 5, 15, 30, 50};
    const int st = dementia::stage;
    return st <= 0 ? 0 : kByStage[st > 4 ? 4 : st];
}
const char* Scramble(const char* text) {
    const int percent = Percent();
    if (!percent || !text) return text;
    size_t len = 0;
    __try {
        while (len < kMax && text[len]) ++len;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return text; }
    if (!len || len >= kMax) return text;
    static const char kGlyphs[] = "/\\|<>^#=+%KXVYZNMWA";
    char* out = ring[static_cast<unsigned>(InterlockedIncrement(&ringAt)) % kRing];
    uint32_t seed = (GetTickCount() / 250u) * 2654435761u;
    for (size_t i = 0; i < len; ++i) seed = seed * 31u + static_cast<unsigned char>(text[i]);
    int depth = 0;
    bool changed = false;
    for (size_t i = 0; i < len; ++i) {
        const char c = text[i];
        out[i] = c;
        if (c == '<' || c == '[' || c == '{') { ++depth; continue; }
        if (c == '>' || c == ']' || c == '}') { if (depth) --depth; continue; }
        const bool letter = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        const bool escaped = i && (text[i - 1] == '%' || text[i - 1] == '$' || text[i - 1] == '\\' || text[i - 1] == '&');
        seed = seed * 1664525u + 1013904223u;
        if (depth || !letter || escaped || static_cast<int>((seed >> 16) % 100u) >= percent) continue;
        out[i] = kGlyphs[(seed >> 8) % (sizeof(kGlyphs) - 1)];
        changed = true;
    }
    out[len] = 0;
    if (!changed) return text;
    InterlockedIncrement(&scrambled);
    return out;
}
}  // namespace marker
const char* __cdecl OnLocStatic(uint32_t hash) {
    if (const char* mine = tbox::Answer(hash)) return marker::Scramble(mine);
    const char* text = locStaticHook.ccall<const char*>(hash);
    if (uiProbeOn) __try { LocLog(hash, text, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(_ReturnAddress())), "static"); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return marker::Scramble(text);
}
const char* __fastcall OnLoc(void* manager, void*, uint32_t hash) {
    if (const char* mine = tbox::Answer(hash)) return marker::Scramble(mine);
    const char* text = locHook.thiscall<const char*>(manager, hash);
    const uint32_t caller = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(_ReturnAddress()));
    if (uiProbeOn && caller != base + 0xF71290)   // the static wrapper logs its own caller
        __try { LocLog(hash, text, caller, "manager"); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    // the static wrapper's own call goes through here too: changed once, by the wrapper
    return caller == base + 0xF71290 ? text : marker::Scramble(text);
}
// Any thread: a message for the box (or the card). Shown on the game thread (BoxTick).
void ShowBox(const char* title, const char* body, const char* footer, DWORD ms) {
    if (!tbox::enabled || tbox::works == 0) { overlay::ShowInfo(title, body, footer ? footer : "", ms); return; }
    AcquireSRWLockExclusive(&tbox::lock);
    std::snprintf(tbox::ask.title, sizeof(tbox::ask.title), "%s", title ? title : "");
    std::snprintf(tbox::ask.body, sizeof(tbox::ask.body), "%s", body ? body : "");   // the box holds two short lines: no footer
    std::snprintf(tbox::ask.footer, sizeof(tbox::ask.footer), "%s", footer ? footer : "");
    tbox::ask.ms = ms < 2000 ? 2000 : ms;
    tbox::ask.pending = true;
    ReleaseSRWLockExclusive(&tbox::lock);
}
// 0.1.3.232 (the user: "at the start of a wave, native message boxes for each curse one after
// another"): boxes queued here come up one after the other, each for its time (ShowBox alone
// replaces the box waiting). QueueClear drops the ones not shown yet (a new wave's).
namespace boxq {
struct Item { char title[64]; char body[128]; char footer[160]; DWORD ms; };
Item items[8]{};
int head = 0, count = 0;
DWORD nextAt = 0;
SRWLOCK lock = SRWLOCK_INIT;
}  // namespace boxq
void QueueBox(const char* title, const char* body, const char* footer, DWORD ms) {
    AcquireSRWLockExclusive(&boxq::lock);
    if (boxq::count < 8) {
        boxq::Item& it = boxq::items[(boxq::head + boxq::count) % 8];
        std::snprintf(it.title, sizeof(it.title), "%s", title ? title : "");
        std::snprintf(it.body, sizeof(it.body), "%s", body ? body : "");
        std::snprintf(it.footer, sizeof(it.footer), "%s", footer ? footer : "");
        it.ms = ms < 2000 ? 2000 : ms;
        ++boxq::count;
    }
    ReleaseSRWLockExclusive(&boxq::lock);
}
void QueueClear() {
    AcquireSRWLockExclusive(&boxq::lock);
    boxq::count = 0;
    boxq::nextAt = 0;
    ReleaseSRWLockExclusive(&boxq::lock);
}
void QueueTick(DWORD now) {
    boxq::Item it{};
    // 0.1.3.404: the boxes waiting (the campaign curse's card at a level's start) come after the loading screen
    if (overlay::LoadingScreenUp()) return;
    AcquireSRWLockExclusive(&boxq::lock);
    const bool due = boxq::count && (!boxq::nextAt || static_cast<LONG>(now - boxq::nextAt) >= 0);
    if (due) {
        it = boxq::items[boxq::head];
        boxq::head = (boxq::head + 1) % 8;
        --boxq::count;
        boxq::nextAt = now + it.ms + 300;   // the box down, a moment, the next one
        if (!boxq::count) boxq::nextAt = now + it.ms;
    }
    ReleaseSRWLockExclusive(&boxq::lock);
    if (due) ShowBox(it.title, it.body, it.footer, it.ms);
}
namespace fit { void Restore(); void Forget(); }   // below: the box's text sizes
// Game thread, each tick: the box up for a message, down when its time is over.
void BoxTick(DWORD now) {
    if (!tbox::enabled) return;
    // a new Isaac (a level, a respawn): the old box went with the old one; the box is tried again
    static uint32_t lastIsaac = 0;
    if (const uint32_t isaacNow = LocalCampaignPlayer(); isaacNow != lastIsaac) {
        lastIsaac = isaacNow;
        tbox::works = -1;
        tbox::slot = 0;
        InterlockedExchange(&tbox::up, 0);
        fit::Forget();   // that level's effects are gone: nothing to write back
    }
    if (InterlockedCompareExchange(&tbox::up, 0, 0) && static_cast<LONG>(now - tbox::until) >= 0) {
        __try {
            if (tbox::slot) reinterpret_cast<void(__thiscall*)(uint32_t*)>(base + tbox::kReleaseRva)(&tbox::slot);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        tbox::slot = 0;
        InterlockedExchange(&tbox::up, 0);
        fit::Restore();
    }
    tbox::Ask a{};
    AcquireSRWLockExclusive(&tbox::lock);
    if (tbox::ask.pending) { a = tbox::ask; tbox::ask.pending = false; }
    ReleaseSRWLockExclusive(&tbox::lock);
    if (!a.pending) return;
    const uint32_t isaac = LocalCampaignPlayer();
    bool ok = false;
    if (isaac) {
        // a box still up goes first (its text changes with the lookup, the element stays)
        __try {
            if (tbox::slot) reinterpret_cast<void(__thiscall*)(uint32_t*)>(base + tbox::kReleaseRva)(&tbox::slot);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        tbox::slot = 0;
        std::snprintf(tbox::title, sizeof(tbox::title), "%s", a.title);
        std::snprintf(tbox::body, sizeof(tbox::body), "%s", a.body);
        InterlockedExchange(&tbox::up, 1);   // answered before the elements first look their text up
        alignas(16) static float pos[4] = {-0.8f, 0.9f, 1.3f, 1.0f};
        __try {
            reinterpret_cast<void(__cdecl*)(uint32_t, const uint32_t*, uint32_t*, const float*, int, int, int)>(base + tbox::kSpawnRva)(isaac, tbox::kGuid, &tbox::slot, pos, 1, 0,
                                                                                                                              0);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        ok = tbox::slot != 0;
    }
    if (ok) {
        tbox::until = now + a.ms;
        if (tbox::works != 1) gate::Event("tutorial box: the game's box came up (\"%s\")", a.title);
        tbox::works = 1;
        InterlockedIncrement(&tbox::shown);
    } else {
        InterlockedExchange(&tbox::up, 0);
        if (isaac && tbox::works != 1) {
            tbox::works = 0;   // not loaded on this map: cards until the next level
            gate::Event("tutorial box: the game's box did not come up (its effect is not loaded here): the overlay's cards instead");
        }
        InterlockedIncrement(&tbox::fellBack);
        overlay::ShowInfo(a.title, a.body, a.footer, a.ms);
    }
}

// The text-effect probe (with UiProbe): 3D text (door labels, wall signs, the RIG's page names and
// the tutorial boxes, 26.11.) is drawn by effect text elements; 0x006B8B00 updates one and, unless
// the owner's text variable (0x006B8A60, hash 0xF3C619FF) gives a string, looks its string hash
// (element +0x18) up at 0x006B8F6F. There: esi the element. Each hash once (up to
// 120): the element, its parameters (+0x14) and its effect (+4) dumped, to tell the tutorial box's
// effect from the rest and see where its GUID and text variable live.
safetyhook::MidHook textFxHook;
uint32_t textFxSeen[120]{};
volatile LONG textFxSeenCount = 0;
// The text fitted to the box ([Buffs] TutorialBoxFit): while our box is up, its title and body
// elements get a size (their parameters' +0x10, docs section 3.4) from the length of our text: the
// full size up to TutorialBoxTitleChars / TutorialBoxBodyChars characters, smaller beyond (by the
// square root: both wrap, so a smaller size fits more per line and more lines), never under
// TutorialBoxMinScale percent. The sizes go back when the box goes (FitRestore).
namespace fit {
bool on = true;
int titleChars = 10, bodyChars = 22, minPercent = 50;
struct Saved { uint32_t params; float size; };
Saved saved[4]{};
volatile LONG applied = 0, lines = 0;
float ScaleFor(const char* text, bool title) {
    const int len = static_cast<int>(std::strlen(text));
    const int cap = title ? titleChars : bodyChars;
    if (len <= cap || cap <= 0) return 1.0f;
    // both wrap (26.11. screenshots: two lines of about 13 characters in the body, the third one
    // cut off): a smaller size fits more per line and more lines
    float s = std::sqrt(static_cast<float>(cap) / static_cast<float>(len));
    const float floor = static_cast<float>(minPercent) / 100.0f;
    return s < floor ? floor : s;
}
void Apply(uint32_t element, uint32_t hash) {
    if (!on) return;
    const bool title = hash == tbox::kTitleHash;
    const char* text = tbox::Answer(hash);
    uint32_t params = 0;
    if (!text || !Read(element + 0x14, &params, 4) || params < 0x10000) return;
    int at = -1;
    for (int i = 0; i < 4; ++i) if (saved[i].params == params) at = i;
    if (at < 0) {
        for (int i = 0; i < 4 && at < 0; ++i) if (!saved[i].params) at = i;
        if (at < 0) return;
        float size = 0.0f;
        if (!Read(params + 0x10, &size, 4) || !(size > 0.1f && size < 50.0f)) return;
        saved[at] = Saved{params, size};
    }
    const float want = saved[at].size * ScaleFor(text, title);
    float now = 0.0f;
    if (Read(params + 0x10, &now, 4) && now == want) return;
    if (!WriteBytes(params + 0x10, &want, 4)) return;
    InterlockedIncrement(&applied);
    if (InterlockedIncrement(&lines) <= 40)
        gate::Event("tutorial box %s fitted: %u characters, size %.2f of %.2f", title ? "title" : "body", static_cast<unsigned>(std::strlen(text)), want, saved[at].size);
}
void Forget() { for (Saved& s : saved) s = Saved{}; }
// The box went: every size back as it was.
void Restore() {
    for (Saved& s : saved) {
        if (s.params) WriteBytes(s.params + 0x10, &s.size, 4);
        s = Saved{};
    }
}
}  // namespace fit
void OnTextFxInner(safetyhook::Context& ctx) {
    const uint32_t element = static_cast<uint32_t>(ctx.esi);
    uint32_t hash = 0;
    if (!Read(element + 0x18, &hash, 4)) return;   // the hook runs before mov edx,[esi+18h]
    if ((hash == tbox::kTitleHash || hash == tbox::kBodyHash) && InterlockedCompareExchange(&tbox::up, 0, 0)) fit::Apply(element, hash);
    if (!uiProbeOn) return;
    const LONG n = InterlockedCompareExchange(&textFxSeenCount, 0, 0);
    for (LONG i = 0; i < n && i < 120; ++i) if (textFxSeen[i] == hash) return;
    if (n >= 120) return;
    textFxSeen[n] = hash;
    InterlockedIncrement(&textFxSeenCount);
    uint32_t e[16]{}, params = 0, fx = 0, p[28]{}, f[64]{};
    Read(element, e, sizeof(e));
    params = e[5];
    fx = e[1];
    if (params) Read(params, p, sizeof(p));
    if (fx) Read(fx, f, sizeof(f));
    gate::Event("ui probe textfx: hash %08X element %08X params %08X effect %08X", hash, element, params, fx);
    auto dump = [](const char* tag, const uint32_t* d, int count) {
        for (int row = 0; row < count; row += 8)
            gate::Event("    %s+%03X %08X %08X %08X %08X %08X %08X %08X %08X", tag, row * 4, d[row], d[row + 1], d[row + 2], d[row + 3], d[row + 4], d[row + 5], d[row + 6],
                        d[row + 7]);
    };
    dump("element", e, 16);
    dump("params", p, 24);
    dump("effect", f, 64);
}
void OnTextFx(safetyhook::Context& ctx) {
    __try {
        OnTextFxInner(ctx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
// The settings that are plain numbers and switches, read at the start and again at the main
// menu or a loading screen when DS2Survival.ini was saved since (LiveReload). The air timer's
// mode, its box and the beep mute install hooks: those stay as the game started.
std::string settingsFile;
FILETIME settingsWritten{};
namespace superstasis { void ReadSettings(const std::string& file); void Install(FILE* log, const std::string& file); }   // below (0.1.3.459)
void ReadSettings(const std::string& file) {
    superstasis::ReadSettings(file);   // 0.1.3.459: [Buffs] SuperStasisLengthPercent, SuperStasisRadiusMeters
    // 0.1.3.339: the beacon flash: the drop's life (the director's own [Buffs] LifeSeconds) and how
    // long before it goes the beacon flashes
    markLifeMs = static_cast<unsigned>(GetPrivateProfileIntA("Buffs", "LifeSeconds", 30, file.c_str())) * 1000u;
    markFlashMs = static_cast<unsigned>(GetPrivateProfileIntA("Buffs", "BeaconFlashSeconds", 5, file.c_str())) * 1000u;
    timerBars = GetPrivateProfileIntA("Buffs", "TimerBars", 0, file.c_str()) != 0;
    cannonInHand = GetPrivateProfileIntA("Buffs", "CannonInHand", 1, file.c_str()) != 0;
    {
        char text[32] = "";
        GetPrivateProfileStringA("Buffs", "BerserkMeleeDamage", "8", text, sizeof(text), file.c_str());
        const float f = static_cast<float>(std::atof(text));
        berserkMelee = std::isfinite(f) && f >= 1.0f ? (f > 20.0f ? 20.0f : f) : 8.0f;
    {
        const int seconds = static_cast<int>(GetPrivateProfileIntA("Buffs", "BerserkKillSeconds", 2, file.c_str()));
        berserkKillMs = static_cast<uint32_t>(seconds < 0 ? 0 : seconds > 30 ? 30 : seconds) * 1000u;
    }
        GetPrivateProfileStringA("Buffs", "SuperKinesisDamage", "8", text, sizeof(text), file.c_str());
        const float k = static_cast<float>(std::atof(text));
        superKinesis = std::isfinite(k) && k >= 1.0f ? (k > 20.0f ? 20.0f : k) : 8.0f;
    }
    noticePlace = static_cast<int>(GetPrivateProfileIntA("Buffs", "Notice", 0, file.c_str()));
    ownLabel = GetPrivateProfileIntA("Buffs", "AirTimerLabel", 0, file.c_str()) != 0;
    ownTextScale = static_cast<int>(GetPrivateProfileIntA("Buffs", "AirTimerTextScale", 100, file.c_str()));
    nameCard = GetPrivateProfileIntA("Buffs", "NameCard", 1, file.c_str()) != 0;
    ownNameMs = static_cast<unsigned>(GetPrivateProfileIntA("Buffs", "AirTimerNameSeconds", 5, file.c_str())) * 1000u;
    if (ownNameMs > 60000u) ownNameMs = 5000u;
    if (ownTextScale < 20 || ownTextScale > 200) ownTextScale = 100;
    escalation::campaigncurse::ReadSettings(file);   // 0.1.3.271: [Curses] Campaign...
    {   // [Curses] PhantomNearPercent: Phantom close to Isaac (runtime_coop_phasing.inc)
        const int pct = static_cast<int>(GetPrivateProfileIntA("Curses", "PhantomNearPercent", 40, file.c_str()));
        phasing::nearPercent = static_cast<unsigned>(pct < 0 ? 0 : pct > 100 ? 100 : pct);
        // [Curses] PhantomFade: fade in and out (1) or blink (0); PhantomFadeLow: how faint (percent)
        phasing::fade = GetPrivateProfileIntA("Curses", "PhantomFade", 1, file.c_str()) != 0;
        const int low = static_cast<int>(GetPrivateProfileIntA("Curses", "PhantomFadeLow", 6, file.c_str()));
        phasing::fadeLow = static_cast<float>(low < 0 ? 0 : low > 90 ? 90 : low) / 100.0f;
    }
    {   // [Buffs] AirTimerFlashSeconds, AirTimerFlashColours (hex RGB, comma or space separated)
        const int seconds = static_cast<int>(GetPrivateProfileIntA("Buffs", "AirTimerFlashSeconds", 5, file.c_str()));
        flashMs = static_cast<unsigned>(seconds < 0 ? 0 : seconds > 60 ? 60 : seconds) * 1000u;
        char list[160] = "";
        GetPrivateProfileStringA("Buffs", "AirTimerFlashColours", "FFFFFF", list, sizeof(list), file.c_str());
        unsigned n = 0;
        for (char* p = list; *p && n < std::size(flashColours);) {
            char* end = nullptr;
            const unsigned long v = std::strtoul(p, &end, 16);
            if (end == p) { ++p; continue; }
            flashColours[n++] = 0xFF000000u | (static_cast<uint32_t>(v) & 0xFFFFFFu);
            p = end;
        }
        flashColourCount = n;
    }
    {   // [Buffs] AirTimerMuteSounds: hex sound ids, comma or space separated
        char list[160] = "";
        GetPrivateProfileStringA("Buffs", "AirTimerMuteSounds", "257A472F,D205CAE6", list, sizeof(list), file.c_str());
        unsigned n = 0;
        for (char* p = list; *p && n < std::size(muteFirst);) {
            char* end = nullptr;
            const unsigned long v = std::strtoul(p, &end, 16);
            if (end == p) { ++p; continue; }
            if (v) muteFirst[n++] = static_cast<uint32_t>(v);
            p = end;
        }
        muteFirstCount = n;
    }
    airColour = GetPrivateProfileIntA("Buffs", "AirTimerColour", 1, file.c_str()) != 0;
    airQuietEnd = GetPrivateProfileIntA("Buffs", "AirTimerQuietEnd", 0, file.c_str()) != 0;
}
// The power-ups' vignette ([Buffs] Vignette, VignetteStrength): the screen's edges glow in each
// running power-up's colour (its beacon's, survival_buffs::Color) while it lasts, fading in over
// half a second and out over its last two (overlay::DrawVignette).
bool vignetteOn = false;
float vignetteStrength = 0.45f;
DWORD vignetteSince[survival_buffs::kBuffEnd]{};
void VignetteTick(DWORD now) {
    uint32_t rgb[8];
    float alpha[8];
    int n = 0;
    if (vignetteOn && LocalCampaignPlayer()) {
        AcquireSRWLockShared(&lock);
        for (int b = survival_buffs::kMaxAmmo; b < survival_buffs::kBuffEnd && n < 8; ++b) {
            if (!survival_buffs::Timed(b) || !active.On(b, now)) { vignetteSince[b] = 0; continue; }
            if (!vignetteSince[b]) vignetteSince[b] = now ? now : 1;
            const DWORD left = active.until[b] - now, gone = now - vignetteSince[b];
            float a = vignetteStrength;
            if (gone < 500) a *= static_cast<float>(gone) / 500.0f;
            if (left < 2000) a *= static_cast<float>(left) / 2000.0f;
            rgb[n] = survival_buffs::Color(b);
            alpha[n++] = a;
        }
        ReleaseSRWLockShared(&lock);
    }
    static int lastCount = -1;
    if (n || lastCount) overlay::SetVignette(rgb, alpha, n);
    lastCount = n;
}
// The hit message probe ([Buffs] HitMessageProbe, 1 in this test build): to give a Super Kinesis
// pull the game's own stagger, the pull has to arrive as a hit. An enemy takes a hit as a message:
// NPC::HandleMessage (0x00EE0BD0, thiscall(npc, message)) finds the DamageData in it, asks the
// health component's gate (+0x2C, at 0x00EE0DB7) and applies it (+0x210). Hooked just before the
// gate (0x00EE0DAF; esi the enemy, edi the DamageData, [ebp+8] the message): this Isaac's first 16
// hits on enemies, the message's first 0x60 bytes and the DamageData's 0xC0, to build one.
namespace hitmsg {
bool on = true;
safetyhook::MidHook hook;
volatile LONG logged = 0, templates = 0;
// The template for Super Kinesis's pull as a hit (superk::HitZone): this Isaac's latest gun hit
// on an enemy, 0x100 bytes of its DamageData (class 0x01B5C74C) and where it was.
constexpr uint32_t kDamageDataVtableRva = 0x175C74C, kTemplateBytes = 0x100;
alignas(16) unsigned char tmpl[kTemplateBytes];
uint32_t tmplFrom = 0;
bool haveTemplate = false;
// 0.224 (Repellant threw nothing all session: "no gun hit yet to copy", local_hits=0): the first gun
// hit of a session is saved to plugins\DS2HitTemplate.bin and loaded at the next start; with no
// file yet, Default() builds one from the plain words of the gun hit the 0.215 log dumped (its
// class, flags 4, the type words at +0x5C/+0x60, +0x68 1, +0x6C 0x2B, +0x90 0x0E650005).
std::string savePath;
bool savedThisSession = false;
const char* tmplSource = "none";
void SaveTemplate() {
    if (savedThisSession || savePath.empty()) return;
    savedThisSession = true;
    if (FILE* f = _fsopen(savePath.c_str(), "wb", _SH_DENYWR)) {
        std::fwrite(tmpl, 1, kTemplateBytes, f);
        std::fclose(f);
        tmplSource = "this session's gun hit";
        gate::Event("hit template: this session's first gun hit saved to %s", savePath.c_str());
    }
}
void LoadTemplate(FILE* log) {
    if (savePath.empty()) return;
    unsigned char buf[kTemplateBytes]{};
    FILE* f = _fsopen(savePath.c_str(), "rb", _SH_DENYNO);
    if (!f) { std::fprintf(log, "hit template: none saved yet (%s); the built-in one until the first gun hit\n", savePath.c_str()); return; }
    const size_t got = std::fread(buf, 1, sizeof(buf), f);
    std::fclose(f);
    uint32_t vt = 0;
    std::memcpy(&vt, buf, 4);
    if (got != sizeof(buf) || vt != base + kDamageDataVtableRva) { std::fprintf(log, "hit template: %s does not fit this build, left aside\n", savePath.c_str()); return; }
    std::memcpy(tmpl, buf, sizeof(buf));
    haveTemplate = true;
    tmplSource = "the saved gun hit";
    std::fprintf(log, "hit template: loaded from %s\n", savePath.c_str());
}
// The template to build a hit from: the gun hit's, else the built-in one (never empty).
const unsigned char* Template() {
    if (haveTemplate) return tmpl;
    alignas(16) static unsigned char def[kTemplateBytes]{};
    static bool built = false;
    if (!built) {
        built = true;
        const uint32_t words[][2] = {{0x00, static_cast<uint32_t>(base + kDamageDataVtableRva)}, {0x54, 4}, {0x5C, 0x2DB00040u}, {0x60, 0x64C1A880u}, {0x68, 1}, {0x6C, 0x2B}, {0x90, 0x0E650005u}};
        for (const auto& w : words) std::memcpy(def + w[0], &w[1], 4);
    }
    return def;
}
void OnGateInner(safetyhook::Context& ctx) {
    const uint32_t npc = static_cast<uint32_t>(ctx.esi), dd = static_cast<uint32_t>(ctx.edi);
    uint32_t message = 0, attacker = 0, inflictor = 0, part = 0, npcVt = 0, ddVt = 0;
    float amount = 0.0f;
    if (!Read(dd + 0x80, &attacker, 4)) return;
    const uint32_t me = LocalCampaignPlayer();
    if (!me || !MineRaw(attacker, me)) return;
    if (Read(dd, &ddVt, 4) && ddVt == base + kDamageDataVtableRva && Read(dd + 0x94, &inflictor, 4) && (inflictor & 0xFFE0u) && Read(dd, tmpl, kTemplateBytes)) {
        tmplFrom = dd;
        haveTemplate = true;
        InterlockedIncrement(&templates);
        SaveTemplate();   // 0.224: kept for the next sessions
    }
    if (!on || InterlockedCompareExchange(&logged, 0, 0) >= 48) return;
    if (!Read(static_cast<uint32_t>(ctx.ebp) + 8, &message, 4)) return;
    // up to 3 hits per kind of weapon (26.11.: the Contact Beam's and the Hand Cannon's force, against the
    // cutter's and a throw's), 48 in all
    {
        uint32_t kindBits = 0;
        Read(dd + 0x94, &kindBits, 4);
        static uint32_t kinds[24]{};
        static int kindCount[24]{};
        int at = -1;
        for (int i = 0; i < 24; ++i) if (kinds[i] == kindBits && kindCount[i]) { at = i; break; }
        if (at < 0) for (int i = 0; i < 24; ++i) if (!kindCount[i]) { at = i; kinds[i] = kindBits; break; }
        if (at < 0 || kindCount[at] >= 3) return;
        ++kindCount[at];
    }
    InterlockedIncrement(&logged);
    Read(dd + 0x94, &inflictor, 4);
    Read(dd + 0x58, &part, 4);
    Read(dd + 0x50, &amount, 4);
    Read(npc, &npcVt, 4);
    uint32_t m[24]{}, d[48]{};
    Read(message, m, sizeof(m));
    Read(dd, d, sizeof(d));
    gate::Event("hit message probe: npc %08X (vtable RVA %08X, kind %d) message %08X DamageData %08X (message %+d) part %u amount %.1f inflictor %08X", npc,
                npcVt - static_cast<uint32_t>(base), static_cast<int>(bot_sense::KindOf(npcVt)), message, dd, static_cast<int>(dd - message), part, amount, inflictor);
    for (int row = 0; row < 24; row += 8)
        gate::Event("    msg+%02X %08X %08X %08X %08X %08X %08X %08X %08X", row * 4, m[row], m[row + 1], m[row + 2], m[row + 3], m[row + 4], m[row + 5], m[row + 6], m[row + 7]);
    for (int row = 0; row < 48; row += 8)
        gate::Event("    dd+%02X %08X %08X %08X %08X %08X %08X %08X %08X", row * 4, d[row], d[row + 1], d[row + 2], d[row + 3], d[row + 4], d[row + 5], d[row + 6], d[row + 7]);
}
void OnGate(safetyhook::Context& ctx) {
    __try {
        OnGateInner(ctx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
void Install(FILE* log, const std::string& file) {
    on = GetPrivateProfileIntA("Buffs", "HitMessageProbe", 0, file.c_str()) != 0;   // the hook stays: the pull's template
    // mov eax,[ebx] / mov edx,[eax+2Ch] / push edi / mov ecx,ebx / call edx
    static const unsigned char kHead[] = {0x8B, 0x03, 0x8B, 0x50, 0x2C, 0x57, 0x8B, 0xCB, 0xFF, 0xD2};
    hook_site::InstallMid(log, "NPC hit messages (hit message probe)", base + 0xAE0DAF, kHead, sizeof(kHead), OnGate, hook);
    const size_t slash = file.find_last_of("\\/");
    savePath = (slash == std::string::npos ? std::string() : file.substr(0, slash + 1)) + "DS2HitTemplate.bin";   // 0.224
    LoadTemplate(log);
}
}  // namespace hitmsg
// 0.220: the Divider's attack variant (crash 8560, 29.11.: 0x00FFCDB5 read through null, ecx a
// Divider of wave 800). From the image dump: 0x012CB2B0 picks the variant at +0x920 (0 to 3) from
// what limbs it has, starting at 4, "none"; vt+0x240 (0x012CB380) then gives the variant's record
// (+0x880 + 0x1C * variant, or +0x928 with +0x94C bit 0) and null for 4. The game's attack state
// (0x00FFCD10) copies that record without a check. A Divider the mod keeps from splitting can be
// left with no variant: the first variant's record is given instead of null, and logged.
namespace dividerguard {
safetyhook::InlineHook hook;
constexpr uint32_t kVariantRecordRva = 0xECB380;
const unsigned char kHead[] = {0x33, 0xC0, 0xF6, 0x81, 0x4C, 0x09, 0x00, 0x00, 0x01};   // xor eax,eax / test byte [ecx+94C],1
volatile LONG saved = 0;
uint32_t __fastcall OnVariantRecord(uint32_t self, void*) {
    const uint32_t record = hook.thiscall<uint32_t>(self);
    if (record || !self) return record;
    if (InterlockedIncrement(&saved) <= 20) {
        int32_t variant = -1;
        Read(self + 0x920, &variant, 4);
        gate::Event("divider guard: Divider %08X has no attack variant (+0x920 = %d): its first one given instead of null (the crash at 0x00FFCDB5)", self, variant);
    }
    return self + 0x880;
}
void Install(FILE* log) {
    const bool ok = hook_site::Install(log, "divider attack variant (no null record)", base + kVariantRecordRva, kHead, sizeof(kHead), reinterpret_cast<void*>(OnVariantRecord), hook);
    std::fprintf(log, "divider guard %s\n", ok ? "on" : "OFF (the site does not match this build)");
}
}  // namespace dividerguard
// The game's own tutorials off ([Hud] BlockTutorials in DS2United.ini, 26.11.): every tutorial message's
// update (0x010CE790, thiscall(message, time, parent, &offset), ret 0Ch, a state machine on +0x64
// whose states 5 and 6 are "over") is answered with "over" before it shows anything. The mod's own
// boxes (tbox) spawn their effect directly and are not tutorial messages.
bool blockTutorials = false;
safetyhook::InlineHook tutorialHook;
volatile LONG tutorialsBlocked = 0;
void __fastcall OnTutorialUpdate(void* message, void*, uint32_t time, uint32_t parent, void* offset) {
    if (blockTutorials) {
        const uint32_t m = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(message));
        int32_t state = 0;
        if (Read(m + 0x64, &state, 4) && state < 5) {
            const int32_t over = 6;
            if (WriteBytes(m + 0x64, &over, 4) && InterlockedIncrement(&tutorialsBlocked) <= 20) gate::Event("tutorials: the game's tutorial message %08X left out", m);
        }
        return;
    }
    tutorialHook.thiscall<void>(message, time, parent, offset);
}
namespace superk { void Install(const std::string& file); bool GrabLivingOn(); }   // below: Super Kinesis on living enemies
namespace repel { void Install(const std::string& file); }    // below: Repellant (0.222)
namespace fxprobe { void Install(FILE* log, const std::string& ini); void Tick(DWORD now); }
namespace skcolor { void Install(FILE* log, const std::string& file); void Reread(const std::string& file); }   // below: red kinesis under Super Kinesis (0.1.3.238)   // below: the effect probe (0.1.3.234)
namespace pick { void Install(FILE* log, const std::string& file); bool ProbeActive(); bool WholeGrabReady(); }   // below: what kinesis takes
namespace cystmine { void Install(const std::string& ini); void Tick(DWORD now); }   // below: the cyst mine probe (0.1.3.240)
namespace hide { void InstallLocalPlayer(FILE* log); }   // below: See No Evil keeps Isaac the local player
bool chaosBrawl = true;   // [Buffs] ChaosBrawl (ChaosBrawlTick, below)
int markerSkin = 0;   // [Buffs] MarkerSkin (MarkerSkinTick, below); off by default since 0.1.3.229 (the user)
unsigned berserkMeleeSpeed = 300;   // [Buffs] BerserkMeleeSpeedPercent (3x, 27.11. (9)) (BerserkMeleeTick, below)
float brawlMeters = 3.0f;
unsigned brawlPercent = 15;
namespace beacon { void Install(const std::string& file); }   // below: the Marker beacons (0.185)
namespace twitchspot { void Install(const std::string& file); }   // below: the TWITCHY curse's blue stasis spot (0.1.3.386)
namespace curseicons { extern bool cardOn; }   // below: the curse icons under the wave card (0.200)
namespace fxtest { extern std::string stateFile; }   // below: the effect test's crash memory (0.201)
void Install(FILE* log, const std::string& ini) {
    const size_t slash = ini.find_last_of("\\/");
    const std::string file = ds2coop::ConfigFile(slash == std::string::npos ? std::string() : ini.substr(0, slash + 1), "DS2Survival.ini");
    settingsFile = file;
    killstats::file = (slash == std::string::npos ? std::string() : ini.substr(0, slash + 1)) + "DS2KillStats.txt";
    fxtest::stateFile = (slash == std::string::npos ? std::string() : ini.substr(0, slash + 1)) + "DS2EffectTest.txt";   // 0.201
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (GetFileAttributesExA(file.c_str(), GetFileExInfoStandard, &a)) settingsWritten = a.ftLastWriteTime;
    ReadSettings(file);
    airMode = static_cast<int>(GetPrivateProfileIntA("Buffs", "AirTimer", 3, file.c_str()));
    ownBoxKind = static_cast<int>(GetPrivateProfileIntA("Buffs", "AirTimerBox", 0, file.c_str()));
    airMute = GetPrivateProfileIntA("Buffs", "AirTimerMute", 1, file.c_str()) != 0;
    {   // 0.1.3.355: the sound start hook is always in (tklook learns the kinesis hold sound); the
        // beep mute itself still only with AirTimer=3 and AirTimerMute=1, as before
        const bool want = airMode == 3 && airMute;
        const bool soundHooked = InstallBeepMute(log);
        airMute = want && soundHooked;
    }
    airTimer = airMode > 0;
    uiProbeOn = GetPrivateProfileIntA("Buffs", "UiProbe", 0, file.c_str()) != 0;
    tbox::enabled = GetPrivateProfileIntA("Buffs", "TutorialBox", 1, file.c_str()) != 0;
    marker::on = GetPrivateProfileIntA("Dementia", "MarkerText", 1, ini.c_str()) != 0 && GetPrivateProfileIntA("Dementia", "Enabled", 0, ini.c_str()) != 0;
    {   // 0.1.3.363: the picked effects (fxlook)
        const bool mine = GetPrivateProfileIntA("Loadout", "MineEffects", 1, ini.c_str()) != 0;
        const bool floor = GetPrivateProfileIntA("Buffs", "BeaconFloorEffect", 1, file.c_str()) != 0;
        const bool link = GetPrivateProfileIntA("Debug", "DetonatorLinkEffect", 1, ini.c_str()) != 0;   // 0.1.3.364
        const bool beam = GetPrivateProfileIntA("Loadout", "DetonatorKinesisBeam", 1, ini.c_str()) != 0;   // 0.1.3.366
        fxlook::Configure(mine, floor, link, beam);
        std::fprintf(log, "fx look: mine light + mine grab %s ([Loadout] MineEffects), buff marker floor %s ([Buffs] BeaconFloorEffect)\n", mine ? "on" : "off", floor ? "on" : "off");
    }
    if (uiProbeOn || tbox::enabled || marker::on) {
        static const unsigned char kLocStaticHead0[] = {0x8B, 0x44, 0x24, 0x04, 0x8B, 0x0D, 0xC8, 0x13, 0x02, 0x02};
        static const unsigned char kLocHead0[] = {0x51, 0x56, 0x57, 0x8B, 0xF9, 0x8B, 0x77, 0x34};
        const bool a = hook_site::Install(log, "localised text lookups (tutorial box text, ui probe)", base + 0xF71280, kLocStaticHead0, sizeof(kLocStaticHead0),
                                          reinterpret_cast<void*>(OnLocStatic), locStaticHook);
        const bool b = hook_site::Install(log, "localised text lookups, the method (tutorial box text, ui probe)", base + 0xF70B60, kLocHead0, sizeof(kLocHead0),
                                          reinterpret_cast<void*>(OnLoc), locHook);
        if (!a || !b) { tbox::enabled = false; marker::on = false; }
        std::fprintf(log, "dementia: Marker script in the game's text %s ([Dementia] MarkerText)\n", marker::on ? "on" : "off");
        std::fprintf(log, "buffs: the game's tutorial box for the mod's messages %s ([Buffs] TutorialBox)\n", tbox::enabled ? "on" : "off");
    }
    uiLog = uiProbeOn;
    hook_site::InstallMid(log, uiProbeOn ? "UI function calls (ui probe: the game's help boxes; the screen shown)" : "UI function calls (the screen shown: controller holds)",
                          base + kUiCallRva, kUiCallHead, sizeof(kUiCallHead), OnUiCall, uiHook);
    rigSpecial::Install(log);
    lineLasers::Install(ini);   // 0.1.3.329: Line Gun bench Special -> lasers between mines
    superk::Install(file);
    repel::Install(file);   // 0.222
    beacon::Install(file);
    twitchspot::Install(file);   // 0.1.3.386
    curseicons::cardOn = GetPrivateProfileIntA("Buffs", "CurseIcons", 1, file.c_str()) != 0;   // 0.200: icons under the curse card
    pick::Install(log, file);
    if (superk::GrabLivingOn() && !bot_sense::losVerified) bot_sense::InstallLineOfSight(log);
    dividerguard::Install(log);   // 0.220: crash 8560
    fxprobe::Install(log, ini);   // 0.1.3.234: [Debug] FxProbe
    skcolor::Install(log, file);   // 0.1.3.238: [Buffs] SuperKinesisRed
    cystmine::Install(ini);   // 0.1.3.240: the cyst mine probe (DS2CystMine.txt)
    bot::EnsureTkAttack(log);   // Super Kinesis's grab after a kill aims at the body (superk::RegrabAim)
    blockTutorials = GetPrivateProfileIntA("Hud", "BlockTutorials", 0, ini.c_str()) != 0;
    if (blockTutorials) {
        // push ebp / push esi / mov esi,ecx / mov eax,[esi+64h] / mov ebp,[esi+0Ch]
        static const unsigned char kTutorialHead[] = {0x55, 0x56, 0x8B, 0xF1, 0x8B, 0x46, 0x64, 0x8B, 0x6E, 0x0C};
        blockTutorials = hook_site::Install(log, "the game's tutorial messages (blocked)", base + 0xCCE790, kTutorialHead, sizeof(kTutorialHead),
                                            reinterpret_cast<void*>(OnTutorialUpdate), tutorialHook);
    }
    markerSkin = static_cast<int>(GetPrivateProfileIntA("Buffs", "MarkerSkin", 0, file.c_str()));
    chaosBrawl = GetPrivateProfileIntA("Buffs", "ChaosBrawl", 1, file.c_str()) != 0;
    brawlPercent = std::min(100u, std::max(1u, static_cast<unsigned>(GetPrivateProfileIntA("Buffs", "ChaosBrawlPercent", 15, file.c_str()))));
    brawlMeters = static_cast<float>(std::min(10u, std::max(1u, static_cast<unsigned>(GetPrivateProfileIntA("Buffs", "ChaosBrawlMeters", 3, file.c_str())))));
    berserkMeleeSpeed = std::min(600u, std::max(50u, static_cast<unsigned>(GetPrivateProfileIntA("Buffs", "BerserkMeleeSpeedPercent", 300, file.c_str()))));
    berserkKillHeal = std::min(100u, static_cast<unsigned>(GetPrivateProfileIntA("Buffs", "BerserkKillHealPercent", 25, file.c_str())));
    hitmsg::Install(log, file);
    hide::InstallLocalPlayer(log);
    superstasis::Install(log, file);   // 0.1.3.459: the players' own stasis freezes outright, longer, 3x the reach
    vignetteOn = GetPrivateProfileIntA("Buffs", "Vignette", 0, file.c_str()) != 0;   // off unless asked (26.11.)
    {
        const int v = static_cast<int>(GetPrivateProfileIntA("Buffs", "VignetteStrength", 45, file.c_str()));
        vignetteStrength = static_cast<float>(v < 5 ? 5 : v > 100 ? 100 : v) / 100.0f;
    }
    fit::on = GetPrivateProfileIntA("Buffs", "TutorialBoxFit", 1, file.c_str()) != 0;
    fit::titleChars = static_cast<int>(GetPrivateProfileIntA("Buffs", "TutorialBoxTitleChars", 10, file.c_str()));
    fit::bodyChars = static_cast<int>(GetPrivateProfileIntA("Buffs", "TutorialBoxBodyChars", 22, file.c_str()));
    fit::minPercent = static_cast<int>(GetPrivateProfileIntA("Buffs", "TutorialBoxMinScale", 50, file.c_str()));
    if (fit::minPercent < 20) fit::minPercent = 20;
    if (fit::minPercent > 100) fit::minPercent = 100;
    if (uiProbeOn || (tbox::enabled && fit::on))
    {
        // mov edx,[esi+18h] / mov eax,[02021344h] / mov ecx,[eax+30h]
        static const unsigned char kTextFxHead[] = {0x8B, 0x56, 0x18, 0xA1, 0x44, 0x13, 0x02, 0x02, 0x8B, 0x48, 0x30};
        hook_site::InstallMid(log, uiProbeOn ? "effect text lookups (ui probe textfx; the tutorial box's text fitted)" : "effect text lookups (the tutorial box's text fitted)",
                              base + 0x2B8F6F, kTextFxHead, sizeof(kTextFxHead), OnTextFx, textFxHook);
    }
    const bool airProbe = GetPrivateProfileIntA("Buffs", "AirProbe", 0, file.c_str()) != 0;
    probe::Install(slash == std::string::npos ? std::string() : ini.substr(0, slash + 1), airProbe);
    if (airProbe) std::fprintf(log, "buffs: AIR PROBE %s (plugins\\DS2AirProbe.log)\n", probe::out ? "on" : "could not open its file");
    std::fprintf(log, "buffs: timer bars %s, air counter timer %s ([Buffs] TimerBars, AirTimer in %s)\n", timerBars ? "on" : "off",
                 airTimer ? "ON (experimental)" : "off", file.c_str());
    if (airTimer)
        std::fprintf(log, "buffs: air counter in the buff's colour %s ([Buffs] AirTimerColour), quiet end %s ([Buffs] AirTimerQuietEnd)\n", airColour ? "on" : "off",
                     airQuietEnd ? "ON (experimental)" : "off");
}
// Game thread, each tick: DS2Survival.ini saved since it was read, and no Isaac in the world (the
// main menu, a loading screen): the plain settings again.
DWORD reloadCheckedAt = 0;
bool reloadPending = false;
volatile LONG reloads = 0;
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
    skcolor::Reread(settingsFile);   // 0.1.3.239: SuperKinesisRed too
    InterlockedIncrement(&reloads);
    gate::Event("buffs: DS2Survival.ini read again (no Isaac in the world): berserk x%.1f +%u ms a kill, super kinesis x%.1f, name card %d, notice %d",
                berserkMelee, berserkKillMs, superKinesis, nameCard ? 1 : 0, noticePlace);
}
void TimerTick(DWORD now) {
    tklook::Tick(now);   // 0.1.3.355: kinesis look on pushed/pulled enemies: released 0.6 s after
    rigSpecial::Tick(now);
    lineLasers::Tick(now);   // 0.1.3.329: mine-class discovery + the beams between mines
    if (!timerBars) return;
    survival_buffs::TimerRow rows[6];
    AcquireSRWLockShared(&lock);
    const int n = survival_buffs::Timers(active, now, rows, 6);
    ReleaseSRWLockShared(&lock);
    static bool shown = false;
    if (!n) {
        if (shown) overlay::HideBuffTimers();
        shown = false;
        return;
    }
    overlay::BuffTimers t{};
    t.count = n;
    t.at = now;
    for (int i = 0; i < n; ++i) {
        std::snprintf(t.rows[i].name, sizeof(t.rows[i].name), "%s", survival_buffs::Name(rows[i].buff));
        t.rows[i].leftMs = rows[i].leftMs;
        t.rows[i].totalMs = rows[i].totalMs;
        t.rows[i].color = survival_buffs::Color(rows[i].buff);
    }
    overlay::SetBuffTimers(t);
    shown = true;
}
// The air counter: PlayerAir = [player+0xFC0] - 0x10, max +0x70, left +0x74, flags +0x7C
// (runtime_coop_bot.inc); the breathing bit: player +0x3D8 bit 0x40; the counter on the screen:
// the AirMeter (PlayerAir +0xB0) makes it at +0x8C/+0x90 (PlayerAir +0x13C/+0x140) while the air
// counts (DS2AirProbe.log, 24.11.). coop_buff_air.h decides. Game thread.
constexpr uint32_t kBreathingFlags = 0x3D8, kMeterShown = 0x140;
constexpr uint8_t kBreathingBit = 0x40;
// Player::SetHasAir (coop_buff_air.h): what a vacuum room's message calls. Its first bytes are
// checked before every use: push ebx / mov ebx,[esp+8] / push esi / mov esi,ecx / mov eax,[esi+3D8h].
constexpr uint32_t kSetHasAirRva = 0x4A0A40;
const unsigned char kSetHasAirHead[] = {0x53, 0x8B, 0x5C, 0x24, 0x08, 0x56, 0x8B, 0xF1, 0x8B, 0x86, 0xD8, 0x03, 0x00, 0x00};
int setHasAirOk = -1;   // -1 not checked yet
// SetHasAir starts the countdown only when the worn suit needs air: player +0x1688 is the suit,
// its data [+0xC] +0x314 bit 0 "needs no air" (the patient suit, no helmet; 0x00EB4F3B sets the
// suit, 0x008A0A7D tests it). In such a suit no vacuum shows a counter either.
constexpr uint32_t kWornSuit = 0x1688, kSuitData = 0xC, kSuitFlags = 0x314;
bool SuitNeedsNoAir(uint32_t player) {
    uint32_t suit = 0, data = 0;
    uint8_t flags = 0;
    if (!player || !Read(player + kWornSuit, &suit, 4) || !suit) return true;
    if (!Read(suit + kSuitData, &data, 4) || !data || !Read(data + kSuitFlags, &flags, 1)) return true;
    return (flags & 1) != 0;
}
bool noAirSaid = false;
// The counter in the buff's colour ([Buffs] AirTimerColour): the AirMeter (PlayerAir +0x88, less
// 0x10) keeps its tint at +0x60 (float RGBA; the game writes (1,0,0,1) when the air falls under
// PlayerAir +0x78, its warning point, and (1,1,1,1) above it, 0x008969CB / 0x0086E395) and copies it
// to its display object ([+0x90] +0x10). While the timer runs the tint is the buff's every tick and
// the warning point is 0 (no red, no low-air warning: a buff starts under 30 s).
// The quiet end ([Buffs] AirTimerQuietEnd): SetHasAir(true) without its effect: the breathing bit
// and the helmet's "has air" flag (player +0xCEC less 0x10, +0x390 bit 4, when +0x310 bit 0) set by
// hand instead of 0x00DC8A00 (whose 0x00DBB250 spawns the recompression), the air full with no
// refill running, and the counter taken down by the AirMeter itself (0x00883900, what the end of a
// refill calls, 0x00896968) without the refill's end event.
bool Poke(uint32_t address, const void* data, size_t bytes);   // below
constexpr uint32_t kAirMeterRef = 0x88, kMeterTint = 0x60, kMeterWarned = 0x84, kMeterDisplay = 0x90, kDisplayTint = 0x10, kWarnAt = 0x78;
constexpr uint32_t kHelmetRef = 0xCEC, kHelmetUsed = 0x310, kHelmetFlags = 0x390, kRefillAim = 0x60, kRefillDone = 0x64;
constexpr uint32_t kMeterHideRva = 0x483900;
const unsigned char kMeterHideHead[] = {0x83, 0xEC, 0x18, 0x53, 0x55, 0x57, 0x8B, 0xF9, 0x8D, 0x9F, 0x8C, 0x00, 0x00, 0x00, 0x33, 0xED};
float savedWarnAt = -1.0f;
int meterHideOk = -1;
uint32_t MeterOf(uint32_t air) {
    uint32_t ref = 0;
    return air && Read(air + kAirMeterRef, &ref, 4) && ref >= 0x10010 ? ref - 0x10 : 0;
}
void TintMeter(uint32_t air, uint32_t argb) {
    const uint32_t meter = MeterOf(air);
    if (!meter) return;
    const float tint[4] = {static_cast<float>((argb >> 16) & 255) / 255.0f, static_cast<float>((argb >> 8) & 255) / 255.0f,
                           static_cast<float>(argb & 255) / 255.0f, 1.0f};
    Poke(meter + kMeterTint, tint, sizeof(tint));
    uint32_t display = 0;
    if (Read(meter + kMeterDisplay, &display, 4) && display >= 0x10000) Poke(display + kDisplayTint, tint, sizeof(tint));
}
bool HideMeter(uint32_t air) {
    if (meterHideOk < 0) {
        unsigned char head[sizeof(kMeterHideHead)]{};
        meterHideOk = Read(base + kMeterHideRva, head, sizeof(head)) && std::memcmp(head, kMeterHideHead, sizeof(head)) == 0 ? 1 : 0;
        if (!meterHideOk) gate::Event("buffs: air counter: AirMeter's hide does not match this game build: the quiet end is off");
    }
    const uint32_t meter = MeterOf(air);
    if (!meterHideOk || !meter) return false;
    const uint8_t calm = 0;
    Poke(meter + kMeterWarned, &calm, 1);
    __try {
        reinterpret_cast<void(__thiscall*)(uint32_t)>(base + kMeterHideRva)(meter);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// SetHasAir(true) by hand, less the recompression; false when a step could not be done (then the
// game's own call follows).
bool QuietEnd(uint32_t player, uint32_t air, float max) {
    if (!HideMeter(air)) return false;   // first: without it the counter would stay up
    uint8_t b = 0;
    if (!Read(player + kBreathingFlags, &b, 1)) return false;
    b = static_cast<uint8_t>(b | kBreathingBit);
    if (!Poke(player + kBreathingFlags, &b, 1)) return false;
    uint32_t helmet = 0;
    uint8_t used = 0, hf = 0;
    if (Read(player + kHelmetRef, &helmet, 4) && helmet >= 0x10010 && Read(helmet - 0x10 + kHelmetUsed, &used, 1) && (used & 1) &&
        Read(helmet - 0x10 + kHelmetFlags, &hf, 1)) {
        hf = static_cast<uint8_t>(hf | 4);
        Poke(helmet - 0x10 + kHelmetFlags, &hf, 1);
    }
    uint8_t flags = 0;
    if (Read(air + bot::kAirFlags, &flags, 1)) {
        flags = static_cast<uint8_t>(flags & ~7);   // not counting, not refilling
        Poke(air + bot::kAirFlags, &flags, 1);
    }
    const float aim[2] = {max, 0.0f};
    Poke(air + kRefillAim, aim, sizeof(aim));
    return true;
}
bool SetHasAir(uint32_t player, bool hasAir) {
    if (setHasAirOk < 0) {
        unsigned char head[sizeof(kSetHasAirHead)]{};
        setHasAirOk = Read(base + kSetHasAirRva, head, sizeof(head)) && std::memcmp(head, kSetHasAirHead, sizeof(head)) == 0 ? 1 : 0;
        if (!setHasAirOk) gate::Event("buffs: air counter: Player::SetHasAir does not match this game build: the air timer stays off");
    }
    if (!setHasAirOk || !player) return false;
    __try {
        reinterpret_cast<void(__thiscall*)(uint32_t, unsigned char)>(base + kSetHasAirRva)(player, hasAir ? 1 : 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// AirTimer=2: the counter without a vacuum. What Player::StartAirless (0x00896AE0) does for the
// counter, without SetHasAir's vacuum (the helmet, the breathing, the beeps): PlayerAir +0x7C bit 1
// (counting) and the AirMeter's show (0x008836A0: the box and its digits on the RIG). The end:
// the AirMeter's own hide (0x00883900) and the flag cleared. A real vacuum Isaac is in at the end
// (the breathing bit clear) keeps its counter: only the air is given back.
constexpr uint32_t kMeterShowRva = 0x4836A0;
// push ebp / mov ebp,esp / and esp,-10h / sub esp,24h / push ebx / push esi / mov esi,ecx
const unsigned char kMeterShowHead[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC, 0x24, 0x53, 0x56, 0x8B, 0xF1};
int meterShowOk = -1;
bool CounterAlone(uint32_t air, bool show, bool breathingBit) {
    if (!air) return false;
    uint8_t flags = 0;
    if (!Read(air + bot::kAirFlags, &flags, 1)) return false;
    if (!show) {
        if (!breathingBit) return true;   // a real vacuum now: its counter stays, the air comes back
        // the end as the game's own: a refill (Player's RefillMax, 0x0086E3D0: counting off,
        // refilling on, aiming at the maximum from nothing done). The game finishes it itself and
        // takes the counter down with what goes with that (25.11.: hidden by hand, Isaac went on
        // gasping after the timer); the helmet and its recompression are not part of it.
        float max = 0.0f;
        if (!Read(air + bot::kAirMax, &max, 4) || !(max > 0.0f)) { HideMeter(air); max = 0.0f; }
        flags = static_cast<uint8_t>((flags & ~5) | 2);
        const float aim[2] = {max, 0.0f};
        return Poke(air + kRefillAim, aim, sizeof(aim)) && Poke(air + bot::kAirFlags, &flags, 1);
    }
    if (meterShowOk < 0) {
        unsigned char head[sizeof(kMeterShowHead)]{};
        meterShowOk = Read(base + kMeterShowRva, head, sizeof(head)) && std::memcmp(head, kMeterShowHead, sizeof(head)) == 0 ? 1 : 0;
        if (!meterShowOk) gate::Event("buffs: air counter: AirMeter's show does not match this game build: no counter");
    }
    const uint32_t meter = MeterOf(air);
    if (!meterShowOk || !meter) return false;
    flags = static_cast<uint8_t>((flags & ~6) | 1);
    if (!Poke(air + bot::kAirFlags, &flags, 1)) return false;
    __try {
        reinterpret_cast<void(__thiscall*)(uint32_t)>(base + kMeterShowRva)(meter);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
coop_buff_air::Timer airClock;
volatile LONG airTakes = 0, airReleases = 0, airYields = 0, airWriteFaults = 0, airShown = 0;
DWORD airTakenAt = 0;
bool airShownLogged = false;
bool Poke(uint32_t address, const void* data, size_t bytes) {
    __try {
        std::memcpy(reinterpret_cast<void*>(static_cast<uintptr_t>(address)), data, bytes);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// AirTimer=3 (the default): the counter's box on Isaac's RIG as the power-up's own timer, the air
// itself never touched (no vacuum, no breathing, no refill, no recompression: 25.11., the other
// modes left Isaac gasping). The AirMeter (PlayerAir +0x88) is the game's: its show (0x008836A0)
// spawns the box from its data's template and attaches a text object ([meter+0x90]) made from its
// digits (meter +0x74, a char buffer the game formats the seconds into) in its tint (meter +0x60);
// its hide (0x00883900) takes both away. Here the digits are written by the mod: the buffer and
// the text object's own copy (0x006F4230 on it) each tenth of a second that changes. A real vacuum
// (the air counting or refilling, the game's own counter) always wins: the mod steps back.
constexpr uint32_t kMeterDigits = 0x74, kTextSetRva = 0x2F4230;
bool ownShown = false;
uint32_t ownMeter = 0;
int ownTenths = -1;
DWORD ownZeroSince = 0;   // the power-up is over: "0.0" stays a second, then the box goes
int ownBuff = 0;
// [Buffs] AirTimerBox (ownBoxKind, declared with airMode): 1 the refill box, 0 the countdown box.
alignas(16) unsigned char ownData[0x80]{};
volatile LONG ownShows = 0, ownUpdates = 0, ownHides = 0, ownYields = 0, ownFaults = 0;
int OwnFilter(unsigned) { InterlockedIncrement(&ownFaults); return EXCEPTION_EXECUTE_HANDLER; }
bool OwnSetText(uint32_t textObject, const char* text) {
    if (!textObject) return false;
    __try {
        reinterpret_cast<void(__thiscall*)(void*, const char*)>(base + kTextSetRva)(reinterpret_cast<void*>(static_cast<uintptr_t>(textObject)), text);
        if (ownTextScale > 0 && ownTextScale != 100)
            *reinterpret_cast<float*>(static_cast<uintptr_t>(textObject + 0x24)) = static_cast<float>(ownTextScale) / 100.0f;
        return true;
    } __except (OwnFilter(GetExceptionCode())) {
        return false;
    }
}
// The box taken down without the game's closing effect: what the AirMeter's hide (0x00883900)
// does first, the box's slot let go (0x0069DF60 on meter +0x8C) and the text object released (its
// count at +4, at zero its vtable +4), and not what it does then: spawn the meter data's +0x20
// (the "air back" piece a vacuum's end plays; 25.11.: decompression effects at each power-up's end).
constexpr uint32_t kSlotReleaseRva = 0x29DF60;
bool OwnHide(uint32_t meter) {
    if (!meter) return false;
    __try {
        uint32_t* slot = reinterpret_cast<uint32_t*>(static_cast<uintptr_t>(meter + 0x8C));
        if (*slot) {
            reinterpret_cast<void(__thiscall*)(void*)>(base + kSlotReleaseRva)(slot);
            // and the slot emptied as the hide does after it (0x008839A9): the element's back
            // link (+8) cleared, the slot zeroed
            if (const uint32_t element = *slot) *reinterpret_cast<uint32_t*>(static_cast<uintptr_t>(element + 8)) = 0;
            *slot = 0;
        }
        uint32_t* textRef = reinterpret_cast<uint32_t*>(static_cast<uintptr_t>(meter + kMeterDisplay));
        if (const uint32_t text = *textRef) {
            LONG* count = reinterpret_cast<LONG*>(static_cast<uintptr_t>(text + 4));
            if (--*count == 0) {
                const uint32_t vtable = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(text));
                reinterpret_cast<void(__thiscall*)(void*)>(*reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(vtable + 4)))(reinterpret_cast<void*>(text));
            }
            *textRef = 0;
        }
        *reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(meter + kMeterWarned)) = 0;
        return true;
    } __except (OwnFilter(GetExceptionCode())) {
        return false;
    }
}
uint32_t ownTotalMs = 0;   // the running power-up's whole length (for the name's first seconds)
void OwnLabel(int buff, const char* digits, uint32_t leftMs, char* out, size_t size) {
    const bool naming = ownLabel && survival_buffs::Valid(buff) && ownTotalMs && leftMs && ownTotalMs - (leftMs < ownTotalMs ? leftMs : ownTotalMs) < ownNameMs;
    if (naming) std::snprintf(out, size, "%s", survival_buffs::Name(buff));
    else std::snprintf(out, size, "%s", digits);
}
void OwnDigits(uint32_t meter, uint32_t leftMs, char* out, size_t size) {
    const unsigned tenths = (leftMs + 99u) / 100u;
    std::snprintf(out, size, "%u.%u", tenths / 10u, tenths % 10u);
    (void)meter;
}
// While our box is up, no low-air warning (26.11.: the box flashed red near its end): the
// PlayerAir's warning threshold (+0x78) held at 0 and the meter's warned flag (+0x84) clear, the
// threshold put back when the box goes, as the older modes do.
float ownSavedWarnAt = -1.0f;
uint32_t ownWarnAir = 0;
void OwnCalm(uint32_t air, bool on) {
    if (on && air) {
        if (ownWarnAir != air) {
            float warn = 0.0f;
            ownSavedWarnAt = Read(air + kWarnAt, &warn, 4) && std::isfinite(warn) && warn > 0.0f ? warn : ownSavedWarnAt;
            ownWarnAir = air;
        }
        const float none = 0.0f;
        Poke(air + kWarnAt, &none, 4);
        if (const uint32_t meter = MeterOf(air)) {
            const uint8_t calm = 0;
            Poke(meter + kMeterWarned, &calm, 1);
        }
    } else if (!on && ownWarnAir) {
        if (ownWarnAir == air && ownSavedWarnAt > 0.0f) Poke(air + kWarnAt, &ownSavedWarnAt, 4);
        ownWarnAir = 0;
    }
}
void OwnBoxTick(uint32_t air, const coop_buff_air::Air& state, uint32_t leftMs, uint32_t totalMs, int buff, DWORD now) {
    if (totalMs) ownTotalMs = totalMs;
    OwnCalm(air, ownShown || (leftMs > 0 && !(state.flags & (coop_buff_air::kCounting | coop_buff_air::kRefilling))));
    const uint32_t meter = MeterOf(air);
    const bool gameCounter = (state.flags & (coop_buff_air::kCounting | coop_buff_air::kRefilling)) != 0;
    if (ownShown && (meter != ownMeter || gameCounter)) {
        // a new Isaac (the old box went with him), or a real vacuum: the game's own counter now
        if (gameCounter && meter == ownMeter) InterlockedIncrement(&ownYields);
        ownShown = false;
        ownMeter = 0;
        ownTenths = -1;
        return;
    }
    // over: "0.0" for a second first
    if (ownShown && meter && leftMs == 0 && !gameCounter) {
        if (!ownZeroSince) {
            ownZeroSince = now ? now : 1;
            Poke(meter + kMeterDigits, "0.0", 4);
            char shown[48];
            OwnLabel(ownBuff, "0.0", 0, shown, sizeof(shown));
            uint32_t text = 0;
            if (Read(meter + kMeterDisplay, &text, 4) && text >= 0x10000) OwnSetText(text, shown);
        }
        if (now - ownZeroSince < 1000) return;
    }
    if (leftMs > 0) ownZeroSince = 0;
    if (buff) ownBuff = buff;
    const bool want = meter && leftMs > 0 && !gameCounter;
    if (!want) {
        if (ownShown) {
            if (!OwnHide(meter ? meter : ownMeter)) HideMeter(air);   // the game's hide only if ours could not
            InterlockedIncrement(&ownHides);
            if (airColour) TintMeter(air, 0xFFFFFFFFu);
        }
        ownShown = false;
        ownMeter = 0;
        ownTenths = -1;
        ownZeroSince = 0;
        return;
    }
    char digits[16];
    OwnDigits(meter, leftMs, digits, sizeof(digits));
    const int tenths = static_cast<int>((leftMs + 99u) / 100u);
    if (!ownShown) {
        if (meterShowOk < 0) {
            unsigned char head[sizeof(kMeterShowHead)]{};
            meterShowOk = Read(base + kMeterShowRva, head, sizeof(head)) && std::memcmp(head, kMeterShowHead, sizeof(head)) == 0 ? 1 : 0;
            if (!meterShowOk) gate::Event("buffs: own timer box: AirMeter's show does not match this game build: no box");
        }
        if (!meterShowOk) return;
        Poke(meter + kMeterDigits, digits, std::strlen(digits) + 1);   // the box comes up with our seconds
        if (airColour) TintMeter(air, survival_buffs::Color(buff));
        // the refill box: the show reads its template from the meter's data (+0xC): for this one
        // call a copy whose first template is the refill one, the data itself never written
        uint32_t data = 0;
        bool swapped = false;
        if (ownBoxKind == 1 && Read(meter + 0xC, &data, 4) && data >= 0x10000 && Read(data, ownData, sizeof(ownData)) &&
            (ownData[0x10] | ownData[0x11] | ownData[0x12] | ownData[0x13])) {
            std::memcpy(ownData, ownData + 0x10, 16);
            const uint32_t copy = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(ownData));
            swapped = Poke(meter + 0xC, &copy, 4);
        }
        ownShowing = true;   // the show's own sounds (the opening beep) muted too
        __try {
            reinterpret_cast<void(__thiscall*)(uint32_t)>(base + kMeterShowRva)(meter);
        } __except (OwnFilter(GetExceptionCode())) {
        }
        ownShowing = false;
        if (swapped) Poke(meter + 0xC, &data, 4);
        uint32_t element = 0;
        if (!Read(meter + 0x8C, &element, 4) || !element) return;   // nothing came up
        if (ownLabel) {
            char shown[48];
            OwnLabel(buff, digits, leftMs, shown, sizeof(shown));
            uint32_t text = 0;
            if (Read(meter + kMeterDisplay, &text, 4) && text >= 0x10000) OwnSetText(text, shown);
        }
        ownShown = true;
        ownMeter = meter;
        ownTenths = tenths;
        ownTint = airColour ? survival_buffs::Color(buff) : 0;
        if (InterlockedIncrement(&ownShows) <= 20)
            gate::Event("buffs: own timer box up on Isaac's RIG for %s (%s s), the air untouched", survival_buffs::Name(buff), digits);
        return;
    }
    // the colour: its own, and in the last AirTimerFlashSeconds a flash through AirTimerFlashColours,
    // each step 400 ms at first and 120 ms at zero
    {
        const uint32_t own = airColour ? survival_buffs::Color(buff) : 0xFFFFFFFFu;
        uint32_t want = own;
        if (flashMs && flashColourCount && leftMs <= flashMs) {
            const float f = static_cast<float>(leftMs) / static_cast<float>(flashMs);
            const DWORD step = static_cast<DWORD>(120.0f + 280.0f * f);
            const unsigned phase = static_cast<unsigned>((now / step) % (flashColourCount + 1));
            want = phase == 0 ? own : flashColours[phase - 1];
        }
        if (want != ownTint && (airColour || want != 0xFFFFFFFFu || ownTint)) {
            TintMeter(air, want);
            ownTint = want;
        }
    }
    if (tenths == ownTenths) return;
    ownTenths = tenths;
    Poke(meter + kMeterDigits, digits, std::strlen(digits) + 1);
    char shown[48];
    OwnLabel(buff, digits, leftMs, shown, sizeof(shown));
    uint32_t text = 0;
    if (Read(meter + kMeterDisplay, &text, 4) && text >= 0x10000 && OwnSetText(text, shown)) InterlockedIncrement(&ownUpdates);
}
// 0.190: the air timer on the other Isaacs (the user: "if I get a buff, will others see the timer
// on my back?" - not yet: every machine drives its own Isaac's AirMeter only). The test (the debug
// menu's TEST tab): for 20 s every other Isaac here - the partners' copies and the companion bots -
// gets the power-up box the local timer uses (the AirMeter's show 0x008836A0 on its PlayerAir
// [player +0xFC0] - 0x10, meter [+0x88] - 0x10), its seconds and a colour written in, then the box
// taken down. Each step is logged: whether that Isaac has a PlayerAir and an AirMeter, whether the
// show put a box up (meter +0x8C) and a text object (+0x90), whether the seconds took.
namespace ghostair {
struct Target { uint32_t player = 0, air = 0, meter = 0; bool shown = false; int tenths = -1; char what[8]{}; };
Target targets[8]{};
int count = 0;
DWORD startedAt = 0;
bool running = false;
constexpr uint32_t kTestMs = 20000, kColour = 0xFF33CCFFu;   // cyan
void Finish(const char* why) {
    for (int i = 0; i < count; ++i) {
        Target& t = targets[i];
        if (t.shown && t.meter) {
            const bool ok = OwnHide(t.meter);
            gate::Event("ghost air test: %s %08X: box taken down %s", t.what, t.player, ok ? "" : "(FAULTED)");
        }
    }
    count = 0;
    running = false;
    gate::Event("ghost air test: over (%s)", why);
}
bool ShowOn(Target& t, const char* digits) {
    if (meterShowOk < 0) {
        unsigned char head[sizeof(kMeterShowHead)]{};
        meterShowOk = Read(base + kMeterShowRva, head, sizeof(head)) && std::memcmp(head, kMeterShowHead, sizeof(head)) == 0 ? 1 : 0;
    }
    if (!meterShowOk) return false;
    Poke(t.meter + kMeterDigits, digits, std::strlen(digits) + 1);
    TintMeter(t.air, kColour);
    ownShowing = true;   // the show's own beep muted, as the local box's
    bool faulted = false;
    __try {
        reinterpret_cast<void(__thiscall*)(uint32_t)>(base + kMeterShowRva)(t.meter);
    } __except (OwnFilter(GetExceptionCode())) {
        faulted = true;
    }
    ownShowing = false;
    uint32_t element = 0, text = 0;
    Read(t.meter + 0x8C, &element, 4);
    Read(t.meter + kMeterDisplay, &text, 4);
    gate::Event("ghost air test: %s %08X: show %s, box element %08X, text object %08X", t.what, t.player, faulted ? "FAULTED" : "called", element, text);
    return !faulted && element;
}
const char* Start(char* out, size_t size) {
    if (running) { Finish("stopped from the menu"); std::snprintf(out, size, "%s", "Partner air timer test stopped"); return out; }
    const uint32_t me = LocalCampaignPlayer();
    count = 0;
    auto add = [&](uint32_t p, const char* what) {
        if (!p || p == me || count >= 8) return;
        for (int i = 0; i < count; ++i) if (targets[i].player == p) return;
        Target& t = targets[count++];
        t = Target{};
        t.player = p;
        std::snprintf(t.what, sizeof(t.what), "%s", what);
    };
    for (const uint32_t b : botEntities) add(b, "bot");
    uint32_t sim = 0;
    if (Read(base + phasing::kSimRva, &sim, 4) && sim)
        for (uint32_t b = 0; b < 4096; ++b) {
            uint32_t node = 0;
            if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
            for (unsigned guard = 0; node && guard < 64; ++guard) {
                uint32_t object = 0;
                if (Read(node + 0x40, &object, 4) && object && IsGhostPlayer(object)) add(object, "partner");
                if (!Read(node + 0x34, &node, 4)) break;
            }
        }
    unsigned shown = 0;
    for (int i = 0; i < count; ++i) {
        Target& t = targets[i];
        uint32_t ref = 0;
        float values[2]{};
        uint8_t flags = 0;
        const bool airOk = Read(t.player + bot::kPlayerAirRef, &ref, 4) && ref >= 0x10010;
        t.air = airOk ? ref - 0x10 : 0;
        if (t.air) { Read(t.air + bot::kAirMax, values, sizeof(values)); Read(t.air + bot::kAirFlags, &flags, 1); }
        t.meter = MeterOf(t.air);
        uint32_t meterData = 0;
        if (t.meter) Read(t.meter + 0xC, &meterData, 4);
        gate::Event("ghost air test: %s %08X: PlayerAir %08X (max %.0f, left %.0f, flags %02X), AirMeter %08X (data %08X)", t.what, t.player, t.air, values[0], values[1],
                    flags, t.meter, meterData);
        if (t.meter && ShowOn(t, "20.0")) { t.shown = true; ++shown; }
    }
    startedAt = GetTickCount();
    running = count > 0;
    std::snprintf(out, size, "Partner air timer test: %d other Isaac(s), box up on %u", count, shown);
    gate::Event("ghost air test: %s", out);
    if (!count) gate::Event("ghost air test: no partner or bot Isaac here (start one, or play with a partner)");
    return out;
}
void Tick(DWORD now) {
    if (!running) return;
    if (mpmap::LmState(nullptr) != coop_mpmap::kRunning) { Finish("the level stopped"); return; }
    const uint32_t gone = now - startedAt;
    if (gone >= kTestMs) { Finish("20 s"); return; }
    const uint32_t left = kTestMs - gone;
    const int tenths = static_cast<int>((left + 99u) / 100u);
    char digits[16];
    std::snprintf(digits, sizeof(digits), "%d.%d", tenths / 10, tenths % 10);
    for (int i = 0; i < count; ++i) {
        Target& t = targets[i];
        if (!t.shown || tenths == t.tenths) continue;
        uint32_t meterNow = MeterOf(t.air);
        if (meterNow != t.meter) { gate::Event("ghost air test: %s %08X: its AirMeter changed (%08X -> %08X): stopped there", t.what, t.player, t.meter, meterNow); t.shown = false; continue; }
        const bool first = t.tenths < 0;
        t.tenths = tenths;
        Poke(t.meter + kMeterDigits, digits, std::strlen(digits) + 1);
        uint32_t text = 0;
        const bool set = Read(t.meter + kMeterDisplay, &text, 4) && text >= 0x10000 && OwnSetText(text, digits);
        if (first || tenths % 50 == 0) gate::Event("ghost air test: %s %08X: %s s %s", t.what, t.player, digits, set ? "written" : "NOT written (no text object)");
    }
}
}  // namespace ghostair
// The countdown box's beep ([Buffs] AirTimerMute): the box beeps once a second by itself (25.11.,
// AirTimer=3 left the air untouched and it still beeped). Every sound the game starts goes through
// one routine (0x00728AC0, thiscall(the audio manager, the sound's hash, options), its three
// wrappers 0x00728B40/0x00728B80/0x00728BC0): while our box is up, a sound that comes again and
// again about a second apart is the beep, and while the box is up it gets no instance (the callers
// check for none). Every sound heard while the box is up is logged once, so a beep from elsewhere
// shows too. Never anything while the box is down.
safetyhook::InlineHook soundHook;
constexpr uint32_t kSoundStartRva = 0x328AC0;
// sub esp,8 / push ebx / push esi / push edi / mov edi,[esp+1Ch] / mov esi,ecx
const unsigned char kSoundStartHead[] = {0x83, 0xEC, 0x08, 0x53, 0x56, 0x57, 0x8B, 0x7C, 0x24, 0x1C, 0x8B, 0xF1};
struct HeardSound { uint32_t hash; DWORD lastAt; unsigned beats, count; bool muted; };
HeardSound heard[64]{};
SRWLOCK heardLock = SRWLOCK_INIT;
volatile LONG soundsMuted = 0, soundLines = 0;
// [Buffs] AirTimerMuteSounds: sounds muted from the first time while the box is up or comes up
// (26.11.: in every log the box's show started 257A472F, the opening beep, then D205CAE6, the
// beep each second; the repeat detection below only caught the second after a few beeps). The
// show plays them inside the game's own show call, before ownShown: ownShowing covers that.
void* __fastcall OnSoundStart(void* manager, void*, uint32_t hash, void* options) {
    if (hash) tklook::NoteSound(hash);   // 0.1.3.355: learns the kinesis hold sound during a grab
    if (hash && fxlook::QuietSound(hash)) return nullptr;   // 0.1.3.363: the Detonator mine light's own sound
    if ((ownShown || ownShowing) && airMute && hash) {
        for (unsigned i = 0; i < muteFirstCount; ++i)
            if (muteFirst[i] == hash) { InterlockedIncrement(&soundsMutedFirst); return nullptr; }
    }
    if (ownShown && airMute && hash) {
        const DWORD now = GetTickCount();
        bool mute = false;
        AcquireSRWLockExclusive(&heardLock);
        HeardSound* h = nullptr;
        for (auto& e : heard) if (e.hash == hash) { h = &e; break; }
        if (!h) for (auto& e : heard) if (!e.hash) { h = &e; h->hash = hash; h->lastAt = 0; h->beats = h->count = 0; h->muted = false; break; }
        if (h) {
            const DWORD gap = h->lastAt ? now - h->lastAt : 0;
            ++h->count;
            // a second since the last, three times running (25.11.: 700..1400 ms twice also caught
            // two other sounds, every ~781 and ~1047 ms, that are not the box's)
            h->beats = (gap >= 940 && gap <= 1060) ? h->beats + 1 : 0;
            h->lastAt = now;
            if (!h->muted && h->beats >= 3) {
                h->muted = true;
                gate::Event("buffs: the timer box's beep is sound %08X (again every ~%lu ms): muted while the box is up", hash, static_cast<unsigned long>(gap));
            }
            if (h->count == 1 && InterlockedIncrement(&soundLines) <= 60) gate::Event("buffs: sound %08X started while the timer box is up", hash);
            mute = h->muted;
        }
        ReleaseSRWLockExclusive(&heardLock);
        if (mute) { InterlockedIncrement(&soundsMuted); return nullptr; }
    }
    return soundHook.thiscall<void*>(manager, hash, options);
}
bool InstallBeepMute(FILE* log) {
    return hook_site::Install(log, "buffs timer box beep (sound start)", base + kSoundStartRva, kSoundStartHead, sizeof(kSoundStartHead),
                              reinterpret_cast<void*>(OnSoundStart), soundHook);
}
void AirTick(DWORD now) {
    if (!airTimer) return;
    const uint32_t player = LocalCampaignPlayer();
    uint32_t ref = 0, air = 0;
    uint8_t breathByte = 0;
    coop_buff_air::Air state{};
    float values[2]{};
    if (player && Read(player + bot::kPlayerAirRef, &ref, 4) && ref >= 0x10010 && Read(ref - 0x10 + bot::kAirMax, values, sizeof(values)) &&
        Read(ref - 0x10 + bot::kAirFlags, &state.flags, 1) && Read(player + kBreathingFlags, &breathByte, 1) && std::isfinite(values[0]) &&
        std::isfinite(values[1]) && values[0] >= 5.0f && values[0] <= 3600.0f) {
        air = ref - 0x10;
        state.max = values[0];
        state.left = values[1];
    }
    survival_buffs::TimerRow longest[1];
    AcquireSRWLockShared(&lock);
    const int n = survival_buffs::Timers(active, now, longest, 1);
    ReleaseSRWLockShared(&lock);
    if (airMode == 3) {
        // the break before the next wave (and the first wave's start delay) counts down over any
        // power-up's timer (26.11.); the power-ups run on meanwhile
        uint32_t breakTotal = 0;
        const uint32_t breakLeft = escalation::NextWaveLeftMs(now, breakTotal);
        if (breakLeft) { OwnBoxTick(air, state, breakLeft, breakTotal, 0, now); return; }
        OwnBoxTick(air, state, n ? longest[0].leftMs : 0u, n ? longest[0].totalMs : 0u, n ? longest[0].buff : 0, now);
        return;
    }
    // the counter alone (AirTimer=2): Isaac keeps breathing; our counting flag is what a vacuum
    // would be to the timer
    const bool bitSet = (breathByte & kBreathingBit) != 0;
    const bool breathing = airMode == 2 ? bitSet && !(airClock.Holding() && (state.flags & coop_buff_air::kCounting)) : bitSet;
    uint32_t buffLeft = n ? longest[0].leftMs : 0;
    // a suit that needs no air: nothing to show, so nothing is started (a running one ends as usual)
    if (!airClock.Holding() && buffLeft && air && SuitNeedsNoAir(player)) {
        if (!noAirSaid) gate::Event("buffs: air counter: the worn suit needs no air (the patient suit): no counter in it, not even in a vacuum");
        noAirSaid = true;
        buffLeft = 0;
    }
    if (!n) noAirSaid = false;
    coop_buff_air::Write w{};
    const coop_buff_air::Act act = airClock.Step(air, state, breathing, buffLeft, now, &w);
    bool quiet = false;
    if (act == coop_buff_air::Act::Release && airMode != 2 && airQuietEnd && w.setBreathing) {
        if (savedWarnAt >= 0.0f) Poke(air + kWarnAt, &savedWarnAt, 4);
        TintMeter(air, 0xFFFFFFFFu);
        quiet = QuietEnd(player, air, airClock.SavedMax() > 0.0f ? airClock.SavedMax() : state.max);
        if (!quiet) gate::Event("buffs: air counter: the quiet end could not be done; the game's own (with the recompression)");
    }
    if (airMode == 2 && (w.clearBreathing || w.setBreathing)) {
        if (!CounterAlone(air, w.clearBreathing, bitSet)) {
            InterlockedIncrement(&airWriteFaults);
            airClock.Reset();
            gate::Event("buffs: air counter: the counter could not be %s, left alone", w.clearBreathing ? "shown" : "taken down");
            return;
        }
    } else if ((w.clearBreathing || w.setBreathing) && !quiet) {
        // as a vacuum room's message does: the game starts or ends the countdown and the counter
        if (!SetHasAir(player, w.setBreathing)) {
            InterlockedIncrement(&airWriteFaults);
            // a start that did not happen leaves nothing to undo; an end that faulted is tried again by
            // hand: the bit back, so the air is not left counting
            if (w.setBreathing) {
                uint8_t b = 0;
                if (Read(player + kBreathingFlags, &b, 1)) {
                    b = static_cast<uint8_t>(b | kBreathingBit);
                    Poke(player + kBreathingFlags, &b, 1);
                }
            }
            airClock.Reset();
            gate::Event("buffs: air counter: Player::SetHasAir(%d) failed, left alone", w.setBreathing ? 1 : 0);
            return;
        }
    }
    if (w.writeLeft && !Poke(air + bot::kAirMax + 4, &w.left, 4)) {
        InterlockedIncrement(&airWriteFaults);
        gate::Event("buffs: air counter: the seconds left could not be written");
    }
    if (airClock.Holding() && air && n) {
        if (act == coop_buff_air::Act::Take) {
            savedWarnAt = -1.0f;
            float warn = 0.0f;
            if (Read(air + kWarnAt, &warn, 4) && std::isfinite(warn)) savedWarnAt = warn;
        }
        const float none = 0.0f;
        Poke(air + kWarnAt, &none, 4);   // no red, no low-air warning while it shows a buff
        if (airColour) TintMeter(air, survival_buffs::Color(longest[0].buff));
    } else if (!airClock.Holding() && savedWarnAt >= 0.0f) {
        if (air && act != coop_buff_air::Act::None) {
            Poke(air + kWarnAt, &savedWarnAt, 4);
            if (!quiet) TintMeter(air, 0xFFFFFFFFu);
        }
        savedWarnAt = -1.0f;
    }
    if (act == coop_buff_air::Act::Take) {
        airTakenAt = now;
        airShownLogged = false;
        if (InterlockedIncrement(&airTakes) <= 20)
            gate::Event("buffs: air counter shows %s: %s, %.0f s left (air max %.0f, flags were %02X)", survival_buffs::Name(longest[0].buff),
                        airMode == 2 ? "the counter alone (AirTimer=2, no vacuum)" : "SetHasAir(0) as a vacuum does",
                        w.left, state.max, state.flags);
    }
    // did the game take it up? its counter object (the probe saw it appear in a real vacuum)
    if (airClock.Holding() && !airShownLogged && now - airTakenAt >= 500) {
        uint32_t meter = 0;
        Read(air + kMeterShown, &meter, 4);
        airShownLogged = true;
        if (meter) InterlockedIncrement(&airShown);
        gate::Event("buffs: air counter: the game %s (flags %02X, left %.1f, meter object %08X)", meter ? "shows its counter" : "made no counter object",
                    state.flags, state.left, meter);
    }
    if (act == coop_buff_air::Act::Release && InterlockedIncrement(&airReleases) <= 20)
        gate::Event("buffs: air counter given back: %s, the air full (%.0f s)", quiet ? "quietly (no recompression)" : "SetHasAir(1)", w.left);
    if (act == coop_buff_air::Act::Yield && InterlockedIncrement(&airYields) <= 20)
        gate::Event("buffs: air counter: %s (flags %02X, left %.1f, breathing %d)",
                    w.setBreathing ? "stopped, SetHasAir(1) called" : "the game put the air back itself", state.flags, state.left, breathing ? 1 : 0);
}
// A wave's end (or the run's): every running power-up of this machine ends now, the usual way
// (its end notice, the Hand Cannon given back; escalation::Tick sees the round end).
volatile LONG roundEnds = 0;
void EndRound(DWORD now) {
    int ended = 0;
    AcquireSRWLockExclusive(&lock);
    for (int b = survival_buffs::kMaxAmmo; b < survival_buffs::kBuffEnd; ++b)
        if (active.On(b, now)) { active.until[b] = now - 1; ++ended; }
    ReleaseSRWLockExclusive(&lock);
    InterlockedIncrement(&roundEnds);
    if (ended) gate::Event("buffs: the wave ended: %d power-up(s) ended with it", ended);
}
// Super Kinesis on living enemies ([Buffs] SuperKinesisPull, SuperKinesisKillSmall): kinesis (the
// med pack button while aiming, the game's pad 15 for the keyboard and mouse, pad 0 for a
// controller; the bots use 12 to 14) aimed at a living enemy within SuperKinesisRange metres:
//  * a slasher: one arm comes off, a blade to grab; an exploder: both arms, the sac drops;
//  * a pack member or a crawler: it dies.
//  * 0.1.3.296 (the user: "when super kenisis grabs a living enemy, kill the enemy"): since the press took
//  a part of it, the enemy it took from dies as well ([Buffs] SuperKinesisKillGrabbed); 0 = its limb pulls
//  only, as before.
// The cut is the game's own (26.11., from the code): the DismemberableHealthComponent's
// 0x00F7CE50 thiscall(component, joint index, 0), as its own message handler 0x00F843B0 cuts the
// zones of a mask, the joint index of a zone from the ragdoll's 0x00B961A0 thiscall(ragdoll, zone, 2)
// (-1 when the body has no such zone). Zones: 1 and 2 the arms (bot_sense).
namespace superk {
bool pull = true, killSmall = true, killGrabbed = true;   // killGrabbed: 0.1.3.296 ([Buffs] SuperKinesisKillGrabbed)
volatile LONG pressLines = 0;
// The stagger after a pull ([Buffs] SuperKinesisStaggerMs): the enemy's animation playback (actor
// +0x194 -> view inner, +0x134 its speed, which its moves follow; the variant runtime's and
// Twitchy's lever) down to 15 % for that long, then back by the same factor unless the game wrote
// its own speed meanwhile. A stand-in: the game's own knockdown is a state of the enemy's AI
// (DeadSpaceNPCKnockdownSM) not reached from here yet.
DWORD staggerMs = 0;   // 26.11.: on, it looked like the game lagging: off unless asked
constexpr float kStaggerFactor = 0.15f;
struct Stall { uint32_t actor, vtable; float written; DWORD until; };
Stall stalls[8]{};
volatile LONG staggered = 0;
bool SpeedAt(uint32_t actor, uint32_t& at) {
    uint32_t inner = 0;
    if (!Read(actor + 0x194, &inner, 4) || inner < 0x10000) return false;
    at = inner + 0x134;
    return true;
}
void Stagger(uint32_t actor, DWORD now) {
    uint32_t at = 0, vtable = 0;
    float speed = 0.0f;
    if (!staggerMs || !SpeedAt(actor, at) || !Read(at, &speed, 4) || !(speed > 0.05f) || !std::isfinite(speed) || !Read(actor, &vtable, 4)) return;
    for (const Stall& s : stalls) if (s.actor == actor) return;   // already stalled
    for (Stall& s : stalls) {
        if (s.actor) continue;
        const float slow = speed * kStaggerFactor;
        if (!WriteBytes(at, &slow, 4)) return;
        s = Stall{actor, vtable, slow, now + staggerMs};
        InterlockedIncrement(&staggered);
        return;
    }
}
void StallTick(DWORD now) {
    for (Stall& s : stalls) {
        if (!s.actor || static_cast<LONG>(now - s.until) < 0) continue;
        uint32_t at = 0, vtable = 0;
        float speed = 0.0f;
        if (Read(s.actor, &vtable, 4) && vtable == s.vtable && SpeedAt(s.actor, at) && Read(at, &speed, 4) && speed == s.written) {
            const float back = speed / kStaggerFactor;
            WriteBytes(at, &back, 4);
        }
        s = Stall{};
    }
}
float range = 100.0f;   // 0.1.3.261 (the user: "SK should have 100m range")
coop_shop::Edge press;
struct Cut { uint32_t entity; unsigned mask; };
Cut cuts[16]{};
unsigned cutAt = 0;
volatile LONG presses = 0, armsCut = 0, killed = 0, missed = 0, faults = 0, lines = 0, sacJointCuts = 0;
constexpr uint32_t kZoneOfJointRva = 0x7961A0, kCutJointRva = 0xB7CE50;
constexpr uint16_t kAimBit = 0x0100, kMedpackBit = 0x0080;
// This Isaac's own pad record (his controller index, Player +0x41C: 15 the keyboard and mouse).
uint32_t OwnSlot() {
    const uint32_t me = LocalCampaignPlayer();
    uint32_t dm = 0, controller = ~0u;
    if (!me || !Read(me + 0x41C, &controller, 4) || controller >= 16 || !Read(base + bot::kDeviceManagerRva, &dm, 4) || !dm) return 0;
    return dm + bot::kPadBase + controller * bot::kPadSize;
}
uint16_t Buttons() {
    uint16_t b = 0;
    const uint32_t slot = OwnSlot();
    if (slot) Read(slot + 0x10, &b, 2);
    return b;
}
// The grab after a kill (26.11.: a pack member died but stayed on the floor: the press was spent
// on the living one): 0.3 s later, kinesis pressed again for him on his pad, the way the cutscene
// leader's input goes in (OnInputFilter, before the game reads the pads): a frame without it, two
// with it (aim held), the game's own grab takes the body in the aim.
// 26.11. (2): bodies were not always taken: now 0.45 s after the kill (the body has to fall first),
// two frames without the button, three with it, and if no grab of his followed (tk::grabs) within
// 0.3 s, up to two tries more.
DWORD regrabAt = 0;
DWORD grabDelayMs = 300;   // 0.1.3.278: [Buffs] SuperKinesisGrabDelayMs, the kill to the grab after it
int regrabStep = 0, regrabTries = 0;
LONG regrabGrabsBefore = 0;
uint32_t regrabBody = 0, lastGrabbed = 0;   // the body killed; what the last grab of his took (SeeGrab)
volatile LONG regrabs = 0, regrabTaken = 0, regrabOther = 0;
coop_bot::Vec3 regrabWhere{};
bool regrabPart = false;   // the grab after a pull: a cut part (blade, sac, tail), not a body (27.11. (5))
int zoneCheat = -1;   // the debug menu's "Super Kinesis zone" row: the zone every press rips (-1: the kind's own)
bool regrabHasPoint = false;   // 27.11. (7): the cut joint: the part's grab aims there, not at the chest
coop_bot::Vec3 regrabPoint{};
void StartRegrab(DWORD now, uint32_t body, bool part);
void StartRegrab(DWORD now, uint32_t body) { StartRegrab(now, body, false); }
void StartRegrab(DWORD now, uint32_t body, bool part) {
    regrabPart = part;
    regrabHasPoint = false;
    regrabBody = body;
    bot_sense::Pos(body, regrabWhere);
    regrabAt = now + grabDelayMs;   // 27.11. (6): 0.3 s; 0.1.3.278 (the user): [Buffs] SuperKinesisGrabDelayMs
    regrabStep = 1;
    regrabTries = 0;
    regrabGrabsBefore = InterlockedCompareExchange(&tk::grabs, 0, 0);
}
// The grab after the kill aims at the body (bot::humanTkRedirect, 27.11. (3)): while it runs, this
// Isaac's kinesis attack casts at the body's chest (or where it died), wherever the crosshair is,
// as a bot's kinesis aims (bot::CenterPointSwap). Before, the cast went down the crosshair and took
// whatever lay there ("took something else ... 8.1 m from where it died").
volatile LONG regrabAimed = 0;
bool JointWorld(uint32_t entity, int joint, coop_bot::Vec3& out);   // below: a ragdoll joint's world position
// 28.11.: ExecuteAttack (0x008A48A0) pulls the aim point back to Isaac's kinesis range (player
// +0xBCC, what kinesis upgrades raise) before it casts: a crawler killed 14 to 17 m away was never
// taken ("no grab after the kill", the pick had it). While the grab after a kill runs, the range
// reaches 2 m past the body; it is put back when that grab ends (ReachTick).
constexpr uint32_t kTkRange = 0xBCC;
uint32_t reachPlayer = 0;
float reachSaved = 0.0f;
volatile LONG reachStretches = 0;
void StretchReach(void* sm, const coop_bot::Vec3& target) {
    uint32_t player = 0;
    float range = 0.0f;
    coop_bot::Vec3 me{};
    if (!Read(reinterpret_cast<uintptr_t>(sm) + 0x50, &player, 4) || !player || !Read(player + kTkRange, &range, 4) || !std::isfinite(range) || !bot_sense::Pos(player, me)) return;
    const float want = coop_bot::Distance(me, target) + 2.0f;
    if (want <= range) return;
    if (reachPlayer != player) { reachPlayer = player; reachSaved = range; }
    WriteBytes(player + kTkRange, &want, 4);
    if (InterlockedIncrement(&reachStretches) <= 20) gate::Event("super kinesis: kinesis reach %.1f -> %.1f m for the grab after the kill", reachSaved, want);
}
void ReachTick() {
    if (regrabStep || !reachPlayer) return;
    float now = 0.0f;
    if (Read(reachPlayer + kTkRange, &now, 4) && now > reachSaved) WriteBytes(reachPlayer + kTkRange, &reachSaved, 4);
    reachPlayer = 0;
}
bool RegrabAim(void* sm, coop_bot::Vec3& to) {
    // only the grab's own presses (steps 3 to 5: kinesis held by the mod), never one of the player's
    // own (27.11. (6): "kinesis sometimes goes in a different direction than where I'm pointing")
    if (regrabStep < 3 || !regrabBody) return false;
    uint32_t owner = 0;
    const uint32_t me = LocalCampaignPlayer();
    if (!me || !Read(reinterpret_cast<uintptr_t>(sm) + tk::kSmOwner, &owner, 4) || (owner != me && owner != LocalSlotZeroEntity())) return false;
    coop_bot::Vec3 at{};
    // 28.11. (4): a dead crawler's own position lags behind its ragdoll ("took something else, 9.3 m
    // from where it died"): the middle of its body parts when it has them
    {
        uint32_t bvt = 0;
        if (!regrabPart && Read(regrabBody, &bvt, 4) && bot_sense::KindOf(bvt) == coop_bot::EnemyKind::TubeBeetle) {
            coop_bot::Vec3 sum{}, part{};
            int parts = 0;
            for (int j = 0; j < 16; ++j)
                if (JointWorld(regrabBody, j, part)) { sum = coop_bot::Add(sum, part); ++parts; }
            coop_bot::Vec3 ownPos{};
            const bool ownOk = bot_sense::Pos(regrabBody, ownPos);
            if (parts || ownOk) {
                coop_bot::Vec3 body = parts ? coop_bot::Scale(sum, 1.0f / static_cast<float>(parts)) : ownPos;
                // a living crawler's parts may lag far behind it: its own position when they disagree
                if (ownOk && coop_bot::Distance(ownPos, body) > 2.0f) body = {ownPos.x, ownPos.y + 0.2f, ownPos.z};
                StretchReach(sm, body);
                to = {body.x, body.y + 0.1f, body.z};
                static volatile LONG bodyAims = 0;
                coop_bot::Vec3 own{};
                if (InterlockedIncrement(&bodyAims) <= 10)
                    gate::Event("super kinesis: the grab aims at the crawler's body (%.1f %.1f %.1f), %.1f m from its own position", body.x, body.y, body.z,
                                bot_sense::Pos(regrabBody, own) ? coop_bot::Distance(own, body) : -1.0f);
                InterlockedIncrement(&regrabAimed);
                return true;
            }
        }
    }
    StretchReach(sm, regrabPart && regrabHasPoint ? regrabPoint : (bot_sense::Pos(regrabBody, at) ? at : regrabWhere));
    if (regrabPart && regrabHasPoint) {
        // the cut part falls from its joint: a little lower on each later try
        to = {regrabPoint.x, regrabPoint.y - 0.25f * static_cast<float>(regrabTries), regrabPoint.z};
        InterlockedIncrement(&regrabAimed);
        return true;
    }
    if (!bot_sense::Pos(regrabBody, at)) at = regrabWhere;
    to = {at.x, at.y + 0.3f, at.z};
    InterlockedIncrement(&regrabAimed);
    return true;
}
void FilterLiveButtons();
void InputFilter() {
    FilterLiveButtons();
    if (!regrabStep || static_cast<LONG>(GetTickCount() - regrabAt) < 0) return;
    if (InterlockedCompareExchange(&tk::grabs, 0, 0) != regrabGrabsBefore) {
        regrabStep = 0;
        // the body, or what it became (a dead one may be a new object where it fell): within 2 m
        coop_bot::Vec3 at{};
        uint32_t vt = 0;
        const float away = bot_sense::Pos(lastGrabbed, at) ? coop_bot::Distance(at, regrabWhere) : -1.0f;
        Read(lastGrabbed, &vt, 4);
        const bool body = lastGrabbed == regrabBody || (away >= 0.0f && away < 2.0f);
        InterlockedIncrement(body ? &regrabTaken : &regrabOther);
        if (InterlockedIncrement(&pressLines) <= 300)
            gate::Event("super kinesis: the grab after the kill took %s (%08X class %08X, %.1f m from where %08X died) on try %d", body ? "the body" : "something else",
                        lastGrabbed, vt - static_cast<uint32_t>(base), away, regrabBody, regrabTries + 1);
        return;
    }
    const uint32_t slot = OwnSlot();
    uint16_t b = 0;
    if (!slot || !Read(slot + 0x10, &b, 2)) { regrabStep = 0; return; }
    b = regrabStep <= 2 ? static_cast<uint16_t>(b & ~kMedpackBit) : static_cast<uint16_t>(b | kMedpackBit | kAimBit);
    WriteBytes(slot + 0x10, &b, 2);
    if (++regrabStep > 5) {
        InterlockedIncrement(&regrabs);
        // 0.226 (the user: "if no grab follows, it tries again after another 0.3 s: disable that"): one try
        // only (before: up to two more, 0.3 s apart, where the grab can be seen)
        regrabStep = 0;
        if (InterlockedIncrement(&pressLines) <= 300) gate::Event("super kinesis: no grab after the kill of %08X (one try)", regrabBody);
    }
}
unsigned& MaskOf(uint32_t entity) {
    for (Cut& c : cuts) if (c.entity == entity) return c.mask;
    Cut& c = cuts[cutAt++ % 16];
    c = Cut{entity, 0};
    return c.mask;
}
// The ragdoll joint of a zone (-1: none).
__declspec(noinline) int JointOf(uint32_t entity, uint32_t zone) {
    uint32_t vtable = 0, ragdollAt = 0, healthAt = 0;
    if (!Read(entity, &vtable, 4) || !bot_sense::ComponentOffsets(entity, vtable, ragdollAt, healthAt)) return -1;
    const uint32_t ragdoll = bot_sense::ComponentAt(entity, ragdollAt, bot_sense::kRagdollVtableRva);
    if (!ragdoll) return -1;
    __try {
        return reinterpret_cast<int(__thiscall*)(uint32_t, uint32_t, uint32_t)>(base + kZoneOfJointRva)(ragdoll, zone, 2);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}
// Whether the body has this zone still to cut (its joint, and its health above 0).
__declspec(noinline) bool HasZone(uint32_t entity, uint32_t zone) {
    uint32_t vtable = 0, ragdollAt = 0, healthAt = 0;
    if (!Read(entity, &vtable, 4) || !bot_sense::ComponentOffsets(entity, vtable, ragdollAt, healthAt)) return false;
    const uint32_t ragdoll = bot_sense::ComponentAt(entity, ragdollAt, bot_sense::kRagdollVtableRva);
    const uint32_t health = bot_sense::ComponentAt(entity, healthAt, hits::kDismemberableVtableRva);
    float zh = 0.0f;
    if (!ragdoll || !health || !Read(health + 0x1F8 + zone * 4, &zh, 4) || !(zh > 0.0f)) return false;
    __try {
        return reinterpret_cast<int(__thiscall*)(uint32_t, uint32_t, uint32_t)>(base + kZoneOfJointRva)(ragdoll, zone, 2) >= 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
__declspec(noinline) bool CutZone(uint32_t entity, uint32_t zone) {
    uint32_t vtable = 0, ragdollAt = 0, healthAt = 0;
    if (!Read(entity, &vtable, 4) || !bot_sense::ComponentOffsets(entity, vtable, ragdollAt, healthAt)) return false;
    const uint32_t ragdoll = bot_sense::ComponentAt(entity, ragdollAt, bot_sense::kRagdollVtableRva);
    const uint32_t health = bot_sense::ComponentAt(entity, healthAt, hits::kDismemberableVtableRva);
    if (!ragdoll || !health) return false;
    __try {
        const int joint = reinterpret_cast<int(__thiscall*)(uint32_t, uint32_t, uint32_t)>(base + kZoneOfJointRva)(ragdoll, zone, 2);
        if (joint < 0) return false;
        reinterpret_cast<void(__thiscall*)(uint32_t, int, uint32_t)>(base + kCutJointRva)(health, joint, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
        return false;
    }
}
// 27.11. (7): the ragdoll's joints read straight from its maps: where a joint is (its Havok body),
// and which joints carry a zone (ZoneOfJoint gives one joint per zone, and none for an exploder's
// sac, zone 6: "zones 5 to 9 cut nothing")
__declspec(noinline) bool JointWorld(uint32_t entity, int joint, coop_bot::Vec3& out) {
    uint32_t vtable = 0, ragdollAt = 0, healthAt = 0, maps = 0, count = 0, body = 0;
    float t[3]{};
    if (joint < 0 || !Read(entity, &vtable, 4) || !bot_sense::ComponentOffsets(entity, vtable, ragdollAt, healthAt)) return false;
    const uint32_t ragdoll = bot_sense::ComponentAt(entity, ragdollAt, bot_sense::kRagdollVtableRva);
    if (!ragdoll || !Read(ragdoll + bot_sense::kJointMaps, &maps, 4) || !maps || !Read(ragdoll + bot_sense::kJointMapCount, &count, 4) ||
        static_cast<uint32_t>(joint) >= count || count > bot_sense::kMaxJoints)
        return false;
    if (!Read(maps + joint * bot_sense::kJointMapSize + bot_sense::kJointBody, &body, 4) || !body || !Read(body + bot_sense::kBodyFrame + 0x30, t, sizeof(t))) return false;
    if (!std::isfinite(t[0]) || !std::isfinite(t[1]) || !std::isfinite(t[2])) return false;
    out = {t[0], t[1], t[2]};
    return true;
}
// The joints of a zone (up to max); with dump, every joint's zone and parent go to the log once.
__declspec(noinline) int JointsOfZone(uint32_t entity, uint32_t zone, int* out, int max, const char* dumpAs) {
    uint32_t vtable = 0, ragdollAt = 0, healthAt = 0, maps = 0, count = 0;
    if (!Read(entity, &vtable, 4) || !bot_sense::ComponentOffsets(entity, vtable, ragdollAt, healthAt)) return 0;
    const uint32_t ragdoll = bot_sense::ComponentAt(entity, ragdollAt, bot_sense::kRagdollVtableRva);
    if (!ragdoll || !Read(ragdoll + bot_sense::kJointMaps, &maps, 4) || !maps || !Read(ragdoll + bot_sense::kJointMapCount, &count, 4) || !count ||
        count > bot_sense::kMaxJoints)
        return 0;
    int n = 0;
    char text[600];
    size_t used = dumpAs ? static_cast<size_t>(std::snprintf(text, sizeof(text), "super kinesis: %s %08X joints (joint:zone/parent):", dumpAs, entity)) : 0;
    for (uint32_t j = 0; j < count; ++j) {
        uint32_t z = 0;
        int32_t parent = -1;
        if (!Read(maps + j * bot_sense::kJointMapSize + bot_sense::kJointZone, &z, 4)) continue;
        Read(maps + j * bot_sense::kJointMapSize + bot_sense::kJointParent, &parent, 4);
        if (z == zone && n < max) out[n++] = static_cast<int>(j);
        if (dumpAs && used < sizeof(text)) used += static_cast<size_t>(std::snprintf(text + used, sizeof(text) - used, " %u:%u/%d", j, z, parent));
    }
    if (dumpAs) gate::Event("%s", text);
    return n;
}
__declspec(noinline) bool CutJoint(uint32_t entity, int joint) {
    uint32_t vtable = 0, ragdollAt = 0, healthAt = 0;
    if (joint < 0 || !Read(entity, &vtable, 4) || !bot_sense::ComponentOffsets(entity, vtable, ragdollAt, healthAt)) return false;
    const uint32_t health = bot_sense::ComponentAt(entity, healthAt, hits::kDismemberableVtableRva);
    if (!health) return false;
    __try {
        reinterpret_cast<void(__thiscall*)(uint32_t, int, uint32_t)>(base + kCutJointRva)(health, joint, 0);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
        return false;
    }
}
const char* KindName(coop_bot::EnemyKind k) {
    using coop_bot::EnemyKind;
    switch (k) {
    case EnemyKind::Slasher: return "slasher";
    case EnemyKind::Pack: return "pack member";
    case EnemyKind::TubeBeetle: return "crawler";
    case EnemyKind::Exploder: return "exploder";
    case EnemyKind::Leaper: return "leaper";
    case EnemyKind::Puker: return "puker";
    case EnemyKind::DividerCore: return "Divider";
    case EnemyKind::DividerPart: return "Divider part";
    case EnemyKind::Stalker: return "stalker";
    case EnemyKind::Lurker: return "lurker";
    case EnemyKind::Brute: return "brute";
    default: return "other";
    }
}
const char* nearestKind = "none";
const char* nearestWhy = "";
float nearestAngle = 1e9f, nearestDistance = 0.0f;
// Every known enemy within 25 m of a press, the three nearest the aim (26.11.: in a POP! wave 55
// presses found nothing and the lines had run out on the slashers): kind, distance, angle off the
// aim, the cone it needed, health, and what ruled it out.
struct Candidate { const char* kind; float distance, angle, cone, health; const char* why; uint32_t entity; };
Candidate cands[3]{};
int candCount = 0;
void Consider(const Candidate& c) {
    int at = 2;
    if (candCount < 3) at = candCount++;
    else if (c.angle >= cands[2].angle) return;
    cands[at] = c;
    for (int i = at; i > 0 && cands[i].angle < cands[i - 1].angle; --i) std::swap(cands[i], cands[i - 1]);
}
// The pull as a hit (26.11.: a limb shot off staggers its owner, a cut alone did not): the latest
// gun hit's DamageData (hitmsg) copied, its pointers into itself moved along, aimed at the zone's
// joint with just enough damage to take the zone off (its health at the component's +0x1F8 + one),
// marked as a kinesis throw by this Isaac; then the way the game takes a hit (NPC::HandleMessage,
// 0x00EE0D9A): the enemy's +0x20C (will it take it), the health component's gate +0x2C (the
// damage; the zone comes off), the enemy's +0x210 (its reaction: the stagger). False when there
// is no template yet, the zone is gone already or the hit was refused: the cut instead.
bool pullByHit = true;
bool pullFullHit = true;   // 0.215: [Buffs] SuperKinesisPullFullHit
volatile LONG hitPulls = 0, hitRefused = 0, hitFaults = 0;
uint32_t lastPullVictim = 0;   // the stats count a pull's hit as kinesis (killstats)
float pullDamage = 25.0f;   // [Buffs] SuperKinesisPullDamage (the floor of a tear's damage now)
// [Buffs] SuperKinesisTearPercent (28.11., the user's choice): a tear hurts the body by this share of
// the torn limb's own health (a slasher's arm 10, a pregnant's or an enhanced one's far more), never
// below SuperKinesisPullDamage's floor of 1 and never the last point of health (but a pack member's)
unsigned tearPercent = 100;
volatile LONG tearTopUps = 0;
// The body down by `amount` (at least 1 left unless lethal), when the game's hit did less: what the
// game took is kept, the rest written (the zone's damage went into the limb alone on some kinds).
void TearBodyDamage(uint32_t entity, float before, float amount, bool lethal) {
    const uint32_t hc = hits::FindHealthComponent(entity);
    float now = 0.0f;
    if (!hc || !Read(hc + hits::kHealthCurrent, &now, 4) || !(now > 0.0f) || !(before > 0.0f)) return;
    const float want = lethal ? before - amount : std::max(1.0f, before - amount);
    if (now <= want + 0.5f) return;
    if (hits::CallSetHealth(hc, want > 0.0f ? want : 0.0f)) InterlockedIncrement(&tearTopUps);
}
float ZoneHealthOf(uint32_t entity, uint32_t zone) {
    uint32_t vtable = 0, ragdollAt = 0, healthAt = 0;
    float zh = 0.0f;
    if (!Read(entity, &vtable, 4) || !bot_sense::ComponentOffsets(entity, vtable, ragdollAt, healthAt)) return 0.0f;
    const uint32_t health = bot_sense::ComponentAt(entity, healthAt, hits::kDismemberableVtableRva);
    return health && zone <= 10 && Read(health + 0x1F8 + zone * 4, &zh, 4) && std::isfinite(zh) ? zh : 0.0f;
}
bool pullLethal = false;    // HitZone: this hit kills (a pack member's tear, 28.11.)
uint32_t pullExtraFlags = 0;   // 0.225: OR'd into the hit's +0x54 (a Divider leg: 0x200, its death split)
DWORD lastPullAt = 0;
alignas(16) unsigned char hitDd[hitmsg::kTemplateBytes];
// 0.217 (the user: "still no stagger"): the rest of the game's own hit (NPC::HandleMessage from
// 0x00EE0DC1, read in the image dump 29.11.): the reaction +0x210 unless +0x290 bit 12 (then that bit
// cleared); then, alive (+0x5C's 0x007E1130 false) and not in a state vt+0x200 / 0x0074D420 refuses,
// and the hit not flagged +0x54 bit 30: 0x00ECAF60, the hit reaction (its reaction controller
// +0x310 and the health component's +0x34: the stagger, which the pull never reached); else vt+0x214.
constexpr uint32_t kNpcDeadRva = 0x3E1130, kNpcBusyRva = 0x34D420, kNpcHitReactRva = 0xACAF60;
const unsigned char kNpcDeadHead[] = {0x8B, 0x41, 0x0C, 0x85, 0xC0, 0x74, 0x13};
const unsigned char kNpcBusyHead[] = {0x8B, 0x89, 0x94, 0x01, 0x00, 0x00, 0x32, 0xC0};
const unsigned char kNpcHitReactHead[] = {0x53, 0x56, 0x8B, 0xF1, 0x57, 0x85, 0xF6, 0x74, 0x11};
int hitReactOk = -1;   // the three functions as this build has them (checked once)
volatile LONG hitReacts = 0, hitReactOther = 0;
bool HitReactOk() {
    if (hitReactOk < 0) {
        unsigned char a[sizeof(kNpcDeadHead)]{}, b[sizeof(kNpcBusyHead)]{}, c[sizeof(kNpcHitReactHead)]{};
        hitReactOk = Read(base + kNpcDeadRva, a, sizeof(a)) && !std::memcmp(a, kNpcDeadHead, sizeof(a)) && Read(base + kNpcBusyRva, b, sizeof(b)) &&
                             !std::memcmp(b, kNpcBusyHead, sizeof(b)) && Read(base + kNpcHitReactRva, c, sizeof(c)) && !std::memcmp(c, kNpcHitReactHead, sizeof(c))
                         ? 1
                         : 0;
        gate::Event("super kinesis: the game's hit reaction (0x00ECAF60) %s", hitReactOk ? "found: a pull ends as a gun hit does" : "does NOT match this build: pulls stay without it");
    }
    return hitReactOk == 1;
}
__declspec(noinline) int CallHit(uint32_t npc, uint32_t component, uint32_t dd) {
    __try {
        uint32_t nv = 0, cv = 0, fTake = 0, fGate = 0, fReact = 0;
        if (!Read(npc, &nv, 4) || !Read(component, &cv, 4) || !Read(nv + 0x20C, &fTake, 4) || !Read(cv + 0x2C, &fGate, 4) || !Read(nv + 0x210, &fReact, 4)) return -1;
        if (!reinterpret_cast<bool(__thiscall*)(uint32_t, uint32_t)>(fTake)(npc, dd)) return 0;
        if (!reinterpret_cast<bool(__thiscall*)(uint32_t, uint32_t)>(fGate)(component, dd)) return 0;
        uint16_t flags290 = 0;
        Read(npc + 0x290, &flags290, 2);
        if (HitReactOk() && (flags290 & 0x1000)) {
            flags290 = static_cast<uint16_t>(flags290 & 0xEFFF);
            WriteBytes(npc + 0x290, &flags290, 2);
        } else {
            reinterpret_cast<void(__thiscall*)(uint32_t, uint32_t)>(fReact)(npc, dd);
        }
        if (HitReactOk()) {
            uint32_t f200 = 0, f214 = 0, ddFlags = 0;
            Read(nv + 0x200, &f200, 4);
            Read(nv + 0x214, &f214, 4);
            Read(dd + 0x54, &ddFlags, 4);
            const bool dead = reinterpret_cast<bool(__thiscall*)(uint32_t)>(base + kNpcDeadRva)(npc + 0x5C);
            bool other = dead;
            if (!other && f200 && reinterpret_cast<bool(__thiscall*)(uint32_t)>(f200)(npc)) other = reinterpret_cast<bool(__thiscall*)(uint32_t)>(base + kNpcBusyRva)(npc);
            if (!other && (ddFlags & 0x40000000u)) other = true;
            if (!other) {
                reinterpret_cast<void(__thiscall*)(uint32_t, uint32_t)>(base + kNpcHitReactRva)(npc, dd);
                InterlockedIncrement(&hitReacts);
            } else if (f214) {
                reinterpret_cast<void(__thiscall*)(uint32_t, uint32_t)>(f214)(npc, dd);
                InterlockedIncrement(&hitReactOther);
            }
        }
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -2;
    }
}
bool HitZone(uint32_t entity, uint32_t zone, uint32_t me) {
    if (!pullByHit || zone > 9) return false;   // 0.224: the built-in template without a gun hit
    uint32_t vtable = 0, ragdollAt = 0, healthAt = 0;
    if (!Read(entity, &vtable, 4) || !bot_sense::ComponentOffsets(entity, vtable, ragdollAt, healthAt)) return false;
    const uint32_t ragdoll = bot_sense::ComponentAt(entity, ragdollAt, bot_sense::kRagdollVtableRva);
    const uint32_t health = bot_sense::ComponentAt(entity, healthAt, hits::kDismemberableVtableRva);
    float zoneHealth = 0.0f;
    if (!ragdoll || !health || !Read(health + 0x1F8 + zone * 4, &zoneHealth, 4) || !(zoneHealth > 0.0f) || !std::isfinite(zoneHealth)) return false;
    int joint = -1;
    __try {
        joint = reinterpret_cast<int(__thiscall*)(uint32_t, uint32_t, uint32_t)>(base + kZoneOfJointRva)(ragdoll, zone, 2);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        joint = -1;
    }
    if (joint < 0) return false;
    // 26.11. (3): a full copy of the template carried its gun (+0x84) and stale pointers, and marked as
    // his kinesis it made the game build him a new kinesis machine at every pull (42 in a session),
    // after which kinesis found nothing. Now a clean one: the class, the type and flag words and the
    // direction from the template, everything else zero but what is set below.
    std::memset(hitDd, 0, sizeof(hitDd));
    const uint32_t to = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(hitDd));
    for (uint32_t o : {0x00u, 0x54u, 0x5Cu, 0x60u, 0x64u, 0x68u, 0x6Cu, 0x70u, 0x74u, 0x78u, 0x90u}) std::memcpy(hitDd + o, hitmsg::Template() + o, 4);
    // 0.215 (the user: "limbs being pulled from enemies still does not stagger them"; staggered=0 in
    // every log): a gun shot that takes a limb off staggers, this hit took it off without. Every
    // plain word of the gun hit now (SuperKinesisPullFullHit): not a pointer (a readable address, its
    // gun +0x84 and the pointers into itself among them, the kinesis trouble of 26.11.), not what is
    // set below. Logged once: which words came and which were left out.
    if (pullFullHit && hitmsg::haveTemplate) {
        static bool told = false;
        char kept[0x100 / 4 + 1]{};
        for (uint32_t o = 4; o < hitmsg::kTemplateBytes; o += 4) {
            uint32_t v = 0, probe = 0;
            std::memcpy(&v, hitmsg::Template() + o, 4);
            const bool setBelow = (o >= 0x40 && o <= 0x4C) || o == 0x50 || o == 0x58 || o == 0x80 || o == 0x84 || o == 0x94;
            const bool pointer = v >= 0x10000 && Read(v, &probe, 4);
            kept[o / 4] = setBelow ? 's' : pointer ? 'p' : v ? 'c' : '0';
            if (!setBelow && !pointer) std::memcpy(hitDd + o, &v, 4);
        }
        kept[0] = 'v';
        if (!told) {
            told = true;
            gate::Event("super kinesis: pull hit template (v class, c copied, 0 zero, p pointer left out, s set by the pull): %s", kept);
            for (int row = 0; row < 0x100 / 4; row += 8) {
                const uint32_t* w = reinterpret_cast<const uint32_t*>(hitmsg::tmpl) + row;
                gate::Event("    pull hit template +%02X %08X %08X %08X %08X %08X %08X %08X %08X", row * 4, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
            }
        }
    }
    coop_bot::Vec3 at{};
    bot_sense::Pos(entity, at);
    const float where[3] = {at.x, at.y + 1.2f, at.z};
    // the zone's health down to almost nothing first, then a hit of 1 (26.11.: a hit worth the zone's
    // health came off the body too, and a pull sometimes killed an unhurt enemy outright); the Super
    // Kinesis factor is laid on kinesis hits at the gate, so this much arrives as 1
    const float sliver = 0.01f;
    WriteBytes(health + 0x1F8 + zone * 4, &sliver, 4);
    // 26.11. (5): a hit of 1 cut the limb but staggered nobody: [Buffs] SuperKinesisPullDamage, never the
    // whole of what the body has left
    float bodyHealth = 0.0f;
    const uint32_t bodyHc = hits::FindHealthComponent(entity);
    if (!bodyHc || !Read(bodyHc + hits::kHealthCurrent, &bodyHealth, 4)) bodyHealth = 0.0f;
    // 28.11.: the torn limb's own health decides (SuperKinesisTearPercent of it)
    float amount = std::max(1.0f, zoneHealth * static_cast<float>(tearPercent) / 100.0f);
    if (bodyHealth > 2.0f && amount > bodyHealth - 1.0f) amount = bodyHealth - 1.0f;
    if (amount < 1.0f) amount = 1.0f;
    // 28.11.: a pack member's tear kills it by its own damage (the user: "have the sever damage kill
    // them"): the hit worth more than it has left (the Super Kinesis factor comes on top at the gate)
    if (pullLethal) amount = std::max(pullDamage, bodyHealth + 5.0f);
    if (pullExtraFlags) { uint32_t fl = 0; std::memcpy(&fl, hitDd + 0x54, 4); fl |= pullExtraFlags; std::memcpy(hitDd + 0x54, &fl, 4); }
    const uint32_t attacker = me + 0x10, inflictor = 0x2u, part = static_cast<uint32_t>(joint);   // RANGED: not his kinesis (see above)
    lastPullVictim = entity;
    lastPullAt = GetTickCount();
    std::memcpy(hitDd + 0x40, where, 12);
    std::memcpy(hitDd + 0x50, &amount, 4);
    std::memcpy(hitDd + 0x58, &part, 4);
    std::memcpy(hitDd + 0x80, &attacker, 4);
    std::memcpy(hitDd + 0x94, &inflictor, 4);
    tearHitNow = true;
    const int r = CallHit(entity, health, to);
    tearHitNow = false;
    if (r == 1) TearBodyDamage(entity, bodyHealth, amount, pullLethal);
    float after = zoneHealth;
    Read(health + 0x1F8 + zone * 4, &after, 4);
    if (r != 1 && after == sliver) WriteBytes(health + 0x1F8 + zone * 4, &zoneHealth, 4);   // refused: the zone as it was
    if (r == 1) InterlockedIncrement(&hitPulls);
    else if (r < 0) InterlockedIncrement(&hitFaults);
    else InterlockedIncrement(&hitRefused);
    if (InterlockedIncrement(&pressLines) <= 300)
        gate::Event("super kinesis: zone %u (joint %d) hit: %s, zone health %.1f -> %.1f", zone, joint, r == 1 ? "taken" : r == 0 ? "refused" : "FAULT", zoneHealth, after);
    if (r == -2) pullByHit = false;   // a fault: the cut from now on
    return r == 1 && !(after > 0.0f);
}
// A Super Kinesis throw's kill: every zone of the body off but the torso, the game's own cut
// (head, arms, legs, tails and sacs), so the body comes apart.
volatile LONG bursts = 0;
void Burst(uint32_t victim) {
    uint32_t vt = 0;
    if (!victim || !Read(victim, &vt, 4)) return;
    // 26.11. (5): the burst of an exploder cut its sac off, the sac blew, and the game crashed in Isaac's
    // aim on the gone body: only the ones that do not blow up, nothing big
    using coop_bot::EnemyKind;
    const EnemyKind k = bot_sense::KindOf(vt);
    if (k != EnemyKind::Slasher && k != EnemyKind::Pack && k != EnemyKind::Leaper && k != EnemyKind::Lurker && k != EnemyKind::Puker && k != EnemyKind::Stalker &&
        k != EnemyKind::Infector)
        return;
    int cut = 0;
    for (uint32_t zone = 0; zone <= 9; ++zone) if (CutZone(victim, zone)) ++cut;
    if (cut) InterlockedIncrement(&bursts);
    if (InterlockedIncrement(&pressLines) <= 300) gate::Event("super kinesis: a throw's kill burst %08X: %d part(s) off", victim, cut);
}
// The throws under Super Kinesis go as fast as the impaling ones (26.11.): an object's launch power is
// its type's TKLaunchPower (its attributes, entity +0xC, at +0x444; 50 unless its data says more:
// the blades and spikes that impale say more). Every object this Isaac grabs shows its power; the
// highest seen is the impaling one. A throw under Super Kinesis goes at least at that power (or
// [Buffs] SuperKinesisLaunchPower, whichever is more): the type's value raised for the launch and
// put back right after it (every object of the type shares it).
float learnedPower = 0.0f, minLaunchPower = 150.0f;
uint32_t boostedAttrs = 0;
float boostedFrom = 0.0f;
volatile LONG launchBoosts = 0;
bool LaunchPowerOf(uint32_t sm, uint32_t& attrs, float& power, uint32_t& entity) {
    uint32_t handle = 0;
    attrs = 0;
    entity = 0;
    if (!Read(sm + 0x104, &handle, 4) || handle < 0x10010) return false;
    entity = handle - 0x10;
    if (!Read(entity + 0xC, &attrs, 4) || attrs < 0x10000 || !Read(attrs + 0x444, &power, 4)) return false;
    return std::isfinite(power) && power > 0.0f && power < 100000.0f;
}
namespace pickcfg { bool grabLiving = true; }   // [Buffs] SuperKinesisGrabLiving (read in pick::Install)
bool GrabLivingOn() { return pickcfg::grabLiving; }
void SeeGrab(uint32_t sm) {
    uint32_t attrs = 0, entity = 0, vt = 0;
    float power = 0.0f;
    const bool known = LaunchPowerOf(sm, attrs, power, entity);
    lastGrabbed = entity;
    if (!known || power <= learnedPower) return;
    learnedPower = power;
    Read(entity, &vt, 4);
    if (InterlockedIncrement(&pressLines) <= 300)
        gate::Event("super kinesis: the strongest throw seen so far: launch power %.0f (object %08X, class %08X)", power, entity, vt - static_cast<uint32_t>(base));
}
// 26.11. (2): the type's TKLaunchPower (+0x444) read 0 or 1 and raising it changed nothing: the
// speed is the kinesis component's own (TKComponent::Launch 0x00FE1C40 only flags the launch; its
// settings block is [component +0x1A0], else component +0x30). Its first four throws under Super
// Kinesis are dumped (the block and the component) to find the speed.
volatile LONG launchDumps = 0;
void BeforeLaunch(uint32_t sm) {
    boostedAttrs = 0;
    if (!On(survival_buffs::kSuperKinesis) || InterlockedCompareExchange(&launchDumps, 0, 0) >= 4) return;
    uint32_t handle = 0, comp = 0, blockPtr = 0, entity = 0, vt = 0;
    if (!Read(sm + 0x104, &handle, 4) || handle < 0x10010 || !Read(sm + 0x10C, &comp, 4) || comp < 0x10010) return;
    entity = handle - 0x10;
    comp -= 0x1C;
    Read(entity, &vt, 4);
    Read(comp + 0x1A0, &blockPtr, 4);
    const uint32_t block = blockPtr ? blockPtr : comp + 0x30;
    uint32_t b[32]{}, c[64]{};
    Read(block, b, sizeof(b));
    Read(comp, c, sizeof(c));
    InterlockedIncrement(&launchDumps);
    gate::Event("super kinesis throw: object %08X class %08X component %08X block %08X (%s)", entity, vt - static_cast<uint32_t>(base), comp, block,
                blockPtr ? "shared" : "its own");
    for (int row = 0; row < 32; row += 8)
        gate::Event("    block+%02X %08X %08X %08X %08X %08X %08X %08X %08X", row * 4, b[row], b[row + 1], b[row + 2], b[row + 3], b[row + 4], b[row + 5], b[row + 6], b[row + 7]);
    for (int row = 0; row < 64; row += 8)
        gate::Event("    comp+%03X %08X %08X %08X %08X %08X %08X %08X %08X", row * 4, c[row], c[row + 1], c[row + 2], c[row + 3], c[row + 4], c[row + 5], c[row + 6], c[row + 7]);
}
void AfterLaunch() {
    if (!boostedAttrs) return;
    WriteBytes(boostedAttrs + 0x444, &boostedFrom, 4);
    boostedAttrs = 0;
}
// 26.11. (4): presses at packs and crawlers were 30 to 70 deg off by this measure. The angle is now
// to whichever of its feet, its low body (+0.4 m) and its chest (+1.1 m) is nearest the aim (close
// up the feet alone were 20 deg below a chest-high aim), and the small ones' cones are wider.
// 27.11. (8): the cone starts wide and narrows with distance (the user: "I am always aiming directly
// at an enemy"; slashers 14 deg off a 13 deg cone took nothing): 22 deg more next to Isaac, down to
// 8 at 25 m; a crawler keeps its 26
float ExtraCone(coop_bot::EnemyKind k, float distance) {
    using EK = coop_bot::EnemyKind;
    if (k == EK::TubeBeetle) return 26.0f;
    const float t = std::min(1.0f, std::max(0.0f, distance / 25.0f));
    return 22.0f - 14.0f * t;
}
float aimLift = 1.1f;   // set per enemy by Target: 0.4 m for the small ones, 1.1 m (the chest) for the rest
float AimOff(const coop_bot::Vec3& dir, const coop_bot::Vec3& eye, const coop_bot::Vec3& at) {
    return bot::AngleDeg(dir, coop_bot::Sub({at.x, at.y + aimLift, at.z}, eye));   // one point, as before 0.112
}
// 0.1.3.235 (the user: "Repellant/SK does not affect divider parts"): a Divider part lives with health
// 0 (15 of 21 parts in the 30.11. log were born with 0, and 3 Repellant took from 15 to 0 lived on), so
// both skipped it as dead. A part's life is the game's own dead check (+0x5C, 0x007E1130, as the
// hit handler asks it); its kill: every zone it has torn by the lethal pull hit, then a hit of 1000.
// Logged per part, so the next log says whether the dead check and the kill work on parts.
bool GameDead(uint32_t npc) {
    if (!HitReactOk()) return false;
    __try {
        return reinterpret_cast<bool(__thiscall*)(uint32_t)>(base + kNpcDeadRva)(npc + 0x5C);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return true;
    }
}
// 0.1.3.236's log: the dead check said 1 (dead) for two living parts at health 15, so it is not a
// part's life either; it is only logged now. Alive: health above 0 or the check saying alive.
bool PartAlive(uint32_t npc) { return HitReactOk() && !GameDead(npc); }
struct PartTry { uint32_t e; DWORD at; };
PartTry partTries[32]{};
volatile LONG partLines = 0, partKills = 0, partMisses = 0;
alignas(16) unsigned char partDd[hitmsg::kTemplateBytes];
// false when this part was tried within the last ms (Repellant looks ten times a second)
bool PartTryDue(uint32_t e, DWORD now, DWORD ms) {
    PartTry* slot = &partTries[0];
    for (PartTry& t : partTries) {
        if (t.e == e) { if (now - t.at < ms) return false; t.at = now; return true; }
        if (!t.e || now - t.at > 30000) slot = &t;
    }
    *slot = PartTry{e, now};
    return true;
}
bool KillPart(uint32_t me, uint32_t e, const char* who) {
    const uint32_t hc = hits::FindHealthComponent(e);
    float h0 = -1.0f, h1 = -1.0f;
    if (hc) Read(hc + hits::kHealthCurrent, &h0, 4);
    const bool dead0 = GameDead(e);
    int zones = 0, torn = 0;
    for (uint32_t z = 0; z < 10; ++z) {
        if (!HasZone(e, z)) continue;
        ++zones;
        pullLethal = true;
        if (HitZone(e, z, me)) ++torn;
        pullLethal = false;
    }
    int r = 2;   // 2: no health component to hit
    if (hc) {   // 0.1.3.237: always (the dead check is no guide on a part)
        std::memset(partDd, 0, sizeof(partDd));
        for (uint32_t o : {0x00u, 0x54u, 0x5Cu, 0x60u, 0x64u, 0x68u, 0x6Cu, 0x90u}) std::memcpy(partDd + o, hitmsg::Template() + o, 4);
        coop_bot::Vec3 at{};
        bot_sense::Pos(e, at);
        const float where[4] = {at.x, at.y + 0.3f, at.z, 1.0f}, d[3] = {0.0f, 1.0f, 0.0f}, amount = 1000.0f, push = 10.0f;
        const uint32_t attacker = me + 0x10, inflictor = kTkInflictor;
        std::memcpy(partDd + 0x40, where, 16);
        std::memcpy(partDd + 0x50, &amount, 4);
        std::memcpy(partDd + 0x70, d, 12);
        std::memcpy(partDd + 0x7C, &push, 4);
        std::memcpy(partDd + 0x80, &attacker, 4);
        std::memcpy(partDd + 0x94, &inflictor, 4);
        r = CallHit(e, hc, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(partDd)));
    }
    if (hc) Read(hc + hits::kHealthCurrent, &h1, 4);
    const bool deadCheck = GameDead(e);
    const bool dead1 = hc && !(h1 > 0.0f);   // 0.1.3.237: by its health after the hit
    InterlockedIncrement(dead1 ? &partKills : &partMisses);
    if (InterlockedIncrement(&partLines) <= 60)
        gate::Event("divider part %08X (%s): health %.0f -> %.0f, the game's dead check %d -> %d, zones %d (torn %d), hit of 1000 %s: %s", e, who, h0, h1, dead0 ? 1 : 0,
                    deadCheck ? 1 : 0, zones, torn, r == 2 ? "not sent (no health component)" : r == 1 ? "taken" : r == 0 ? "refused" : "FAULT", dead1 ? "health 0" : "STILL ALIVE");
    return dead1;
}
// The living enemy nearest the aim (within a cone that widens close up), 0 for none.
volatile LONG crawlerCenters = 0;
uint32_t Target(uint32_t me, coop_bot::EnemyKind& kind, float& distance, bool livePress = false) {
    coop_bot::Vec3 feet{};
    float heading = 0.0f, pitch = 0.0f;
    if (!bot_sense::Pos(me, feet) || !bot::AimAngles(me, bot::kGunAim, heading, pitch)) return 0;
    const coop_bot::Vec3 eye = bot::CameraEyeOf(feet, 0);
    coop_bot::Vec3 dir = bot::Direction(heading, pitch);
    bool cpOk = false;
    coop_bot::Vec3 cpAt{};
    // 28.11.: the game's own crosshair point (the point the kinesis cast aims at, [0x020213AC]+0x10)
    // decides the direction when it is readable: on mp_solar (Isaac born facing yaw 180) every press at
    // a crawler in front of him read 113 to 162 deg off by the aim angles
    {
        uint32_t cpa = 0;
        float cp[3]{};
        if (Read(base + bot::kCenterPointRva, &cpa, 4) && cpa && Read(cpa + bot::kCenterPoint, cp, sizeof(cp)) && std::isfinite(cp[0]) && std::isfinite(cp[1]) &&
            std::isfinite(cp[2])) {
            const coop_bot::Vec3 to = coop_bot::Sub({cp[0], cp[1], cp[2]}, eye);
            if (coop_bot::Length(to) > 0.5f && coop_bot::Length(to) < 500.0f) {
                const float between = bot::AngleDeg(dir, to);
                static volatile LONG dirLines = 0;
                if ((between > 20.0f && InterlockedIncrement(&dirLines) <= 20) || InterlockedIncrement(&dirLines) <= 3)
                    gate::Event("super kinesis: the crosshair point (%.1f %.1f %.1f) is %.0f deg from the aim angles' direction: the crosshair decides", cp[0], cp[1], cp[2],
                                between);
                dir = to;
                cpOk = true;
                cpAt = {cp[0], cp[1], cp[2]};
            }
        }
    }
    uint32_t sim = 0, best = 0;
    float bestAngle = 1e9f;
    nearestKind = "none"; nearestWhy = ""; nearestAngle = 1e9f; nearestDistance = 0.0f;
    candCount = 0;
    if (livePress && cpOk && bot_sense::losReady) {
        const auto end = coop_bot::Add(eye, coop_bot::Scale(dir, range / coop_bot::Length(dir)));
        uint32_t hit=0, vt=0;
        float fraction=1, hp=0;
        coop_bot::Vec3 pos{};
        if (bot::CastRay(eye,end,me,fraction,hit) && hit && Read(hit,&vt,4) &&
            bot_sense::KindOf(vt)==coop_bot::EnemyKind::Pack &&
            !IsPlayerOrNecroEntity(hit) && !phantom::Is(hit) && bot_sense::Pos(hit,pos)) {
            pos.y += 0.4f;
            const auto hc=hits::FindHealthComponent(hit);
            const float d=coop_bot::Distance(eye,pos);
            if (d>0.3f && d<=range && hc && Read(hc+hits::kHealthCurrent,&hp,4) && hp>0) {
                kind=coop_bot::EnemyKind::Pack;
                distance=d;
                return hit;
            }
        }
    }
    if (!Read(base + 0x1C1C0A0, &sim, 4) || !sim) return 0;
    // 0.221: the SimManager's objects, then the director's living enemies not among them (they were
    // missing from it, 29.11.: attacking, never marked, never taken)
    static uint32_t objs[4096];
    static uint32_t buckets[4096];
    const bool snapshot = Read(sim + 0x70, buckets, sizeof(buckets));
    unsigned simCount = 0;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (snapshot) node = buckets[b];
        else if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0;
            if (Read(node + 0x40, &object, 4) && object && simCount < std::size(objs) - 64) objs[simCount++] = object;
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
    const unsigned objCount = marks::AddDirectorActors(objs, simCount, std::size(objs), "Super Kinesis");
    for (unsigned oi = 0; oi < objCount; ++oi) {
        {
            const uint32_t object = objs[oi];
            uint32_t vt = 0;
            if (Read(object, &vt, 4)) {
                const auto k = bot_sense::KindOf(vt);
                // a kind the mod does not know (logged as the nearest when nothing else is: a crawler of
                // another class?), anything living with health in the aim
                if (!livePress && k == coop_bot::EnemyKind::Unknown && !IsPlayerOrNecroEntity(object)) {
                    coop_bot::Vec3 at{};
                    const coop_bot::Vec3 to = bot_sense::Pos(object, at) ? coop_bot::Sub({at.x, at.y + 0.4f, at.z}, eye) : coop_bot::Vec3{1e6f, 0.0f, 0.0f};
                    const float off = coop_bot::Length(to) <= range ? bot::AngleDeg(dir, to) : 1e9f;
                    // the health component (a slow lookup) only for one nearer the aim than any before
                    const uint32_t hc = off < nearestAngle && off < 30.0f ? hits::FindHealthComponent(object) : 0;
                    float health = 0.0f;
                    if (hc && Read(hc + hits::kHealthCurrent, &health, 4) && health > 0.0f) {
                        {
                            static char unknownName[48];
                            std::snprintf(unknownName, sizeof(unknownName), "unknown class %08X", vt - static_cast<uint32_t>(base));
                            nearestAngle = off; nearestDistance = coop_bot::Length(to); nearestKind = unknownName; nearestWhy = "not a kind Super Kinesis knows";
                        }
                    }
                }
                if (k != coop_bot::EnemyKind::Unknown && !IsPlayerOrNecroEntity(object) && !phantom::Is(object)) {
                    aimLift = k == coop_bot::EnemyKind::Pack || k == coop_bot::EnemyKind::TubeBeetle ? 0.4f : 1.1f;
                    coop_bot::Vec3 at{};
                    float health = 0.0f;
                    bool posOk = bot_sense::Pos(object, at);
                    // 28.11.: a crawler's own position (+0xC0) stays where it came from (every press at one was
                    // 49 to 70 deg off while the plain kinesis took it from the crosshair): the middle of its
                    // ragdoll bodies instead, and its own aim point is that middle (no lift)
                    if (posOk && k == coop_bot::EnemyKind::TubeBeetle) {
                        coop_bot::Vec3 sum{}, part{};
                        int parts = 0;
                        for (int j = 0; j < 16; ++j)
                            if (JointWorld(object, j, part)) { sum = coop_bot::Add(sum, part); ++parts; }
                        if (parts) {
                            const coop_bot::Vec3 body = coop_bot::Scale(sum, 1.0f / static_cast<float>(parts));
                            if (InterlockedIncrement(&crawlerCenters) <= 10)
                                gate::Event("super kinesis: crawler %08X: its position %.1f %.1f %.1f, its body %.1f %.1f %.1f (%d parts, %.1f m apart)", object, at.x, at.y, at.z, body.x,
                                            body.y, body.z, parts, coop_bot::Distance(at, body));
                            // 28.11. (2): the parts lag far behind now and then (17 to 26 m apart as a crawler
                            // appears; the one aimed at then fell out of the 25 m list): the body only when it
                            // agrees with the position
                            if (coop_bot::Distance(at, body) < 2.0f) {
                                at = body;
                                aimLift = 0.0f;
                            }
                        }
                    }
                    // the health component (a slow lookup) only within range
                    const bool inRange = posOk && coop_bot::Distance(at, eye) <= range + 2.0f;
                    const uint32_t hc = inRange ? hits::FindHealthComponent(object) : 0;
                    const bool healthOk = hc && Read(hc + hits::kHealthCurrent, &health, 4);
                    // 0.1.3.235: a Divider part lives with health 0: the game's dead check decides
                    if (healthOk && !(health > 0.0f) && k == coop_bot::EnemyKind::DividerPart && PartAlive(object)) health = 1.0f;
                    if (posOk && coop_bot::Distance(at, eye) <= range + 2.0f) {   // 0.1.3.261: the whole range (was 25 m)
                        const coop_bot::Vec3 to0 = coop_bot::Sub({at.x, at.y + 0.4f, at.z}, eye);
                        const float d0 = coop_bot::Length(to0);
                        const float cone0 = std::atan2(0.9f, d0 > 0.1f ? d0 : 0.1f) * 180.0f / 3.14159265f + ExtraCone(k, d0);
                        const float a0 = AimOff(dir, eye, at);
                        const char* why = !inRange ? "too far" : !hc ? "no health component" : !healthOk ? "health unreadable" : !(health > 0.0f) ? "dead"
                                        : a0 > cone0 ? "outside the aim" : "taken";
                        Consider(Candidate{KindName(k), d0, a0, cone0, healthOk ? health : -1.0f, why, object});
                    }
                    if (posOk && !healthOk && nearestAngle > 1e8f) { nearestKind = KindName(k); nearestWhy = "no health found"; }
                    if (posOk && healthOk && health > 0.0f) {
                        const coop_bot::Vec3 to = coop_bot::Sub({at.x, at.y + 0.4f, at.z}, eye);
                        const float d = coop_bot::Length(to);
                        const float off = AimOff(dir, eye, at);
                        if (off < nearestAngle) { nearestAngle = off; nearestDistance = d; nearestKind = KindName(k); nearestWhy = d > range ? "too far" : "outside the aim"; }
                        if (d > 0.3f && d <= range) {
                            const float slack = std::atan2(0.9f, d) * 180.0f / 3.14159265f;   // about a body's width
                            // a crawler: 26.11. presses at one were 17 to 24 deg off, whatever the distance
                            const float extra = ExtraCone(k, d);
                            if (off <= slack + extra && off < bestAngle) { bestAngle = off; best = object; kind = k; distance = d; }
                            // 28.11. (3): the angle comes from a guessed camera eye; a small one low and close
                            // (crawlers 9 m off, 34 to 45 deg against a 31 deg cone) is taken when the point under
                            // the crosshair lies on or beside it (1.5 m, more far away), nearest first
                            if (cpOk) {
                                const float nearCp = coop_bot::Distance(cpAt, {at.x, at.y + 0.3f, at.z});
                                const float allow = 1.5f + 0.06f * d;
                                if (nearCp <= allow && nearCp * 2.0f < bestAngle) {
                                    bestAngle = nearCp * 2.0f;   // a metre from the point counts as 2 deg
                                    best = object; kind = k; distance = d;
                                    static volatile LONG cpTakes = 0;
                                    if (InterlockedIncrement(&cpTakes) <= 20)
                                        gate::Event("super kinesis: %s %08X taken by the crosshair point (%.1f m from it, %.0f deg by the eye)", KindName(k), object, nearCp, off);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    return best;
}
// The debug menu's zone on the d-pad (27.11. (13)): while one is set, left and right step it
// (0 to 10, round), told in the game's box
const char* ZoneName(int z) {
    static const char* const k[11] = {"head", "front limb 1", "front limb 2", "back limb 1", "back limb 2", "tail", "sac", "other 7", "other 8", "other 9", "torso"};
    return z >= 0 && z <= 10 ? k[z] : "auto";
}
// 28.11.: the debug pad controls ([Debug] PadControls, the debug menu's row): while aiming, d-pad
// left and right step the zone (AUTO, 0 .. 10, round), the guns' d-pad left alone otherwise
bool padControls = true;
void ZonePadTick() {
    static LONG seenLeft = -1, seenRight = -1;
    const LONG left = InterlockedCompareExchange(&focusrate::padhold::zoneLeftPresses, 0, 0), right = InterlockedCompareExchange(&focusrate::padhold::zoneRightPresses, 0, 0);
    if (!padControls && zoneCheat < 0) { seenLeft = left; seenRight = right; return; }
    if (LocalCampaignPlayer()) focusrate::padhold::ZonePlay();
    if (seenLeft < 0) { seenLeft = left; seenRight = right; }
    const int step = static_cast<int>(right - seenRight) - static_cast<int>(left - seenLeft);
    seenLeft = left; seenRight = right;
    if (!step) return;
    zoneCheat = ((zoneCheat + 1 + step) % 12 + 12) % 12 - 1;   // -1 (AUTO) .. 10
    char line[64];
    if (zoneCheat < 0) std::snprintf(line, sizeof(line), "%s", "AUTO: each enemy's own part");
    else std::snprintf(line, sizeof(line), "Zone %d: %s", zoneCheat, ZoneName(zoneCheat));
    ShowBox("SUPER KINESIS ZONE", line, "Aim + d-pad left / right", 2500);
    gate::Event("super kinesis: zone %d (%s) by the d-pad", zoneCheat, ZoneName(zoneCheat));
}
// 0.213: the RIG probe: each change of the game's top Flash screen in a level, the first 100 (the
// user: "the break skips when the rig is open"; whether the RIG shows as a screen at all)
// 0.1.3.260 (the user: "can SK be prevented from killing an enemy it will not grab"; the log: a crawler
// killed at 23.0 m, past the kinesis reach of 20 m, and the grab after it "took something else" 20.2 m
// out; one at 6.4 m, the grab took a cut limb 4.3 m from it): before the kill, the enemy must be within
// this Isaac's kinesis reach (player +0xBCC) plus 1 m, and no loose object kinesis takes (a kinesis
// component or a cut limb, DismemberableProp) may lie nearer than it near the line to it (within 1 m of
// the line or 8 degrees of the aim at it). Else nothing happens to the enemy (the kinesis takes what
// it takes); logged "super kinesis: not killed: ...".
volatile LONG refusedReach = 0, refusedBlocked = 0;
bool GrabLikely(uint32_t me, uint32_t enemy, coop_bot::EnemyKind kind, float distance) {
    coop_bot::Vec3 feet{}, at{};
    if (!bot_sense::Pos(me, feet) || !bot_sense::Pos(enemy, at)) return true;
    // 0.1.3.261: no reach limit of its own: Super Kinesis reaches SuperKinesisRange (100 m), the grab
    // after the kill stretches the kinesis reach to the body (StretchReach); only Target's range counts
    if (distance > range + 2.0f) {
        InterlockedIncrement(&refusedReach);
        if (InterlockedIncrement(&pressLines) <= 300)
            gate::Event("super kinesis: not killed: the %s %08X is %.1f m away, past SuperKinesisRange %.0f m", KindName(kind), enemy, distance, range);
        return false;
    }
    const coop_bot::Vec3 eye = bot::CameraEyeOf(feet, 0);
    const coop_bot::Vec3 target{at.x, at.y + 1.0f, at.z};
    const coop_bot::Vec3 line = coop_bot::Sub(target, eye);
    const float len = coop_bot::Length(line);
    if (len < 0.5f) return true;
    const coop_bot::Vec3 u = coop_bot::Scale(line, 1.0f / len);
    unsigned char type = 0;
    Read(base + bot::kTkTypeRva, &type, 1);
    uint32_t sim = 0, blocker = 0, blockerVt = 0;
    float blockerAt = 0.0f, blockerOff = 0.0f;
    if (!Read(base + phasing::kSimRva, &sim, 4) || !sim) return true;
    for (uint32_t b = 0; b < 4096 && !blocker; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vt = 0;
            coop_bot::Vec3 p{};
            if (Read(node + 0x40, &object, 4) && object && object != enemy && object != me && Read(object, &vt, 4) && bot_sense::KindOf(vt) == coop_bot::EnemyKind::Unknown &&
                !IsPlayerOrNecroEntity(object) && bot_sense::Pos(object, p) &&
                (vt == base + bot::kDismemberablePropVtableRva || (type && bot::TkComponentOf(object, type)))) {
                const coop_bot::Vec3 d = coop_bot::Sub(p, eye);
                const float along = coop_bot::Dot(d, u);
                // 0.1.3.262 (the user: "SK no longer grabs anyting"; 0.1.3.261's log: every press refused for
                // object 2447E8C0, class 017515D8, 0.6 m from the eye: something Isaac carries): nothing
                // within 1.5 m of the eye counts
                if (along > 1.5f && coop_bot::Length(d) > 1.5f && along < len - 0.5f) {
                    const coop_bot::Vec3 off = coop_bot::Sub(d, coop_bot::Scale(u, along));
                    const float side = coop_bot::Length(off);
                    const float deg = std::atan2(side, along) * 180.0f / 3.14159265f;
                    if (side < 1.0f || deg < 8.0f) { blocker = object; blockerVt = vt; blockerAt = along; blockerOff = side; break; }
                }
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
    if (!blocker) return true;
    InterlockedIncrement(&refusedBlocked);
    if (InterlockedIncrement(&pressLines) <= 300)
        gate::Event("super kinesis: not killed: the %s %08X (%.1f m) has %08X (class %08X) in front of it, %.1f m out, %.1f m off the line: the grab would take that",
                    KindName(kind), enemy, distance, blocker, blockerVt - static_cast<uint32_t>(base), blockerAt, blockerOff);
    return false;
}
// 0.1.3.296 (the user: "when 'super kenisis' grabs a living enemy, kill the enemy"): the press that took
// a part of a living enemy takes its life with it. The quiet kill a crawler gets (its health set to 0: no
// hit, so nothing but his own kinesis kill scores it), after the part is already going into the kinesis:
// the part is what the press throws, the body (dead, so the next press's cast can see it as every dead
// body is) lies where it stood. An enemy the pull has already killed (a Divider leg, a slasher whose both
// arms came off) is read first: its health is 0, so nothing is counted twice.
bool KillGrabbed(uint32_t me, uint32_t enemy, coop_bot::EnemyKind kind) {
    const uint32_t chc = hits::FindHealthComponent(enemy);
    if (!chc) {
        if (InterlockedIncrement(&pressLines) <= 300)
            gate::Event("super kinesis: the %s %08X it took has no health component: it is not killed", KindName(kind), enemy);
        return false;
    }
    float left = 1.0f;
    Read(chc + hits::kHealthCurrent, &left, 4);
    if (!(left > 0.0f)) return false;   // already dead by this press (a Divider leg, both arms of a slasher): nothing to kill, nothing to count twice
    if (!hits::CallSetHealth(chc, 0.0f)) {
        if (InterlockedIncrement(&pressLines) <= 300)
            gate::Event("super kinesis: the %s %08X it took: SetHealth(0) failed (its health %.1f): it is not killed", KindName(kind), enemy, left);
        return false;
    }
    InterlockedIncrement(&killed);
    killstats::Note(me, kTkInflictor, enemy);   // no hit to see it by: his kinesis kill
    if (InterlockedIncrement(&pressLines) <= 300)
        gate::Event("super kinesis: the %s %08X it took is killed (its health set to 0): its body lies for the next press", KindName(kind), enemy);
    return true;
}

// Let the game's Kinesis machine own the hold and throw. Until it accepts
// the target we only queue a grab, without driving an enemy's transform.
#include "coop_grab_transition.h"
struct WholeGrab {
    bool liveRetry = false, retryNeutral = false;
    bool torsoJoint = false, jointAllowed = false;
    uint32_t watching = 0;
    bool retried = false;
    uint32_t actor = 0, owner = 0, vtable = 0, guid[4]{};
    uint32_t machine = 0, body = 0;
    DWORD readyAt = 0, expiresAt = 0;
    unsigned checks = 0, allowed = 0;
    bool pulsing = false, ragdoll = false;
    coop_bot::EnemyKind kind = coop_bot::EnemyKind::Unknown;
    coop_bot::Vec3 point{};
};
WholeGrab wholeGrab;
bool liveGrabDown = false, suppressHeldFire = false;
bool consumeGrabUntilUp = false;

bool LiveKind(coop_bot::EnemyKind kind) {
    return kind == coop_bot::EnemyKind::Pack || kind == coop_bot::EnemyKind::TubeBeetle;
}
bool WholeGrabIdentity() {
    uint32_t vt = 0, guid[4]{};
    return wholeGrab.actor && Read(wholeGrab.actor, &vt, 4) && vt == wholeGrab.vtable &&
           Read(wholeGrab.actor + 0x24, guid, sizeof(guid)) && std::memcmp(guid, wholeGrab.guid, sizeof(guid)) == 0;
}
void ClearWholeGrab(const char* reason) {
    if (wholeGrab.actor)
        gate::Event("super kinesis native: %s %08X %s (eligibility: %u accepted of %u)",
                    KindName(wholeGrab.kind), wholeGrab.actor, reason, wholeGrab.allowed, wholeGrab.checks);
    wholeGrab = {};
}
void CancelLiveCarry() {
    ClearWholeGrab("cancelled at level change");
    consumeGrabUntilUp = false;
    liveGrabDown = suppressHeldFire = false;
}
bool WholeGrabMatches(uint32_t entity) {
    return entity && wholeGrab.actor && (entity == wholeGrab.actor || entity == wholeGrab.actor + 0x10);
}

// Offer an owned joint when the primary ray misses. The game still
// validates the component and body before attaching. Never move it by hand.
void FindWholeJoint() {
    wholeGrab.body = 0;
    wholeGrab.torsoJoint = wholeGrab.jointAllowed = false;
    uint32_t ragdollAt = 0, healthAt = 0, maps = 0, count = 0;
    if (!bot_sense::ComponentOffsets(wholeGrab.actor, wholeGrab.vtable, ragdollAt, healthAt)) return;
    const uint32_t ragdoll = bot_sense::ComponentAt(wholeGrab.actor, ragdollAt, bot_sense::kRagdollVtableRva);
    if (!ragdoll || !Read(ragdoll + bot_sense::kJointMaps, &maps, 4) || !maps ||
        !Read(ragdoll + bot_sense::kJointMapCount, &count, 4) || count > bot_sense::kMaxJoints) return;
    auto torso = wholeGrab.point;
    const bool pack = wholeGrab.kind == coop_bot::EnemyKind::Pack;
    if (pack && !wholeGrab.ragdoll) torso.y += 0.45f;
    float nearest = 2.5f;
    for (uint32_t joint = 0; joint < count; ++joint) {
        uint32_t body = 0;
        unsigned char motion = 0;
        coop_bot::Vec3 at{};
        if (!Read(maps + joint * bot_sense::kJointMapSize + bot_sense::kJointBody, &body, 4) || !body ||
            !Read(body + tk::kBodyMotionType, &motion, 1) || !motion || motion >= (wholeGrab.ragdoll ? tk::kMotionKeyframed : tk::kMotionFixed) ||
            !WholeGrabMatches(bot::EntityOfBody(body)) ||
            !Read(body + tk::kBodyPos, &at, sizeof(at)) ||
            !std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z)) continue;
        const float distance = coop_bot::Distance(at, torso);
        uint32_t zone = 0;
        const bool chest = pack && Read(maps + joint * bot_sense::kJointMapSize + bot_sense::kJointZone, &zone, 4)
                                && zone == bot_sense::kZoneTorso;
        if (!grab_transition::PreferJoint(chest, distance, wholeGrab.torsoJoint, nearest)) continue;
        nearest = distance;
        wholeGrab.torsoJoint = chest;
        wholeGrab.body = body;
        wholeGrab.point = at;
    }
}

bool WholeGrabClear(uint32_t me, uint32_t enemy, const coop_bot::Vec3& point) {
    coop_bot::Vec3 feet{};
    if (!bot_sense::Pos(me, feet)) return false;
    const auto eye = bot::CameraEyeOf(feet, 0);
    const auto toward = coop_bot::Sub(point, eye);
    const float distance = coop_bot::Length(toward);
    if (!std::isfinite(distance)) return false;
    if (distance <= 0.5f) return true;
    const auto end = coop_bot::Add(eye, coop_bot::Scale(toward, (distance - 0.25f) / distance));
    float fraction = 1.0f;
    uint32_t hit = 0;
    return bot::CastRay(eye, end, me, fraction, hit) && (fraction >= 0.999f || hit == enemy);
}

bool TryWholeGrab(uint32_t me, uint32_t enemy, coop_bot::EnemyKind kind, DWORD now) {
    if (tk::LocalHeldBody() || !bot_sense::losReady || !bot::tkAttackInstalled || !pick::WholeGrabReady()) return false;
    WholeGrab next;
    next.actor = enemy;
    next.owner = me;
    next.kind = kind;
    if (!Read(enemy, &next.vtable, 4) || !Read(enemy + 0x24, next.guid, sizeof(next.guid)) ||
        !bot_sense::Pos(enemy, next.point)) return false;
    next.point.y += kind == coop_bot::EnemyKind::Pack ? 0.85f : 0.4f;
    if (!WholeGrabClear(me, enemy, next.point)) return false;
    const uint32_t health = hits::FindHealthComponent(enemy);
    float before = 0.0f;
    if (!health || !Read(health + hits::kHealthCurrent, &before, sizeof(before)) || !std::isfinite(before) || before <= 0.0f) return false;
    next.readyAt = now;
    next.expiresAt = now + 750;
    wholeGrab = next;
    return true;
}
bool BeginWholeGrab(void* sm, coop_bot::Vec3& point) {
    uint32_t owner = 0;
    if (!wholeGrab.pulsing || !WholeGrabIdentity() ||
        !Read(reinterpret_cast<uintptr_t>(sm) + tk::kSmOwner, &owner, 4) || owner != wholeGrab.owner) return false;
    wholeGrab.machine = reinterpret_cast<uint32_t>(sm);
    coop_bot::Vec3 current{};
    if (bot_sense::Pos(wholeGrab.actor,current)) {
        current.y += 0.4f;
        wholeGrab.point = current;
    }
    FindWholeJoint();
    if (wholeGrab.body && !WholeGrabClear(owner, wholeGrab.actor, wholeGrab.point)) wholeGrab.body = 0;
    point = wholeGrab.point;
    StretchReach(sm, point);
    return true;
}
bool NativeWholeHold(uint32_t machine) {
    uint32_t vt=0, owner=0, target=0, body=0;
    return machine && Read(machine,&vt,4) && vt==base+tk::kSmVtableRva &&
        Read(machine+tk::kSmOwner,&owner,4) && owner==wholeGrab.owner &&
        Read(machine+tk::kSmTarget,&target,4) && target==wholeGrab.actor+0x10 &&
        Read(machine+tk::kSmBody,&body,4) && body>=0x10000 &&
        WholeGrabMatches(bot::EntityOfBody(body));
}
bool RetryLivePack(DWORD now) {
    auto& g = wholeGrab;
    if (g.kind!=coop_bot::EnemyKind::Pack || g.liveRetry || g.ragdoll ||
        g.watching || !WholeGrabIdentity() || tk::LocalHeldBody()) return false;
    coop_bot::Vec3 pos{}, feet{};
    if (!bot_sense::Pos(g.actor,pos) || !bot_sense::Pos(g.owner,feet)) return false;
    pos.y+=0.85f;
    if (!(coop_bot::Distance(bot::CameraEyeOf(feet,0),pos)<=range) ||
        !WholeGrabClear(g.owner,g.actor,pos)) return false;
    g.liveRetry=g.retryNeutral=true;
    g.pulsing=false;
    g.readyAt=now+65;
    g.expiresAt=g.readyAt+350;
    return true;
}
void FinishWholeGrab(void* sm) {
    const auto machine = reinterpret_cast<uint32_t>(sm);
    if (wholeGrab.machine != machine) return;
    wholeGrab.machine = 0; // eligibility filtering ends with the synchronous cast
    wholeGrab.pulsing = false;
    if (wholeGrab.kind == coop_bot::EnemyKind::Pack) {
        uint32_t held = 0;
        Read(machine + tk::kSmBody, &held, 4);
        gate::Event("super kinesis native: Pack anchor=%s chosen=%08X held=%08X",
                    wholeGrab.torsoJoint && wholeGrab.body ? "torso" : "fallback", wholeGrab.body, held);
    }
    if (!WholeGrabIdentity() || !NativeWholeHold(machine)) {
        gate::Event("super kinesis native: candidate=%08X retry=%d",wholeGrab.body,wholeGrab.retried);
        if (!RetryLivePack(GetTickCount())) ClearWholeGrab("native hold not confirmed");
    } else if (!killSmall && !wholeGrab.ragdoll) {
        ClearWholeGrab("living hold confirmed, kill disabled");
    } else {
        tk::lastSm = machine;
        wholeGrab.watching = machine;
        wholeGrab.readyAt = GetTickCount() + (wholeGrab.retried ? 100 : 0);
        wholeGrab.expiresAt = wholeGrab.readyAt + 750;
    }
    ReachTick();
}
void CheckWholeHold(DWORD now, bool freshFire) {
    using grab_transition::Action;
    const bool held = tk::lastSm == wholeGrab.watching && NativeWholeHold(wholeGrab.watching);
    const auto action = grab_transition::Next(held, !held && tk::LocalHeldBody(),
        wholeGrab.ragdoll, static_cast<LONG>(now-wholeGrab.readyAt)>=0, wholeGrab.retried, freshFire);
    if (action == Action::Cancel) ClearWholeGrab("native hold lost");
    if (action == Action::Finish) ClearWholeGrab("ragdoll hold confirmed");
    if (action == Action::Retry) {
        wholeGrab.retried = true;
        wholeGrab.watching = 0;
        wholeGrab.body = 0;
        wholeGrab.expiresAt = now+750;
        gate::Event("super kinesis native: retrying detached ragdoll %08X",wholeGrab.actor);
    }
    if (action != Action::Kill) return;
    const auto enemy = wholeGrab.actor;
    const auto hc = hits::FindHealthComponent(enemy);
    float hp = 0;
    if (!killSmall || !hc || !Read(hc+hits::kHealthCurrent,&hp,4) || !std::isfinite(hp)) {
        ClearWholeGrab("kill skipped");
        return;
    }
    if (hp>0) {
        if (wholeGrab.kind==coop_bot::EnemyKind::TubeBeetle) rider::Release(enemy);
        if (!WholeGrabIdentity() || !NativeWholeHold(wholeGrab.watching) ||
            !hits::CallSetHealth(hc,0.0f) || !WholeGrabIdentity() ||
            hits::FindHealthComponent(enemy)!=hc || !Read(hc+hits::kHealthCurrent,&hp,4) || !(hp<=0)) {
            ClearWholeGrab("death not confirmed");
            return;
        }
        InterlockedIncrement(&killed);
        killstats::Note(wholeGrab.owner,kTkInflictor,enemy);
        gate::Event("super kinesis native: living hold confirmed, killed %08X",enemy);
    }
    wholeGrab.ragdoll = true;
    wholeGrab.readyAt = now + (grabDelayMs < 100 ? 100 : grabDelayMs);
    wholeGrab.expiresAt = wholeGrab.readyAt + 750;
}
void FilterLiveButtons() {
    const uint32_t slot = OwnSlot();
    uint16_t raw = 0;
    if (!slot || !Read(slot + 0x10, &raw, sizeof(raw))) {
        liveGrabDown = suppressHeldFire = false;
        ClearWholeGrab("cancelled with no controller");
        return;
    }
    const bool aiming = (raw & kAimBit) != 0;
    const bool grab = aiming && (raw & kMedpackBit);
    const bool newGrab = grab && !liveGrabDown;
    liveGrabDown = grab;
    if (!(raw & bot::kFire)) suppressHeldFire = false;
    const uint32_t me = LocalCampaignPlayer();
    const DWORD now = GetTickCount();
    const bool canGrab = me && aiming && NetRole() != 2 && inLevel && !LevelChangePending() &&
                         focusrate::GameSees() && !streams::curtain::HoldsInput() && !cutscene::SequenceRunningNow() &&
                         !cutscene::Following() && !pick::ProbeActive() && On(survival_buffs::kSuperKinesis);
    const bool alreadyPending = wholeGrab.actor != 0;
    if (alreadyPending && (!canGrab || me != wholeGrab.owner || !WholeGrabIdentity() || (!wholeGrab.watching && tk::LocalHeldBody())))
        ClearWholeGrab("cancelled before attachment");
    if (wholeGrab.actor && static_cast<LONG>(now - wholeGrab.expiresAt) >= 0)
        ClearWholeGrab("expired before attachment");
    const bool watching = wholeGrab.watching != 0;
    if (watching) CheckWholeHold(now, (raw & bot::kFire) && !suppressHeldFire);
    if (wholeGrab.pulsing && !watching && !wholeGrab.liveRetry &&
        static_cast<LONG>(now-wholeGrab.readyAt)>=150) RetryLivePack(now);
    if (!alreadyPending && newGrab && canGrab && !regrabStep && GrabLivingOn() && zoneCheat < 0) {
        coop_bot::EnemyKind kind = coop_bot::EnemyKind::Unknown;
        float distance = 0.0f;
        LARGE_INTEGER start{}, end{}, freq{};
        QueryPerformanceCounter(&start);
        const uint32_t enemy = Target(me, kind, distance, true);
        QueryPerformanceCounter(&end);
        if (QueryPerformanceFrequency(&freq) && freq.QuadPart>0) {
            const double ms=1000.0*(end.QuadPart-start.QuadPart)/freq.QuadPart;
            if (ms>=4) gate::Event("super kinesis native: slow target search %.2f ms",ms);
        }
        if (enemy && LiveKind(kind)) TryWholeGrab(me, enemy, kind, now);
    }
    // Preserve a clean fire edge after the result. The press during the handoff
    // is consumed even if the native attack is refused or aim is released.
    if (!grab) consumeGrabUntilUp = false;
    else if (wholeGrab.actor || alreadyPending) consumeGrabUntilUp = true;
    suppressHeldFire = grab_transition::BlockFire((raw & bot::kFire)!=0, wholeGrab.actor!=0, suppressHeldFire);
    uint16_t masked = suppressHeldFire ? static_cast<uint16_t>(raw & ~bot::kFire) : raw;
    if (wholeGrab.actor) {
        const bool neutral = !alreadyPending || watching || wholeGrab.retryNeutral;
        wholeGrab.retryNeutral = false;
        bool ready = !neutral && static_cast<LONG>(now - wholeGrab.readyAt) >= 0;
        if (ready && wholeGrab.ragdoll) {
            const uint32_t hc = hits::FindHealthComponent(wholeGrab.actor);
            float health = 0.0f;
            ready = hc && Read(hc + hits::kHealthCurrent, &health, sizeof(health)) && health <= 0.0f;
        }
        wholeGrab.pulsing = ready;
        masked = ready ? static_cast<uint16_t>(masked | kMedpackBit) : static_cast<uint16_t>(masked & ~kMedpackBit);
    } else if (alreadyPending || consumeGrabUntilUp) {
        masked = static_cast<uint16_t>(masked & ~kMedpackBit);
    }
    if (raw != masked && !WriteBytes(slot + 0x10, &masked, sizeof(masked))) ClearWholeGrab("controller write refused");
}

void RigScreenProbe() {
    static char last[5] = "?";
    static int lines = 0;
    if (lines >= 100) return;
    char top[5]{};
    focusrate::padhold::TopName(top);
    if (std::strcmp(top, last) == 0) return;
    std::memcpy(last, top, sizeof(last));
    ++lines;
    gate::Event("rig probe: top screen %s (tick %lu)", top[0] ? top : "none", static_cast<unsigned long>(GetTickCount()));
}
void Tick() {
    RigScreenProbe();
    ReachTick();
    ZonePadTick();
    StallTick(GetTickCount());
    const uint32_t me = LocalCampaignPlayer();
    const uint16_t b = Buttons();
    const bool kinesis = (b & kMedpackBit) && (b & kAimBit) && focusrate::GameSees();
    const bool pressed = press.Pressed(kinesis);
    if (wholeGrab.actor) return;
    // our own press for the grab after a kill is no new pull
    // 0.216 (the user: "why are there multiple kinesis activations"): the grab's own held buttons
    // read as a new press of his when it ended ("the grab after the kill took the body", then at
    // once "pressed at a exploder" on the same one): after it, the button has to be let go first
    static bool waitRelease = false;
    if (regrabStep) { waitRelease = true; return; }
    if (waitRelease) {
        if (kinesis) return;
        waitRelease = false;
    }
    if (!pressed || !me || pick::ProbeActive() || !On(survival_buffs::kSuperKinesis) || (!pull && !killSmall && !GrabLivingOn())) return;
    if (wholeGrab.actor) return; // synthetic live pulse already has a target
    InterlockedIncrement(&presses);
    coop_bot::EnemyKind kind = coop_bot::EnemyKind::Unknown;
    float distance = 0.0f;
    const uint32_t enemy = Target(me, kind, distance);
    if (!enemy) {
        InterlockedIncrement(&missed);
        if (InterlockedIncrement(&pressLines) <= 300) {
            char text[400];
            size_t used = static_cast<size_t>(std::snprintf(text, sizeof(text), "super kinesis: pressed, nothing taken; nearest the aim:"));
            for (int i = 0; i < candCount && used < sizeof(text); ++i)
                used += static_cast<size_t>(std::snprintf(text + used, sizeof(text) - used, " [%s %08X %.1f m, %.0f deg off (cone %.0f), health %.0f: %s]", cands[i].kind,
                                                          cands[i].entity, cands[i].distance, cands[i].angle, cands[i].cone, cands[i].health, cands[i].why));
            if (!candCount && used < sizeof(text)) std::snprintf(text + used, sizeof(text) - used, " no known enemy within 25 m (unknown nearest: %s)", nearestKind);
            gate::Event("%s", text);
        }
        return;
    }
    if (InterlockedIncrement(&pressLines) <= 300) gate::Event("super kinesis: pressed at a %s %08X, %.1f m", KindName(kind), enemy, distance);
    // 0.1.3.273 (the user: "SK wont grab anything reliably anymore since you fixed it"; the logs: six
    // presses in a row at a stalker refused for one kinesis object 4 m off the line, crawlers and
    // slashers the same): the 0.1.3.260 refusal is off; the press's own kinesis pick is held back
    // instead (pick::OnChoose, PressWillAct), so the grab after the pull or kill takes this enemy's part
    constexpr bool kRefuseBlocked = false;
    if (kRefuseBlocked && zoneCheat < 0 && !GrabLikely(me, enemy, kind, distance)) return;
    if (zoneCheat >= 0) {   // the debug menu's zone: that one, from any enemy, the piece into the kinesis
        const uint32_t zone = static_cast<uint32_t>(zoneCheat);
        coop_bot::Vec3 at{};
        int joint = JointOf(enemy, zone);
        bool known = JointWorld(enemy, joint, at), cut = joint >= 0 && CutZone(enemy, zone);
        if (!cut) {   // no joint by ZoneOfJoint (a sac): the zone's own joints from the maps, the outermost first
            int js[4]{};
            const int n = JointsOfZone(enemy, zone, js, 4, nullptr);
            for (int i = n - 1; i >= 0 && !cut; --i) {
                joint = js[i];
                known = JointWorld(enemy, joint, at);
                cut = CutJoint(enemy, joint);
            }
        }
        if (InterlockedIncrement(&pressLines) <= 300)
            gate::Event("super kinesis: forced zone %u on a %s %08X: %s (joint %d)", zone, KindName(kind), enemy, cut ? "cut" : "nothing to cut", joint);
        if (cut) {
            InterlockedIncrement(&armsCut);
            StartRegrab(GetTickCount(), enemy, true);
            regrabHasPoint = known; regrabPoint = at;
        }
        return;
    }
    if (LiveKind(kind) && GrabLivingOn()) return;   // the input filter owns live grabs
    // Divider parts and the opt-in legacy small-enemy kill use the corpse or limb grab.
    const bool part = kind == coop_bot::EnemyKind::DividerPart;
    const bool small = kind == coop_bot::EnemyKind::Pack || kind == coop_bot::EnemyKind::TubeBeetle || part;
    if (kind == coop_bot::EnemyKind::TubeBeetle) rider::Release(enemy);   // a rider: unfrozen first, then as any crawler
    if (small && (killSmall || GrabLivingOn())) {
        if (part) {   // 0.1.3.235: its zones torn and a hit of 1000 (its health is not its life)
            if (!KillPart(me, enemy, "super kinesis")) return;
            InterlockedIncrement(&killed);
            killstats::Note(me, kTkInflictor, enemy);
            StartRegrab(GetTickCount(), enemy);
            return;
        }
        if (kind == coop_bot::EnemyKind::TubeBeetle) {
            const uint32_t chc = hits::FindHealthComponent(enemy);
            if (!chc || !hits::CallSetHealth(chc, 0.0f)) {
                if (InterlockedIncrement(&pressLines) <= 300) gate::Event("super kinesis: the crawler's health could not be set (component %08X)", chc);
                return;
            }
            InterlockedIncrement(&killed);
            killstats::Note(me, kTkInflictor, enemy);
            StartRegrab(GetTickCount(), enemy);
            if (InterlockedIncrement(&pressLines) <= 300) gate::Event("super kinesis: crawler %08X at %.1f m killed quietly (sac untouched); its body into the kinesis", enemy, distance);
            return;
        }
        // a pack member (27.11. (9), the user: "forget picking them up, rip off a limb and kill them"):
        // the first limb that comes off, then dead; nothing goes into the kinesis
        const bool pack = kind == coop_bot::EnemyKind::Pack;
        coop_bot::Vec3 packLimbAt{};
        bool packLimbKnown = false;
        bool tornDead = false;
        if (pack) {
            // 28.11.: any of its limbs (the user: "allow SK pulling any limb from a pack and kill"), picked
            // at random, torn off by a hit whose damage kills it (the game's own death, its kill counted)
            uint32_t have[4]{};
            int n = 0;
            for (uint32_t z : {1u, 2u, 3u, 4u})
                if (HasZone(enemy, z)) have[n++] = z;
            int limb = -1;
            for (int tries = 0; n && tries < n && limb < 0; ++tries) {
                const uint32_t z = have[(GetTickCount() / 7u + static_cast<unsigned>(tries)) % static_cast<unsigned>(n)];
                packLimbKnown = JointWorld(enemy, JointOf(enemy, z), packLimbAt);
                pullLethal = true;
                const bool hit = HitZone(enemy, z, me);
                pullLethal = false;
                if (hit || CutZone(enemy, z)) { limb = static_cast<int>(z); InterlockedIncrement(&armsCut); }
                float left = 1.0f;
                const uint32_t hc0 = hits::FindHealthComponent(enemy);
                if (hit && hc0 && Read(hc0 + hits::kHealthCurrent, &left, 4) && !(left > 0.0f)) tornDead = true;
            }
            if (limb < 0) packLimbKnown = false;
            if (InterlockedIncrement(&pressLines) <= 300)
                gate::Event("super kinesis: pack member %08X: %s%s", enemy, limb >= 0 ? "a limb torn off (zone " : "no limb zone to tear", limb >= 0 ? (tornDead ? "): the tear killed it" : "): still alive, finished") : "");
        }
        const uint32_t hc = hits::FindHealthComponent(enemy);
        if (tornDead) {   // dead by the tear: the kill counted by the game's own hit; the limb into the kinesis
            InterlockedIncrement(&killed);
            if (packLimbKnown) { StartRegrab(GetTickCount(), enemy, true); regrabHasPoint = true; regrabPoint = packLimbAt; }
            return;
        }
        if (!hc || !hits::CallSetHealth(hc, 0.0f)) {
            if (InterlockedIncrement(&pressLines) <= 300) gate::Event("super kinesis: the %s's health could not be set (component %08X)", KindName(kind), hc);
        } else {
            InterlockedIncrement(&killed);
            killstats::Note(me, kTkInflictor, enemy);   // no hit to see it by: his kinesis kill
            // a crawler's body into the kinesis; a pack member's torn limb (27.11. (10), the user: "the
            // torn limb should be in kinesis"): the grab aims where it came off
            if (!pack) StartRegrab(GetTickCount(), enemy);
            else if (packLimbKnown) { StartRegrab(GetTickCount(), enemy, true); regrabHasPoint = true; regrabPoint = packLimbAt; }
            if (InterlockedIncrement(&pressLines) <= 300) gate::Event("super kinesis: killed a %s at %.1f m%s", KindName(kind), distance, pack ? "" : "; its body into the kinesis");
        }
        return;
    }
    const bool slasher = kind == coop_bot::EnemyKind::Slasher, exploder = kind == coop_bot::EnemyKind::Exploder, brute = kind == coop_bot::EnemyKind::Brute;
    const bool leaper = kind == coop_bot::EnemyKind::Leaper;   // 27.11. (4): its tail blade (zone 5, the tail)
    // 0.225 (the user): a Puker loses zones 0, 1 and 2 (head, front limbs), one a pull; a Divider every
    // limb and its head, one a pull, and a leg (zones 3, 4) pulled kills it, which is its split into parts
    const bool puker = kind == coop_bot::EnemyKind::Puker, divider = kind == coop_bot::EnemyKind::DividerCore;
    // 0.1.3.273 (the user: "cant pull blades from stalker"; a stalker was never in this list, so a press
    // at one did nothing): its arms (zones 1, 2), then its legs, one a pull; each zone's joint logged
    const bool stalker = kind == coop_bot::EnemyKind::Stalker;
    if (!pull || (!slasher && !exploder && !brute && !leaper && !puker && !divider && !stalker)) return;
    if (divider) {   // its joint map once, to check which zones are its legs
        static bool dumped = false;
        if (!dumped) { dumped = true; int js[4]{}; JointsOfZone(enemy, 3, js, 4, "divider"); }
    }
    // a pregnant is a slasher of the game's class on another skeleton (26.11.: its zone 1 is joint 37, a
    // slasher's 33): every limb zone it has, one a pull, and it is not killed for its arms
    const bool pregnant = slasher && JointOf(enemy, 1) >= 0 && JointOf(enemy, 1) != 33;
    unsigned& mask = MaskOf(enemy);
    int cutNow = 0;
    // a slasher: its arms (the blades), one a pull; an exploder: its appendages first (the sac is
    // one of zones 5 to 9, 26.11.: cutting both arms left it on), then the arms
    // (26.11.: a pregnant is a slasher of the game's class with another body: its blades are not
    // zones 1 and 2 alone; every limb zone the body has, one a pull)
    static const uint32_t kSlasherZones[] = {1, 2}, kPregnantZones[] = {1, 2, 3, 4, 5, 6, 7, 8, 9}, kExploderZones[] = {3, 4, 0},   // 27.11. (6): zones 1 and 2 are its legs (joints 6, 35); 5 to 9 cut nothing
                          kBruteZones[] = {1, 2}, kLeaperZones[] = {5}, kPukerZones[] = {0, 1, 2}, kDividerZones[] = {1, 2, 3, 4, 0}, kStalkerZones[] = {1, 2, 3, 4};
    const uint32_t* zones = pregnant ? kPregnantZones : slasher ? kSlasherZones : brute ? kBruteZones : leaper ? kLeaperZones : puker ? kPukerZones : divider ? kDividerZones : stalker ? kStalkerZones : kExploderZones;
    const int zoneCount = pregnant ? 9 : slasher || brute ? 2 : leaper ? 1 : divider ? 5 : stalker ? 4 : 3;   // an exploder: zones 3, 4, 0 (its sac); a puker 0, 1, 2
    coop_bot::Vec3 cutAt{};
    bool cutAtKnown = false;
    // 27.11. (7): an exploder's sac (zone 6) has no joint by ZoneOfJoint: its own joints, from the
    // ragdoll's maps, are cut straight off (their joint map dumped once, for the next fix)
    // 0.213: AUTO takes zone 4 first (the user: "make AUTO use zone 4 on exploders"; the debug pad's
    // forced zone 4 pulled the whole sac: 0.211 "forced zone 4 on a exploder ...: cut (joint 18)"),
    // cut as the forced zone cuts it; the sac's own joints stay the fallback below
    if (exploder && !(mask & (1u << 4))) {
        mask |= 1u << 4;
        int joint = JointOf(enemy, 4);
        cutAtKnown = JointWorld(enemy, joint, cutAt);
        bool cut = joint >= 0 && CutZone(enemy, 4);
        if (!cut) {
            int js[4]{};
            const int n = JointsOfZone(enemy, 4, js, 4, nullptr);
            for (int i = n - 1; i >= 0 && !cut; --i) {
                joint = js[i];
                cutAtKnown = JointWorld(enemy, joint, cutAt);
                cut = CutJoint(enemy, joint);
            }
        }
        if (cut) { ++cutNow; InterlockedIncrement(&armsCut); InterlockedIncrement(&sacJointCuts); }
        if (InterlockedIncrement(&pressLines) <= 300) gate::Event("super kinesis: exploder %08X zone 4 (AUTO, joint %d): %s", enemy, joint, cut ? "cut, the sac with it" : "nothing to cut");
    }
    if (exploder && !cutNow && !(mask & (1u << 6))) {
        mask |= 1u << 6;
        static bool dumped = false;
        int sac[4]{};
        const int n = JointsOfZone(enemy, 6, sac, 4, dumped ? nullptr : "exploder");
        dumped = true;
        for (int i = n - 1; i >= 0 && !cutNow; --i) {   // the last listed: the outermost (a parent comes first)
            cutAtKnown = JointWorld(enemy, sac[i], cutAt);
            if (CutJoint(enemy, sac[i])) { ++cutNow; InterlockedIncrement(&armsCut); InterlockedIncrement(&sacJointCuts); }
            if (InterlockedIncrement(&pressLines) <= 300) gate::Event("super kinesis: exploder %08X sac joint %d (of %d): %s", enemy, sac[i], n, cutNow ? "cut" : "not cut");
        }
        if (!n && InterlockedIncrement(&pressLines) <= 300) gate::Event("super kinesis: exploder %08X: no joint carries zone 6 (its sac)", enemy);
    }
    for (int i = 0; i < zoneCount && !cutNow; ++i) {
        const uint32_t zone = zones[i];
        if (mask & (1u << zone)) continue;
        cutAtKnown = JointWorld(enemy, JointOf(enemy, zone), cutAt);   // the loop stops at the first cut: this one's joint
        mask |= 1u << zone;   // tried: never twice on one body
        // a brute: the limb cut alone, no hit (27.11. (4): brutes died when an arm was pulled); 28.11.: the
        // cut then hurts it by its limb's health too, as the others' tears do (never the last point)
        const float limbBefore = ZoneHealthOf(enemy, zone);
        float bodyBefore = 0.0f;
        if (const uint32_t bhc = brute ? hits::FindHealthComponent(enemy) : 0) Read(bhc + hits::kHealthCurrent, &bodyBefore, 4);
        // 0.225: a Divider's leg (zones 3, 4): the hit kills it and carries 0x200 at +0x54, which is how the
        // game's DividerCore::OnDismember (0x012F68D0) splits it into its five parts at death
        const bool dividerLeg = divider && (zone == 3 || zone == 4);
        pullLethal = dividerLeg;
        pullExtraFlags = dividerLeg ? 0x200u : 0u;
        const bool hitOk = !brute && HitZone(enemy, zone, me);
        pullLethal = false;
        pullExtraFlags = 0;
        if (hitOk) { ++cutNow; InterlockedIncrement(&armsCut); }
        else if (CutZone(enemy, zone)) {
            ++cutNow;
            InterlockedIncrement(&armsCut);
            if (brute && limbBefore > 0.0f) TearBodyDamage(enemy, bodyBefore, std::max(1.0f, limbBefore * static_cast<float>(tearPercent) / 100.0f), false);
        }
        if (dividerLeg && cutNow) {
            float left = 1.0f;
            const uint32_t dhc = hits::FindHealthComponent(enemy);
            if (dhc) Read(dhc + hits::kHealthCurrent, &left, 4);
            if (dhc && left > 0.0f && hits::CallSetHealth(dhc, 0.0f)) left = 0.0f;   // the hit left it standing: its death (the split) by its health
            if (!(left > 0.0f)) { InterlockedIncrement(&killed); killstats::Note(me, kTkInflictor, enemy); }
            if (InterlockedIncrement(&pressLines) <= 300) gate::Event("super kinesis: Divider %08X leg (zone %u) pulled: %s", enemy, zone, left > 0.0f ? "it still stands" : "dead, so it splits");
        }
        if (stalker && InterlockedIncrement(&pressLines) <= 300) gate::Event("super kinesis: stalker %08X zone %u (joint %d): %s", enemy, zone, JointOf(enemy, zone), cutNow ? "cut" : "nothing cut");
        if (cutNow && (slasher || brute || leaper || exploder || puker || divider || stalker)) break;   // one part a pull
        if (InterlockedIncrement(&pressLines) <= 300) gate::Event("super kinesis: %s zone %u is joint %d", KindName(kind), zone, JointOf(enemy, zone));
    }
    if (cutNow) Stagger(enemy, GetTickCount());
    // an exploder's sac (one of its arms) cut off: the grab after it takes the loose piece (the
    // kinesis prefers cut parts, runtime_coop_buffs.inc pick)
    // an exploder's sac (27.11. (4), the user's choice): once something came off it, the loose piece goes
    // into the kinesis (the grab after it aims at the exploder, where its sac lies)
    if (cutNow && !exploder && GrabLivingOn()) {
        StartRegrab(GetTickCount(), enemy, true);   // the blade (or tail, or arm) into the kinesis
        regrabHasPoint = cutAtKnown; regrabPoint = cutAt;
    }
    if (exploder && cutNow && GrabLivingOn()) {
        StartRegrab(GetTickCount(), enemy, true);
        regrabHasPoint = cutAtKnown; regrabPoint = cutAt;
        if (InterlockedIncrement(&pressLines) <= 300) gate::Event("super kinesis: an exploder's part cut: it goes into the kinesis");
    }
    // 0.1.3.296 (the user: "when 'super kenisis' grabs a living enemy, kill the enemy"): the enemy the press
    // took its part from dies as well. After both regrab blocks, so the part (never the corpse: too big for
    // the hands) is what goes into the kinesis, and the body lies where it stood: dead, so the next press's
    // cast can see it as it sees every dead body. A pregnant and a Divider go through their own death (the
    // split); a Divider leg's pull that already killed it reads as dead and is not counted twice. [Buffs]
    // SuperKinesisKillGrabbed = 0 goes back to the limb pulls alone.
    if (cutNow && killGrabbed) KillGrabbed(me, enemy, kind);
    // a slasher with both arms gone dies (26.11. (2): the rule "no limb left" waited on its legs)
    if (slasher && !pregnant && (mask & 0x6u) == 0x6u) {
        const uint32_t hc = hits::FindHealthComponent(enemy);
        float health = 0.0f;
        if (hc && Read(hc + hits::kHealthCurrent, &health, 4) && health > 0.0f && hits::CallSetHealth(hc, 0.0f)) {
            InterlockedIncrement(&killed);
            killstats::Note(me, kTkInflictor, enemy);   // no hit to see it by: his kinesis kill
            if (InterlockedIncrement(&pressLines) <= 300) gate::Event("super kinesis: the slasher has no arms left: killed");
        }
    }
    if (InterlockedIncrement(&pressLines) <= 300)
        gate::Event("super kinesis: %s at %.1f m: %d part(s) cut (zones tried %X)", pregnant ? "pregnant" : KindName(kind), distance, cutNow, mask);
}
// 0.1.3.273: whether a press now would be Super Kinesis's (an enemy in its aim that it pulls or kills):
// then the game's own kinesis pick of that press takes nothing (pick::OnChoose); the grab after the
// pull or kill (StartRegrab) takes the part or the body. Before, the press's own pick took any blade
// lying near the aim first ("the grab after the kill took something else ... class 0175CCB0").
volatile LONG ownPicksHeld = 0;
bool PressWillAct(uint32_t me) {
    if (!me || regrabStep || !On(survival_buffs::kSuperKinesis) || (!pull && !killSmall && !GrabLivingOn())) return false;
    if (wholeGrab.actor) return false;   // the native attack is scoped to the requested target
    coop_bot::EnemyKind kind = coop_bot::EnemyKind::Unknown;
    float distance = 0.0f;
    const uint32_t enemy = Target(me, kind, distance);
    if (!enemy) return false;
    if (zoneCheat >= 0) return true;
    using coop_bot::EnemyKind;
    if (LiveKind(kind) && GrabLivingOn()) return false;   // the input filter consumed a successful live grab
    const bool small = kind == EnemyKind::Pack || kind == EnemyKind::TubeBeetle || kind == EnemyKind::DividerPart;
    if (small) return killSmall || GrabLivingOn();
    const bool pulled = kind == EnemyKind::Slasher || kind == EnemyKind::Exploder || kind == EnemyKind::Brute || kind == EnemyKind::Leaper || kind == EnemyKind::Puker ||
                        kind == EnemyKind::DividerCore || kind == EnemyKind::Stalker;
    if (!pulled || !pull || !GrabLivingOn()) return false;
    if (kind == EnemyKind::Slasher && (MaskOf(enemy) & 0x6u) == 0x6u) return false;   // both arms tried: the kinesis as usual
    if (InterlockedIncrement(&ownPicksHeld) <= 40)
        gate::Event("super kinesis: the press's own kinesis pick held back (the %s %08X at %.1f m is Super Kinesis's): the grab after it takes its part", KindName(kind), enemy, distance);
    return true;
}
void Install(const std::string& file) {
    bot::humanTkRedirect = RegrabAim;
    pull = GetPrivateProfileIntA("Buffs", "SuperKinesisPull", 1, file.c_str()) != 0;
    crawlerOneShot = GetPrivateProfileIntA("Buffs", "CrawlerOneShot", 1, file.c_str()) != 0;
    padControls = GetPrivateProfileIntA("Buffs", "SuperKinesisPadZone", 1, file.c_str()) != 0;
    tearPercent = std::min(1000u, static_cast<unsigned>(GetPrivateProfileIntA("Buffs", "SuperKinesisTearPercent", 100, file.c_str())));
    killSmall = GetPrivateProfileIntA("Buffs", "SuperKinesisKillSmall", 1, file.c_str()) != 0;
    killGrabbed = GetPrivateProfileIntA("Buffs", "SuperKinesisKillGrabbed", 1, file.c_str()) != 0;   // 0.1.3.296 (the user): the enemy whose part the press took dies too
    const int r = static_cast<int>(GetPrivateProfileIntA("Buffs", "SuperKinesisRange", 100, file.c_str()));   // 0.1.3.261: 100 (the user), at most 150
    range = static_cast<float>(r < 3 ? 3 : r > 150 ? 150 : r);
    {   // 0.1.3.278 (the user: "add ini option to set delay from killing enemy to grabbing with SK")
        const int d = static_cast<int>(GetPrivateProfileIntA("Buffs", "SuperKinesisGrabDelayMs", 300, file.c_str()));
        grabDelayMs = static_cast<DWORD>(d < 0 ? 0 : d > 5000 ? 5000 : d);
        gate::Event("super kinesis: the grab follows a kill or pull after %lu ms ([Buffs] SuperKinesisGrabDelayMs)", static_cast<unsigned long>(grabDelayMs));
    }
    pullByHit = GetPrivateProfileIntA("Buffs", "SuperKinesisPullByHit", 1, file.c_str()) != 0;
    pullFullHit = GetPrivateProfileIntA("Buffs", "SuperKinesisPullFullHit", 1, file.c_str()) != 0;
    minLaunchPower = static_cast<float>(GetPrivateProfileIntA("Buffs", "SuperKinesisLaunchPower", 150, file.c_str()));
    superKinesisMin = static_cast<float>(GetPrivateProfileIntA("Buffs", "SuperKinesisMinDamage", 20, file.c_str()));
    pullDamage = static_cast<float>(GetPrivateProfileIntA("Buffs", "SuperKinesisPullDamage", 25, file.c_str()));
    if (minLaunchPower < 1.0f) minLaunchPower = 1.0f;
    const int st = static_cast<int>(GetPrivateProfileIntA("Buffs", "SuperKinesisStaggerMs", 0, file.c_str()));
    staggerMs = static_cast<DWORD>(st < 0 ? 0 : st > 5000 ? 5000 : st);
}
}  // namespace superk
// 0.222: REPELLANT (the user: "a buff that kills and throws enemies within 3 m of Isaac as if they
// were thrown with kinesis"). While it runs for this Isaac, every 0.1 s each living enemy within
// RepellantMeters (the SimManager's and the director's) takes one killing hit the way the game takes
// a kinesis hit: the last gun hit's template (hitmsg), marked as his kinesis (inflictor 0x40000),
// aimed straight away from Isaac (the hit's direction +0x70, a little upward) with RepellantForce
// (+0x7C, 5 on a gun shot), through superk::CallHit (the game's whole handler, the hit reaction with
// it). No template yet (no gun hit this session): the health set to 0 instead (no throw).
// Never the unkillable ones (bosses, nests, tentacles, Guardians); the Ubermorph loses its limbs (0.224).
// 0.1.3.349 (the user: "repell's ability to push enemys away was never finished"): the hit's
// direction (+0x70) and push (+0x7C) never moved a body - the game's knockback is not part of this
// hit path (the mine pull's first game log said the same: the one 0-amount hit taken came without
// a drag, the rest refused by the game's gate). The throw is the body's own now: a kill launches
// it away from Isaac at a RepellantForce-scaled speed and ThrowTick flies it (bot::MoveEntity, the
// necro vent rescue's way) under gravity until it lands.
namespace repel {
float meters = 4.0f, force = 40.0f, shoveSpeed = 25.0f;   // 0.224: RepellantMeters 100; shoveSpeed (0.X): push-away speed
volatile LONG hits = 0, quiet = 0, refused = 0, lines = 0;
DWORD lastAt = 0;
alignas(16) unsigned char dd[hitmsg::kTemplateBytes];
// 0.1.3.349: the bodies in flight. A launch registers the body, its speed away from Isaac (a
// little up, as the hit aimed) and the ground it left from; ThrowTick integrates the arc every
// frame and writes the position with bot::MoveEntity until the body is back at its launch height
// (it landed), 2.5 s passed or the entity is gone. 32 slots; the oldest is recycled when full.
struct Throw { uint32_t e = 0; float x = 0, y = 0, z = 0, vx = 0, vy = 0, vz = 0, floorY = 0; DWORD at = 0; };
Throw thrown[32]{};
volatile LONG throwLines = 0;
// 0.1.3.361 (the user: "repel sometimes pushes enemies through walls"): bot::MoveEntity sets the
// position outright, so nothing stopped a shove or a throw at a wall. Before each move the game's own
// line-of-sight ray (bot::CastRay) runs from the enemy along the move, at knee and chest height, out
// to the step plus kBodyRoom: the move is cut to stop kBodyRoom short of whatever it hits (a wall, a
// crate, another body). A ray that cannot be cast moves nothing. Returns how far it may go (0..want).
constexpr float kBodyRoom = 0.6f;
volatile LONG wallStops = 0, rayFails = 0, wallLines = 0;
float FreeRun(uint32_t enemy, const coop_bot::Vec3& from, const coop_bot::Vec3& dir, float want) {
    if (!(want > 0.0f)) return 0.0f;
    const float reach = want + kBodyRoom;
    float allowed = want;
    for (float h : {0.5f, 1.2f}) {
        const coop_bot::Vec3 a{from.x, from.y + h, from.z}, b{from.x + dir.x * reach, from.y + h + dir.y * reach, from.z + dir.z * reach};
        float fraction = 1.0f;
        uint32_t hit = 0;
        if (!bot::CastRay(a, b, enemy, fraction, hit)) {
            if (InterlockedIncrement(&rayFails) == 1) gate::Event("repellant: the wall ray could not be cast: nothing is moved until it can");
            return 0.0f;
        }
        if (fraction >= 0.999f || hit == enemy || (hit && hit - 0x10 == enemy)) continue;
        const float room = fraction * reach - kBodyRoom;
        if (room < allowed) allowed = room;
    }
    if (allowed < want) {
        InterlockedIncrement(&wallStops);
        if (InterlockedIncrement(&wallLines) <= 20)
            gate::Event("repellant: %08X stopped short of a wall (%.2f of %.2f m)", enemy, allowed > 0.0f ? allowed : 0.0f, want);
    }
    return allowed > 0.0f ? allowed : 0.0f;
}
DWORD lastThrowAt = 0;
void LaunchThrow(uint32_t enemy, const coop_bot::Vec3& at, const coop_bot::Vec3& from) {
    Throw* s = nullptr;
    for (Throw& t : thrown) if (!t.e) { s = &t; break; }
    if (!s) for (Throw& t : thrown) if (!s || t.at < s->at) s = &t;
    if (!s) return;
    coop_bot::Vec3 dir = coop_bot::Sub(at, from);
    dir.y = 0.0f;
    float len = coop_bot::Length(dir);
    if (len < 0.01f) { dir = {1.0f, 0.0f, 0.0f}; len = 1.0f; }
    dir = coop_bot::Scale(dir, 1.0f / len);
    dir.y = 0.35f;   // up a little: thrown off, not into the floor
    dir = coop_bot::Scale(dir, 1.0f / coop_bot::Length(dir));
    const float speed = 1.0f + force * 0.15f;   // the default 40 leaves at 7 m/s; 5 (a gun shot's push) at 1.75
    *s = Throw{enemy, at.x, at.y, at.z, dir.x * speed, dir.y * speed, dir.z * speed, at.y, GetTickCount()};
    if (InterlockedIncrement(&throwLines) <= 12)
        gate::Event("repellant: %08X thrown off at %.1f m/s (force %.0f)", enemy, speed, force);
}
void ThrowTick(DWORD now) {
    const float dt = lastThrowAt ? static_cast<float>(static_cast<LONG>(now - lastThrowAt)) / 1000.0f : 0.0f;
    lastThrowAt = now;
    if (!(dt > 0.0f) || dt > 0.05f) return;   // a stalled frame: the arc waits for the next one
    for (Throw& t : thrown) {
        if (!t.e) continue;
        uint32_t vt = 0;
        if (!Read(t.e, &vt, 4) || static_cast<LONG>(now - t.at) > 2500) { t = Throw{}; continue; }   // gone, or its time is up
        t.vy -= 15.0f * dt;   // gravity, a touch heavy so the arc reads as a throw
        {   // 0.1.3.361: a wall ends the flight (the body's own physics takes it from there)
            const float sx = t.vx * dt, sz = t.vz * dt, flat = std::sqrt(sx * sx + sz * sz);
            if (flat > 0.0001f && FreeRun(t.e, coop_bot::Vec3{t.x, t.y, t.z}, coop_bot::Vec3{sx / flat, 0.0f, sz / flat}, flat) < flat) { t = Throw{}; continue; }
        }
        t.x += t.vx * dt; t.y += t.vy * dt; t.z += t.vz * dt;
        if (t.y <= t.floorY && t.vy < 0.0f) { t = Throw{}; continue; }   // it landed: the body's own physics takes it from here
        bot::MoveEntity(t.e, coop_bot::Vec3{t.x, t.y, t.z}, 0.0f);
    }
}
bool Killable(coop_bot::EnemyKind k) {
    using EK = coop_bot::EnemyKind;
    return k != EK::Unknown && k != EK::Hunter && k != EK::Boss && k != EK::Nest && k != EK::GuardianTentacle && k != EK::Guardian;
}
void Strike(uint32_t me, uint32_t enemy, coop_bot::EnemyKind kind, const coop_bot::Vec3& mine, const coop_bot::Vec3& at, uint32_t hc, float health) {
    bool done = false;
    {   // 0.224: always (the saved or built-in template when this session had no gun hit)
        const unsigned char* tp = hitmsg::Template();
        std::memset(dd, 0, sizeof(dd));
        for (uint32_t o : {0x00u, 0x54u, 0x5Cu, 0x60u, 0x64u, 0x68u, 0x6Cu, 0x90u}) std::memcpy(dd + o, tp + o, 4);
        coop_bot::Vec3 dir = coop_bot::Sub(at, mine);
        dir.y = 0.0f;
        float len = coop_bot::Length(dir);
        if (len < 0.01f) { dir = {1.0f, 0.0f, 0.0f}; len = 1.0f; }
        dir = coop_bot::Scale(dir, 1.0f / len);
        dir.y = 0.35f;   // up a little: thrown off, not into the floor
        dir = coop_bot::Scale(dir, 1.0f / coop_bot::Length(dir));
        const float where[4] = {at.x, at.y + 1.0f, at.z, 1.0f};
        const float d[3] = {dir.x, dir.y, dir.z};
        const float amount = health + 100.0f;
        int joint = superk::JointOf(enemy, 10);
        const uint32_t part = joint >= 0 ? static_cast<uint32_t>(joint) : 0u, attacker = me + 0x10, inflictor = kTkInflictor;
        std::memcpy(dd + 0x40, where, 16);
        std::memcpy(dd + 0x50, &amount, 4);
        std::memcpy(dd + 0x58, &part, 4);
        std::memcpy(dd + 0x70, d, 12);
        std::memcpy(dd + 0x7C, &force, 4);
        std::memcpy(dd + 0x80, &attacker, 4);
        std::memcpy(dd + 0x94, &inflictor, 4);
        const int r = superk::CallHit(enemy, hc, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(dd)));
        float after = 1.0f;
        Read(hc + hits::kHealthCurrent, &after, 4);
        done = r == 1 && !(after > 0.0f);
        if (done) {
            InterlockedIncrement(&hits);
            LaunchThrow(enemy, at, mine);   // 0.1.3.349: the body flies off away from Isaac (the hit's own push never did)
        }
        if (InterlockedIncrement(&lines) <= 40)
            gate::Event("repellant: %s %08X at %.1f m: kinesis hit %s (health %.0f -> %.0f, force %.0f, template: %s)", superk::KindName(kind), enemy, coop_bot::Distance(at, mine),
                        r == 1 ? "taken" : r == 0 ? "refused" : "FAULT", health, after, force, hitmsg::tmplSource);
    }
    if (!done) {
        if (hits::CallSetHealth(hc, 0.0f)) {
            InterlockedIncrement(&quiet);
            LaunchThrow(enemy, at, mine);   // 0.1.3.349: the quiet kill is thrown too
            if (InterlockedIncrement(&lines) <= 40)
                gate::Event("repellant: %s %08X killed by its health (the hit did not kill it)", superk::KindName(kind), enemy);
        } else {
            InterlockedIncrement(&refused);
        }
    }
    killstats::Note(me, kTkInflictor, enemy);
}
// 0.1.3.356 (the user: "make the kinesis effect from repel stagger enemies every time it hits them and
// deal a small amount of damage, if it kills an enemy that enemy's body should be thrown away with
// force"): every RepellantHitMs per enemy the push lands as the game's own kinesis hit (superk::CallHit:
// the gate takes RepellantHitDamage, the hit reaction 0x00ECAF60 is the stagger), aimed away from Isaac
// with RepellantForce; a hit that kills throws the body off (LaunchThrow) and counts as a kinesis kill.
unsigned hitMs = 700;
float hitDamage = 5.0f;
struct Pulsed { uint32_t e; DWORD at; };
Pulsed pulsed[32]{};
volatile LONG pulses = 0, pulseKills = 0, pulseRefused = 0, pulseLines = 0;
bool PulseDue(uint32_t e, DWORD now) {
    for (Pulsed& p : pulsed) if (p.e == e) { if (now - p.at < hitMs) return false; p.at = now; return true; }
    Pulsed* s = nullptr;
    for (Pulsed& p : pulsed) if (!p.e || now - p.at > 10000) { s = &p; break; }
    if (!s) { s = &pulsed[0]; for (Pulsed& p : pulsed) if (p.at < s->at) s = &p; }
    *s = Pulsed{e, now};
    return true;
}
void Pulse(uint32_t me, uint32_t enemy, coop_bot::EnemyKind kind, const coop_bot::Vec3& mine, const coop_bot::Vec3& at, uint32_t hc, float health) {
    const unsigned char* tp = hitmsg::Template();
    std::memset(dd, 0, sizeof(dd));
    for (uint32_t o : {0x00u, 0x54u, 0x5Cu, 0x60u, 0x64u, 0x68u, 0x6Cu, 0x90u}) std::memcpy(dd + o, tp + o, 4);
    coop_bot::Vec3 dir = coop_bot::Sub(at, mine);
    dir.y = 0.0f;
    float len = coop_bot::Length(dir);
    if (len < 0.01f) { dir = {1.0f, 0.0f, 0.0f}; len = 1.0f; }
    dir = coop_bot::Scale(dir, 1.0f / len);
    dir.y = 0.35f;
    dir = coop_bot::Scale(dir, 1.0f / coop_bot::Length(dir));
    const float where[4] = {at.x, at.y + 1.0f, at.z, 1.0f};
    const float d[3] = {dir.x, dir.y, dir.z};
    const float amount = hitDamage;
    const int joint = superk::JointOf(enemy, 10);
    const uint32_t part = joint >= 0 ? static_cast<uint32_t>(joint) : 0u, attacker = me + 0x10, inflictor = kTkInflictor;
    std::memcpy(dd + 0x40, where, 16);
    std::memcpy(dd + 0x50, &amount, 4);
    std::memcpy(dd + 0x58, &part, 4);
    std::memcpy(dd + 0x70, d, 12);
    std::memcpy(dd + 0x7C, &force, 4);
    std::memcpy(dd + 0x80, &attacker, 4);
    std::memcpy(dd + 0x94, &inflictor, 4);
    const int r = superk::CallHit(enemy, hc, static_cast<uint32_t>(reinterpret_cast<uintptr_t>(dd)));
    float after = health;
    Read(hc + hits::kHealthCurrent, &after, 4);
    const bool killed = r == 1 && !(after > 0.0f);
    if (r == 1) InterlockedIncrement(&pulses); else InterlockedIncrement(&pulseRefused);
    if (killed) {
        InterlockedIncrement(&pulseKills);
        LaunchThrow(enemy, at, mine);
        killstats::Note(me, kTkInflictor, enemy);
    }
    if (InterlockedIncrement(&pulseLines) <= 40)
        gate::Event("repellant: %s %08X at %.1f m: kinesis pulse %s (health %.0f -> %.0f, damage %.0f)%s", superk::KindName(kind), enemy, coop_bot::Distance(at, mine),
                    r == 1 ? "taken (stagger)" : r == 0 ? "refused" : "FAULT", health, after, hitDamage, killed ? ", killed: body thrown" : "");
}
// 0.224 (the user: "have repellant dismember the ubermorph"): it cannot die (it regrows), so every
// limb it has comes off by the pull's hit (superk::HitZone: the game's whole hit, the reaction with
// it), at most once a second per Ubermorph; a limb the hit leaves is cut.
struct UberSeen { uint32_t e; DWORD at; };
UberSeen ubers[8]{};
volatile LONG uberTears = 0;
void TearUber(uint32_t me, uint32_t e, const coop_bot::Vec3& at, const coop_bot::Vec3& mine, DWORD now) {
    UberSeen* u = nullptr;
    for (UberSeen& s : ubers) if (s.e == e) u = &s;
    if (!u) { u = &ubers[0]; for (UberSeen& s : ubers) if (!s.e || now - s.at > 10000) { u = &s; break; } *u = UberSeen{e, 0}; }
    if (u->at && now - u->at < 1000) return;
    u->at = now;
    int torn = 0;
    for (uint32_t z : {1u, 2u, 3u, 4u, 0u}) {
        if (!superk::HasZone(e, z)) continue;
        if (superk::HitZone(e, z, me) || superk::CutZone(e, z)) { ++torn; InterlockedIncrement(&uberTears); }
    }
    if (torn && InterlockedIncrement(&lines) <= 40) gate::Event("repellant: Ubermorph %08X at %.1f m: %d limb(s) torn off", e, coop_bot::Distance(at, mine), torn);
}
// Push an in-range living enemy away from Isaac by REPOSITIONING it (0.1.3.351 fix): a body-velocity
// write is overwritten every frame by a living enemy's AI, so the first attempt - SetRagdollLinearVelocity
// on the ragdoll bodies - did not repel anything. bot::MoveEntity writes the entity's and character
// controller's world matrix directly, so it moves a living enemy; no damage, no kill (health untouched).
// The direction is flat, from Isaac to the enemy; `dt` is the tick's seconds and step = shoveSpeed * dt
// is how far this push goes. Safe when Kinesis itself is not installed. Returns true if it moved.
bool Shove(uint32_t enemy, const coop_bot::Vec3& mine, const coop_bot::Vec3& at, float dt) {
    coop_bot::Vec3 dir = coop_bot::Sub(at, mine);
    dir.y = 0.0f;
    float len = coop_bot::Length(dir);
    if (len < 0.01f) { dir = {1.0f, 0.0f, 0.0f}; } else dir = coop_bot::Scale(dir, 1.0f / len);
    const float step = FreeRun(enemy, at, dir, shoveSpeed * dt);   // 0.1.3.361: never through a wall
    if (!(step > 0.001f)) return false;
    const coop_bot::Vec3 to{at.x + dir.x * step, at.y, at.z + dir.z * step};
    InterlockedIncrement(&hits);
    return bot::MoveEntity(enemy, to, 0.0f);
}
void Tick(DWORD now) {
    ThrowTick(now);   // 0.1.3.349: a body in flight keeps flying after the buff ran out (or the level moved on)
    if (!On(survival_buffs::kRepellant) || now - lastAt < 100) return;
    const float dt = std::min((lastAt ? static_cast<float>(now - lastAt) : 100.0f) / 1000.0f, 0.1f);
    lastAt = now;
    const uint32_t me = LocalCampaignPlayer();
    coop_bot::Vec3 mine{};
    if (!me || !bot_sense::Pos(me, mine)) return;
    // 0.1.3.233 (the user: Repellant as a filter, "so I can use it to find the enemies not affected by
    // Super Kinesis"): the same enemies Super Kinesis looks at, found the same way (superk::Target):
    // the SimManager's objects and the director's living enemies not among them; a kind the mod does
    // not know, a player and a Dementia hallucination (phantom::Is) are left, as Super Kinesis leaves
    // them (the PHANTOM curse's phasing enemies are ordinary enemies and are taken). What
    // survives it is what Super Kinesis cannot take.
    uint32_t sim = 0;
    if (!Read(base + 0x1C1C0A0, &sim, 4) || !sim) return;
    static uint32_t objs[4096];
    unsigned n = 0;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0;
            if (Read(node + 0x40, &object, 4) && object && n < std::size(objs) - 64) objs[n++] = object;
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
    n = marks::AddDirectorActors(objs, n, std::size(objs), "Repellant");
    for (unsigned i = 0; i < n; ++i) {
        const uint32_t e = objs[i];
        uint32_t vt = 0;
        if (!Read(e, &vt, 4)) continue;
        const auto k = bot_sense::KindOf(vt);
        const bool uber = k == coop_bot::EnemyKind::Hunter;
        if ((!Killable(k) && !uber) || IsPlayerOrNecroEntity(e) || phantom::Is(e)) continue;   // 0.1.3.233: as Super Kinesis (a Dementia hallucination is only on one screen)
        coop_bot::Vec3 at{};
        if (!bot_sense::Pos(e, at) || coop_bot::Distance(at, mine) > meters) continue;
        if (uber) { TearUber(me, e, at, mine, now); continue; }
        // 0.1.3.259 (the user chose "Remove them": 0.1.3.258's log: every part took the killing hit,
        // "health 15 -> 0", and went on living): a Divider part in range is deleted from the world
        // (the spawn test's DeleteRaw, BaseEntity delete 0x007568B0), counted as a Repellant kill
        // first. No death animation. At most one try per part every 2 s.
        if (k == coop_bot::EnemyKind::DividerPart) {
            if (!superk::PartTryDue(e, now, 2000)) continue;
            killstats::Note(me, kTkInflictor, e);
            const bool gone = debugmenu::spawntest::DeleteRaw(e);
            static volatile LONG partLines = 0;
            if (InterlockedIncrement(&partLines) <= 40)
                gate::Event("repellant: divider part %08X at %.1f m %s", e, coop_bot::Distance(at, mine), gone ? "removed from the world" : "could NOT be removed (fault)");
            continue;
        }
        const uint32_t hc = hits::FindHealthComponent(e);
        float health = 0.0f;
        if (!hc || !Read(hc + hits::kHealthCurrent, &health, 4) || !(health > 0.0f)) continue;
        // 0.1.3.351 (the user: repel did nothing - a body-velocity write is overridden by a living enemy's
        // AI). Reposition the in-range enemy outward with bot::MoveEntity (a direct transform override, so it
        // moves a living enemy); no damage, no kill. The game's hit handler is kept for the limb bomb (limbbomb::Blast).
        if (!Shove(e, mine, at, dt)) {
            if (InterlockedIncrement(&lines) <= 40)
                gate::Event("repellant: %s %08X at %.1f m: not shoved (a wall in the way, or no transform)", superk::KindName(k), e, coop_bot::Distance(at, mine));
        } else {
            tklook::Touch(e, now);   // 0.1.3.355: the kinesis look and sound on what is pushed
            if (InterlockedIncrement(&lines) <= 40)
                gate::Event("repellant: %s %08X at %.1f m shoved away (%.0f m/s)", superk::KindName(k), e, coop_bot::Distance(at, mine), shoveSpeed);
        }
        if (PulseDue(e, now)) Pulse(me, e, k, mine, at, hc, health);   // 0.1.3.356: stagger + damage; a kill is thrown
    }
}
void Install(const std::string& file) {
    const int m = static_cast<int>(GetPrivateProfileIntA("Buffs", "RepellantMeters", 4, file.c_str()));   // 0.224: 100; 0.1.3.265: 4 (the user)
    meters = static_cast<float>(m < 1 ? 1 : m > 200 ? 200 : m);
    const int f = static_cast<int>(GetPrivateProfileIntA("Buffs", "RepellantForce", 40, file.c_str()));
    force = static_cast<float>(f < 1 ? 1 : f > 200 ? 200 : f);
    const int s = static_cast<int>(GetPrivateProfileIntA("Buffs", "RepellantShoveSpeed", 25, file.c_str()));
    shoveSpeed = static_cast<float>(s < 1 ? 1 : s > 200 ? 200 : s);
    const int hm = static_cast<int>(GetPrivateProfileIntA("Buffs", "RepellantHitMs", 700, file.c_str()));
    hitMs = static_cast<unsigned>(hm < 100 ? 100 : hm > 10000 ? 10000 : hm);
    const int hd = static_cast<int>(GetPrivateProfileIntA("Buffs", "RepellantHitDamage", 5, file.c_str()));
    hitDamage = static_cast<float>(hd < 0 ? 0 : hd > 1000 ? 1000 : hd);
}
}  // namespace repel
namespace killstats {
bool PulledNow(uint32_t victim) { return victim && victim == superk::lastPullVictim && GetTickCount() - superk::lastPullAt < 2000; }
}  // namespace killstats
// What kinesis takes (26.11.): the pickup's sphere cast (PlayerFireTKSM::GetTargetPositionFromCast
// 0x008A3530, mode 0) hands its hits to the chooser 0x0089BE50 (thiscall(sm, hits, from, to), ret
// 0Ch, the index taken; hits at +0x10, 0x30 bytes each, the collidable at +0x28, count +0x14).
// Each hit's score is 0x0088AAB0 (cdecl(collidable, bool* by aim), the float in st0): the object's
// kinesis grab priority (TK data +0x88, the TKComponent's own via 0x00FE9CD0), -1 without a
// kinesis component; 0x0088B390 then drops the ones it may not take (immune, held, keyframed) to
// -1. The highest wins; on a tie, with the data's flag 0x800 at +0x24, the one nearest the aim.
// The game's priority knows nothing of blades: a box and a slasher's blade side by side went by
// how the data sets them. For this Isaac's own machine ([Kinesis] PreferBlades in DS2Survival.ini's
// [Buffs]: on) an object that impales (its kinesis launch damage, TK data +0x18, at least
// PreferBladeDamage) gets PreferBladeBonus on top, more for more damage; the body Super Kinesis
// just killed goes before everything while its regrab runs.
namespace pick {
bool on = true;
bool blades = true;     // 0.1.3.279: [Buffs] PreferBlades (on: `on` is whether the hooks are in)
bool canisters = true;  // 0.1.3.279 (the user): [Buffs] PreferCanisters: explosive and stasis canisters first too
float bladeDamage = 40.0f, bladeBonus = 1000.0f;
safetyhook::InlineHook chooseHook, priorityHook;
safetyhook::InlineHook eligibilityHook;
safetyhook::MidHook emptyCastHook, secondCastHook, packAnchorHook;
bool probeReady = false;
bool WholeGrabReady() { return probeReady; }
std::atomic<DWORD> probeUntil{0};
std::atomic<unsigned> probeCasts{0};
bool ProbeActive() {
    const DWORD until = probeUntil.load();
    return until && static_cast<LONG>(GetTickCount() - until) < 0;
}
bool ProbeReady() { return probeReady && bot::tkAttackInstalled; }
bool ToggleProbe() {
    if (ProbeActive()) { probeUntil.store(0); return false; }
    probeCasts.store(0);
    const DWORD until = GetTickCount() + 30000;
    probeUntil.store(until ? until : 1);
    gate::Event("kinesis live probe: ready for 30 seconds; Super Kinesis pulls suppressed");
    return true;
}
struct LiveProbe {
    unsigned cast = 0;
    uint32_t target = 0;
    unsigned hits = 0, matches = 0, checks = 0, targetChecks = 0, accepted = 0;
    unsigned chooserCalls = 0;
    bool Matches(uint32_t entity) const { return entity && target && (entity == target || entity + 0x10 == target); }
};
thread_local LiveProbe liveProbe;
uint32_t choosing = 0;   // this Isaac's machine is choosing (the priority hook's only caller is the chooser)
bool holding = false;     // 0.1.3.273: this pick is a Super Kinesis press's own: it takes nothing
volatile LONG picks = 0, bladesPreferred = 0, canistersPreferred = 0, bodies = 0, lines = 0;
DWORD pickNo = 0;
uint32_t EntityOfCollidable(uint32_t collidable) {
    signed char rel = 0;
    if (collidable < 0x10000 || !Read(collidable + 0x10, &rel, 1)) return 0;
    const uint32_t body = collidable + static_cast<int32_t>(rel);
    return body >= 0x10000 ? bot::EntityOfBody(body) : 0;
}
uint32_t ProbeTkComponent(uint32_t entity) {
    unsigned char type = 0;
    return entity && Read(base + bot::kTkTypeRva, &type, 1) && type ? bot::TkComponentOf(entity, type) : 0;
}
bool BeginProbe(void* sm) {
    if (!ProbeActive() || liveProbe.cast || superk::regrabStep || probeCasts.load() >= 8) return false;
    const uint32_t machine = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(sm));
    const uint32_t me = LocalCampaignPlayer();
    uint32_t owner = 0;
    if (!me || tk::BotMachine(machine) || !Read(machine + tk::kSmOwner, &owner, 4) ||
        (owner != me && owner != LocalSlotZeroEntity())) return false;
    liveProbe = {};
    liveProbe.cast = probeCasts.fetch_add(1) + 1;
    coop_bot::EnemyKind kind = coop_bot::EnemyKind::Unknown;
    float distance = 0.0f;
    liveProbe.target = superk::Target(me, kind, distance);
    const int role = NetRole();
    gate::Event("kinesis live probe %u: role=%s aimed=%s entity=%08X tk=%08X distance=%.1f",
                liveProbe.cast, role == 1 ? "host" : role == 2 ? "client" : "solo", superk::KindName(kind), liveProbe.target,
                ProbeTkComponent(liveProbe.target), distance);
    return true;
}
void EndProbe() {
    const LiveProbe& probe = liveProbe;
    gate::Event("kinesis live probe %u: choosers=%u hits=%u aimed_hits=%u aimed_checks=%u aimed_allowed=%u",
                probe.cast, probe.chooserCalls, probe.hits, probe.matches, probe.targetChecks, probe.accepted);
    liveProbe.cast = 0;
}
bool __cdecl OnEligibility(uint32_t body, bool multiplayer, uint32_t actor) {
    const bool wholeGrab = superk::wholeGrab.machine != 0;
    if (wholeGrab && !superk::WholeGrabMatches(body >= 0x10000 ? EntityOfCollidable(body + 0x10) : 0))
        return false;
    bool allowed = eligibilityHook.ccall<bool>(body, multiplayer, actor);
    // Super Kinesis may take a live joint normally excluded by the stock
    // picker. Keep entity, component, parent and motion restrictions.
    const auto& g = superk::wholeGrab;
    if (!allowed && wholeGrab && !g.ragdoll && superk::killSmall &&
        body && body==g.body && superk::WholeGrabIdentity() &&
        bot::EntityOfBody(body)==g.actor) {
        const auto component = ProbeTkComponent(g.actor);
        uint32_t attr=0, parent=0;
        unsigned char flags=0, disabled=0, locked=0, motion=0;
        allowed = component && Read(g.actor+0x16a,&flags,1) && !(flags&1) &&
            Read(g.actor+0x16d,&disabled,1) && !disabled &&
            Read(g.actor+0x6c,&parent,4) && !parent &&
            Read(component+0x1a0,&attr,4) &&
            Read((attr ? attr : component+0x30)+0x58,&locked,1) && !locked &&
            Read(body+tk::kBodyMotionType,&motion,1) && motion && motion<tk::kMotionFixed;
        if (!g.checks && !allowed)
            gate::Event("super kinesis native: live joint=%08X tk=%08X permitted=%d",body,component,allowed);
    }
    if (wholeGrab) {
        ++superk::wholeGrab.checks;
        if (body == g.body) superk::wholeGrab.jointAllowed = allowed;
        if (allowed) ++superk::wholeGrab.allowed;
    }
    if (LiveProbe& probe = liveProbe; probe.cast) {
        const uint32_t entity = body >= 0x10000 ? EntityOfCollidable(body + 0x10) : 0;
        const bool match = probe.Matches(entity);
        if (match) { ++probe.targetChecks; if (allowed) ++probe.accepted; }
        if (++probe.checks <= 12 || match)
            gate::Event("kinesis live probe %u: eligibility body=%08X entity=%08X aimed=%d tk=%08X native_mp=%d allowed=%d",
                        probe.cast, body, entity, match, ProbeTkComponent(entity), multiplayer, allowed);
    }
    return allowed;
}
// Native component remapping can replace the validated joint just before
// attachment. Restore only a verified torso belonging to the same Pack.
void OnPackAnchor(SafetyHookContext& ctx) {
    const auto& g = superk::wholeGrab;
    if (!g.machine || g.machine != ctx.esi || !g.torsoJoint || !g.body ||
        !g.jointAllowed || ctx.edi == g.body || !superk::WholeGrabIdentity()) return;
    if (bot::EntityOfBody(g.body) == g.actor && bot::EntityOfBody(ctx.edi) == g.actor)
        ctx.edi = g.body;
}
void OnPrimaryCast(SafetyHookContext& ctx) {
    const auto& grab = superk::wholeGrab;
    // ExecuteAttack still runs the second cast, rechecks native eligibility,
    // and attaches the body normally if accepted.
    if (grab.machine && grab.machine == ctx.esi && grab.body &&
        (!ctx.eax || superk::WholeGrabMatches(bot::EntityOfBody(ctx.eax))))
        ctx.eax = grab.body;
}
// ExecuteAttack compares body pointers. Two different joints on the
// same NPC are one target. Never discard an unrelated obstruction.
void OnSecondCast(SafetyHookContext& ctx) {
    const auto& g = superk::wholeGrab;
    if (!g.machine || g.machine!=ctx.esi || !g.body || ctx.edi!=g.body ||
        !ctx.eax || ctx.eax==ctx.edi) return;
    const auto owner = bot::EntityOfBody(ctx.eax);
    if (superk::WholeGrabMatches(owner)) ctx.eax=ctx.edi;
    else gate::Event("super kinesis native: second ray blocked by %08X owner=%08X",ctx.eax,owner);
}
float __cdecl OnPriority(void* collidable, bool* byAim) {
    float p = priorityHook.ccall<float>(collidable, byAim);
    if (LiveProbe& probe = liveProbe; probe.cast) {
        const uint32_t hit = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(collidable));
        const uint32_t entity = EntityOfCollidable(hit);
        const bool match = probe.Matches(entity);
        if (match) ++probe.matches;
        if (++probe.hits <= 12 || match)
            gate::Event("kinesis live probe %u: cast collidable=%08X entity=%08X aimed=%d tk=%08X priority=%.2f",
                        probe.cast, hit, entity, match, ProbeTkComponent(entity), p);
    }
    if (!choosing) return p;
    if (holding) return -1.0f;   // 0.1.3.273: superk::PressWillAct
    const uint32_t entity = EntityOfCollidable(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(collidable)));
    if (!entity) return p;
    if (!(p >= 0.0f)) return p;
    float extra = 0.0f, damage = 0.0f;
    unsigned char type = 0;
    uint32_t comp = 0, data = 0, vt = 0;
    if (Read(base + bot::kTkTypeRva, &type, 1) && type && (comp = bot::TkComponentOf(entity, type)) != 0 && Read(comp + bot::kTkDataRef, &data, 4)) {
        if (!data) data = comp + bot::kTkDataInline;
        Read(data + bot::kTkLaunchDamage, &damage, 4);
    }
    // a blade: a severed part (DismemberableProp; 26.11. (2): their launch damage read 0, every one,
    // so the class decides), or anything whose launch damage says it impales
    Read(entity, &vt, 4);
    // the grab after a Super Kinesis kill takes the body, never a cut limb next to it (27.11. (2): the
    // blade bonus made it take limbs: "took something else (class 0175CCB0)")
    const bool regrabbing = superk::regrabStep != 0 && !superk::regrabPart;
    if (blades && !regrabbing && (vt == base + bot::kDismemberablePropVtableRva || (std::isfinite(damage) && damage >= bladeDamage))) {
        extra = bladeBonus + (std::isfinite(damage) && damage > 0.0f ? (damage < 1000.0f ? damage : 1000.0f) : 0.0f);
        InterlockedIncrement(&bladesPreferred);
    }
    // 0.1.3.279 (the user: "prioritize grabbing blades and explosives at all time not just with SK", "and
    // stasis canisters"): a canister, explosive or stasis (a DamageableProp whose kinesis grab priority is
    // 50 or more, as the bots tell them, runtime_coop_bot.inc), gets the blades' bonus on every kinesis grab
    if (canisters && !regrabbing && extra == 0.0f && vt == base + bot_sense::kDamageablePropVtableRva && data) {
        float grab = 0.0f;
        if (Read(data + bot::kTkGrabPriority, &grab, 4) && std::isfinite(grab) && grab >= 50.0f) {
            extra = bladeBonus;
            InterlockedIncrement(&canistersPreferred);
        }
    }
    // 27.11. (7): the grab after a cut takes the part that came off at that joint (an exploder's sac,
    // a blade): every candidate then is logged with its distance from the joint
    if (superk::regrabStep && superk::regrabPart && superk::regrabHasPoint) {
        coop_bot::Vec3 at{};
        const float away = bot_sense::Pos(entity, at) ? coop_bot::Distance(at, superk::regrabPoint) : -1.0f;
        if (away >= 0.0f && away < 1.5f && entity != superk::regrabBody) extra += bladeBonus * 4.0f;
        static volatile LONG partLines = 0;
        if (InterlockedIncrement(&partLines) <= 150)
            gate::Event("kinesis pick %lu (a cut part's grab): candidate %08X class %08X priority %.1f, %.1f m from the cut joint%s", static_cast<unsigned long>(pickNo), entity,
                        vt - static_cast<uint32_t>(base), p, away, away >= 0.0f && away < 1.5f ? " (preferred)" : "");
    }
    if (superk::regrabStep && superk::regrabBody && !superk::regrabPart && (entity == superk::regrabBody || entity + 0x10 == superk::regrabBody)) {
        extra += bladeBonus * 4.0f;
        InterlockedIncrement(&bodies);
    }
    if (InterlockedIncrement(&lines) <= 200)
        gate::Event("kinesis pick %lu: candidate %08X class %08X priority %.1f launch damage %.0f%s -> %.1f", static_cast<unsigned long>(pickNo), entity,
                    vt - static_cast<uint32_t>(base), p, damage, extra > 0.0f ? " (preferred)" : "", p + extra);
    return p + extra;
}
int __fastcall OnChoose(void* sm, void*, void* hits, void* from, void* to) {
    const uint32_t machine = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(sm));
    uint32_t owner = 0;
    const uint32_t me = LocalCampaignPlayer();
    const bool diagnosing = ProbeActive();
    const bool mine = on && !diagnosing && me && !tk::BotMachine(machine) && Read(machine + tk::kSmOwner, &owner, 4) &&
                      (owner == me || owner == LocalSlotZeroEntity());
    if (liveProbe.cast) {
        ++liveProbe.chooserCalls;
        int hitCount = -1;
        if (hits) Read(reinterpret_cast<uintptr_t>(hits) + 0x14, &hitCount, sizeof(hitCount));
        gate::Event("kinesis live probe %u: chooser=%u native_hits=%d", liveProbe.cast, liveProbe.chooserCalls, hitCount);
    }
    if (mine) { choosing = machine; ++pickNo; InterlockedIncrement(&picks); }
    holding = mine && superk::PressWillAct(me);
    const int chosen = chooseHook.thiscall<int>(sm, hits, from, to);
    choosing = 0;
    holding = false;
    return chosen;
}
void Install(FILE* log, const std::string& file) {
    blades = GetPrivateProfileIntA("Buffs", "PreferBlades", 1, file.c_str()) != 0;
    canisters = GetPrivateProfileIntA("Buffs", "PreferCanisters", 1, file.c_str()) != 0;
    on = blades || canisters;
    bladeDamage = static_cast<float>(GetPrivateProfileIntA("Buffs", "PreferBladeDamage", 40, file.c_str()));
    bladeBonus = static_cast<float>(GetPrivateProfileIntA("Buffs", "PreferBladeBonus", 1000, file.c_str()));
    superk::pickcfg::grabLiving = GetPrivateProfileIntA("Buffs", "SuperKinesisGrabLiving", 1, file.c_str()) != 0;
    // push ebp / mov ebp,esp / and esp,-16 / sub esp,44h / push ebx / mov ebx,[ebp+8] / push esi
    static const unsigned char kChooseHead[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x83, 0xEC, 0x44, 0x53, 0x8B, 0x5D, 0x08, 0x56};
    // sub esp,8 / mov eax,[esp+0Ch] / movss xmm0,[...]
    static const unsigned char kPriorityHead[] = {0x83, 0xEC, 0x08, 0x8B, 0x44, 0x24, 0x0C, 0xF3, 0x0F, 0x10, 0x05};
    // The chooser calls this with its physics body, native multiplayer flag, and owner.
    static const unsigned char kEligibilityHead[] = {0x83, 0xEC, 0x08, 0x53, 0x55, 0x56, 0x8B, 0x74, 0x24, 0x18, 0x83, 0xC6, 0x10, 0x57};
    const bool pickerReady = hook_site::Install(log, "kinesis target priority", base + 0x48AAB0, kPriorityHead, sizeof(kPriorityHead),
                                               reinterpret_cast<void*>(OnPriority), priorityHook) &&
                             hook_site::Install(log, "kinesis target chooser", base + 0x49BE50, kChooseHead, sizeof(kChooseHead),
                                                reinterpret_cast<void*>(OnChoose), chooseHook);
    probeReady = pickerReady && hook_site::Install(log, "kinesis target eligibility", base + 0x48B390, kEligibilityHead, sizeof(kEligibilityHead),
                                                   reinterpret_cast<void*>(OnEligibility), eligibilityHook);
    // ExecuteAttack's primary cast returned in EAX, with its machine in ESI.
    static const unsigned char kPrimaryResult[] = {0x0F, 0x28, 0x44, 0x24, 0x10, 0x8B, 0xF8, 0x0F, 0x29, 0x86, 0xB0, 0, 0, 0};
    if (probeReady)
        hook_site::InstallMid(log, "super kinesis native ragdoll candidate", base + 0x4A4977, kPrimaryResult, sizeof(kPrimaryResult),
                              OnPrimaryCast, emptyCastHook);
    static const unsigned char kSecondResult[] = {0x3B,0xC7,0x74,0x08,0x85,0xC0,0x0F,0x85,0xC6,0,0,0};
    if (probeReady)
        hook_site::InstallMid(log,"super kinesis same enemy joints",base+0x4A499D,kSecondResult,sizeof(kSecondResult),
                              OnSecondCast,secondCastHook);
    static const unsigned char kAttach[] = {0x57,0x8B,0xCE,0xE8,0xF1,0x77,0xFF,0xFF};
    if (probeReady)
        hook_site::InstallMid(log,"super kinesis Pack torso anchor",base+0x4A4A67,kAttach,sizeof(kAttach),
                              OnPackAnchor,packAnchorHook);
    on = on && pickerReady;
    std::fprintf(log, "buffs: kinesis first takes: blades %s (launch damage >= %.0f), canisters %s (explosive and stasis); +%.0f, on every grab, %s\n", blades ? "yes" : "no", bladeDamage,
                 canisters ? "yes" : "no", bladeBonus, on ? "on" : pickerReady ? "off by config" : "off (hooks missing)");
}
}  // namespace pick
// The power-ups' clocks stop while the game does (26.11.: they ran on in the pause menu): game time
// (turret::SimMs) standing for more than 0.1 s counts as paused, and every running power-up's end
// moves on by the time that passed meanwhile.
volatile LONG pausedMsKept = 0;
void PauseTick(DWORD now) {
    static uint32_t lastSim = 0;
    static DWORD lastNow = 0, stillMs = 0;
    const uint32_t sim = turret::SimMs();
    const DWORD dt = lastNow ? now - lastNow : 0;
    lastNow = now;
    if (sim != lastSim || !dt || dt > 1000) { lastSim = sim; stillMs = 0; return; }
    const DWORD before = stillMs;
    stillMs += dt;
    if (stillMs <= 100) return;
    const DWORD add = before <= 100 ? stillMs : dt;   // the first 0.1 s too, once it counts as paused
    AcquireSRWLockExclusive(&lock);
    for (int b = survival_buffs::kMaxAmmo; b < survival_buffs::kBuffEnd; ++b)
        if (survival_buffs::Timed(b) && active.On(b, now)) active.until[b] += add;
    ReleaseSRWLockExclusive(&lock);
    InterlockedExchangeAdd(&pausedMsKept, static_cast<LONG>(add));
}
// Endless Mag (Max Ammo's slot, 26.11.): while it runs, the clip of the gun in this Isaac's
// hands (gun +0x39C) never goes below what it last held (a reload raises that), and an empty one
// gets one shot.
uint32_t clipGun = 0;
int32_t clipKept = -1;
volatile LONG clipRestores = 0;
void ClipTick(DWORD now) {
    if (!On(survival_buffs::kMaxAmmo)) { clipGun = 0; clipKept = -1; return; }
    const uint32_t me = LocalCampaignPlayer();
    const uint32_t gun = me ? HeldItem(me) : 0;
    int32_t clip = -1;
    if (!gun || !Read(gun + bot::kGunClip, &clip, 4) || clip < 0 || clip > 1000) return;
    if (gun != clipGun) { clipGun = gun; clipKept = clip > 0 ? clip : 1; }
    int32_t want = clip;
    if (clip < clipKept) want = clipKept;
    if (want < 1) want = 1;
    if (want != clip && WriteBytes(gun + bot::kGunClip, &want, 4)) InterlockedIncrement(&clipRestores);
    if (clip > clipKept) clipKept = clip;
    (void)now;
}
// See No Evil and Chaos (personal, 26.11.): while either runs on this machine, its Isaac leaves the
// players' group (GroupManager 0x0201C... +0x1C50E18, RemoveFromGroupByGroupID 0x007A8130 /
// AddToGroupByGroupID 0x007A8030, thiscall(manager, entity, group id), as Versus moves its teams);
// the enemies hunt that group, so they lose him; once, every living enemy's tracked list (awareness
// component actor +0x71C, its count at +0x720, the forced flag 4 at +0x724) is emptied, so the ones
// after him let go. Back in the group when it ends (or for a new Isaac).
namespace hide {
constexpr uint32_t kGroupPlayer = 0x3A574BC0u, kGroupManagerRva = 0x1C50E18, kAddRva = 0x3A8030, kRemoveRva = 0x3A8130;
constexpr uint32_t kNpcAwareness = 0x71C, kAwareVtableRva = 0x17646B0, kAwCount = 0x720, kAwFlags = 0x724;
uint32_t outEntity = 0;
DWORD clearedAt = 0;
// 27.11. (crash 316 at 0x00DB4204, and 15628 before it): the game's "local player n" (0x00869E60,
// cdecl(index)) answers only for a player in the players' group (entity +0x150, bit 1: 0x007A75F4);
// out of it (See No Evil) it answered 0 and the gun's update (0x00DB41F0, from 0x00DC0C7A /
// 0x00DEA29B) read through that 0. While this Isaac is out, slot 0 still answers him.
safetyhook::InlineHook localPlayerHook;
volatile LONG localPlayerSaves = 0;
uint32_t __cdecl OnLocalPlayer(uint32_t index) {
    const uint32_t r = localPlayerHook.ccall<uint32_t>(index);
    if (r || index != 0 || !outEntity) return r;
    uint32_t vt = 0;
    if (!Read(outEntity, &vt, 4) || vt != base + placement::kPlayerPrimaryVtableRva) return r;
    InterlockedIncrement(&localPlayerSaves);
    return outEntity;
}
void InstallLocalPlayer(FILE* log) {
    // mov eax,[0x0201C0D4] / push edi / xor edi,edi / test eax,eax
    const uint32_t slots = static_cast<uint32_t>(base + 0x1C1C0D4);
    const unsigned char kHead[] = {0xA1, static_cast<unsigned char>(slots), static_cast<unsigned char>(slots >> 8), static_cast<unsigned char>(slots >> 16),
                                   static_cast<unsigned char>(slots >> 24), 0x57, 0x33, 0xFF, 0x85, 0xC0};
    hook_site::Install(log, "local player lookup (See No Evil keeps Isaac the local player)", base + 0x469E60, kHead, sizeof(kHead),
                       reinterpret_cast<void*>(OnLocalPlayer), localPlayerHook);
}
volatile LONG leaves = 0, rejoins = 0, listsCleared = 0, faults = 0;
__declspec(noinline) bool Group(uint32_t entity, bool join) {
    uint32_t gm = 0;
    if (!entity || !Read(base + kGroupManagerRva, &gm, 4) || !gm) return false;
    __try {
        using GroupFn = void(__thiscall*)(uint32_t, uint32_t, uint32_t);
        reinterpret_cast<GroupFn>(base + (join ? kAddRva : kRemoveRva))(gm, entity, kGroupPlayer);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
        return false;
    }
}
void ClearTracking() {
    uint32_t sim = 0;
    if (!Read(base + 0x1C1C0A0, &sim, 4) || !sim) return;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vt = 0, comp = 0, cvt = 0, owner = 0;
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown &&
                Read(object + kNpcAwareness, &comp, 4) && comp && Read(comp, &cvt, 4) && cvt == base + kAwareVtableRva && Read(comp + 0x10, &owner, 4) && owner == object) {
                const uint32_t zero = 0;
                uint8_t flags = 0;
                if (WriteBytes(comp + kAwCount, &zero, 4)) InterlockedIncrement(&listsCleared);
                if (Read(comp + kAwFlags, &flags, 1) && (flags & 4)) { const uint8_t f = static_cast<uint8_t>(flags & ~4); WriteBytes(comp + kAwFlags, &f, 1); }
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
}
// The director forces every enemy aware of the players every few seconds; while this Isaac hides
// it forces nobody (DS2Survival_SetHidden, 26.11. (5): the cloak came back unevenly).
using HiddenFn = void(__cdecl*)(int);
HiddenFn hiddenFn = nullptr;
bool toldHidden = false;
void TellDirector(bool hidden) {
    if (hidden == toldHidden) return;
    if (!hiddenFn)
        if (const HMODULE observer = ds2coop::PartnerModule("DS2RandomizerObserver.asi"))
            hiddenFn = reinterpret_cast<HiddenFn>(GetProcAddress(observer, "DS2Survival_SetHidden"));
    if (hiddenFn) hiddenFn(hidden ? 1 : 0);
    toldHidden = hidden;
}
void Tick(DWORD now) {
    const uint32_t me = LocalCampaignPlayer();
    TellDirector(me && On(survival_buffs::kCloak));
    // 26.11. (4): kinesis found nothing while he was out of GroupPlayer (two logs, to the line). He is
    // back in it only for kinesis (26.11. (5): not for every aim): while its button is down (aim + the
    // med pack button), 1.5 s after, and while it holds something (tk::LocalHeldBody)
    uint16_t pad = 0;
    if (const uint32_t slot = superk::OwnSlot()) Read(slot + 0x10, &pad, 2);
    static DWORD kinesisAt = 0;
    if ((pad & superk::kAimBit) && (pad & superk::kMedpackBit)) kinesisAt = now ? now : 1;
    const bool kinesisNow = (kinesisAt && now - kinesisAt < 1500) || tk::LocalHeldBody() != 0;
    const bool want = me && On(survival_buffs::kCloak) && !kinesisNow;   // Chaos is everyone's: nobody hides for it
    if (outEntity && (!want || outEntity != me)) {   // ended, or a new Isaac: the old one back in
        if (outEntity == me && Group(outEntity, true)) InterlockedIncrement(&rejoins);
        if (InterlockedCompareExchange(&leaves, 0, 0) <= 20) gate::Event("hide: Isaac %08X back among the players", outEntity);
        outEntity = 0;
    }
    if (want && !outEntity) {
        if (Group(me, false)) {
            outEntity = me;
            InterlockedIncrement(&leaves);
            if (InterlockedCompareExchange(&leaves, 0, 0) <= 20) gate::Event("hide: Isaac %08X left the players' group (See No Evil)", me);
            ClearTracking();
            clearedAt = now;
        }
    } else if (want && now - clearedAt >= 1500) {   // the director's forced awareness may come back: again now and then
        ClearTracking();
        clearedAt = now;
    }
    // Chaos (everyone's, 26.11. (3)): the director adds GroupNPC to every enemy's hunted groups, the
    // players stay; the enemies already on the map pick again from them when their lists are emptied
    // (the host's machine: it runs the enemies)
    static DWORD chaosClearedAt = 0;
    if (On(survival_buffs::kChaos) && NetRole() != 2 && now - chaosClearedAt >= 1500) {
        ClearTracking();
        chaosClearedAt = now;
    }
}
}  // namespace hide
// Chaos's brawls ([Buffs] ChaosBrawl, 26.11.): under Chaos the enemies pick each other as targets
// (an enemy's current target: npc +0x6F8, a reference, the same field for every kind; 0x00FFEEF0)
// but their blows never land on another enemy: they stood posturing. Now an enemy whose target is
// another living enemy within ChaosBrawlMeters lands a blow every 0.9 to 1.6 s: the target loses
// ChaosBrawlPercent of its full health (a real SetHealth: a 0 is a death the game knows). The host
// (or a solo game) runs it: the enemies are the host's.
struct Brawler { uint32_t entity; DWORD nextAt; };
Brawler brawlers[64]{};
volatile LONG brawlBlows = 0, brawlKills = 0, brawlLines = 0;
uint32_t brawlRng = 0x1234567u;
void ChaosBrawlTick(DWORD now) {
    if (!chaosBrawl || !On(survival_buffs::kChaos) || (network && !IsHost())) return;
    static DWORD scanAt = 0;
    if (now - scanAt < 200) return;
    scanAt = now;
    uint32_t sim = 0;
    if (!Read(base + phasing::kSimRva, &sim, 4) || !sim) return;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t npc = 0, vt = 0, ref = 0, tvt = 0;
            if (Read(node + 0x40, &npc, 4) && npc && Read(npc, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown && !IsPlayerOrNecroEntity(npc) &&
                Read(npc + 0x6F8, &ref, 4) && ref > 0x10010) {
                const uint32_t target = ref - 0x10;
                if (target != npc && Read(target, &tvt, 4) && bot_sense::KindOf(tvt) != coop_bot::EnemyKind::Unknown && !IsPlayerOrNecroEntity(target) &&
                    phasing::Alive(npc) && phasing::Alive(target)) {
                    float a[3]{}, t[3]{};
                    if (Read(npc + 0xC0, a, 12) && Read(target + 0xC0, t, 12)) {
                        const float dx = a[0] - t[0], dy = a[1] - t[1], dz = a[2] - t[2];
                        if (dx * dx + dy * dy + dz * dz <= brawlMeters * brawlMeters) {
                            Brawler* slot = nullptr;
                            for (Brawler& w : brawlers) if (w.entity == npc) { slot = &w; break; }
                            if (!slot) { slot = &brawlers[npc % 64]; *slot = Brawler{npc, now + 400}; }   // a first moment to square up
                            if (static_cast<LONG>(now - slot->nextAt) >= 0) {
                                brawlRng = brawlRng * 1664525u + 1013904223u;
                                slot->nextAt = now + 900 + (brawlRng >> 8) % 700;
                                const uint32_t hc = hits::FindHealthComponent(target);
                                float health = 0.0f, max = 0.0f;
                                if (hc && Read(hc + hits::kHealthCurrent, &health, 4) && Read(hc + hits::kHealthMax, &max, 4) && max > 0.0f && health > 0.0f) {
                                    const float left = std::max(0.0f, health - max * static_cast<float>(brawlPercent) / 100.0f);
                                    if (hits::CallSetHealth(hc, left)) {
                                        InterlockedIncrement(&brawlBlows);
                                        if (left <= 0.0f) InterlockedIncrement(&brawlKills);
                                        if (InterlockedIncrement(&brawlLines) <= 40)
                                            gate::Event("chaos brawl: %08X (kind %d) hits %08X (kind %d): %.0f -> %.0f of %.0f", npc, static_cast<int>(bot_sense::KindOf(vt)),
                                                        target, static_cast<int>(bot_sense::KindOf(tvt)), health, left, max);
                                    }
                                }
                            }
                        }
                    }
                }
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
}
// Marker script over Isaac ([Buffs] MarkerSkin, 26.11.): while a power-up of his runs, his
// skeleton (the ragdoll's joints, each with its parent: bot_sense's joint maps, positions through
// the entity's WorldBonePos, vtable +0xA0) goes to the overlay every frame, which runs Marker
// glyphs along every bone in the power-up's colour (overlay::DrawMarkerSkin). 2 = always.
volatile LONG markerSkinReads = 0, markerSkinMisses = 0;
void MarkerSkinTick(DWORD now) {
    if (!markerSkin) return;
    // every power-up running: its colour (several: the glyphs share them out)
    uint32_t colors[8]{};
    int colorCount = 0;
    AcquireSRWLockShared(&lock);
    for (int b = survival_buffs::kMaxAmmo; b < survival_buffs::kBuffEnd && colorCount < 8; ++b)
        if (survival_buffs::Timed(b) && active.On(b, now)) colors[colorCount++] = survival_buffs::Color(b);
    ReleaseSRWLockShared(&lock);
    if (markerSkin == 1 && !colorCount) return;
    // 27.11.: nothing was logged in a run with 13 power-ups: every reason is logged once now, and a
    // joint whose position cannot be read is skipped instead of giving the whole skeleton up
    static bool saidFn = false, saidRagdoll = false, saidMaps = false, saidBones = false;
    const uint32_t me = LocalCampaignPlayer();
    uint32_t vtable = 0, fn = 0, ragdollAt = 0, healthAt = 0, maps = 0, count = 0;
    if (!me) return;
    if (!Read(me, &vtable, 4) || !Read(vtable + bot_sense::kWorldBonePosSlot, &fn, 4) || fn < base + 0x1000 || fn >= base + gate::kRdataLo) {
        InterlockedIncrement(&markerSkinMisses);
        if (!saidFn) { saidFn = true; gate::Event("marker skin: Isaac %08X (vtable RVA %08X): no bone position function (%08X)", me, vtable - static_cast<uint32_t>(base), fn); }
        return;
    }
    if (!bot_sense::ComponentOffsets(me, vtable, ragdollAt, healthAt)) {
        // 27.11.: Isaac has no ragdoll of the enemies' class: his animation skeleton instead (the view
        // +0x194 with its bone count at +0xB0, no parents there): a short column of glyphs at every
        // bone, so the body is covered all the same
        uint32_t view = 0, bones = 0;
        float feet[3]{};
        if (!Read(me + bot_sense::kAnimView, &view, 4) || !view || !Read(view + bot_sense::kBoneCount, &bones, 4) || bones < 4 || bones > 200 || !Read(me + 0xC0, feet, 12)) {
            InterlockedIncrement(&markerSkinMisses);
            if (!saidRagdoll) { saidRagdoll = true; gate::Event("marker skin: Isaac %08X: no ragdoll and no animation skeleton (view %08X, bones %u)", me, view, bones); }
            return;
        }
        // 27.11. (4): along his limbs, not columns: every bone joined to the nearest bone listed before
        // it (a skeleton lists a parent before its children) within 45 cm, so the glyphs follow the
        // arms, legs, spine and head as the ragdoll's bones did for the enemies
        overlay::MarkerSkin m{};
        alignas(16) float pos[200][4]{};
        bool have[200]{};
        for (uint32_t i = 0; i < bones; ++i) {
            if (!bot_sense::WorldBonePos(me, fn, i, pos[i])) continue;
            const float* b = pos[i];
            have[i] = !(std::fabs(b[0] - feet[0]) > 1.5f || std::fabs(b[2] - feet[2]) > 1.5f || b[1] < feet[1] - 0.3f || b[1] > feet[1] + 2.3f);   // a locator, not the body
        }
        for (uint32_t i = 1; i < bones && m.count < 96; ++i) {
            if (!have[i]) continue;
            int nearestBone = -1;
            float best = 0.45f * 0.45f;
            for (uint32_t j = 0; j < i; ++j) {
                if (!have[j]) continue;
                const float dx = pos[i][0] - pos[j][0], dy = pos[i][1] - pos[j][1], dz = pos[i][2] - pos[j][2];
                const float d = dx * dx + dy * dy + dz * dz;
                if (d > 0.0004f && d < best) { best = d; nearestBone = static_cast<int>(j); }   // 2 cm and more: not the same spot
            }
            if (nearestBone < 0) continue;
            float* seg = m.seg[m.count++];
            seg[0] = pos[nearestBone][0]; seg[1] = pos[nearestBone][1]; seg[2] = pos[nearestBone][2];
            seg[3] = pos[i][0]; seg[4] = pos[i][1]; seg[5] = pos[i][2];
        }
        if (!m.count) { InterlockedIncrement(&markerSkinMisses); return; }
        std::memcpy(m.colors, colors, sizeof(colors));
        m.colorCount = colorCount;
        overlay::SetMarkerSkin(m);
        if (InterlockedIncrement(&markerSkinReads) == 1) gate::Event("marker skin: on, %d of Isaac's %u animation bones in %d colour(s)", m.count, bones, m.colorCount);
        return;
    }
    const uint32_t ragdoll = bot_sense::ComponentAt(me, ragdollAt, bot_sense::kRagdollVtableRva);
    constexpr uint32_t kMaxSkinJoints = 64;
    if (!ragdoll || !Read(ragdoll + bot_sense::kJointMaps, &maps, 4) || !Read(ragdoll + bot_sense::kJointMapCount, &count, 4) || !maps || count < 2 ||
        count > kMaxSkinJoints) {
        InterlockedIncrement(&markerSkinMisses);
        if (!saidMaps) { saidMaps = true; gate::Event("marker skin: Isaac's ragdoll %08X: joint maps %08X, count %u: unusable", ragdoll, maps, count); }
        return;
    }
    float pos[kMaxSkinJoints][4]{};
    int parent[kMaxSkinJoints]{};
    bool have[kMaxSkinJoints]{};
    unsigned failed = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t map = maps + i * bot_sense::kJointMapSize;
        uint32_t bone = 0;
        int32_t p = -1;
        parent[i] = -1;
        if (!Read(map + bot_sense::kJointBone, &bone, 4) || !Read(map + bot_sense::kJointParent, &p, 4) || !bot_sense::WorldBonePos(me, fn, bone >> 2, pos[i])) { ++failed; continue; }
        have[i] = true;
        parent[i] = p >= 0 && static_cast<uint32_t>(p) < count ? p : -1;
    }
    overlay::MarkerSkin m{};
    for (uint32_t i = 0; i < count && m.count < 96; ++i) {
        if (!have[i] || parent[i] < 0 || !have[parent[i]]) continue;
        const float* a = pos[parent[i]];
        const float* b = pos[i];
        const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
        if (dx * dx + dy * dy + dz * dz > 1.0f) continue;   // a stray locator, not a bone
        float* seg = m.seg[m.count++];
        seg[0] = a[0]; seg[1] = a[1]; seg[2] = a[2];
        seg[3] = b[0]; seg[4] = b[1]; seg[5] = b[2];
    }
    if (!m.count) {
        InterlockedIncrement(&markerSkinMisses);
        if (!saidBones) { saidBones = true; gate::Event("marker skin: Isaac's %u joints gave no bone (%u unreadable)", count, failed); }
        return;
    }
    std::memcpy(m.colors, colors, sizeof(colors));
    m.colorCount = colorCount;   // none (MarkerSkin=2 without a power-up): the holograms' cyan
    overlay::SetMarkerSkin(m);
    if (InterlockedIncrement(&markerSkinReads) == 1) gate::Event("marker skin: on, %d bone(s) of Isaac (%u joints, %u unreadable) in %d colour(s)", m.count, count, failed, m.colorCount);
}
// Berserk's faster melee ([Buffs] BerserkMeleeSpeedPercent, 27.11.): while Berserk runs and this
// Isaac is in a melee attack (his state machine tree, root at entity +0x24C, children +0x20,
// siblings +0x28, holds a PlayerMeleeAttackSM: id 0xCDC59D55 at +8, made by 0x00877740 for each
// attack), his animations play at that speed (the CCT AnimView's m_AnimSpeed: entity +0x194, then
// +0x134, as the stat variants' speed); afterwards back to what it was, only where it still holds
// our value (stasis and the game's own speeds are never overwritten).
uint32_t meleeSpedEntity = 0;
float meleeSpedFrom = 1.0f, meleeSpedTo = 1.0f;
volatile LONG meleeSpeedUps = 0;
bool InStateMachine(uint32_t entity, uint32_t wanted);
bool InMeleeAttack(uint32_t entity) { return InStateMachine(entity, 0xCDC59D55u); }
bool InStateMachine(uint32_t entity, uint32_t wanted) {
    uint32_t stack[64], root = 0;
    int n = 0, visited = 0;
    if (!Read(entity + 0x24C, &root, 4) || !root) return false;
    stack[n++] = root;
    while (n && visited < 256) {
        const uint32_t sm = stack[--n];
        ++visited;
        uint32_t id = 0, child = 0, sibling = 0;
        if (Read(sm + 8, &id, 4) && id == wanted) return true;
        if (Read(sm + 0x20, &child, 4) && child && n < 64) stack[n++] = child;
        if (Read(sm + 0x28, &sibling, 4) && sibling && n < 64) stack[n++] = sibling;
    }
    return false;
}
void BerserkMeleeTick() {
    const uint32_t me = LocalCampaignPlayer();
    uint32_t inner = 0;
    const bool melee = me && On(survival_buffs::kBerserk) && berserkMeleeSpeed != 100 && InMeleeAttack(me);
    const unsigned percent = melee ? berserkMeleeSpeed : 100;
    const bool want = percent != 100;
    static unsigned spedPercent = 0;
    if (meleeSpedEntity && (!want || meleeSpedEntity != me || spedPercent != percent)) {   // over: put back what it was
        uint32_t was = 0;
        float now = 0.0f;
        if (Read(meleeSpedEntity + 0x194, &was, 4) && was && Read(was + 0x134, &now, 4) && now == meleeSpedTo) WriteBytes(was + 0x134, &meleeSpedFrom, 4);
        meleeSpedEntity = 0;
    }
    if (!want || meleeSpedEntity || !Read(me + 0x194, &inner, 4) || !inner) return;
    float speed = 1.0f;
    if (!Read(inner + 0x134, &speed, 4) || !std::isfinite(speed) || !(speed > 0.0f)) return;
    const float faster = speed * static_cast<float>(percent) / 100.0f;
    if (!WriteBytes(inner + 0x134, &faster, 4)) return;
    meleeSpedEntity = me;
    meleeSpedFrom = speed;
    meleeSpedTo = faster;
    spedPercent = percent;
    if (melee && InterlockedIncrement(&meleeSpeedUps) <= 3) gate::Event("berserk: melee at %u%% (anim speed %.2f -> %.2f)", percent, speed, faster);
}
void BerserkHealTick() {
    if (!InterlockedCompareExchange(&berserkHealsDue, 0, 0)) return;
    const LONG due = InterlockedExchange(&berserkHealsDue, 0);
    const uint32_t me = LocalCampaignPlayer();
    const uint32_t hc = me ? hits::FindHealthComponent(me) : 0;
    float health = 0.0f, max = 0.0f;
    if (!hc || !Read(hc + hits::kHealthCurrent, &health, 4) || !Read(hc + hits::kHealthMax, &max, 4) || !(max > 0.0f) || !(health > 0.0f)) return;   // dead: no heal
    const float to = std::min(max, health + max * static_cast<float>(berserkKillHeal) / 100.0f * static_cast<float>(due));
    if (to > health && hits::CallSetHealth(hc, to) && InterlockedIncrement(&berserkHeals) <= 20)
        gate::Event("buffs: BERSERK melee kill heals Isaac %.0f -> %.0f of %.0f", health, to, max);
}
// 27.11. (11): a power node gained in survival (a drop, one picked up, the debug menu's) is told in
// the game's own box: what a node is for at the store
volatile LONG nodeNotices = 0;
void NodeNoticeTick() {
    static uint32_t seenPlayer = 0;
    static int32_t seenNodes = -1;
    const uint32_t me = LocalCampaignPlayer();
    if (!me) { seenPlayer = 0; seenNodes = -1; return; }
    const int32_t nodes = shop::NodesOf(me);
    const bool survival = shop::survState != coop_shop::kSurvOff && shop::survState >= 0;
    if (me == seenPlayer && seenNodes >= 0 && nodes > seenNodes && survival && !shop::upgradeNotices) {
        // 0.1.3.464: no box ([Shop] UpgradeNotices=0); the node itself is there, the store counts it
        if (InterlockedIncrement(&nodeNotices) <= 20) gate::Event("buffs: power nodes %d -> %d: no box ([Shop] UpgradeNotices=0)", static_cast<int>(seenNodes), static_cast<int>(nodes));
    } else if (me == seenPlayer && seenNodes >= 0 && nodes > seenNodes && survival) {
        char footer[48];
        std::snprintf(footer, sizeof(footer), "Power nodes: %d", static_cast<int>(nodes));
        ShowBox("POWER NODE", "1 Node = 1 Free Upgrade", footer, 5000);
        if (InterlockedIncrement(&nodeNotices) <= 20) gate::Event("buffs: power nodes %d -> %d: '1 Node = 1 Free Upgrade' shown", static_cast<int>(seenNodes), static_cast<int>(nodes));
    }
    seenPlayer = me;
    seenNodes = nodes;
}
// SUPER STASIS (0.1.3.459, the user: "change super stasis to make the players stasis completely
// freeze an enemy in time, last longer and have 3X the radius"; from 27.11. (13) to 0.1.3.448 it
// froze every enemy on the map, held the spawns and opened the store). The power-up is not
// personal: it runs on every machine, and while it runs each human player's own stasis shot
//  - freezes outright: the hit goes out at 100% strength and the enemy's time multiplier (+0x84,
//    what stasis lowers) is held near 0 every tick until its time is up, then set back to 1.0;
//  - lasts [Buffs] SuperStasisLengthPercent of the player's own stasis duration (300 = 3x),
//    counted from the hit, also once the power-up itself has run out; per enemy times what the
//    game's stasis does to it (its resistance; an immune one is not held) and the escalation's
//    cut (Stasis Jam, the bosses' resistance), so it is 3x what a normal stasis gives that enemy;
//  - reaches [Buffs] SuperStasisRadiusMeters around the first enemy the shot caught (6 m: 3x the
//    2 m this assumes for the game's own burst; "super stasis: shot" logs how far apart the game's
//    own hits of that shot were, to set it by). A shot that catches no enemy spreads nothing.
// The hits come through FireStasisFunction::Hit (PC 0x00889730, thiscall(fn, entity, collidable),
// ret 8) with the object PlayerFireStasisSM::ProcessAttackCollision builds, owner at fn+0x10
// (runtime_coop_gadgets.inc). The mod's own stasis calls (gadgets::StasisRaw: the mine, the
// coating, the spread below) pass through untouched. Bots, partners' bodies, immune enemies and
// the rest of the game's stasis (canisters) keep the game's own stasis.
// Co-op: the shooter's machine sends the frozen enemies' GUIDs and the time left (SST1); every
// other machine hits the same enemies with its own player's stasis look and holds them for that
// time, so they stand still on every screen.
namespace superstasis {
using coop_superstasis::V3;
safetyhook::InlineHook hitHook;
bool hooked = false;
coop_superstasis::Config cfg;
coop_superstasis::HeldList held;
// The local human's super hits from the hook, worked off in Tick (spread, send).
struct Shot { uint32_t entity; uint32_t durationMs; DWORD at; float playerSeconds; };
Shot shots[32]{};
unsigned shotCount = 0;
// One shot: its first enemy is the centre, the game's later hits of it widen "spread".
uint32_t shotCentre = 0;
DWORD shotAt = 0;
V3 shotCentrePos{};
float shotSpread = 0.0f;
unsigned shotGameHits = 0;
bool shotOpen = false;
// Received from partners, worked off in Tick.
coop_superstasis::Packet inbox[8]{};
unsigned inboxCount = 0;
uint32_t sequence = 0;
struct Seen { uint32_t token, sequence; };
Seen seen[coop_peers::kMaxPeers]{};
volatile LONG gameHits = 0, superHits = 0, spreadHits = 0, spreadPasses = 0, released = 0, sent = 0, received = 0, receivedFrozen = 0, missing = 0, refused = 0;
unsigned lines = 0;

bool Enemy(uint32_t entity) {
    uint32_t vt = 0;
    return entity && Read(entity, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown && !IsPlayerOrNecroEntity(entity) && !IsBotEntity(entity) &&
           !guidfix::IsGhostEntity(entity);
}
bool PosOf(uint32_t entity, V3& out) {
    coop_gadgets::V3 at;
    if (!gadgets::Pos(entity, at)) return false;
    out = V3{at.x, at.y, at.z};
    return coop_superstasis::Finite(out);
}
float PlayerSeconds(uint32_t player) {
    float s = -1.0f;
    return player && Read(player + gadgets::kPlayerStasisDuration, &s, 4) ? s : -1.0f;
}
// Our own hit (through gadgets::StasisRaw, which the hook lets pass): the look and the game's slow.
bool SuperHit(uint32_t entity, uint32_t owner, uint32_t durationMs) {
    if (!hooked || !owner) return false;
    const gadgets::StasisFn fn{static_cast<uint32_t>(base + gadgets::kStasisFnVtableRva), static_cast<uint8_t>(gadgets::Multiplayer() ? 1 : 0), {}, 100.0f,
                               static_cast<float>(durationMs) / 1000.0f, owner};
    return gadgets::StasisRaw(&fn, entity);
}
// How long this enemy stays frozen: the shot's length times what the game's stasis does to it
// (its resistance; 0 or immune = not at all) and the escalation's cut (Stasis Jam, the bosses).
uint32_t HoldMs(uint32_t entity, uint32_t baseMs) {
    float resistance = 1.0f;
    bool immune = false;
    if (gadgets::Resistance(entity, resistance, immune) && (immune || !(resistance > 0.0f))) return 0;
    if (!std::isfinite(resistance) || resistance <= 0.0f) resistance = 1.0f;
    float factor = std::min(resistance, 4.0f) * escalation::StasisFactor(entity);
    if (!std::isfinite(factor) || factor <= 0.0f) return 0;
    const float ms = static_cast<float>(baseMs) * factor;
    return ms >= 1000.0f * coop_superstasis::kMaxSeconds ? coop_superstasis::Ms(coop_superstasis::kMaxSeconds) : static_cast<uint32_t>(ms);
}
// false: this enemy is not frozen (immune, resistance 0)
bool Hold(uint32_t entity, uint32_t baseMs, DWORD now) {
    constexpr float kHold = coop_superstasis::kHoldMultiplier;
    const uint32_t ms = HoldMs(entity, baseMs);
    if (ms < 100) return false;
    held.Add(entity, static_cast<uint32_t>(now) + ms);
    WriteBytes(entity + gadgets::kTimeMultiplier, &kHold, 4);
    return true;
}
// Held already for (nearly) as long as this would give it.
bool HeldEnough(uint32_t entity, uint32_t baseMs, DWORD now) { return held.LeftMs(entity, now) + 250 >= HoldMs(entity, baseMs); }

// FireStasisFunction::Hit. Every Player's stasis hit and the mod's own pass here.
void __fastcall OnHit(const gadgets::StasisFn* fn, void*, uint32_t entity, const void* collidable) {
    InterlockedIncrement(&gameHits);
    uint32_t owner = 0;
    if (gadgets::ownHitDepth || !fn || !entity || !On(survival_buffs::kNuke) || !Read(reinterpret_cast<uintptr_t>(fn) + 0x10, &owner, 4) || !owner ||
        owner != LocalCampaignPlayer() || IsBotEntity(owner) || !Enemy(entity)) {
        hitHook.thiscall<void>(fn, entity, collidable);
        return;
    }
    gadgets::StasisFn strong = *fn;
    const float playerSeconds = std::isfinite(fn->duration) && fn->duration > 0.0f ? fn->duration : PlayerSeconds(owner);
    const uint32_t ms = coop_superstasis::Ms(coop_superstasis::SuperSeconds(playerSeconds, cfg.lengthPercent));
    strong.strength = 100.0f;
    strong.duration = static_cast<float>(ms) / 1000.0f;
    hitHook.thiscall<void>(&strong, entity, collidable);
    InterlockedIncrement(&superHits);
    if (shotCount < std::size(shots)) shots[shotCount++] = Shot{entity, ms, GetTickCount(), playerSeconds};
}

void SendSome(const uint32_t* entities, unsigned n, uint32_t durationMs) {
    if (!network || !inLevel || !levelSettled || !peerTable.Count() || !n) return;
    coop_superstasis::Packet p{};
    p.magic = coop_superstasis::kMagic;
    p.token = peerReadiness.token;
    p.map = loadsync::SceneMapHash();
    p.generation = loadsync::SceneGeneration();
    p.durationMs = durationMs;
    for (unsigned i = 0; i < n && p.count < coop_superstasis::kMaxGuids; ++i)
        if (Read(entities[i] + hits::kEntityGuid, p.guid[p.count], 16) && coop_superstasis::GuidSet(p.guid[p.count])) ++p.count;
    if (!p.count) return;
    p.sequence = ++sequence;
    if (!coop_superstasis::Valid(p)) return;
    SendToPeers(&p, sizeof(p));
    InterlockedIncrement(&sent);
}
// in packets of 16
void Send(const uint32_t* entities, unsigned n, uint32_t durationMs) {
    for (unsigned at = 0; at < n; at += coop_superstasis::kMaxGuids)
        SendSome(entities + at, std::min(n - at, coop_superstasis::kMaxGuids), durationMs);
}

// The shot's spread: every other enemy within the reach of its first one.
void Spread(const Shot& s, DWORD now, bool centreFrozen) {
    uint32_t frozenNow[64]{};
    unsigned n = 0;
    if (centreFrozen) frozenNow[n++] = s.entity;
    const uint32_t me = LocalCampaignPlayer();
    uint32_t sim = 0;
    if (cfg.radiusMeters > 0.0f && me && Read(base + phasing::kSimRva, &sim, 4) && sim) {
        InterlockedIncrement(&spreadPasses);
        for (uint32_t b = 0; b < 4096; ++b) {
            uint32_t node = 0;
            if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
            for (unsigned guard = 0; node && guard < 64; ++guard) {
                uint32_t object = 0;
                V3 at;
                if (Read(node + 0x40, &object, 4) && object != s.entity && Enemy(object) && phasing::Alive(object) && PosOf(object, at) &&
                    coop_superstasis::InReach(shotCentrePos, at, cfg.radiusMeters) && !HeldEnough(object, s.durationMs, now)) {
                    if (SuperHit(object, me, s.durationMs)) InterlockedIncrement(&spreadHits);
                    if (Hold(object, s.durationMs, now) && n < std::size(frozenNow)) frozenNow[n++] = object;
                }
                if (!Read(node + 0x34, &node, 4)) break;
            }
        }
    }
    Send(frozenNow, n, s.durationMs);
}

void Tick(DWORD now) {
    constexpr float kHold = coop_superstasis::kHoldMultiplier, kBack = 1.0f;
    // the local player's super hits: the first of a shot spreads, the game's later hits of the
    // same shot (its own burst) only widen the measured spread
    for (unsigned i = 0; i < shotCount; ++i) {
        const Shot& s = shots[i];
        V3 at;
        const bool pos = PosOf(s.entity, at);
        if (shotOpen && s.at - shotAt <= coop_superstasis::kShotGroupMs) {
            const bool already = HeldEnough(s.entity, s.durationMs, now);   // the spread took it
            ++shotGameHits;
            if (pos) shotSpread = std::max(shotSpread, coop_superstasis::Distance(shotCentrePos, at));
            if (!already && Hold(s.entity, s.durationMs, now)) Send(&s.entity, 1, s.durationMs);
            continue;
        }
        if (shotOpen && lines < 40) {
            ++lines;
            gate::Event("super stasis: shot on %08X: %u of the game's own hits, %.2f m apart at most (reach %.1f m)", shotCentre, shotGameHits, shotSpread, cfg.radiusMeters);
        }
        shotOpen = pos;
        shotCentre = s.entity;
        shotAt = s.at;
        shotCentrePos = at;
        shotSpread = 0.0f;
        shotGameHits = 1;
        const bool frozen = Hold(s.entity, s.durationMs, now);
        if (pos) Spread(s, now, frozen);
        else if (frozen) Send(&s.entity, 1, s.durationMs);
        if (lines < 40) {
            ++lines;
            gate::Event("super stasis: %08X %s for %.1f s (player's own %.1f s x%u%%), spread %s", s.entity, frozen ? "frozen" : "NOT held (immune or resistance 0)",
                        HoldMs(s.entity, s.durationMs) / 1000.0f, s.playerSeconds, cfg.lengthPercent, pos ? "done" : "skipped (no position)");
        }
    }
    shotCount = 0;
    if (shotOpen && now - shotAt > 1000) {
        if (lines < 40) {
            ++lines;
            gate::Event("super stasis: shot on %08X: %u of the game's own hits, %.2f m apart at most (reach %.1f m)", shotCentre, shotGameHits, shotSpread, cfg.radiusMeters);
        }
        shotOpen = false;
    }
    // the partners' freezes: the same enemies, the same time left
    const uint32_t me = LocalCampaignPlayer();
    for (unsigned k = 0; k < inboxCount; ++k) {
        const coop_superstasis::Packet& p = inbox[k];
        if (p.map != loadsync::SceneMapHash() || p.generation != loadsync::SceneGeneration()) { InterlockedIncrement(&refused); continue; }
        for (unsigned i = 0; i < p.count; ++i) {
            const uint32_t object = mirror::ObjectByGuid(p.guid[i]);
            if (!Enemy(object) || !phasing::Alive(object)) { InterlockedIncrement(&missing); continue; }
            if (HeldEnough(object, p.durationMs, now)) continue;
            SuperHit(object, me, p.durationMs);
            if (Hold(object, p.durationMs, now)) InterlockedIncrement(&receivedFrozen);
        }
    }
    inboxCount = 0;
    // hold the frozen ones near 0; at their end (or death) 1.0 back
    for (unsigned i = 0; i < held.count;) {
        const uint32_t entity = held.items[i].entity;
        uint32_t vt = 0;
        const bool there = Read(entity, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown;
        if (!there) { held.RemoveAt(i); continue; }
        if (held.Expired(i, now) || !phasing::Alive(entity)) {
            if (!bot::endlessStasis) WriteBytes(entity + gadgets::kTimeMultiplier, &kBack, 4);
            InterlockedIncrement(&released);
            held.RemoveAt(i);
            continue;
        }
        WriteBytes(entity + gadgets::kTimeMultiplier, &kHold, 4);
        ++i;
    }
}

// From the receive loop: a partner's freeze (checked here, applied in Tick). 0 not this packet,
// 1 ours but refused or seen already, 2 a new one (the host passes it on).
int OnBytes(const void* data, int size, unsigned slot) {
    if (size != static_cast<int>(sizeof(coop_superstasis::Packet))) return 0;
    coop_superstasis::Packet p{};
    std::memcpy(&p, data, sizeof(p));
    if (p.magic != coop_superstasis::kMagic) return 0;
    if (!coop_superstasis::Valid(p) || !KnownPeerToken(p.token) || p.token == peerReadiness.token || slot >= coop_peers::kMaxPeers ||
        (IsHost() && peerTable.peers[slot].token != p.token)) {
        InterlockedIncrement(&refused);
        return 1;
    }
    auto* peer = peerTable.FindByToken(p.token);
    if (!peer) { InterlockedIncrement(&refused); return 1; }
    Seen& s = seen[PeerSlot(peer)];
    if (s.token == p.token && !coop_superstasis::Newer(p.sequence, s.sequence)) return 1;
    s = Seen{p.token, p.sequence};
    InterlockedIncrement(&received);
    if (inboxCount < std::size(inbox)) inbox[inboxCount++] = p;
    return 2;
}

void ReadSettings(const std::string& file) {
    coop_superstasis::Config c;
    c.lengthPercent = static_cast<unsigned>(GetPrivateProfileIntA("Buffs", "SuperStasisLengthPercent", static_cast<int>(c.lengthPercent), file.c_str()));
    char text[32]{};
    GetPrivateProfileStringA("Buffs", "SuperStasisRadiusMeters", "6", text, sizeof(text), file.c_str());
    c.radiusMeters = static_cast<float>(std::atof(text));
    cfg = coop_superstasis::Sanitized(c);
}
void Install(FILE* log, const std::string& file) {
    ReadSettings(file);
    // push ebp / mov ebp,esp / and esp,-16 / sub esp,0B4h / push ebx / push esi / mov esi,[ebp+..]
    static const unsigned char kHit[] = {0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF0, 0x81, 0xEC, 0xB4, 0x00, 0x00, 0x00, 0x53, 0x56, 0x8B, 0x75};
    hooked = hook_site::Install(log, "super stasis FireStasisFunction::Hit", base + gadgets::kStasisHitRva, kHit, sizeof(kHit), reinterpret_cast<void*>(OnHit), hitHook);
    std::fprintf(log, "buffs: super stasis hooked=%d length %u%% of the player's stasis, reach %.1f m ([Buffs] SuperStasisLengthPercent, SuperStasisRadiusMeters)\n",
                 hooked ? 1 : 0, cfg.lengthPercent, cfg.radiusMeters);
}
}  // namespace superstasis
// STASIS COATING (0.230): while it runs, every enemy this Isaac's shots hit is stasis-coated: the
// stasis mine's look and slow (gadgets::StasisRaw) plus its time multiplier (+0x84) held near 0, so
// it stands frozen until the buff ends. One application per enemy per 250 ms (the coating sticks);
// the tick holds the rest. Detached from the phasing sim: the coats are the ones the player shot.
namespace coat {
struct Coat { uint32_t entity; DWORD lastAt; };
Coat coats[128]{};
unsigned coatCount = 0;
volatile LONG coatHits = 0, coatApplied = 0, coatFaults = 0;
// Called from the outer-hit observer for every hit on any damageable thing. A bot's or the game's
// hit coats nothing: only the player's own shots freeze the ones they hit.
void OnHit(const void* damage, uint32_t object) {
    if (!On(survival_buffs::kStasisCoat) || !object) return;
    const uint32_t human = bot::HumanBehind(damage);
    if (!human) return;
    DWORD now = GetTickCount();
    for (unsigned i = 0; i < coatCount; ++i) {
        if (coats[i].entity != object) continue;
        if (now - coats[i].lastAt < 250) { InterlockedIncrement(&coatHits); return; }   // already coated recently
        if (!gadgets::stasisHitOk) { InterlockedIncrement(&coatFaults); return; }
        const gadgets::StasisFn stasisFn{static_cast<uint32_t>(base + gadgets::kStasisFnVtableRva),
                                         static_cast<uint8_t>(gadgets::Multiplayer() ? 1 : 0), {}, 100.0f,
                                         static_cast<float>(active.LeftMs(survival_buffs::kStasisCoat, now) / 1000.0f) + 1.0f, human};
        if (gadgets::StasisRaw(&stasisFn, object)) InterlockedIncrement(&coatApplied);
        else InterlockedIncrement(&coatFaults);
        coats[i].lastAt = now;
        InterlockedIncrement(&coatHits);
        return;
    }
    if (coatCount < std::size(coats)) { coats[coatCount].entity = object; coats[coatCount].lastAt = now; InterlockedIncrement(&coatHits); ++coatCount; }
}
// Held near 0 every tick while the buff runs; released when it ends (like Super Stasis).
void Tick(DWORD now) {
    (void)now;
    constexpr float kHold = 0.0001f, kBack = 1.0f;
    if (!On(survival_buffs::kStasisCoat)) {
        if (coatCount) {
            for (unsigned i = 0; i < coatCount; ++i) {
                uint32_t vt = 0;
                if (Read(coats[i].entity, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown) WriteBytes(coats[i].entity + gadgets::kTimeMultiplier, &kBack, 4);
            }
            if (coatCount) gate::Event("buffs: STASIS COATING over: %u enemies let go", coatCount);
            coatCount = 0;
        }
        return;
    }
    for (unsigned i = 0; i < coatCount; ++i) {
        uint32_t vt = 0;
        if (!Read(coats[i].entity, &vt, 4) || bot_sense::KindOf(vt) == coop_bot::EnemyKind::Unknown) continue;
        WriteBytes(coats[i].entity + gadgets::kTimeMultiplier, &kHold, 4);
    }
}
}  // namespace coat
// Limb glow test (28.11.): an effect on one limb of every enemy. The game's stasis effect (player
// settings +0x4F4, as StasisManager's routine 0x00BACCD0 spawns it) is a shell over the whole body
// (the user's screenshots), so the test steps through point effects instead: every GUID of the
// player settings' block (+0x300 .. +0x700, the shape X-X-X-Y) and the ones the enemy effect probe
// saw. Each is spawned by 0x006A04A0(&out, &guid, &matrix (the entity's +0xD0), bone, 0, entity,
// bone, 0) on the limb's bone, moved into a slot (0x006D2130; the element's +8 links back) and
// spawned anew every second (a burst then reads as a glow); its colour (the element's +0x8C, four
// floats 1.0 in the 28.11. dump) is written yellow ([Debug] LimbGlowTint). Off: all let go (0x0069DF90).
namespace limbglow {
int pick = 0;   // 0 off, n: candidate n
struct Candidate { uint32_t guid[4]; char from[24]; };
Candidate cands[32]{};
int candCount = 0;
bool tint = true;
struct Glow { uint32_t entity; uint32_t slot; DWORD at; };   // slot: the element (its +8 points here)
Glow glows[96]{};
volatile LONG spawned = 0, released = 0, faults = 0, noBone = 0;
constexpr uint32_t kSpawnFxRva = 0x2A04A0, kSlotAssignRva = 0x2D2130, kSlotStopRva = 0x29DF90, kSettingsRva = 0x1C87C38, kTint = 0x8C;
void Gather() {
    if (candCount) return;
    uint32_t settings = 0, attrs = 0;
    if (Read(base + kSettingsRva, &settings, 4) && settings && Read(settings + 0xC, &attrs, 4) && attrs)
        for (uint32_t o = 0x300; o < 0x700 && candCount < 24; o += 4) {
            uint32_t g[4]{};
            if (!Read(attrs + o, g, 16) || !g[0] || g[0] != g[1] || g[1] != g[2] || g[0] == g[3] || g[0] == 0xBADBADBAu) continue;
            bool dup = false;
            for (int i = 0; i < candCount && !dup; ++i) dup = cands[i].guid[0] == g[0] && cands[i].guid[3] == g[3];
            if (dup) continue;
            Candidate& c = cands[candCount++];
            std::memcpy(c.guid, g, 16);
            std::snprintf(c.from, sizeof(c.from), "settings +%03X", o);
            o += 12;
        }
    // the enemy effect probe's (26.11. .. 28.11. logs)
    static const uint32_t kSeen[][2] = {{0x93F648B4u, 0x7978638Bu}, {0xB7F95FD6u, 0x5DE9343Bu}, {0x9BC7663Cu, 0x0A8883F5u}, {0xAB08E629u, 0x15123879u},
                                        {0x0D941467u, 0x6A3D1A39u}, {0xFF0FC46Au, 0x3C166C5Fu}};
    for (const auto& k : kSeen) {
        if (candCount >= 32) break;
        Candidate& c = cands[candCount++];
        c.guid[0] = c.guid[1] = c.guid[2] = k[0];
        c.guid[3] = k[1];
        std::snprintf(c.from, sizeof(c.from), "enemy probe");
    }
    for (int i = 0; i < candCount; ++i)
        gate::Event("limb glow: candidate %d %08X-%08X-%08X-%08X (%s)", i + 1, cands[i].guid[0], cands[i].guid[1], cands[i].guid[2], cands[i].guid[3], cands[i].from);
}
__declspec(noinline) void Stop(Glow& g) {
    __try {
        if (g.slot) reinterpret_cast<void(__thiscall*)(void*)>(base + kSlotStopRva)(&g.slot);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
    }
    g.slot = 0;
}
void Release(Glow& g) {
    Stop(g);
    g = Glow{};
    InterlockedIncrement(&released);
}
// The next candidate (the debug menu's row): its line for the box; "" off.
const char* Next(char* out, size_t size) {
    Gather();
    pick = candCount ? (pick + 1) % (candCount + 1) : 0;
    for (Glow& g : glows) if (g.entity) Release(g);
    if (!pick) { std::snprintf(out, size, "%s", "Limb glow OFF"); return out; }
    const Candidate& c = cands[pick - 1];
    std::snprintf(out, size, "Effect %d of %d: %08X-%08X (%s)", pick, candCount, c.guid[0], c.guid[3], c.from);
    gate::Event("limb glow: now candidate %d %08X-%08X-%08X-%08X (%s)", pick, c.guid[0], c.guid[1], c.guid[2], c.guid[3], c.from);
    return out;
}
// The bone index of the enemy's first limb zone (its joint's bone), -1 none.
int LimbBone(uint32_t entity, uint32_t& zoneOut) {
    static const uint32_t kZones[] = {1, 2, 3, 4, 5};
    uint32_t vtable = 0, ragdollAt = 0, healthAt = 0, maps = 0, count = 0;
    if (!Read(entity, &vtable, 4) || !bot_sense::ComponentOffsets(entity, vtable, ragdollAt, healthAt)) return -1;
    const uint32_t ragdoll = bot_sense::ComponentAt(entity, ragdollAt, bot_sense::kRagdollVtableRva);
    if (!ragdoll || !Read(ragdoll + bot_sense::kJointMaps, &maps, 4) || !maps || !Read(ragdoll + bot_sense::kJointMapCount, &count, 4) || !count ||
        count > bot_sense::kMaxJoints)
        return -1;
    for (uint32_t z : kZones) {
        const int joint = superk::JointOf(entity, z);
        uint32_t bone = 0;
        if (joint < 0 || static_cast<uint32_t>(joint) >= count || !Read(maps + joint * bot_sense::kJointMapSize + bot_sense::kJointBone, &bone, 4)) continue;
        zoneOut = z;
        return static_cast<int>(bone >> 2);
    }
    return -1;
}
__declspec(noinline) bool Spawn(Glow& g, uint32_t entity, int bone, const uint32_t* guid) {
    alignas(16) float matrix[16]{};
    if (!Read(entity + 0xD0, matrix, sizeof(matrix))) return false;
    uint32_t out = 0;
    __try {
        reinterpret_cast<void*(__cdecl*)(uint32_t*, const uint32_t*, const float*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(base + kSpawnFxRva)(
            &out, guid, matrix, static_cast<uint32_t>(bone), 0u, entity, static_cast<uint32_t>(bone), 0u);
        g.entity = entity;
        g.slot = 0;
        reinterpret_cast<void(__thiscall*)(void*, uint32_t*)>(base + kSlotAssignRva)(&g.slot, &out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&faults);
        g = Glow{};
        return false;
    }
    if (g.slot && tint) {   // yellow, this copy alone
        const float yellow[4] = {1.0f, 0.85f, 0.05f, 1.0f};
        float was[4]{};
        if (Read(g.slot + kTint, was, sizeof(was)) && was[0] > 0.5f && was[0] < 1.5f && was[3] > 0.5f && was[3] < 1.5f) WriteBytes(g.slot + kTint, yellow, sizeof(yellow));
    }
    return g.slot != 0;
}
void Tick(DWORD now) {
    if (!pick) {
        for (Glow& g : glows)
            if (g.entity) Release(g);
        return;
    }
    static DWORD at = 0;
    if (now - at < 250) return;
    at = now;
    if (InterlockedCompareExchange(&faults, 0, 0) >= 3) {
        pick = 0;
        gate::Event("limb glow: three faults: off");
        return;
    }
    const uint32_t* guid = cands[pick - 1].guid;
    for (Glow& g : glows) {
        if (!g.entity) continue;
        uint32_t vt = 0;
        if (!Read(g.entity, &vt, 4) || bot_sense::KindOf(vt) == coop_bot::EnemyKind::Unknown || !phasing::Alive(g.entity)) { Release(g); continue; }
        if (g.at && now - g.at >= 1000) {   // spawned anew each second
            uint32_t zone = 0;
            const int bone = LimbBone(g.entity, zone);
            const uint32_t e = g.entity;
            Stop(g);
            if (bone >= 0 && Spawn(g, e, bone, guid)) g.at = now;
            else { g.entity = e; g.at = now; }
        }
    }
    uint32_t sim = 0;
    if (!Read(base + phasing::kSimRva, &sim, 4) || !sim) return;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vt = 0;
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown && !IsPlayerOrNecroEntity(object) &&
                phasing::Alive(object)) {
                bool known = false;
                Glow* free = nullptr;
                for (Glow& g : glows) {
                    if (g.entity == object) known = true;
                    if (!g.entity && !free) free = &g;
                }
                if (!known && free) {
                    uint32_t zone = 0;
                    const int bone = LimbBone(object, zone);
                    if (bone < 0) { InterlockedIncrement(&noBone); free->entity = object; free->slot = 0; free->at = 0; continue; }
                    if (Spawn(*free, object, bone, guid)) {
                        free->at = now;
                        if (InterlockedIncrement(&spawned) <= 20) {
                            float c[4]{};
                            Read(free->slot + kTint, c, sizeof(c));
                            gate::Event("limb glow: candidate %d on %08X (kind %d) zone %u bone %d: element %08X, colour now %.2f %.2f %.2f %.2f", pick, object,
                                        static_cast<int>(bot_sense::KindOf(vt)), zone, bone, free->slot, c[0], c[1], c[2], c[3]);
                        }
                    } else {
                        free->entity = object;
                        free->slot = 0;
                        free->at = 0;
                    }
                }
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
}
}  // namespace limbglow
// 0.1.3.248 (the user: "lets make as a test so that a limb of every enemy has a visual effect
// attached to it and explodes when damaged"; the way chosen over the real cyst pod: an effect plus
// a blast the mod makes itself). The debug menu's CHEATS row "Limb bombs": every living enemy gets
// 0.1.3.249: effect 18 of the effect test (kGlow, PlayerSettings +5D4; the user: "try apply effect 18") on its first
// limb (zones 1-5), renewed each second as the limb glow test does. The limb's own health
// (DismemberableHealthComponent +0x1F8, by zone) is watched: when it drops (the limb is hit or cut
// off) the bomb goes off where the enemy stands:
//  - the look: the first loaded effect of kBlastNames (found by name in the VFX manager's table,
//    fxcolor::Find), at the enemy (bone 0xFFFF); none loaded: no picture, the blast still happens;
//  - the blast: every killable enemy within kRadius (the carrier too) takes the Repellant's killing
//    hit thrown away from the blast (repel::Strike: the game's hit handler, the hit reaction).
// Players are not hurt yet, and it runs on this machine only (a test: no co-op sync).
// Logged: "limb bomb: ..." lines.
namespace limbbomb {
bool on = false;
constexpr uint32_t kGlow[4] = {0x27CAAD95u, 0x27CAAD95u, 0x27CAAD95u, 0x84DC8A31u};   // 0.1.3.249: the effect test's effect 18 (cands[0] showed nothing)
constexpr float kRadius = 4.0f;
constexpr int kMax = 64;
struct Bomb { uint32_t entity = 0, zone = 0; int bone = -1; float zoneHp = 0.0f; limbglow::Glow glow{}; DWORD at = 0; };   // bone: the raw value (index << 2, 0.1.3.250)
Bomb bombs[kMax]{};
uint32_t blastGuid[4]{};
bool blastLooked = false, haveBlast = false;
char blastName[40] = "";
volatile LONG armed = 0, blasts = 0, killed = 0, lines = 0, noLimb = 0;
const char* const kBlastNames[] = {"emy_pod_explode", "npc_xpldr_explodech", "guardianpod_explode", "forcegun_alt_explode", "flamer_alt_explode"};
// the blast's look: the first of kBlastNames loaded on this map
__declspec(noinline) void FindBlast() {
    blastLooked = true;
    uint32_t mgr = 0, table = 0, n = 0;
    if (!Read(base + fxcolor::kVfxManagerRva, &mgr, 4) || !mgr || !Read(mgr, &table, 4) || !table || !Read(mgr + 4, &n, 4) || !n || n > (1u << 20)) return;
    int best = static_cast<int>(std::size(kBlastNames));
    __try {
        for (uint32_t b = 0; b < n; ++b) {
            uint32_t node = 0;
            if (!Read(table + b * 4, &node, 4)) break;
            for (unsigned guard = 0; node && guard < 256; ++guard) {
                uint32_t data = 0, gp = 0, g[4]{};
                if (Read(node, &data, 4) && data && Read(data + 0x10, &gp, 4) && gp && Read(gp, g, 16)) {
                    if (const ds2fx::Effect* e = fxcolor::Find(reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(data))))
                        for (int i = 0; i < best; ++i)
                            if (std::strcmp(e->name, kBlastNames[i]) == 0) {
                                best = i;
                                std::memcpy(blastGuid, g, 16);
                                std::snprintf(blastName, sizeof(blastName), "%s", e->name);
                                haveBlast = true;
                                break;
                            }
                }
                if (!Read(node + 4, &node, 4)) break;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    if (haveBlast) gate::Event("limb bomb: the blast looks like %s %08X-%08X-%08X-%08X", blastName, blastGuid[0], blastGuid[1], blastGuid[2], blastGuid[3]);
    else gate::Event("limb bomb: none of the blast effects is loaded on this map: blasts without a picture");
}
// the limb's own health (DismemberableHealthComponent +0x1F8, by zone); false: none to read
bool ZoneHp(uint32_t entity, uint32_t zone, float& hp) {
    const uint32_t hc = hits::FindHealthComponent(entity);
    uint32_t vt = 0;
    float zones[11]{};
    if (!hc || !Read(hc, &vt, 4) || vt != base + hits::kDismemberableVtableRva || zone > 10 || !Read(hc + bot_sense::kZoneHealths, zones, sizeof(zones))) return false;
    hp = std::isfinite(zones[zone]) ? zones[zone] : 0.0f;
    return true;
}
// 0.1.3.250 (the user: "the light did not align to the explosive spot", "the leaper did not seem to
// have a spot at all"): the bone goes to the effect spawn as the game keeps it in a joint map (index
// << 2, as the effect test does and the game's own WorldBonePos takes it; limbglow::LimbBone's
// index >> 2 put the light on another bone), the effect's matrix is the entity's +0x90 (the effect
// test's), and every zone with a joint and limb health is tried (1-9, then the head), not only the
// first of 1-5 with a joint (a leaper's had no limb health: no bomb at all).
int PickLimb(uint32_t entity, uint32_t& zoneOut, float& hpOut) {
    static const uint32_t kZones[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 0};
    uint32_t vtable = 0, ragdollAt = 0, healthAt = 0, maps = 0, count = 0;
    if (!Read(entity, &vtable, 4) || !bot_sense::ComponentOffsets(entity, vtable, ragdollAt, healthAt)) return -1;
    const uint32_t ragdoll = bot_sense::ComponentAt(entity, ragdollAt, bot_sense::kRagdollVtableRva);
    if (!ragdoll || !Read(ragdoll + bot_sense::kJointMaps, &maps, 4) || !maps || !Read(ragdoll + bot_sense::kJointMapCount, &count, 4) || !count ||
        count > bot_sense::kMaxJoints)
        return -1;
    for (uint32_t z : kZones) {
        const int joint = superk::JointOf(entity, z);
        uint32_t bone = 0;
        float hp = 0.0f;
        if (joint < 0 || static_cast<uint32_t>(joint) >= count || !Read(maps + joint * bot_sense::kJointMapSize + bot_sense::kJointBone, &bone, 4) || bone > 0xFFFF) continue;
        if (!ZoneHp(entity, z, hp) || !(hp > 0.0f)) continue;
        zoneOut = z;
        hpOut = hp;
        return static_cast<int>(bone);
    }
    return -1;
}
// an effect on the entity at a bone (raw value), the effect test's way (fxtest::Put)
__declspec(noinline) bool FxOn(limbglow::Glow& g, uint32_t entity, uint32_t bone, const uint32_t* guid) {
    alignas(16) float matrix[16]{};
    if (!Read(entity + 0x90, matrix, sizeof(matrix))) return false;
    uint32_t out = 0;
    g = limbglow::Glow{};
    __try {
        reinterpret_cast<void*(__cdecl*)(uint32_t*, const uint32_t*, const float*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(base + limbglow::kSpawnFxRva)(
            &out, guid, matrix, bone, 0u, entity, bone, 0u);
        reinterpret_cast<void(__thiscall*)(void*, uint32_t*)>(base + limbglow::kSlotAssignRva)(&g.slot, &out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&limbglow::faults);
        g = limbglow::Glow{};
        return false;
    }
    g.entity = entity;
    return g.slot != 0;
}
// the blast's look at the limb; its slot is kept a while (Blasted) so the game does not drop it
limbglow::Glow blastFx[16]{};
DWORD blastFxAt[16]{};
unsigned blastFxNext = 0;
volatile LONG looks = 0, lookFails = 0;
void BlastLook(uint32_t entity, uint32_t bone) {
    if (!haveBlast) return;
    const unsigned i = blastFxNext++ % 16;
    if (blastFx[i].slot) limbglow::Stop(blastFx[i]);
    if (FxOn(blastFx[i], entity, bone, blastGuid)) { blastFxAt[i] = GetTickCount(); InterlockedIncrement(&looks); }
    else InterlockedIncrement(&lookFails);
}
// where the limb is now (its bone's world position); false: not readable
bool LimbPos(uint32_t entity, uint32_t bone, coop_bot::Vec3& at) {
    uint32_t vt = 0, fn = 0;
    alignas(16) float p[4]{};
    if (!Read(entity, &vt, 4) || !Read(vt + bot_sense::kWorldBonePosSlot, &fn, 4) || fn < base + 0x1000 || fn >= base + gate::kRdataLo) return false;
    if (!bot_sense::WorldBonePos(entity, fn, bone >> 2, p)) return false;
    at = {p[0], p[1], p[2]};
    return true;
}
void Blast(Bomb& b, float was, float now_hp) {
    const uint32_t me = LocalCampaignPlayer();
    coop_bot::Vec3 centre{};
    const bool atLimb = b.bone >= 0 && LimbPos(b.entity, static_cast<uint32_t>(b.bone), centre);   // 0.1.3.250: the limb, else the feet
    if (!atLimb && !bot_sense::Pos(b.entity, centre)) return;
    InterlockedIncrement(&blasts);
    if (b.bone >= 0) BlastLook(b.entity, static_cast<uint32_t>(b.bone));
    unsigned hit = 0;
    uint32_t sim = 0;
    if (me && Read(base + phasing::kSimRva, &sim, 4) && sim)
        for (uint32_t k = 0; k < 4096; ++k) {
            uint32_t node = 0;
            if (!Read(sim + 0x70 + k * 4, &node, 4)) break;
            for (unsigned guard = 0; node && guard < 64; ++guard) {
                uint32_t object = 0, vt = 0;
                coop_bot::Vec3 at{};
                if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && !IsPlayerOrNecroEntity(object) && phasing::Alive(object) && bot_sense::Pos(object, at) &&
                    coop_bot::Distance(at, centre) <= kRadius) {
                    const coop_bot::EnemyKind kind = bot_sense::KindOf(vt);
                    const uint32_t hc = hits::FindHealthComponent(object);
                    float health = 0.0f;
                    if (repel::Killable(kind) && hc && Read(hc + hits::kHealthCurrent, &health, 4) && health > 0.0f) {
                        repel::Strike(me, object, kind, centre, at, hc, health);
                        ++hit;
                    }
                }
                if (!Read(node + 0x34, &node, 4)) break;
            }
        }
    InterlockedExchangeAdd(&killed, static_cast<LONG>(hit));
    if (InterlockedIncrement(&lines) <= 40)
        gate::Event("limb bomb: %08X's limb (zone %u) hit, %.0f -> %.0f: blast at the %s (%.1f %.1f %.1f), %u enemy(ies) within %.0f m struck, look %s (%ld shown, %ld failed)",
                    b.entity, b.zone, was, now_hp, atLimb ? "limb" : "feet", centre.x, centre.y, centre.z, hit, kRadius, haveBlast ? blastName : "none", looks, lookFails);
}
void Clear() {
    for (limbglow::Glow& g : blastFx) if (g.slot) limbglow::Stop(g);
    for (Bomb& b : bombs) {
        if (b.glow.slot) limbglow::Stop(b.glow);
        b = Bomb{};
    }
}
const char* Toggle(char* out, size_t size) {
    on = !on;
    Clear();
    blastLooked = haveBlast = false;
    if (on) limbglow::Gather();
    std::snprintf(out, size, "Limb bombs %s", on ? "ON: shoot the glowing limb" : "OFF");
    gate::Event("limb bomb: %s (effect %08X-%08X, radius %.0f m)", on ? "on" : "off", kGlow[0], kGlow[3], kRadius);
    return out;
}
void Tick(DWORD now) {
    if (!on) return;
    static DWORD at = 0;
    if (now - at < 100) return;
    at = now;
    if (!LocalCampaignPlayer()) { Clear(); blastLooked = haveBlast = false; return; }
    if (!blastLooked) FindBlast();
    for (unsigned i = 0; i < 16; ++i)
        if (blastFx[i].slot && now - blastFxAt[i] > 5000) limbglow::Stop(blastFx[i]);
    const uint32_t* guid = kGlow;
    // the bombs standing: blown when the limb's health dropped, renewed each second, gone with the enemy
    for (Bomb& b : bombs) {
        if (!b.entity) continue;
        uint32_t vt = 0;
        if (!Read(b.entity, &vt, 4) || bot_sense::KindOf(vt) == coop_bot::EnemyKind::Unknown || !phasing::Alive(b.entity)) {
            if (b.glow.slot) limbglow::Stop(b.glow);
            b = Bomb{};
            continue;
        }
        float hp = 0.0f;
        if (b.bone >= 0 && ZoneHp(b.entity, b.zone, hp) && hp < b.zoneHp - 0.01f) {
            const float was = b.zoneHp;
            if (b.glow.slot) limbglow::Stop(b.glow);
            Bomb gone = b;
            b.bone = -1;   // kept (no second bomb on it) until it dies
            Blast(gone, was, hp);   // the bone kept in gone
            continue;
        }
        if (b.bone >= 0 && now - b.at >= 1000) {
            const uint32_t e = b.entity;
            if (b.glow.slot) limbglow::Stop(b.glow);
            if (FxOn(b.glow, e, static_cast<uint32_t>(b.bone), guid)) b.at = now;
            else { b.glow.entity = e; b.at = now; }
        }
    }
    // new enemies get one
    uint32_t sim = 0;
    if (!Read(base + phasing::kSimRva, &sim, 4) || !sim) return;
    for (uint32_t k = 0; k < 4096; ++k) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + k * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vt = 0;
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown && !IsPlayerOrNecroEntity(object) &&
                phasing::Alive(object)) {
                Bomb* free = nullptr;
                bool known = false;
                for (Bomb& b : bombs) {
                    if (b.entity == object) { known = true; break; }
                    if (!b.entity && !free) free = &b;
                }
                if (!known && free) {
                    Bomb n{};
                    n.entity = object;
                    n.bone = PickLimb(object, n.zone, n.zoneHp);
                    if (n.bone >= 0 && FxOn(n.glow, object, static_cast<uint32_t>(n.bone), guid)) {
                        n.at = now;
                        if (InterlockedIncrement(&armed) <= 20)
                            gate::Event("limb bomb: on %08X (kind %d), zone %u bone %d, limb health %.0f", object, static_cast<int>(bot_sense::KindOf(vt)), n.zone, n.bone, n.zoneHp);
                    } else {
                        if (n.glow.slot) limbglow::Stop(n.glow);
                        if (InterlockedIncrement(&noLimb) <= 10)
                            gate::Event("limb bomb: none on %08X (kind %d): %s", object, static_cast<int>(bot_sense::KindOf(vt)),
                                        n.bone < 0 ? "no zone with a joint and limb health" : "the effect did not spawn");
                        n.bone = -1;   // none for this one: not tried again
                    }
                    *free = n;
                }
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
}
}  // namespace limbbomb
// 0.1.3.248: a fault turns the test off
namespace limbbomb {
void SafeTick(DWORD now) {
    __try { Tick(now); } __except (EXCEPTION_EXECUTE_HANDLER) { on = false; gate::Event("limb bomb: a fault: off"); }
}
}  // namespace limbbomb
// 0.1.3.431 (the user: "can we create an effect to have the unitologist font scrawl over the player",
// "i want it to flow over the player model can we create an effect via .str/dat?"): a test of the
// game's own electrocution effect on Isaac, plyhurt_shockchd (global_assets.str: arcs on his body,
// _shockchdsp, whose strip texture is litng1, and a glow, _shockchdgl). For the test litng1 was
// redrawn as a column of Unitology letters and the package put into DS2DAT9.DAT by hand
// (research\dsmod\unitology-script, with its undo); this code only plays the effect. The TEST row
// "Unitology script on Isaac (test)" plays it on this Isaac (bone 0xFFFF, as the Marker beacons'
// stasis shell) every kEveryMs; up to 4 copies run at once, the oldest stopped. The effect is found
// in the VFX manager's table by the first 16 bytes of its buffer (the packed name, as the .vfb file
// starts: "plyhurt_shockchd"). Logged: "script fx: ...". This machine only (a test).
namespace scriptfx {
// 0.1.3.432 (the user: only his left hand showed the arcs, "can effect 10 be used instead?", "could
// the effect be duplicated and modified separately?"): effect 10 of the effect test is stasis_body
// (9E70B9F2-249DA0F5), the stasis shell over the whole body: one 'rcs.' record whose 16-byte
// texture slot is empty (the death screen's names vignette_fade01 there) and whose colour is the
// stasis blue. research\dsmod\unitology-script\build_shell_test.py adds four copies under ids of
// their own (stock stasis_body untouched) and a 256x256 texture of Unitology letters, ds2u_script01:
//  a a plain copy (does a copy load and play?), b its texture slot litng1 (the letters strip),
//  c the slot ds2u_script01, d the slot ds2u_script01 and the colour white.
// The row steps: 1 stock stasis_body, 2-5 the copies a-d, 6 the electrocution (0.1.3.431), off.
// Each step stops what played, holds the new effect back kLeadMs while the overlay's texture probe
// watches without it (window A), then plays it on this Isaac (bone 0xFFFF) every kEveryMs, up to
// 4 at once; the probe's window B sees it: "shell probe: ..." lists what was bound only (or far
// more often) with it on, with its first bytes, to find the texture the shell draws with.
// Each step logs whether its effect is loaded ("script fx: ...").
int mode = 0;
constexpr int kModes = 6;
constexpr DWORD kEveryMs = 2000, kLeadMs = 1500;
struct Fx { const char* name; uint32_t g0, g3; };
const Fx kFx[kModes + 1] = {{"off", 0, 0},
                            {"stock stasis_body (effect 10)", 0x9E70B9F2u, 0x249DA0F5u},
                            {"copy a (plain)", 0xD5D20001u, 0x5C21D001u},
                            {"copy b (slot litng1)", 0xD5D20002u, 0x5C21D002u},
                            {"copy c (slot ds2u_script01)", 0xD5D20003u, 0x5C21D003u},
                            {"copy d (slot ds2u_script01, white)", 0xD5D20004u, 0x5C21D004u},
                            {"electrocution (plyhurt_shockchd)", 0, 0}};
const uint8_t kShockKey[16] = {'p', 'l', 'y', 'h', 'u', 'r', 't', '_', 's', 'h', 'o', 'c', 'k', 'c', 'h', 'd'};
uint32_t guid[4]{};
limbglow::Glow fx[4]{};
int next = 0;
DWORD playAt = 0;
volatile LONG plays = 0, fails = 0;
// the effect in the VFX manager's table: by its id, or (key) by the first 16 bytes of its buffer
__declspec(noinline) bool Find(const uint32_t* want, const uint8_t* key, uint32_t* out, char* name) {
    uint32_t mgr = 0, table = 0, n = 0;
    if (!Read(base + fxcolor::kVfxManagerRva, &mgr, 4) || !mgr || !Read(mgr, &table, 4) || !table || !Read(mgr + 4, &n, 4) || !n || n > (1u << 20)) return false;
    for (uint32_t b = 0; b < n; ++b) {
        uint32_t node = 0;
        if (!Read(table + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 256; ++guard) {
            uint32_t data = 0, gp = 0, g[4]{};
            uint8_t k[16]{};
            if (Read(node, &data, 4) && data && Read(data, k, 16) && Read(data + 0x10, &gp, 4) && gp && Read(gp, g, 16) &&
                (key ? !std::memcmp(k, key, 16) : (g[0] == want[0] && g[3] == want[3]))) {
                std::memcpy(out, g, 16);
                for (int i = 0; i < 16; ++i) name[i] = (k[i] >= 32 && k[i] < 127) ? static_cast<char>(k[i]) : (k[i] ? '?' : 0);
                name[16] = 0;
                return true;
            }
            if (!Read(node + 4, &node, 4)) break;
        }
    }
    return false;
}
void StopAll() {
    for (limbglow::Glow& g : fx) if (g.slot) limbglow::Stop(g);
    for (limbglow::Glow& g : fx) g = limbglow::Glow{};
}
const char* Toggle(char* out, size_t size) {
    StopAll();
    mode = mode >= kModes ? 0 : mode + 1;
    if (!mode) {
        gate::Event("script fx: off (%ld played, %ld failed)", plays, fails);
        std::snprintf(out, size, "Unitology script test off");
        return out;
    }
    // a step whose effect is not loaded is skipped (logged)
    for (; mode && mode <= kModes; mode = mode >= kModes ? 0 : mode + 1) {
        const Fx& f = kFx[mode];
        const uint32_t want[4] = {f.g0, f.g0, f.g0, f.g3};
        char name[17] = "";
        bool found = false;
        __try { found = Find(f.g0 ? want : nullptr, f.g0 ? nullptr : kShockKey, guid, name); } __except (EXCEPTION_EXECUTE_HANDLER) { found = false; }
        gate::Event("script fx: step %d, %s: %s%s (%08X-%08X)", mode, f.name, found ? "loaded as " : "NOT loaded", found ? name : "", f.g0 ? f.g0 : guid[0], f.g0 ? f.g3 : guid[3]);
        if (found) break;
        if (mode >= kModes) { mode = 0; break; }
    }
    if (!mode) { std::snprintf(out, size, "Unitology script test off (effects not loaded: see the log)"); return out; }
    playAt = GetTickCount() + kLeadMs;
    overlay::buttonswap::AskShell(mode);
    std::snprintf(out, size, "Script test %d: %s", mode, kFx[mode].name);
    return out;
}
const char* State() {   // the row's right column (23 characters)
    static const char* const kShort[kModes + 1] = {"OFF", "1 STOCK SHELL", "2 COPY A", "3 COPY B LITNG1", "4 COPY C SCRIPT", "5 COPY D WHITE", "6 ELECTROCUTION"};
    return kShort[mode >= 0 && mode <= kModes ? mode : 0];
}
void Tick(DWORD now) {
    if (!mode) return;
    const uint32_t me = LocalCampaignPlayer();
    if (!me) { StopAll(); mode = 0; gate::Event("script fx: no Isaac (the level stopped): off"); return; }
    if (static_cast<LONG>(now - playAt) < 0) return;
    playAt = now + kEveryMs;
    limbglow::Glow& g = fx[next];
    next = (next + 1) % 4;
    if (g.slot) limbglow::Stop(g);
    const bool ok = limbbomb::FxOn(g, me, 0xFFFFu, guid);
    const LONG n = InterlockedIncrement(ok ? &plays : &fails);
    if (n <= 8 || (n % 50) == 0) gate::Event("script fx: step %d played on Isaac %08X: %s (slot %08X; %ld played, %ld failed)", mode, me, ok ? "ok" : "FAILED", g.slot, plays, fails);
}
void SafeTick(DWORD now) {
    __try { Tick(now); } __except (EXCEPTION_EXECUTE_HANDLER) { mode = 0; gate::Event("script fx: a fault: off"); }
}
}  // namespace scriptfx
// 0.1.3.386 (the user: "add a blue glowing spot to enemys effected by the twitchy curse that when
// shot applies stasis to them"): every enemy of the TWITCHY curse's share (escalation::Picked, the
// host's picks on a partner through cursepick; or every enemy while the debug menu's "Twitchy
// enemies" runs) carries the limb bomb's glow, tinted blue, on one limb (limbbomb::PickLimb: a
// zone with a joint and limb health). When that limb's health drops (it was shot) the enemy gets
// the player's own stasis (gadgets::StasisRaw, as the stasis mine) for [Buffs]
// TwitchyStasisSpotSeconds, and the spot comes back [Buffs] TwitchyStasisSpotRearmSeconds later.
// [Buffs] TwitchyStasisSpot=0 turns it off. Logged: "twitchy spot: ..." lines.
namespace twitchspot {
bool enabled = true;
float stasisSeconds = 4.0f;
DWORD rearmMs = 10000;
constexpr int kMax = 64;
struct Spot { uint32_t entity = 0, zone = 0; int bone = -1; float zoneHp = 0.0f; limbglow::Glow glow{}; DWORD at = 0, rearmAt = 0; };
Spot spots[kMax]{};
volatile LONG placed = 0, triggered = 0, stasisApplied = 0, stasisFailed = 0, tinted = 0, lines = 0;
void Install(const std::string& file) {
    enabled = GetPrivateProfileIntA("Buffs", "TwitchyStasisSpot", 1, file.c_str()) != 0;
    const int sec = static_cast<int>(GetPrivateProfileIntA("Buffs", "TwitchyStasisSpotSeconds", 4, file.c_str()));
    stasisSeconds = static_cast<float>(sec < 1 ? 1 : sec > 30 ? 30 : sec);
    const int re = static_cast<int>(GetPrivateProfileIntA("Buffs", "TwitchyStasisSpotRearmSeconds", 10, file.c_str()));
    rearmMs = static_cast<DWORD>((re < 0 ? 0 : re > 120 ? 120 : re) * 1000);
    gate::Event("twitchy spot: %s (stasis %.0f s, back after %lu s; [Buffs] TwitchyStasisSpot / TwitchyStasisSpotSeconds / TwitchyStasisSpotRearmSeconds)",
                enabled ? "on" : "off", stasisSeconds, static_cast<unsigned long>(rearmMs / 1000));
}
void Drop(Spot& s) {
    if (s.glow.slot) limbglow::Stop(s.glow);
    s = Spot{};
}
void Clear() { for (Spot& s : spots) Drop(s); }
bool Twitchy(uint32_t entity) { return debugmenu::twitchyCheat || escalation::Picked(entity, survival_curses::kTwitchy); }
// the glow on the spot's limb, blue (only where the colour reads as the effect's own, as limbglow does)
void Show(Spot& s, DWORD now) {
    if (s.glow.slot) limbglow::Stop(s.glow);
    if (!limbbomb::FxOn(s.glow, s.entity, static_cast<uint32_t>(s.bone), limbbomb::kGlow)) { s.glow.entity = s.entity; s.at = now; return; }
    s.at = now;
    const float blue[4] = {0.1f, 0.45f, 1.0f, 1.0f};
    float was[4]{};
    if (Read(s.glow.slot + limbglow::kTint, was, sizeof(was)) && was[0] > 0.0f && was[0] < 1.5f && was[3] > 0.5f && was[3] < 1.5f &&
        WriteBytes(s.glow.slot + limbglow::kTint, blue, sizeof(blue)))
        InterlockedIncrement(&tinted);
}
void Fire(Spot& s, float was, float hp, DWORD now) {
    InterlockedIncrement(&triggered);
    const uint32_t me = LocalCampaignPlayer();
    bool ok = false;
    if (gadgets::stasisHitOk && me) {
        const gadgets::StasisFn fn{static_cast<uint32_t>(base + gadgets::kStasisFnVtableRva), static_cast<uint8_t>(gadgets::Multiplayer() ? 1 : 0), {}, 100.0f,
                                   stasisSeconds, me};
        ok = gadgets::StasisRaw(&fn, s.entity);
    }
    InterlockedIncrement(ok ? &stasisApplied : &stasisFailed);
    if (InterlockedIncrement(&lines) <= 60)
        gate::Event("twitchy spot: %08X's spot (zone %u) shot, %.0f -> %.0f: stasis for %.0f s %s; back in %lu s", s.entity, s.zone, was, hp, stasisSeconds,
                    ok ? "applied" : gadgets::stasisHitOk ? "FAILED" : "unavailable (the stasis hit was not verified at start)", static_cast<unsigned long>(rearmMs / 1000));
    if (s.glow.slot) limbglow::Stop(s.glow);
    s.bone = -1;
    s.rearmAt = now + rearmMs;
}
void Tick(DWORD now) {
    if (!enabled) return;
    static DWORD at = 0;
    if (now - at < 100) return;
    at = now;
    const bool any = debugmenu::twitchyCheat || escalation::Share(survival_curses::kTwitchy) > 0;
    if (!any || !LocalCampaignPlayer()) { Clear(); return; }
    for (Spot& s : spots) {
        if (!s.entity) continue;
        uint32_t vt = 0;
        if (!Read(s.entity, &vt, 4) || bot_sense::KindOf(vt) == coop_bot::EnemyKind::Unknown || !phasing::Alive(s.entity) || !Twitchy(s.entity)) { Drop(s); continue; }
        if (s.bone < 0) {   // shot: back after the pause, on a limb it still has
            if (!s.rearmAt || static_cast<LONG>(now - s.rearmAt) < 0) continue;
            float hp = 0.0f;
            uint32_t zone = 0;
            const int bone = limbbomb::PickLimb(s.entity, zone, hp);
            s.rearmAt = 0;
            if (bone < 0) continue;   // no limb left: none again
            s.bone = bone; s.zone = zone; s.zoneHp = hp;
            Show(s, now);
            continue;
        }
        float hp = 0.0f;
        if (limbbomb::ZoneHp(s.entity, s.zone, hp) && hp < s.zoneHp - 0.01f) { Fire(s, s.zoneHp, hp, now); continue; }
        if (now - s.at >= 1000) Show(s, now);   // renewed each second, as the limb bombs
    }
    uint32_t sim = 0;
    if (!Read(base + phasing::kSimRva, &sim, 4) || !sim) return;
    for (uint32_t k = 0; k < 4096; ++k) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + k * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vt = 0;
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown && !IsPlayerOrNecroEntity(object) &&
                phasing::Alive(object) && Twitchy(object)) {
                bool known = false;
                Spot* free = nullptr;
                for (Spot& s : spots) {
                    if (s.entity == object) known = true;
                    if (!s.entity && !free) free = &s;
                }
                if (!known && free) {
                    Spot n{};
                    n.entity = object;
                    n.bone = limbbomb::PickLimb(object, n.zone, n.zoneHp);
                    if (n.bone >= 0) {
                        *free = n;
                        Show(*free, now);
                        if (InterlockedIncrement(&placed) <= 20)
                            gate::Event("twitchy spot: on %08X (kind %d) zone %u bone %d: element %08X (%ld tinted blue so far)", object, static_cast<int>(bot_sense::KindOf(vt)),
                                        n.zone, n.bone, free->glow.slot, static_cast<long>(tinted));
                    } else {
                        n.bone = -1;   // no limb: kept so it is not tried every tick
                        *free = n;
                    }
                }
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
}
void SafeTick(DWORD now) {
    __try { Tick(now); } __except (EXCEPTION_EXECUTE_HANDLER) { enabled = false; gate::Event("twitchy spot: a fault: off"); }
}
}  // namespace twitchspot
// 0.1.3.234: the effect probe ([Debug] FxProbe, research, read only). The user wants a buffed
// player's own effects coloured (red kinesis for Super Kinesis, and stasis, the RIG UI, health, the
// stasis meter, thrown objects, weapon lasers, the breadcrumbs, the weapon d-pad menu, the visor, the
// buff markers, the debug menu's effects) on that player alone: possible only where the running copy
// of an effect has its own colour (the element's RGBA at +0x8C, as the limb glow's yellow). Every
// effect spawned by the world call (0x006A04A0, cdecl(&out, &guid, matrix, bone, 0, entity, ...)) and
// the UI call (0x00B94010, cdecl(parent, &guid, &slot, ...)) is noted; 0.1 s later its element is read
// once: who it belongs to, which code spawned it, whether +0x8C holds a colour. Each effect and caller
// once (600 at most), with the time of day, to match the player's steps and screenshots.
namespace fxprobe {
bool on = false;
safetyhook::MidHook worldHook;
struct Pending { uint32_t out, guid[4], parent, caller, element; DWORD at; bool ui, have; };
Pending pending[256]{};
unsigned pendHead = 0, pendCount = 0;
SRWLOCK lock = SRWLOCK_INIT;
uint32_t seen[600]{};
unsigned seenCount = 0;
volatile LONG spawns = 0, logged = 0, withTint = 0, dropped = 0;
void Note(uint32_t out, const uint32_t* guid, uint32_t parent, uint32_t caller, bool ui, bool have = false, uint32_t element = 0) {
    if (!on || (!out && !have)) return;
    InterlockedIncrement(&spawns);
    AcquireSRWLockExclusive(&lock);
    if (pendCount < std::size(pending)) {
        Pending& p = pending[(pendHead + pendCount) % std::size(pending)];
        p.out = out;
        std::memcpy(p.guid, guid, 16);
        p.parent = parent;
        p.caller = caller;
        p.at = GetTickCount();
        p.ui = ui;
        p.have = have;
        p.element = element;
        ++pendCount;
    } else {
        InterlockedIncrement(&dropped);
    }
    ReleaseSRWLockExclusive(&lock);
}
// 0.1.3.235: at the spawn's end (0x006A04FB, pop esi: esi is &out, the element just written; the
// stack 0x14 below the entry's). 0.1.3.234 read &out 100 ms later, from a caller's stack long reused:
// its "no element"/"no tint" verdicts were noise.
void OnWorldSpawnEnd(safetyhook::Context& ctx) {
    __try {
        uint32_t a[7]{}, g[4]{}, element = 0;   // the return address, &out, &guid, matrix, bone, 0, entity
        if (Read(static_cast<uint32_t>(ctx.esp) + 0x14, a, sizeof(a)) && a[2] && Read(a[2], g, 16)) {
            if (!ctx.esi || !Read(static_cast<uint32_t>(ctx.esi), &element, 4)) element = 0;
            Note(a[1], g, a[6], a[0], false, true, element);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
const char* Whose(uint32_t parent) {
    const uint32_t me = LocalCampaignPlayer();
    if (!parent) return "nobody";
    if (me && (parent == me || parent == me + 0x10)) return "this Isaac";
    if (IsPlayerOrNecroEntity(parent) || IsPlayerOrNecroEntity(parent - 0x10)) return "another player";
    uint32_t vt = 0;
    if (Read(parent, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown) return "an enemy";
    return "something else";
}
void Tick(DWORD now) {
    if (!on) return;
    for (int guard = 0; guard < 64; ++guard) {
        Pending p{};
        AcquireSRWLockExclusive(&lock);
        const bool due = pendCount && now - pending[pendHead].at >= 100;
        if (due) { p = pending[pendHead]; pendHead = (pendHead + 1) % std::size(pending); --pendCount; }
        ReleaseSRWLockExclusive(&lock);
        if (!due) return;
        const uint32_t key = (p.guid[0] * 2654435761u) ^ p.guid[3] ^ (p.caller << 1) ^ (p.ui ? 1u : 0u);
        bool fresh = true;
        for (unsigned i = 0; i < seenCount && fresh; ++i) fresh = seen[i] != key;
        if (!fresh || seenCount >= std::size(seen)) continue;
        seen[seenCount++] = key;
        uint32_t element = 0;
        float t[4]{};
        char tint[64] = "no element (ended or none)";
        char colours[200] = " (not read)";
        if ((p.have ? (element = p.element) != 0 : Read(p.out, &element, 4)) && element >= 0x10000) {
            const bool read = Read(element + 0x8C, t, sizeof(t));
            const bool colour = read && t[3] > 0.05f && t[3] <= 4.0f && t[0] >= 0.0f && t[0] <= 4.0f && t[1] >= 0.0f && t[1] <= 4.0f && t[2] >= 0.0f && t[2] <= 4.0f;
            if (colour) { std::snprintf(tint, sizeof(tint), "TINT %.2f %.2f %.2f %.2f", t[0], t[1], t[2], t[3]); InterlockedIncrement(&withTint); }
            else std::snprintf(tint, sizeof(tint), "no tint (+0x8C %08X %08X)", read ? *reinterpret_cast<uint32_t*>(&t[0]) : 0u, read ? *reinterpret_cast<uint32_t*>(&t[3]) : 0u);
            // 0.1.3.237: +0x8C read (a, a, 1, 1) with a from 0.01 to 3.5 in the 0.1.3.236 run: not a
            // colour. Every 16-byte-aligned group of four floats in the element's first 0x200 bytes
            // that looks like one (each 0..1, alpha above 0, the three not all equal or all 1)
            float w[0x80]{};
            if (Read(element, w, sizeof(w))) {
                size_t used = 0;
                int found = 0;
                for (int i = 0; i + 3 < 0x80 && found < 4; i += 4) {
                    const float r = w[i], g = w[i + 1], b = w[i + 2], a = w[i + 3];
                    auto unit = [](float v) { return std::isfinite(v) && v >= 0.0f && v <= 1.0f; };
                    if (!unit(r) || !unit(g) || !unit(b) || !unit(a) || !(a > 0.0f)) continue;
                    if ((r == g && g == b) || (r == 0.0f && g == 0.0f) || (g == 0.0f && b == 0.0f) || (r == 0.0f && b == 0.0f)) continue;
                    used += static_cast<size_t>(std::snprintf(colours + used, sizeof(colours) - used, " +%03X(%.2f %.2f %.2f %.2f)", i * 4, r, g, b, a));
                    ++found;
                    if (used >= sizeof(colours)) break;
                }
                if (!found) std::snprintf(colours, sizeof(colours), " none");
            }
        }
        SYSTEMTIME st{};
        GetLocalTime(&st);
        InterlockedIncrement(&logged);
        gate::Event("fx probe %02u:%02u:%02u: %s %08X-%08X-%08X-%08X from %08X on %s (%08X), element %08X: %s; colour-like:%s", st.wHour, st.wMinute, st.wSecond,
                    p.ui ? "UI" : "world", p.guid[0], p.guid[1], p.guid[2], p.guid[3], p.caller, Whose(p.parent), p.parent, element, tint, colours);
    }
}
void Install(FILE* log, const std::string& ini) {
    on = GetPrivateProfileIntA("Debug", "FxProbe", 0, ini.c_str()) != 0;
    if (!on) return;
    // the spawn's end, 0x5B past its start: pop esi / add esp,10h / ret
    static const unsigned char kHead[] = {0x5E, 0x83, 0xC4, 0x10, 0xC3};
    const bool ok = hook_site::InstallMid(log, "fx probe: world effect spawns (at their end)", base + limbglow::kSpawnFxRva + 0x5B, kHead, sizeof(kHead), OnWorldSpawnEnd, worldHook);
    std::fprintf(log, "fx probe on ([Debug] FxProbe=1): world spawns %s, UI spawns through the store's hook\n", ok ? "hooked" : "NOT hooked");
}
// 0.1.3.380: the grab prompt turns the probe on for the first seconds of a struggle, to find the
// effect the game shows its button icon with (m_buttonMashVFXGUID). The hook goes in here, off.
bool Arm(FILE* log) {
    if (worldHook) return true;
    static const unsigned char kHead[] = {0x5E, 0x83, 0xC4, 0x10, 0xC3};
    const bool ok = hook_site::InstallMid(log, "fx probe: world effect spawns (for the grab prompt)", base + limbglow::kSpawnFxRva + 0x5B, kHead, sizeof(kHead), OnWorldSpawnEnd, worldHook);
    return ok;
}
}  // namespace fxprobe
// 0.1.3.355 (the user: Repellant's push and the Line Gun mines' pull should look and sound like Isaac's
// kinesis holding something). The look is learned from the game rather than guessed: the effect kinesis
// starts on the held object comes through the world effect spawn from 0x0089B965 with its GUID from the
// kinesis tuning (read in skcolor::OnSpawn, the hook already there), and the sounds that start in the
// 600 ms after that spawn are the grab/hold sounds (OnSoundStart). A sound heard in two grabs is kept.
// Both are saved in plugins\DS2KinesisLook.txt so they work from the next start without a grab first.
// An affected enemy gets the effect on a body joint (limbbomb::FxOn), refreshed every 1.5 s while it is
// pushed or pulled and stopped 0.6 s after; the sound plays on it through Entity::PlaySound (vtable
// +0xA4, 0x007D1610, default options) when it starts being affected, at most every 3 s per enemy.
// [Buffs] KinesisLookOnPush=1 / KinesisSoundOnPush=1 (DS2Survival.ini). Logged: "tk look: ..." lines.
namespace tklook {
bool fxOn = true, soundOn = true, loaded = false;
uint32_t fx[4]{};
volatile LONG haveFx = 0;
uint32_t sounds[2]{};
volatile LONG soundCount = 0;
volatile DWORD grabAt = 0;
SRWLOCK lock = SRWLOCK_INIT;
uint32_t heard[2][8]{};   // the sounds of the last two grabs
unsigned heardN[2]{}, grabIndex = 0;
volatile LONG lines = 0, fxSpawned = 0, fxFailed = 0, played = 0, playRefused = 0;
struct Slot { uint32_t e; limbglow::Glow glow; DWORD fxAt, soundAt, lastTouch; };
Slot slots[32]{};
constexpr uint32_t kEntityPlaySoundRva = 0x3D1610;
std::string Path() {
    const size_t cut = settingsFile.find_last_of("\\/");
    return (cut == std::string::npos ? std::string() : settingsFile.substr(0, cut + 1)) + "DS2KinesisLook.txt";
}
void Save() {
    FILE* f = nullptr;
    if (fopen_s(&f, Path().c_str(), "w") || !f) return;
    if (haveFx) std::fprintf(f, "fx=%08X-%08X-%08X-%08X\n", fx[0], fx[1], fx[2], fx[3]);
    for (LONG i = 0; i < soundCount && i < 2; ++i) std::fprintf(f, "sound=%08X\n", sounds[i]);
    std::fclose(f);
}
void Load() {
    loaded = true;
    fxOn = GetPrivateProfileIntA("Buffs", "KinesisLookOnPush", 1, settingsFile.c_str()) != 0;
    soundOn = GetPrivateProfileIntA("Buffs", "KinesisSoundOnPush", 1, settingsFile.c_str()) != 0;
    FILE* f = nullptr;
    if (fopen_s(&f, Path().c_str(), "r") || !f) { gate::Event("tk look: nothing learned yet (%s): grab something with kinesis once", Path().c_str()); return; }
    char line[96];
    while (std::fgets(line, sizeof(line), f)) {
        unsigned a = 0, b = 0, c = 0, d = 0;
        if (sscanf_s(line, "fx=%8X-%8X-%8X-%8X", &a, &b, &c, &d) == 4) { fx[0] = a; fx[1] = b; fx[2] = c; fx[3] = d; haveFx = 1; }
        else if (sscanf_s(line, "sound=%8X", &a) == 1 && a && soundCount < 2) sounds[soundCount++] = a;
    }
    std::fclose(f);
    gate::Event("tk look: loaded effect %08X-%08X (%s), %ld sound(s) %08X %08X; effect %s, sound %s", fx[0], fx[3], haveFx ? "known" : "not learned",
                soundCount, sounds[0], sounds[1], fxOn ? "on" : "off ([Buffs] KinesisLookOnPush=0)", soundOn ? "on" : "off ([Buffs] KinesisSoundOnPush=0)");
}
// the effect spawn from kinesis code: the held object's effect
void NoteSpawn(uint32_t ret, const uint32_t* guid) {
    if (!LocalCampaignPlayer()) return;
    const DWORD now = GetTickCount();
    AcquireSRWLockExclusive(&lock);
    if (now - grabAt > 1500) { grabIndex ^= 1; heardN[grabIndex] = 0; }
    grabAt = now;
    const bool changed = !haveFx || std::memcmp(fx, guid, 16) != 0;
    if (changed) { std::memcpy(fx, guid, 16); haveFx = 1; }
    ReleaseSRWLockExclusive(&lock);
    if (changed) {
        Save();
        gate::Event("tk look: learned the held-object effect %08X-%08X-%08X-%08X (from %08X)", guid[0], guid[1], guid[2], guid[3], ret);
    }
}
// any thread: a sound starting within 600 ms of the held-object effect is a grab/hold sound
void NoteSound(uint32_t hash) {
    const DWORD at = grabAt;
    if (!at || GetTickCount() - at > 600) return;
    bool keep = false, dup = false;
    AcquireSRWLockExclusive(&lock);
    unsigned& n = heardN[grabIndex];
    for (unsigned i = 0; i < n; ++i) if (heard[grabIndex][i] == hash) dup = true;
    if (!dup && n < 8) {
        heard[grabIndex][n++] = hash;
        const unsigned other = grabIndex ^ 1;
        for (unsigned i = 0; i < heardN[other]; ++i) if (heard[other][i] == hash) keep = true;
        for (LONG i = 0; i < soundCount; ++i) if (sounds[i] == hash) keep = false;   // already kept
        if (keep && soundCount < 2) sounds[soundCount++] = hash;
        else keep = false;
    }
    ReleaseSRWLockExclusive(&lock);
    if (!dup && InterlockedIncrement(&lines) <= 40)
        gate::Event("tk look: sound %08X started %lu ms after the held-object effect%s", hash, static_cast<unsigned long>(GetTickCount() - at), keep ? ": heard in two grabs, kept" : "");
    if (keep) Save();
}
__declspec(noinline) bool PlayOn(uint32_t e, uint32_t hash) {
    uint32_t vt = 0, fn = 0;
    if (!Read(e, &vt, 4) || !Read(vt + 0xA4, &fn, 4) || fn != base + kEntityPlaySoundRva) return false;   // only the game's own Entity::PlaySound
    __try {
        reinterpret_cast<void*(__thiscall*)(void*, uint32_t, void*)>(base + kEntityPlaySoundRva)(reinterpret_cast<void*>(static_cast<uintptr_t>(e)), hash, nullptr);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// game thread: this enemy is being pushed or pulled now
void Touch(uint32_t e, DWORD now) {
    if (!loaded) Load();
    if (!e || (!fxOn && !soundOn)) return;
    Slot* s = nullptr;
    for (Slot& x : slots) if (x.e == e) { s = &x; break; }
    const bool fresh = !s;
    if (!s) {
        for (Slot& x : slots) if (!x.e) { s = &x; break; }
        if (!s) {   // full: reuse the one touched longest ago
            s = &slots[0];
            for (Slot& x : slots) if (x.lastTouch < s->lastTouch) s = &x;
            if (s->glow.slot) limbglow::Stop(s->glow);
        }
        *s = Slot{};
        s->e = e;
    }
    s->lastTouch = now;
    // 0.1.3.363: the look is effect 6 through fxlook (on limb bones; 0.1.3.355-362 gave the joint number
    // as the bone and nothing showed)
    if (fxOn) fxlook::Keep(fxlook::kRepel, e, now);
    if (soundOn && soundCount && (fresh || now - s->soundAt >= 3000)) {
        s->soundAt = now;
        bool any = false;
        for (LONG i = 0; i < soundCount && i < 2; ++i) any |= PlayOn(e, sounds[i]);
        if (any) InterlockedIncrement(&played);
        else if (InterlockedIncrement(&playRefused) <= 10) gate::Event("tk look: no sound on %08X (its PlaySound slot is not Entity::PlaySound)", e);
    }
}
void Tick(DWORD now) {
    for (Slot& s : slots) {
        if (!s.e || now - s.lastTouch < 600) continue;
        if (s.glow.slot) limbglow::Stop(s.glow);
        s = Slot{};
    }
    static DWORD said = 0;
    if ((fxSpawned || played) && now - said > 60000) {
        said = now;
        gate::Event("tk look: effects %ld (failed %ld), sounds %ld (refused %ld)", fxSpawned, fxFailed, played, playRefused);
    }
}
}  // namespace tklook
// 0.1.3.238 (the user: "players with buffs have red kinesis rather than blue, but only that
// player"): the effect probe found no colour of its own on a running effect (0.1.3.237: no
// colour-like fields in an element's first 0x200 bytes; +0x8C is no tint), so the colour is the
// effect's loaded buffer, shared by everyone. A kinesis effect gets a second buffer: as the game
// hands the VFX manager an effect's raw data (0x0083FE7D, before VFXManager::LoadInit 0x006A0B60:
// ebx the resource, its GUID at [ebx+4], the data at [esp+8], the word beside it at [esp+0xC]),
// the data of an effect fxcolor names a kinesis one is copied, given its own GUID, put through
// the game's own steps (PatchInit 0x006DA2C0 through fxcolor's hook, the GUID pointer at +0x10,
// the register 0x006A0A60) and painted red (fxcolor::PaintBuffer). At a world effect's spawn
// (0x006A04A0, &guid at [esp+8], the entity at [esp+0x18]) a kinesis effect for this Isaac while
// Super Kinesis runs gets the red copy's GUID; so does one kinesis code starts on what he holds
// (0x0089B965) within 1.5 s of his. Other players' kinesis keeps the game's colour.
// [Buffs] SuperKinesisRed=1 (0: off). Logged: "sk colour: ..." lines.
namespace skcolor {
bool on = true, hooked = false;
safetyhook::MidHook loadHook, spawnHook;
// tag 0: a red kinesis copy; tag b+1 (0.1.3.363): effect 7 in buff b's colour, the buff marker's floor
struct Clone { uint32_t original[4]; alignas(16) uint32_t guid[4]; uint8_t* data; volatile LONG ready; int tag; };
Clone clones[48]{};
volatile LONG cloneCount = 0, made = 0, refused = 0, swaps = 0, lines = 0, sizesSeen = 0;
DWORD localAt = 0;
const float kRed[3] = {1.0f, 0.1f, 0.1f};
// the bytes a raw effect needs: past its last record (the record ends are not stored: the word
// beside the data when it is a size, else the last record's offset plus 0x800)
uint32_t SizeOf(const uint8_t* data, uint32_t beside, bool& fromBeside) {
    const unsigned n = data[0x1C];
    fromBeside = false;
    if (!n || n > 63) return 0;
    uint32_t last = 0;
    for (unsigned i = 0; i < n; ++i) {
        uint32_t o = 0;
        std::memcpy(&o, data + 0x40 + 0x24 * i, 4);
        if (o < 0x40 + 0x24 * n || o >= 0x10000 || o <= last) return 0;
        last = o;
    }
    if (beside > last && beside <= 0x40000) { fromBeside = true; return beside; }
    return last + 0x800;
}
// 0.1.3.363: effect 7 (8ABFFFFF-8DE55BD5, the buff marker's floor) gets a copy per buff, each painted the
// buff's colour, made the same way as the red kinesis copies. A later load of the effect (the next level)
// makes them again in the same slots.
constexpr uint32_t kFloorA = 0x8ABFFFFFu, kFloorD = 0x8DE55BD5u;
volatile LONG floorMade = 0;
void FloorCopies(uint32_t data, uint32_t beside, const uint32_t* g) {
    const uint8_t* raw = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(data));
    bool fromBeside = false;
    const uint32_t size = SizeOf(raw, beside, fromBeside);
    if (!size) { gate::Event("sk colour: buff floor effect %08X-%08X loads but its size is not readable: no coloured copies", g[0], g[3]); return; }
    unsigned made = 0, painted = 0;
    for (unsigned b = 0; b < survival_buffs::kBuffCount; ++b) {
        Clone* c = nullptr;
        for (Clone& x : clones) if (x.tag == static_cast<int>(b + 1)) { c = &x; break; }
        if (!c) {
            const LONG at = InterlockedIncrement(&cloneCount) - 1;
            if (at >= static_cast<LONG>(std::size(clones))) { InterlockedIncrement(&refused); break; }
            c = &clones[at];
        }
        InterlockedExchange(&c->ready, 0);
        uint8_t* copy = static_cast<uint8_t*>(VirtualAlloc(nullptr, size + 0x40, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));   // kept for good
        if (!copy || !Read(data, copy, size)) { InterlockedIncrement(&refused); continue; }
        std::memcpy(c->original, g, 16);
        std::memcpy(c->guid, g, 16);
        c->guid[3] ^= 0x5ED0F100u + b;
        c->data = copy;
        c->tag = static_cast<int>(b + 1);
        if (!reinterpret_cast<bool(__cdecl*)(uint8_t*)>(base + fxcolor::kPatchInitRva)(copy)) { InterlockedIncrement(&refused); continue; }
        const uint32_t guidAt = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(c->guid));
        std::memcpy(copy + 0x10, &guidAt, 4);
        reinterpret_cast<void(__cdecl*)(uint8_t*)>(base + 0x2A0A60)(copy);
        const uint32_t argb = survival_buffs::Color(static_cast<int>(b));
        const float rgb[3] = {static_cast<float>((argb >> 16) & 255) / 255.0f, static_cast<float>((argb >> 8) & 255) / 255.0f, static_cast<float>(argb & 255) / 255.0f};
        painted += fxcolor::PaintBuffer(copy, rgb);
        InterlockedExchange(&c->ready, 1);
        ++made;
    }
    InterlockedIncrement(&floorMade);
    gate::Event("sk colour: buff floor effect %08X-%08X loads (%u bytes, %s): %u coloured copies registered, %u colour field(s) painted", g[0], g[3], size,
                fromBeside ? "size from the word beside it" : "last record + 0x800", made, painted);
}
// the buff's coloured copy of effect 7, or null
const uint32_t* BuffGuid(int b) {
    for (const Clone& c : clones)
        if (c.tag == b + 1 && c.ready) return c.guid;
    return nullptr;
}
void OnLoad(safetyhook::Context& ctx) {
    __try {
        if (!hooked) return;   // 0.1.3.239: the copies are made whatever SuperKinesisRed says; it decides the swap
        uint32_t data = 0, beside = 0, gp = 0, g[4]{};
        if (!Read(static_cast<uint32_t>(ctx.esp) + 8, &data, 4) || !data || !Read(static_cast<uint32_t>(ctx.esp) + 0xC, &beside, 4)) return;
        if (!Read(static_cast<uint32_t>(ctx.ebx) + 4, &gp, 4) || !gp || !Read(gp, g, 16)) return;
        if (g[0] == kFloorA && g[3] == kFloorD) { FloorCopies(data, beside, g); return; }   // 0.1.3.363
        uint8_t* raw = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(data));
        const ds2fx::Effect* e = fxcolor::Find(raw);
        if (!e || (e->group != ds2fx::kKinesis && e->group != ds2fx::kKinesisThrow)) return;
        bool fromBeside = false;
        const uint32_t size = SizeOf(raw, beside, fromBeside);
        if (InterlockedIncrement(&sizesSeen) <= 40)
            gate::Event("sk colour: kinesis effect %s %08X-%08X loads (data %08X, the word beside it %08X, %u bytes copied, %s)", e->name, g[0], g[3], data, beside, size,
                        fromBeside ? "that word as its size" : "the last record + 0x800");
        if (!size) { InterlockedIncrement(&refused); return; }
        const LONG at = InterlockedIncrement(&cloneCount) - 1;
        if (at >= static_cast<LONG>(std::size(clones))) { InterlockedIncrement(&refused); return; }
        // kept for good: the game may hold on to it
        uint8_t* copy = static_cast<uint8_t*>(VirtualAlloc(nullptr, size + 0x40, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!copy || !Read(data, copy, size)) { InterlockedIncrement(&refused); return; }
        Clone& c = clones[at];
        c.tag = 0;
        std::memcpy(c.original, g, 16);
        std::memcpy(c.guid, g, 16);
        c.guid[3] ^= 0x5ED0C0DEu;   // its own GUID: the same but for the last word
        c.data = copy;
        // through fxcolor's hook first: the configured colours, the palette PaintBuffer uses
        const bool patched = reinterpret_cast<bool(__cdecl*)(uint8_t*)>(base + fxcolor::kPatchInitRva)(copy);
        if (!patched) {
            gate::Event("sk colour: the copy of %s was refused by PatchInit", e->name);
            InterlockedIncrement(&refused);
            return;
        }
        const uint32_t guidAt = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(c.guid));
        std::memcpy(copy + 0x10, &guidAt, 4);
        reinterpret_cast<void(__cdecl*)(uint8_t*)>(base + 0x2A0A60)(copy);
        const unsigned painted = fxcolor::PaintBuffer(copy, kRed);
        InterlockedExchange(&c.ready, 1);
        InterlockedIncrement(&made);
        gate::Event("sk colour: red copy of %s %08X-%08X registered as %08X-%08X at %08X: %u colour field(s) red", e->name, g[0], g[3], c.guid[0], c.guid[3],
                    static_cast<uint32_t>(reinterpret_cast<uintptr_t>(copy)), painted);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&refused);
    }
}
void OnSpawn(safetyhook::Context& ctx) {
    __try {
        {   // 0.1.3.355: tklook learns the effect kinesis starts on what Isaac holds (0x0089B965)
            uint32_t ret = 0, gp = 0, g[4]{};
            if (Read(static_cast<uint32_t>(ctx.esp), &ret, 4) && ret == static_cast<uint32_t>(base) + 0x49B965 &&
                Read(static_cast<uint32_t>(ctx.esp) + 8, &gp, 4) && gp && Read(gp, g, 16)) tklook::NoteSpawn(ret, g);
        }
        if (!on || !hooked || !cloneCount || !On(survival_buffs::kSuperKinesis)) return;
        uint32_t a[7]{}, g[4]{};   // the return address, &out, &guid, matrix, bone, 0, entity
        if (!Read(static_cast<uint32_t>(ctx.esp), a, sizeof(a)) || !a[2] || !Read(a[2], g, 16)) return;
        const LONG count = cloneCount, n = count < static_cast<LONG>(std::size(clones)) ? count : static_cast<LONG>(std::size(clones));
        for (LONG i = 0; i < n; ++i) {
            Clone& c = clones[i];
            if (!c.ready || c.tag || std::memcmp(c.original, g, 16) != 0) continue;
            const uint32_t me = LocalCampaignPlayer();
            const DWORD now = GetTickCount();
            const bool mine = me && (a[6] == me || a[6] == me + 0x10);
            const bool held = a[0] == static_cast<uint32_t>(base) + 0x49B965 && localAt && now - localAt < 1500;
            if (!mine && !held) return;
            if (mine) localAt = now;
            uint32_t to = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(c.guid));
            WriteBytes(static_cast<uint32_t>(ctx.esp) + 8, &to, 4);
            InterlockedIncrement(&swaps);
            if (InterlockedIncrement(&lines) <= 30)
                gate::Event("sk colour: %08X-%08X from %08X on %s %08X: the red copy", g[0], g[3], a[0], mine ? "this Isaac" : "what he holds", a[6]);
            return;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
// 0.1.3.239 (the user: SuperKinesisRed=0 did nothing in the next match): read again with the
// other DS2Survival.ini settings (between matches, no Isaac in the world)
void Reread(const std::string& file) {
    const bool was = on;
    on = GetPrivateProfileIntA("Buffs", "SuperKinesisRed", 1, file.c_str()) != 0;
    if (on != was) gate::Event("sk colour: [Buffs] SuperKinesisRed=%d read again: %s", on ? 1 : 0, on ? "red kinesis under Super Kinesis" : "kinesis keeps its colour");
}
void Install(FILE* log, const std::string& file) {
    on = GetPrivateProfileIntA("Buffs", "SuperKinesisRed", 1, file.c_str()) != 0;
    std::fprintf(log, "sk colour %s ([Buffs] SuperKinesisRed=%d); the red copies are made either way\n", on ? "on" : "off", on ? 1 : 0);
    static const unsigned char kLoadHead[] = {0x8B, 0x43, 0x04, 0x8B, 0x4C, 0x24, 0x08};   // mov eax,[ebx+4] / mov ecx,[esp+8]
    static const unsigned char kSpawnHead[] = {0x83, 0xEC, 0x10, 0x8B, 0x44, 0x24, 0x28, 0x8B, 0x4C, 0x24, 0x30};
    const bool a = hook_site::InstallMid(log, "sk colour: effect loads (a red copy of each kinesis effect)", base + 0x43FE7D, kLoadHead, sizeof(kLoadHead), OnLoad, loadHook);
    const bool b = a && hook_site::InstallMid(log, "sk colour: effect spawns (the red copy for this Isaac's Super Kinesis)", base + limbglow::kSpawnFxRva, kSpawnHead,
                                              sizeof(kSpawnHead), OnSpawn, spawnHook);
    hooked = b;
}
}  // namespace skcolor
// 0.185: the power-up beacon is the main menu's Marker (the user: "replace the buff marker with the
// menu marker made transparent and coloured"). randomizer\ds2coop_marker.str (the Marker alone,
// tools/build_marker_package.py) is loaded while a level runs and drops stand; each drop gets a
// Marker (SpawnEntity by its GUID, placed on the drop), see-through (Entity::SetAlpha, as PHANTOM
// fades) and wrapped in the game's stasis shell tinted the power-up's colour (the limb glow's
// effect and tint, limbglow). The drop's name stays above it; the overlay's drawn beacon stays the
// fallback when the package is missing or the Marker does not come ([Buffs] BeaconMarker=0: always).
// Every Marker goes and the package is given back when the level stops or the main menu is up.
namespace beacon {
bool enabled = true;
float alpha = 0.45f, scale = 1.0f, lift = 0.0f;
std::string stream = "randomizer\\ds2coop_marker";
uint32_t guid[4] = {0x58CB6A5A, 0x054D0F28, 0x324E4559, 0x314B524D};
uint32_t handle = 0;
bool locked = false, missing = false;
DWORD askedAt = 0;
struct Beacon { uint32_t entity = 0; limbglow::Glow glow{}; float pos[3]{}; uint8_t buff = 0; bool seen = false; DWORD tintAt = 0; };
Beacon beacons[survival_buffs::kMaxDrops]{};
volatile LONG placed = 0, removed = 0, spawnFails = 0, glowFails = 0;
uint32_t Manager() {
    uint32_t m = 0;
    return Read(base + 0x1C1C098, &m, 4) ? m : 0;
}
__declspec(noinline) int Status() {
    const uint32_t m = Manager();
    if (!m || !handle) return -1;
    __try {
        return reinterpret_cast<int(__thiscall*)(void*, uint32_t)>(base + 0xDAA0)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), handle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}
__declspec(noinline) void Request() {
    const uint32_t m = Manager();
    if (!m) return;
    __try {
        using Load = uint32_t(__thiscall*)(void*, const char*, float, unsigned, const void*, const char*);
        using Lock = bool(__thiscall*)(void*, uint32_t);
        handle = reinterpret_cast<Load>(base + 0x34BDD0)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), stream.c_str(), 0.0f, 2, nullptr, nullptr);
        if (handle) locked = reinterpret_cast<Lock>(base + 0x34AC80)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), handle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        handle = 0;
    }
    askedAt = GetTickCount();
    gate::Event("beacon marker: %s asked for: handle %08X, %s", stream.c_str(), handle, locked ? "held" : "NOT held");
}
__declspec(noinline) void Unlock() {
    const uint32_t m = Manager();
    if (!m || !handle || !locked) return;
    __try {
        reinterpret_cast<bool(__thiscall*)(void*, uint32_t)>(base + 0x34ACB0)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), handle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
bool Alive(uint32_t e) {
    uint32_t vt = 0;
    return e && Read(e, &vt, 4) && vt == base + 0x175B268;   // a ScriptableProp, as the Marker is
}
void Remove(Beacon& b) {
    if (b.glow.slot) limbglow::Stop(b.glow);
    if (Alive(b.entity)) debugmenu::spawntest::DeleteRaw(b.entity);
    if (b.entity) InterlockedIncrement(&removed);
    b = Beacon{};
}
void ReleaseAll(const char* why) {
    bool any = handle != 0;
    for (Beacon& b : beacons) if (b.entity) { Remove(b); any = true; }
    if (!any) return;
    Unlock();
    gate::Event("beacon marker: every Marker gone and the package given back (%s)", why);
    handle = 0;
    locked = false;
}
void Tint(Beacon& b, float mul = 1.0f) {   // 0.1.3.339: mul dims the glow while the drop flashes
    if (!b.glow.slot) return;
    if (mul < 0.15f) mul = 0.15f;
    if (mul > 1.0f) mul = 1.0f;
    const uint32_t c = survival_buffs::Color(b.buff);
    const float rgba[4] = {static_cast<float>((c >> 16) & 255) / 255.0f * mul, static_cast<float>((c >> 8) & 255) / 255.0f * mul, static_cast<float>(c & 255) / 255.0f * mul, mul};
    float was[4]{};   // 0.203: only a colour is overwritten
    if (Read(b.glow.slot + limbglow::kTint, was, sizeof(was)) && was[3] > 0.05f && was[3] <= 4.0f && was[0] >= 0.0f && was[0] <= 4.0f && was[1] >= 0.0f &&
        was[1] <= 4.0f && was[2] >= 0.0f && was[2] <= 4.0f)
        WriteBytes(b.glow.slot + limbglow::kTint, rgba, sizeof(rgba));
}
// The stasis shell over the whole Marker (bone 0xFFFF), from PlayerSettings +0x4F4.
__declspec(noinline) bool Glow(Beacon& b) {
    uint32_t settings = 0, attrs = 0, g[4]{};
    if (!Read(base + limbglow::kSettingsRva, &settings, 4) || !settings || !Read(settings + 0xC, &attrs, 4) || !attrs || !Read(attrs + 0x4F4, g, 16) || !g[0]) return false;
    alignas(16) float matrix[16]{};
    if (!Read(b.entity + 0x90, matrix, sizeof(matrix))) return false;
    uint32_t out = 0;
    __try {
        reinterpret_cast<void*(__cdecl*)(uint32_t*, const uint32_t*, const float*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(base + limbglow::kSpawnFxRva)(
            &out, g, matrix, 0xFFFFu, 0u, b.entity, 0xFFFFu, 0u);
        b.glow.entity = b.entity;
        b.glow.slot = 0;
        reinterpret_cast<void(__thiscall*)(void*, uint32_t*)>(base + limbglow::kSlotAssignRva)(&b.glow.slot, &out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        b.glow = limbglow::Glow{};
        return false;
    }
    Tint(b);
    return b.glow.slot != 0;
}
bool Place(Beacon& b) {
    const uint32_t e = debugmenu::spawntest::SpawnEntityRaw(guid);
    if (!Alive(e)) {
        if (e) debugmenu::spawntest::DeleteRaw(e);
        if (InterlockedIncrement(&spawnFails) <= 5) gate::Event("beacon marker: the Marker did not spawn (GUID %08X-%08X): drawn beacons stay", guid[0], guid[3]);
        return false;
    }
    b.entity = e;
    const coop_bot::Vec3 at{b.pos[0], b.pos[1] + lift, b.pos[2]};
    bot::MoveEntity(e, at, 0.0f);
    uint32_t inner = 0;
    if (scale != 1.0f && Read(e + 0x194, &inner, 4) && inner) {
        const float inv = 1.0f / scale;
        WriteBytes(inner + 0x108, &scale, 4);
        WriteBytes(inner + 0x10C, &inv, 4);
    }
    phasing::SetAlpha(e, alpha);
    if (!Glow(b)) InterlockedIncrement(&glowFails);
    if (InterlockedIncrement(&placed) <= 20)
        gate::Event("beacon marker: %s Marker %08X at (%.1f %.1f %.1f), alpha %.2f, glow %s", survival_buffs::Name(b.buff), e, at.x, at.y, at.z, alpha,
                    b.glow.slot ? "tinted" : "none");
    return true;
}
// The marks code asks: is the drop at this spot shown as a Marker (then only its name is drawn)?
bool ShownAt(const float* xyz) {
    for (const Beacon& b : beacons)
        if (b.entity && std::fabs(b.pos[0] - xyz[0]) < 0.05f && std::fabs(b.pos[1] - xyz[1]) < 0.05f && std::fabs(b.pos[2] - xyz[2]) < 0.05f) return true;
    return false;
}
void Tick(DWORD now) {
    const bool running = mpmap::LmState(nullptr) == coop_mpmap::kRunning;
    if (!running) missing = false;   // the next level asks again
    if (!enabled || !running || debugmenu::InMainMenu()) { ReleaseAll(!enabled ? "off" : !running ? "the level stopped running" : "the main menu"); return; }
    float xyz[survival_buffs::kMaxDrops][3]{};
    uint8_t kinds[survival_buffs::kMaxDrops]{};
    const int n = MarksNow(xyz, kinds, static_cast<int>(survival_buffs::kMaxDrops));
    if (n > 0 && !handle && !missing) Request();
    if (handle && Status() != 3) {
        if (now - askedAt > 30000 && !missing) {
            missing = true;
            gate::Event("beacon marker: %s not in after 30 s (status %d): the drawn beacons stay (put ds2coop_marker.str into the randomizer folder)", stream.c_str(), Status());
            ReleaseAll("not loaded");
        }
        return;
    }
    for (Beacon& b : beacons) b.seen = false;
    for (int i = 0; i < n; ++i) {
        Beacon* hit = nullptr;
        for (Beacon& b : beacons)
            if (b.entity && b.buff == kinds[i] && std::fabs(b.pos[0] - xyz[i][0]) < 0.05f && std::fabs(b.pos[1] - xyz[i][1]) < 0.05f && std::fabs(b.pos[2] - xyz[i][2]) < 0.05f) hit = &b;
        if (!hit && handle) {
            for (Beacon& b : beacons)
                if (!b.entity) {
                    b = Beacon{};
                    std::memcpy(b.pos, xyz[i], sizeof(b.pos));
                    b.buff = kinds[i];
                    if (Place(b)) hit = &b; else b = Beacon{};
                    break;
                }
        }
        if (hit) {
            hit->seen = true;
            fxlook::Keep(fxlook::kBuffFloor, hit->entity, now, hit->buff);   // 0.1.3.363: effect 7 in the buff's colour
            // 0.1.3.339 (the user: "make the buff markers flash before dissapeering"): while the drop
            // is about to go, the Marker and its glow pulse (~3 Hz) instead of standing steady
            const bool expiring = SeenExpiring(hit->pos, hit->buff, now);
            const float pulse = expiring ? 0.2f + 0.8f * (0.5f + 0.5f * std::sin(now * 0.02f)) : 1.0f;
            if (now - hit->tintAt >= (expiring ? 60 : 1000)) {
                hit->tintAt = now;
                Tint(*hit, pulse);
                phasing::SetAlpha(hit->entity, alpha * pulse);
            }
        }
    }
    for (Beacon& b : beacons)
        if (b.entity && (!b.seen || !Alive(b.entity))) Remove(b);
}
void Install(const std::string& file) {
    enabled = GetPrivateProfileIntA("Buffs", "BeaconMarker", 1, file.c_str()) != 0;
    alpha = static_cast<float>(std::min(100u, std::max(5u, static_cast<unsigned>(GetPrivateProfileIntA("Buffs", "BeaconMarkerAlpha", 45, file.c_str()))))) / 100.0f;
    scale = static_cast<float>(std::min(400u, std::max(10u, static_cast<unsigned>(GetPrivateProfileIntA("Buffs", "BeaconMarkerScale", 100, file.c_str()))))) / 100.0f;
    lift = static_cast<float>(static_cast<int>(GetPrivateProfileIntA("Buffs", "BeaconMarkerLiftCm", 0, file.c_str()))) / 100.0f;
    gate::Event("beacon marker: %s (alpha %.2f, scale %.2f, lift %.2f m, %s)", enabled ? "on" : "off ([Buffs] BeaconMarker=0)", alpha, scale, lift, stream.c_str());
}
}  // namespace beacon
bool BeaconShownAt(const float* xyz) { return beacon::ShownAt(xyz); }
// 0.186: the effect test (the debug menu's TEST tab, the user: "a test row that applies to all enemy
// limbs, Isaac and the Marker"). Each press steps to the next effect of the limb glow's list (the
// player settings' effect GUIDs and the ones seen on enemies) and puts it, in its own colours, on
// every limb (zones 1 to 5 that have a bone) of every living enemy, over Isaac's whole body and
// over every Marker (the power-up beacons and the TEST tab's); renewed each second (one-shot
// effects play again). The last press turns it off.
namespace fxtest {
int pick = 0;
// 0.187: the effect's colour (the TEST tab's "Effect colour" row): 0 its own, then a tint written
// over the effect's colour (the element's RGBA at +0x8C, as the limb glow's yellow)
int colour = 0;
struct Colour { const char* name; float rgba[4]; };
constexpr Colour kColours[] = {{"OWN", {0, 0, 0, 0}},          {"RED", {1.0f, 0.1f, 0.1f, 1}},    {"ORANGE", {1.0f, 0.5f, 0.05f, 1}},
                               {"YELLOW", {1.0f, 0.85f, 0.05f, 1}}, {"GREEN", {0.1f, 1.0f, 0.2f, 1}},  {"CYAN", {0.1f, 0.9f, 1.0f, 1}},
                               {"BLUE", {0.15f, 0.3f, 1.0f, 1}},  {"PURPLE", {0.6f, 0.15f, 1.0f, 1}}, {"PINK", {1.0f, 0.3f, 0.75f, 1}},
                               {"WHITE", {1, 1, 1, 1}}};
constexpr int kColourCount = static_cast<int>(sizeof(kColours) / sizeof(kColours[0]));
const char* ColourName() { return kColours[colour].name; }
DWORD refreshedAtForColour = 0;
struct Fx { uint32_t entity; limbglow::Glow glow; };
Fx fx[400]{};
// 0.1.3.235 (the user: the effect test crashed, "probably because there were too many, limit them to
// 2 per actor"): at most 2 copies on each enemy and on Isaac (they were up to 5 an enemy and 64 on Isaac)
constexpr int kPerActor = 2;   // 0.198: Isaac's every joint too
volatile LONG placed = 0, failed = 0, noColour = 0;   // noColour: effects with no colour at +0x8C (left as they are)
DWORD refreshedAt = 0;
int Count() { limbglow::Gather(); return limbglow::candCount; }
// 0.1.3.364 (the user: the effect between Isaac's left hand and what kinesis holds, "unless you know
// what it is add a setting to draw the current effect between Isaac and a mine from the detonator").
// Not known: the kinesis grab code (0x0089B960) spawns its effect on the held object with an offset
// point (the 8th argument, from 0x0088B710) and, with nothing held, on Isaac's "l_wrist" bone
// (0x0089B9F6, the bone from the Player vtable +0x90 by name); neither call takes a second end. So
// while the effect test runs, its current effect is also laid along the line from Isaac's left wrist
// to every Detonator mine on the level's list, one copy every 0.5 m (free effects, as the Line Gun
// lasers' dots), renewed with the rest of the test every second. Step through the effects and tell
// which number draws the kinesis beam. [Debug] DetonatorLinkEffect=1 (DS2United.ini).
// Logged: "effect test: link: ..." lines.
bool linkOn = true;
constexpr unsigned kLinkMax = 64;
uint32_t linkDots[kLinkMax]{};
constexpr uint32_t kDetMineListRva = 0x1C976B8, kDetMineCountRva = 0x1C979B8;
void LinkClear() {
    for (uint32_t& h : linkDots) {
        if (h && turret::HandleLive(&h)) turret::SoftKillRaw(&h);
        h = 0;
    }
}
// the Player's bone by name (Player vtable +0x90, thiscall(this, &out, name); the bone is out >> 2, as
// the kinesis code reads it)
__declspec(noinline) bool NamedBone(uint32_t e, const char* name, uint32_t& bone) {
    uint32_t vt = 0, fn = 0, out = 0;
    if (!Read(e, &vt, 4) || !Read(vt + 0x90, &fn, 4) || fn < base + 0x1000 || fn >= base + gate::kRdataLo) return false;
    __try {
        reinterpret_cast<void(__thiscall*)(void*, uint32_t*, const char*)>(fn)(reinterpret_cast<void*>(static_cast<uintptr_t>(e)), &out, name);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    bone = out >> 2;
    return bone > 0 && bone < 400;
}
// Isaac's left wrist in the world; his chest when the bone cannot be read (said in `how`)
bool HandPos(uint32_t me, float* p, const char*& how) {
    float feet[3]{};
    if (!Read(me + 0xC0, feet, 12)) return false;
    uint32_t bone = 0, vt = 0, fn = 0;
    alignas(16) float w[4]{};
    if (NamedBone(me, "l_wrist", bone) && Read(me, &vt, 4) && Read(vt + bot_sense::kWorldBonePosSlot, &fn, 4) && bot_sense::WorldBonePos(me, fn, bone, w)) {
        const float dx = w[0] - feet[0], dy = w[1] - feet[1], dz = w[2] - feet[2];
        if (std::isfinite(w[0]) && std::isfinite(w[1]) && std::isfinite(w[2]) && dx * dx + dz * dz < 1.5f * 1.5f && dy > -0.3f && dy < 2.5f) {
            std::memcpy(p, w, 12);
            how = "the l_wrist bone";
            return true;
        }
    }
    p[0] = feet[0]; p[1] = feet[1] + 1.3f; p[2] = feet[2];
    how = "his chest (the l_wrist bone was not readable)";
    return true;
}
void Link(const uint32_t* guid) {
    LinkClear();
    if (!linkOn) return;
    const uint32_t me = LocalCampaignPlayer();
    float hand[3]{};
    const char* how = "";
    uint32_t count = 0;
    if (!me || !HandPos(me, hand, how) || !Read(base + kDetMineCountRva, &count, 4) || !count || count > 64) return;
    unsigned n = 0, mines = 0, failed = 0;
    for (uint32_t i = 0; i < count && n < kLinkMax; ++i) {
        uint32_t ref = 0;
        float at[3]{};
        if (!Read(base + kDetMineListRva + i * 12, &ref, 4) || ref < 0x10010 || !Read(ref - 0x10 + 0xC0, at, 12) || !std::isfinite(at[0]) || !std::isfinite(at[1]) ||
            !std::isfinite(at[2]))
            continue;
        const float dx = at[0] - hand[0], dy = at[1] - hand[1], dz = at[2] - hand[2];
        const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (!(d > 0.2f) || d > 40.0f) continue;
        ++mines;
        const unsigned steps = static_cast<unsigned>(d / 0.5f) + 1;
        for (unsigned k = 0; k < steps && n < kLinkMax; ++k) {
            const float t = (static_cast<float>(k) + 0.5f) / static_cast<float>(steps);
            alignas(16) float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, hand[0] + dx * t, hand[1] + dy * t, hand[2] + dz * t, 1};
            if (turret::CreateRaw(&linkDots[n], guid, m) && linkDots[n]) ++n;
            else { linkDots[n] = 0; ++failed; }
        }
    }
    static uint32_t said = 0;
    if (mines && said != guid[0] + guid[3]) {
        said = guid[0] + guid[3];
        gate::Event("effect test: link: %08X-%08X from Isaac's left hand (%s) to %u Detonator mine(s): %u copies laid, %u not created", guid[0], guid[3], how, mines, n, failed);
    }
}
void ClearAll() {
    for (Fx& f : fx) {
        if (f.glow.slot) limbglow::Stop(f.glow);
        f = Fx{};
    }
    LinkClear();   // 0.1.3.364
}
// The effect on an entity at a bone (0xFFFF: the whole body); the start matrix is its own
// (+0x90: the entity's world matrix, which every entity has).
__declspec(noinline) bool Put(uint32_t entity, uint32_t bone, const uint32_t* guid) {
    Fx* free = nullptr;
    for (Fx& f : fx) if (!f.entity) { free = &f; break; }
    if (!free) return false;
    alignas(16) float matrix[16]{};
    if (!Read(entity + 0x90, matrix, sizeof(matrix))) return false;
    // 0.1.3.363: the handle goes straight into the kept slot. The game's effect keeps the handle's
    // address (element +8) and writes 0 there when it ends; 0.1.3.235-0.1.3.362 handed it a local
    // here, so an effect that ended later (at exit, at a level change) wrote into stale stack: the
    // crashes at exit in the effect's destructor 0x006D89E6 and the heap fault 0x013FBCDC.
    uint32_t out = 0;
    uint32_t& slot = free->glow.slot;
    slot = 0;
    __try {
        reinterpret_cast<void*(__cdecl*)(uint32_t*, const uint32_t*, const float*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(base + limbglow::kSpawnFxRva)(
            &out, guid, matrix, bone, 0u, entity, bone, 0u);
        reinterpret_cast<void(__thiscall*)(void*, uint32_t*)>(base + limbglow::kSlotAssignRva)(&slot, &out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&limbglow::faults);
        InterlockedIncrement(&failed);
        return false;
    }
    if (!slot) { InterlockedIncrement(&failed); return false; }
    free->entity = entity;
    free->glow.entity = entity;
    if (colour > 0) {   // 0.203: only where +0x8C holds a colour (0.187-0.202 wrote it into every effect: the crash at 0x006D99DD)
        float was[4]{};
        if (Read(slot + limbglow::kTint, was, sizeof(was)) && was[3] > 0.05f && was[3] <= 4.0f && was[0] >= 0.0f && was[0] <= 4.0f && was[1] >= 0.0f && was[1] <= 4.0f &&
            was[2] >= 0.0f && was[2] <= 4.0f)
            WriteBytes(slot + limbglow::kTint, kColours[colour].rgba, sizeof(kColours[colour].rgba));
        else
            InterlockedIncrement(&noColour);
    }
    InterlockedIncrement(&placed);
    return true;
}
// Every joint's bone of an entity's ragdoll (Isaac's whole skeleton), each once.
int AllBones(uint32_t entity, uint32_t* bones, int max) {
    uint32_t vtable = 0, ragdollAt = 0, healthAt = 0, maps = 0, count = 0;
    if (!Read(entity, &vtable, 4) || !bot_sense::ComponentOffsets(entity, vtable, ragdollAt, healthAt)) return 0;
    const uint32_t ragdoll = bot_sense::ComponentAt(entity, ragdollAt, bot_sense::kRagdollVtableRva);
    if (!ragdoll || !Read(ragdoll + bot_sense::kJointMaps, &maps, 4) || !maps || !Read(ragdoll + bot_sense::kJointMapCount, &count, 4) || !count ||
        count > bot_sense::kMaxJoints)
        return 0;
    int n = 0;
    for (uint32_t j = 0; j < count && n < max; ++j) {
        uint32_t bone = 0;
        if (!Read(maps + j * bot_sense::kJointMapSize + bot_sense::kJointBone, &bone, 4) || bone > 0xFFFF) continue;
        bool dup = false;
        for (int k = 0; k < n && !dup; ++k) dup = bones[k] == bone;
        if (!dup) bones[n++] = bone;
    }
    return n;
}
// 0.199: a Player's skeleton (0.198's ragdoll read found none for Isaac: "Isaac 1 part(s)"): the
// animation view (+0x194, its bone count at +0xB0, as the Marker skin reads it), every bone that sits
// on the body (within 1.5 m across, from 0.3 m under the feet to 2.3 m over them: no locators), and
// of those only one in 12 cm, at most `max`.
int SkeletonBones(uint32_t entity, uint32_t* bones, int max) {
    uint32_t view = 0, count = 0, vtable = 0, fn = 0;
    float feet[3]{};
    if (!Read(entity + bot_sense::kAnimView, &view, 4) || !view || !Read(view + bot_sense::kBoneCount, &count, 4) || count < 4 || count > 200 ||
        !Read(entity, &vtable, 4) || !Read(vtable + bot_sense::kWorldBonePosSlot, &fn, 4) || fn < base + 0x1000 || fn >= base + gate::kRdataLo || !Read(entity + 0xC0, feet, 12))
        return 0;
    alignas(16) float kept[64][4]{};
    int n = 0;
    for (uint32_t i = 0; i < count && n < max && n < 64; ++i) {
        alignas(16) float p[4]{};
        if (!bot_sense::WorldBonePos(entity, fn, i, p)) continue;
        if (std::fabs(p[0] - feet[0]) > 1.5f || std::fabs(p[2] - feet[2]) > 1.5f || p[1] < feet[1] - 0.3f || p[1] > feet[1] + 2.3f) continue;
        bool close = false;
        for (int k = 0; k < n && !close; ++k) {
            const float dx = p[0] - kept[k][0], dy = p[1] - kept[k][1], dz = p[2] - kept[k][2];
            close = dx * dx + dy * dy + dz * dz < 0.12f * 0.12f;
        }
        if (close) continue;
        std::memcpy(kept[n], p, sizeof(p));
        bones[n++] = i;
    }
    return n;
}
// Every limb bone of an enemy (zones 1 to 5 with a joint and a bone).
int LimbBones(uint32_t entity, uint32_t* bones, int max) {
    uint32_t vtable = 0, ragdollAt = 0, healthAt = 0, maps = 0, count = 0;
    if (!Read(entity, &vtable, 4) || !bot_sense::ComponentOffsets(entity, vtable, ragdollAt, healthAt)) return 0;
    const uint32_t ragdoll = bot_sense::ComponentAt(entity, ragdollAt, bot_sense::kRagdollVtableRva);
    if (!ragdoll || !Read(ragdoll + bot_sense::kJointMaps, &maps, 4) || !maps || !Read(ragdoll + bot_sense::kJointMapCount, &count, 4) || !count ||
        count > bot_sense::kMaxJoints)
        return 0;
    int n = 0;
    for (uint32_t z = 1; z <= 5 && n < max; ++z) {
        const int joint = superk::JointOf(entity, z);
        uint32_t bone = 0;
        if (joint < 0 || static_cast<uint32_t>(joint) >= count || !Read(maps + joint * bot_sense::kJointMapSize + bot_sense::kJointBone, &bone, 4) || bone > 0xFFFF) continue;
        bones[n++] = bone;
    }
    return n;
}
void Apply(DWORD now) {
    ClearAll();
    const uint32_t* guid = limbglow::cands[pick - 1].guid;
    // 0.210: the effect's own colours in the chosen one (most effects have no +0x8C tint)
    const unsigned painted = fxcolor::TestPaint(guid, colour > 0 ? kColours[colour].rgba : nullptr);
    static uint32_t loggedPaint = 0;
    if (colour > 0 && (loggedPaint != guid[0] + static_cast<uint32_t>(colour))) {
        loggedPaint = guid[0] + static_cast<uint32_t>(colour);
        gate::Event("effect test: %08X-%08X's colours in %s: %u field(s) written%s", guid[0], guid[3], kColours[colour].name, painted,
                    fxcolor::paintedData ? "" : " (its buffer not found)");
    }
    unsigned enemies = 0, limbs = 0, markers = 0;
    bool isaac = false;
    uint32_t sim = 0;
    if (Read(base + phasing::kSimRva, &sim, 4) && sim)
        for (uint32_t b = 0; b < 4096; ++b) {
            uint32_t node = 0;
            if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
            for (unsigned guard = 0; node && guard < 64; ++guard) {
                uint32_t object = 0, vt = 0;
                if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown &&
                    !IsPlayerOrNecroEntity(object) && phasing::Alive(object)) {
                    uint32_t bones[kPerActor]{};
                    const int n = LimbBones(object, bones, kPerActor);
                    for (int i = 0; i < n; ++i) limbs += Put(object, bones[i], guid) ? 1u : 0u;
                    ++enemies;
                }
                if (!Read(node + 0x34, &node, 4)) break;
            }
        }
    // 0.198: every part of Isaac (the user): one on each of his ragdoll's joints (head, spine, arms,
    // hands, legs, feet); the whole body only when no ragdoll can be read
    unsigned isaacParts = 0;
    if (const uint32_t me = LocalCampaignPlayer()) {
        uint32_t bones[64]{};
        int n = AllBones(me, bones, 64);
        if (!n) n = SkeletonBones(me, bones, 48);   // 0.199: Isaac has no ragdoll of that class: his animation skeleton
        if (n > kPerActor) { bones[1] = bones[n / 2]; n = kPerActor; }   // 0.1.3.235: the first bone and one from the middle
        for (int i = 0; i < n; ++i) isaacParts += Put(me, bones[i], guid) ? 1u : 0u;
        if (!n) isaacParts = Put(me, 0xFFFFu, guid) ? 1u : 0u;
        isaac = isaacParts > 0;
    }
    for (const beacon::Beacon& b : beacon::beacons)
        if (beacon::Alive(b.entity)) markers += Put(b.entity, 0xFFFFu, guid) ? 1u : 0u;
    if (beacon::Alive(debugmenu::spawntest::markerObject)) markers += Put(debugmenu::spawntest::markerObject, 0xFFFFu, guid) ? 1u : 0u;
    Link(guid);   // 0.1.3.364: along the line from Isaac's left hand to each Detonator mine
    refreshedAt = now;
    static int loggedPick = 0;
    if (loggedPick != pick) {
        loggedPick = pick;
        gate::Event("effect test: effect %d %08X-%08X (%s), colour %s: %u limb(s) on %u enemies, Isaac %u part(s), %u Marker(s)", pick, guid[0], guid[3],
                    limbglow::cands[pick - 1].from, kColours[colour].name, limbs, enemies, isaacParts, markers);
    }
}
// The next colour; the effects standing take it at once (renewed with it).
const char* NextColour(char* out, size_t size) {
    colour = (colour + 1) % kColourCount;
    refreshedAt = 0;
    std::snprintf(out, size, "Effect colour: %s%s", kColours[colour].name, colour ? "" : " (the effect's own)");
    gate::Event("effect test: colour %s", kColours[colour].name);
    return out;
}
// 0.201: an effect that took the game down is never tried again (a crash at 0x006F4669 in the
// effect text code with effect 4, 17B1A102-8F0D0EB7, on Isaac, 28.11.). The effect on now is
// written to plugins\DS2EffectTest.txt ("on <guid>"); turned off or stepped on, "ok"; a file left
// at "on" at the next start names one that crashed: it goes to the list of bad ones there.
std::string stateFile;
uint32_t lastA = 0, lastB = 0;   // 0.208: the effect tried last (the file's last "on"), the test resumes after it
bool lastCrashed = false;   // 0.1.3.235: it was still on when the game went down: the test resumes AT it (tried again)
// 0.1.3.235 (the user: "effects that caused crashes were disabled, re-enable them"): with 2 copies
// per actor the crashes may be gone, so nothing is remembered as bad across sessions any more and
// effects 4 and 14 are no longer blocked in code; this list is only this session's three-fault skips
uint32_t bad[64][2]{};
unsigned badCount = 0;
bool badLoaded = false;
void LoadBad() {
    if (badLoaded || stateFile.empty()) return;
    badLoaded = true;
    FILE* f = nullptr;
    if (fopen_s(&f, stateFile.c_str(), "r") != 0 || !f) return;
    char line[96];
    uint32_t onA = 0, onB = 0;
    bool open = false;
    while (std::fgets(line, sizeof(line), f)) {
        unsigned a = 0, b = 0;
        if (std::sscanf(line, "bad %8x-%8x", &a, &b) == 2) continue;   // 0.1.3.235: old crash memory, ignored
        if (std::sscanf(line, "on %8x-%8x", &a, &b) == 2) { onA = a; onB = b; open = true; }
        else if (std::strncmp(line, "ok", 2) == 0) open = false;
    }
    std::fclose(f);
    if (onA || onB) { lastA = onA; lastB = onB; }   // 0.208: the test goes on after this one
    if (open) {
        lastCrashed = true;
        gate::Event("effect test: effect %08X-%08X was on when the game last went down: the test starts at it again", onA, onB);
    }
    // the file again: the last one only (no bad list since 0.1.3.235)
    if (fopen_s(&f, stateFile.c_str(), "w") == 0 && f) {
        if (lastA || lastB) std::fprintf(f, "on %08X-%08X\nok\n", lastA, lastB);   // kept for the next start
        std::fclose(f);
    }
}
bool IsBad(const uint32_t* g) {
    for (unsigned i = 0; i < badCount; ++i) if (bad[i][0] == g[0] && bad[i][1] == g[3]) return true;
    return false;
}
void Note(const char* what, const uint32_t* g) {
    if (stateFile.empty()) return;
    FILE* f = nullptr;
    if (fopen_s(&f, stateFile.c_str(), "a") != 0 || !f) return;
    if (g) std::fprintf(f, "%s %08X-%08X\n", what, g[0], g[3]);
    else std::fprintf(f, "%s\n", what);
    std::fflush(f);
    std::fclose(f);
}
const char* Next(char* out, size_t size) {
    limbglow::Gather();
    LoadBad();
    if (pick) Note("ok", nullptr);
    pick = limbglow::candCount ? (pick + 1) % (limbglow::candCount + 1) : 0;
    // 0.208: the first press of a session goes on after the effect tried last (a crash at effect 14
    // meant stepping through 1-13 again); found by its GUID, the list's order can change
    if (pick == 1 && (lastA || lastB)) {
        for (unsigned i = 0; i < limbglow::candCount; ++i)
            if (limbglow::cands[i].guid[0] == lastA && limbglow::cands[i].guid[3] == lastB) {
                pick = lastCrashed ? static_cast<int>(i + 1) : static_cast<int>((i + 2) % (limbglow::candCount + 1));
                if (!pick) pick = 1;
                gate::Event("effect test: goes on %s %08X-%08X (effect %u last time)", lastCrashed ? "at" : "after", lastA, lastB, i + 1);
                break;
            }
        lastA = lastB = 0;
        lastCrashed = false;
    }
    while (pick && IsBad(limbglow::cands[pick - 1].guid)) {   // a bad one is stepped over
        gate::Event("effect test: effect %d skipped (it crashed the game before)", pick);
        pick = (pick + 1) % (limbglow::candCount + 1);
    }
    ClearAll();
    InterlockedExchange(&limbglow::faults, 0);   // 0.205: each effect counts its own faults
    if (pick) Note("on", limbglow::cands[pick - 1].guid);
    if (!pick) fxcolor::TestPaint(nullptr, nullptr);   // 0.210: the test off: the effect's own colours back
    if (!pick) { std::snprintf(out, size, "%s", "Effect test OFF"); return out; }
    const limbglow::Candidate& c = limbglow::cands[pick - 1];
    std::snprintf(out, size, "Effect %d of %d: %08X-%08X (%s)", pick, limbglow::candCount, c.guid[0], c.guid[3], c.from);
    refreshedAt = 0;
    return out;
}
void Tick(DWORD now) {
    if (!pick) return;
    // 0.205: three faults with one effect: that effect is left out for the session and the test goes
    // on with the next (0.186-0.204 turned the whole test off, and the count never went back to 0:
    // every later press switched it off at once, the row back to START)
    if (InterlockedCompareExchange(&limbglow::faults, 0, 0) >= 3) {
        const limbglow::Candidate& c = limbglow::cands[pick - 1];
        if (badCount < 64) { bad[badCount][0] = c.guid[0]; bad[badCount++][1] = c.guid[3]; }
        gate::Event("effect test: effect %d %08X-%08X faulted three times: left out, the next one", pick, c.guid[0], c.guid[3]);
        char line[96];
        Next(line, sizeof(line));
        debugmenu::SetStatus(coop_shop::kStatusInfo, "%s", line);
        return;
    }
    if (mpmap::LmState(nullptr) != coop_mpmap::kRunning || debugmenu::InMainMenu()) { ClearAll(); return; }   // the effect stays "on": a crash in the level change still counts
    if (!refreshedAt || now - refreshedAt >= 1000) Apply(now);
}
}  // namespace fxtest
// 0.1.3.363 (the user, after the effect test: "apply the light from effect 1 (without the sound) to the
// mines from the detonators alt fire. effect 2 should be applied to the mine when it grabs an enemy ...
// Effect 6 should be applied to enemy's effected by repel. effect 7 should be beneath a buff marker colour
// coded for each one"). The numbers are the effect test's (PlayerSettings +464, +474, +4B4, +4C4). One
// keeper for all four: Keep() puts the effect on the entity (an enemy on two limb bones, as the test
// did; a mine or a Marker on the whole body, bone 0xFFFF) and Tick stops it 0.6 s after the last Keep.
// The handle lives in this table: the game's effect keeps the handle's address (element +8) and zeroes
// it when the effect ends, so one that ended by itself is started again, at most once a second. Effect 6
// is what 0.1.3.355's kinesis look already spawned (AB08E629), on a joint number given as a bone: it
// showed nowhere. The mine light's sound: a sound started inside its spawn call is learned and muted,
// and the learned ones for 1.5 s after each of its starts; another sound in the 0.6 s after one is only
// logged. The buff floor uses the coloured copy of effect 7 for the buff (skcolor makes one per buff
// as the effect loads); the effect's own colour when there is none.
// [Loadout] MineEffects=1 (DS2United.ini) for both mine looks, [Buffs] KinesisLookOnPush for repel,
// [Buffs] BeaconFloorEffect=1 (DS2Survival.ini) for the markers. Logged: "fx look: ..." lines.
namespace fxlook {
struct Def { const char* name; uint32_t a, d; };
const Def kDefs[kLookCount] = {{"mine light (effect 1)", 0x18701DA0u, 0xF91A313Bu},
                               {"mine grab (effect 2)", 0x0F887577u, 0x470460C1u},
                               {"repel (effect 6)", 0xAB08E629u, 0x15123879u},
                               {"buff floor (effect 7)", 0x8ABFFFFFu, 0x8DE55BD5u}};
bool mineOn = true, floorOn = true;
bool beamOn = true;   // 0.1.3.366: [Loadout] DetonatorKinesisBeam (BeamTick below)
struct Entry { int look; uint32_t entity; uint32_t bone; uint32_t slot; DWORD startedAt, keptAt; int buff; };
Entry table[128]{};
volatile LONG started = 0, restarted = 0, failed = 0, stopped = 0, full = 0, coloured = 0, plain = 0;
LONG startLines[kLookCount]{};
LONG perLook[kLookCount]{};
// the mine light's sound
DWORD quietThread = 0, quietAt = 0;
uint32_t quiet[8]{};
volatile LONG quietCount = 0, muted = 0, soundLines = 0;

void Configure(bool mine, bool floor, bool link, bool beam) {
    beamOn = beam;
    mineOn = mine;
    floorOn = floor;
    fxtest::linkOn = link;
}
bool On(int look) {
    switch (look) {
    case kMineLight:
    case kMineGrab: return mineOn;
    case kRepel: return tklook::fxOn;
    case kBuffFloor: return floorOn;
    default: return false;
    }
}
bool QuietSound(uint32_t hash) {
    if (quietThread && quietThread == GetCurrentThreadId()) {   // inside the mine light's own spawn call
        bool known = false;
        const LONG n = quietCount;
        for (LONG i = 0; i < n && i < 8; ++i) known |= quiet[i] == hash;
        if (!known && n < 8) {
            quiet[n] = hash;
            InterlockedIncrement(&quietCount);
            gate::Event("fx look: sound %08X started inside the mine light's spawn: muted (and for 1.5 s after each mine light)", hash);
        }
        InterlockedIncrement(&muted);
        return true;
    }
    const DWORD at = quietAt;
    if (!at) return false;
    const DWORD since = GetTickCount() - at;
    if (since > 1500) return false;
    const LONG n = quietCount;
    for (LONG i = 0; i < n && i < 8; ++i)
        if (quiet[i] == hash) { InterlockedIncrement(&muted); return true; }
    if (since <= 600 && InterlockedIncrement(&soundLines) <= 30)
        gate::Event("fx look: sound %08X started %lu ms after a mine light (not muted; if it is the light's, tell)", hash, static_cast<unsigned long>(since));
    return false;
}
void GuidOf(const Entry& e, uint32_t* g) {
    const Def& d = kDefs[e.look];
    g[0] = g[1] = g[2] = d.a;
    g[3] = d.d;
    if (e.look == kBuffFloor && e.buff >= 0) {
        if (const uint32_t* c = skcolor::BuffGuid(e.buff)) { std::memcpy(g, c, 16); InterlockedIncrement(&coloured); }
        else InterlockedIncrement(&plain);
    }
}
__declspec(noinline) bool CallSpawn(Entry& e, const uint32_t* g, const float* matrix) {
    uint32_t out = 0;
    __try {
        reinterpret_cast<void*(__cdecl*)(uint32_t*, const uint32_t*, const float*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t)>(base + limbglow::kSpawnFxRva)(
            &out, g, matrix, e.bone, 0u, e.entity, e.bone, 0u);
        reinterpret_cast<void(__thiscall*)(void*, uint32_t*)>(base + limbglow::kSlotAssignRva)(&e.slot, &out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&limbglow::faults);
        e.slot = 0;
        return false;
    }
    return e.slot != 0;
}
__declspec(noinline) void CallStop(Entry& e) {
    __try {
        if (e.slot) reinterpret_cast<void(__thiscall*)(void*)>(base + limbglow::kSlotStopRva)(&e.slot);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        InterlockedIncrement(&limbglow::faults);
    }
    e.slot = 0;
}
void Start(Entry& e, DWORD now) {
    alignas(16) float matrix[16]{};
    const bool again = e.startedAt != 0;
    e.startedAt = now;
    if (!Read(e.entity + 0x90, matrix, sizeof(matrix))) { InterlockedIncrement(&failed); return; }
    uint32_t g[4];
    GuidOf(e, g);
    e.slot = 0;
    const bool quietOne = e.look == kMineLight;
    if (quietOne) quietThread = GetCurrentThreadId();
    const bool ok = CallSpawn(e, g, matrix);
    if (quietOne) { quietThread = 0; quietAt = GetTickCount(); }
    if (!ok) {
        if (InterlockedIncrement(&failed) <= 10) gate::Event("fx look: %s did NOT start on %08X (bone %X)", kDefs[e.look].name, e.entity, e.bone);
        return;
    }
    InterlockedIncrement(again ? &restarted : &started);
    ++perLook[e.look];
    if (!again && ++startLines[e.look] <= 4)
        gate::Event("fx look: %s on %08X (bone %X%s): started, GUID %08X-%08X", kDefs[e.look].name, e.entity, e.bone, e.bone == 0xFFFFu ? ", the whole body" : "",
                    g[0], g[3]);
}
void Keep(int look, uint32_t entity, DWORD now, int buff) {
    if (!entity || look < 0 || look >= kLookCount || !On(look)) return;
    uint32_t bones[2] = {0xFFFFu, 0};
    int n = 1;
    if (look == kRepel) {
        n = fxtest::LimbBones(entity, bones, 2);
        if (n <= 0) { bones[0] = 0xFFFFu; n = 1; }
    }
    for (int i = 0; i < n; ++i) {
        Entry* e = nullptr;
        for (Entry& x : table)
            if (x.entity == entity && x.look == look && x.bone == bones[i]) { e = &x; break; }
        if (e && e->buff != buff) { CallStop(*e); e->startedAt = 0; e->buff = buff; }   // another buff on the same Marker
        if (!e) {
            for (Entry& x : table)
                if (!x.entity && !x.slot) { e = &x; break; }
            if (!e) { InterlockedIncrement(&full); return; }
            *e = Entry{look, entity, bones[i], 0, 0, 0, buff};
        }
        e->keptAt = now;
        if (!e->slot && (!e->startedAt || now - e->startedAt >= 1000)) Start(*e, now);
    }
}
// 0.1.3.366 (the user: the kinesis effect between Isaac's left hand and what he grabs plays "whether
// isaac's kinesis picks something up or not"; draw it between Isaac and the Detonator's mines). What
// the exe does: on every kinesis use, 0x008A4AC5 starts PlayerSettings +0x494 on the held object and
// 0x008A4B01 starts +0x4A4 (the effect test's effect 5) through the kinesis effect helper 0x0089B570
// in its mode 2: a free effect (no parent) placed at the kinesis target point (state +0xB0) and turned
// to point at Isaac's "l_wrist" bone by 0x00843B00 (cdecl(matrix, dir, 0, 0.01f, 1), only when the
// two are more than 0.1 m apart). Here the same effect, read from PlayerSettings +0x4A4 as the game
// reads it, stands at every Detonator mine (the level's list) within 30 m and points at Isaac's left
// wrist, turned again every tick as he moves (SetMatrix), made again when it has ended (at most every
// 0.3 s); a sound started inside its spawn is muted with the mine light's. [Loadout]
// DetonatorKinesisBeam=1. Logged: "detonator beam: ..." lines.
struct Beam { uint32_t mine; uint32_t handle; DWORD seen, madeAt; uint32_t wrist; DWORD wristAt; };   // wrist: the TEST tab's second copy
Beam beams[16]{};
volatile LONG beamMade = 0, beamRemade = 0, beamFailed = 0, beamLines = 0;
// 0.1.3.368 (the user stepped the TEST tab row through every effect: "it seemed to be effect 4"):
// the beam is PlayerSettings +0x494 (17B1A102-8F0D0EB7), the effect 0x008A4AC5 starts on the held
// object on every kinesis use (helper mode 0); 0.1.3.366-367 used +0x4A4 (effect 5, a short burst).
bool BeamGuid(uint32_t* g) {
    uint32_t settings = 0, attrs = 0;
    if (Read(base + limbglow::kSettingsRva, &settings, 4) && settings && Read(settings + 0xC, &attrs, 4) && attrs && Read(attrs + 0x494, g, 16) && g[0] &&
        g[0] == g[1] && g[1] == g[2])
        return true;
    g[0] = g[1] = g[2] = 0x17B1A102u;   // what +0x494 held in every log so far
    g[3] = 0x8F0D0EB7u;
    return false;
}
__declspec(noinline) bool Aim(float* matrix, const float* dir) {
    __try {
        reinterpret_cast<void(__cdecl*)(float*, const float*, int, float, int)>(base + 0x443B00)(matrix, dir, 0, 0.01f, 1);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void BeamDrop(Beam& b) {
    if (b.handle && turret::HandleLive(&b.handle)) turret::SoftKillRaw(&b.handle);
    if (b.wrist && turret::HandleLive(&b.wrist)) turret::SoftKillRaw(&b.wrist);
    b = Beam{};
}
// 0.1.3.367 (the user: effect 5 "did not extend between isaac and the mine"; "add a tab to the test tab
// to go through them all"): the TEST tab's row 24 steps the beam through every effect-test effect.
// Each is drawn twice per mine: at the mine pointing at Isaac's left wrist (as the game places effect 5)
// and at the wrist pointing at the mine. After the last: back to [Loadout] DetonatorKinesisBeam's effect 5.
int beamPick = 0;
int BeamCount() { limbglow::Gather(); return limbglow::candCount; }
const char* BeamNext(char* out, size_t size) {
    limbglow::Gather();
    beamPick = limbglow::candCount ? (beamPick + 1) % (limbglow::candCount + 1) : 0;
    for (Beam& b : beams) if (b.mine) BeamDrop(b);
    if (!beamPick) std::snprintf(out, size, "Mine beam: back to effect 4 (%s)", beamOn ? "DetonatorKinesisBeam on" : "off");
    else std::snprintf(out, size, "Mine beam: effect %d of %d, %08X-%08X", beamPick, limbglow::candCount, limbglow::cands[beamPick - 1].guid[0], limbglow::cands[beamPick - 1].guid[3]);
    gate::Event("detonator beam: TEST tab: %s", out);
    return out;
}
void BeamTick(DWORD now) {
    const bool running = mpmap::LmState(nullptr) == coop_mpmap::kRunning && !debugmenu::InMainMenu();
    const uint32_t me = running && (beamOn || beamPick) ? LocalCampaignPlayer() : 0;
    float hand[3]{};
    const char* how = "";
    uint32_t count = 0;
    if (!me || !fxtest::HandPos(me, hand, how) || !Read(base + fxtest::kDetMineCountRva, &count, 4) || count > 64) count = 0;
    uint32_t g[4];
    const bool test = beamPick > 0 && beamPick <= limbglow::candCount;
    if (test) std::memcpy(g, limbglow::cands[beamPick - 1].guid, 16);
    const bool live = count && (test || BeamGuid(g));
    if (count && !live) {
        static bool said = false;
        if (!said) { said = true; gate::Event("detonator beam: PlayerSettings +0x494 not readable: using %08X-%08X", g[0], g[3]); }
    }
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t ref = 0;
        float at[3]{};
        if (!Read(base + fxtest::kDetMineListRva + i * 12, &ref, 4) || ref < 0x10010) continue;
        const uint32_t mine = ref - 0x10;
        if (!Read(mine + 0xC0, at, 12) || !std::isfinite(at[0]) || !std::isfinite(at[1]) || !std::isfinite(at[2])) continue;
        alignas(16) float dir[4] = {hand[0] - at[0], hand[1] - at[1], hand[2] - at[2], 0.0f};
        const float d = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
        if (d > 30.0f) continue;
        Beam* b = nullptr;
        for (Beam& x : beams) if (x.mine == mine) { b = &x; break; }
        if (!b) {
            for (Beam& x : beams) if (!x.mine) { b = &x; break; }
            if (!b) break;
            *b = Beam{mine, 0, 0, 0};
        }
        b->seen = now;
        alignas(16) float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, at[0], at[1], at[2], 1};
        if (d > 0.1f) {
            dir[0] /= d; dir[1] /= d; dir[2] /= d;
            Aim(m, dir);
        }
        if (test) {   // the TEST tab's second copy: at the wrist, pointing at the mine
            alignas(16) float w[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, hand[0], hand[1], hand[2], 1};
            alignas(16) float back[4] = {-dir[0], -dir[1], -dir[2], 0.0f};
            if (d > 0.1f) Aim(w, back);
            if (b->wrist && turret::HandleLive(&b->wrist)) turret::SetMatrixRaw(&b->wrist, w);
            else if (!b->wristAt || now - b->wristAt >= 300) {
                b->wristAt = now;
                b->wrist = 0;
                if (!turret::CreateRaw(&b->wrist, g, w)) b->wrist = 0;
            }
        }
        if (b->handle && turret::HandleLive(&b->handle)) { turret::SetMatrixRaw(&b->handle, m); continue; }
        if (b->madeAt && now - b->madeAt < 300) continue;
        const bool again = b->madeAt != 0;
        b->madeAt = now;
        b->handle = 0;
        quietThread = GetCurrentThreadId();
        const bool ok = turret::CreateRaw(&b->handle, g, m) && b->handle;
        quietThread = 0;
        if (!ok) { b->handle = 0; if (InterlockedIncrement(&beamFailed) <= 5) gate::Event("detonator beam: %08X-%08X did NOT start at mine %08X", g[0], g[3], mine); continue; }
        InterlockedIncrement(again ? &beamRemade : &beamMade);
        if (InterlockedIncrement(&beamLines) <= 12)
            gate::Event("detonator beam: %08X-%08X %s at mine %08X, pointing at Isaac's left hand (%s), %.1f m", g[0], g[3], again ? "started again (the last one ended)" : "started",
                        mine, how, d);
    }
    for (Beam& b : beams)
        if (b.mine && b.seen != now) BeamDrop(b);
    static DWORD said = 0;
    if (beamMade && now - said > 60000) {
        said = now;
        gate::Event("detonator beam: started %ld, started again %ld (a beam that keeps ending is short-lived), failed %ld", beamMade, beamRemade, beamFailed);
    }
}
void Tick(DWORD now) {
    BeamTick(now);   // 0.1.3.366
    const bool running = mpmap::LmState(nullptr) == coop_mpmap::kRunning && !debugmenu::InMainMenu();
    for (Entry& e : table) {
        if (!e.entity) continue;
        if (running && now - e.keptAt < 600) continue;
        if (e.slot) { CallStop(e); InterlockedIncrement(&stopped); }
        e = Entry{};
    }
    static DWORD said = 0;
    if ((started || failed) && now - said > 60000) {
        said = now;
        gate::Event("fx look: started %ld (again %ld, failed %ld, table full %ld), stopped %ld; light %ld, grab %ld, repel %ld, floor %ld (coloured %ld, plain %ld); sounds muted %ld",
                    started, restarted, failed, full, stopped, perLook[kMineLight], perLook[kMineGrab], perLook[kRepel], perLook[kBuffFloor], coloured, plain, muted);
    }
}
}  // namespace fxlook
// 0.1.3.240 (the user: "a version of the cyst projectile that has no collision so it can be stuck to
// an enemy", for a curse, an enemy variant and a player buff alike, going off when shot, when the
// enemy dies or near a player). Step 1, evidence: how a wall cyst's mine comes into the world is not
// known (no package tools on this PC; the wall cyst 0x0178D508's code reaches neither GetSpawnInfo
// nor SpawnEntity within 4 calls, so it may be a pooled projectile). So:
// - the probe walks the SimManager's objects twice a second while a wall cyst is loaded; an object
//   that turns up within 6 m of a cyst it already knew is logged ("cyst mine: new object ...") with
//   its vtable, own GUID (+0x24), template GUID ([+0xC]+0xC), position and components, followed for
//   4 s (where it goes, when it is gone), and the first of each vtable is written to
//   DS2CystMine.txt (next to DS2United.ini) so the next game start knows it too;
// - the TEST tab's row 10 makes a copy of the recorded object (SpawnEntityRaw by its template GUID,
//   then its own) and puts it on the nearest living enemy's chest every frame for 20 s, logging what
//   becomes of it. Collision is not touched yet: the components the probe logs are for that.
namespace cystmine {
constexpr uint32_t kCystVtableRva = 0x178D508;
constexpr float kNear = 6.0f;
constexpr int kMaxCysts = 48, kMaxKnown = 3000, kMaxWatch = 8, kMaxKinds = 8;
struct Cyst { uint32_t object; float pos[3]; };
struct Watch { uint32_t object, vtable; DWORD since, lastLog; float pos[3]; };
struct Kind { uint32_t vtable, guid[4], tmpl[4]; };
Cyst cysts[kMaxCysts]{}, prevCysts[kMaxCysts]{};
int cystCount = 0, prevCount = 0;
uint32_t known[kMaxKnown]{};
int knownCount = 0;
Watch watch[kMaxWatch]{};
Kind kinds[kMaxKinds]{};
int kindCount = 0;
std::string file;
DWORD lastScan = 0;
volatile LONG newSeen = 0, lines = 0;
// the TEST row's copy
uint32_t stuck = 0, stuckVtable = 0, target = 0;
DWORD stuckAt = 0, stuckLog = 0;
bool targetDeadLogged = false;
float D2(const float* a, const float* b) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return dx * dx + dy * dy + dz * dz;
}
bool PosOf(uint32_t object, float* p) {
    if (!Read(object + 0xC0, p, 12)) return false;
    for (int i = 0; i < 3; ++i) if (!std::isfinite(p[i]) || std::fabs(p[i]) > 100000.0f) return false;
    return true;
}
bool Known(uint32_t o) {
    for (int i = 0; i < knownCount; ++i) if (known[i] == o) return true;
    return false;
}
void Remember(uint32_t o) {
    if (knownCount < kMaxKnown) known[knownCount++] = o;
}
bool WasCyst(uint32_t o) {
    for (int i = 0; i < prevCount; ++i) if (prevCysts[i].object == o) return true;
    return false;
}
// the components behind +0x48 whose owner (+0x10) is the object: their vtables, as RVAs
void Components(uint32_t object, char* out, size_t size) {
    out[0] = 0;
    uint32_t list = 0;
    if (!Read(object + 0x48, &list, 4) || !list) { std::snprintf(out, size, "none"); return; }
    size_t at = 0;
    for (uint32_t i = 0; i < 24 && at + 12 < size; ++i) {
        uint32_t c = 0, vt = 0, owner = 0;
        if (!Read(list + i * 4, &c, 4)) break;
        if (!c || !Read(c, &vt, 4) || !Read(c + 0x10, &owner, 4) || owner != object) continue;
        at += std::snprintf(out + at, size - at, "%s%u:%08X", at ? " " : "", i, vt - static_cast<uint32_t>(base));
    }
    if (!at) std::snprintf(out, size, "none owned");
}
void SaveKinds() {
    if (file.empty()) return;
    FILE* f = nullptr;
    if (fopen_s(&f, file.c_str(), "w") != 0 || !f) return;
    std::fprintf(f, "; DS2 United 0.1.3.240: objects that appeared by a wall cyst (vtableRVA guid template); the TEST tab's cyst mine row uses the first\n");
    for (int i = 0; i < kindCount; ++i)
        std::fprintf(f, "%08X %08X-%08X-%08X-%08X %08X-%08X-%08X-%08X\n", kinds[i].vtable, kinds[i].guid[0], kinds[i].guid[1], kinds[i].guid[2], kinds[i].guid[3],
                     kinds[i].tmpl[0], kinds[i].tmpl[1], kinds[i].tmpl[2], kinds[i].tmpl[3]);
    std::fclose(f);
}
void LoadKinds() {
    kindCount = 0;
    FILE* f = nullptr;
    if (file.empty() || fopen_s(&f, file.c_str(), "r") != 0 || !f) return;
    char line[256];
    while (kindCount < kMaxKinds && std::fgets(line, sizeof(line), f)) {
        Kind k{};
        if (line[0] == ';') continue;
        if (std::sscanf(line, "%x %x-%x-%x-%x %x-%x-%x-%x", &k.vtable, &k.guid[0], &k.guid[1], &k.guid[2], &k.guid[3], &k.tmpl[0], &k.tmpl[1], &k.tmpl[2], &k.tmpl[3]) == 9)
            kinds[kindCount++] = k;
    }
    std::fclose(f);
}
constexpr uint32_t kPodVtableRva = 0x174E0E8;   // the pod a wall cyst throws (0.1.3.240's log: kinesis took it out of the cyst)
void TakeSnap(uint32_t object, DWORD now);   // below (0.1.3.242)
void Note(uint32_t object, uint32_t vt, const float* p, const Cyst& by, DWORD now) {
    uint32_t g[4]{}, t[4]{}, attrs = 0;
    Read(object + 0x24, g, 16);
    if (Read(object + 0xC, &attrs, 4) && attrs) Read(attrs + 0xC, t, 16);
    char comps[300];
    Components(object, comps, sizeof(comps));
    const uint32_t rva = vt - static_cast<uint32_t>(base);
    if (rva == kPodVtableRva) TakeSnap(object, now);   // 0.1.3.242
    InterlockedIncrement(&newSeen);
    if (InterlockedIncrement(&lines) <= 60)
        gate::Event("cyst mine: new object %08X (vtable %08X, kind %d) %.1f m from cyst %08X at (%.1f %.1f %.1f); guid %08X-%08X-%08X-%08X, template %08X-%08X-%08X-%08X; components %s",
                    object, rva, static_cast<int>(bot_sense::KindOf(vt)), std::sqrt(D2(p, by.pos)), by.object, p[0], p[1], p[2], g[0], g[1], g[2], g[3], t[0], t[1], t[2],
                    t[3], comps);
    bool have = false;
    for (int i = 0; i < kindCount; ++i) have = have || kinds[i].vtable == rva;
    if (!have && kindCount < kMaxKinds) {
        Kind& k = kinds[kindCount++];
        k.vtable = rva;
        std::memcpy(k.guid, g, 16);
        std::memcpy(k.tmpl, t, 16);
        SaveKinds();
        gate::Event("cyst mine: vtable %08X recorded in %s (the TEST tab's cyst mine row can copy it now)", rva, file.c_str());
    }
    for (Watch& w : watch)
        if (!w.object) { w = Watch{object, vt, now, now, {p[0], p[1], p[2]}}; break; }
}
void Follow(DWORD now) {
    for (Watch& w : watch) {
        if (!w.object) continue;
        uint32_t vt = 0;
        float p[3]{};
        if (!Read(w.object, &vt, 4) || vt != w.vtable || !PosOf(w.object, p)) {
            if (InterlockedIncrement(&lines) <= 60) gate::Event("cyst mine: %08X gone after %lu ms (last at %.1f %.1f %.1f)", w.object, static_cast<unsigned long>(now - w.since), w.pos[0], w.pos[1], w.pos[2]);
            w = Watch{};
            continue;
        }
        if (now - w.lastLog >= 500 && InterlockedIncrement(&lines) <= 60) {
            gate::Event("cyst mine: %08X after %lu ms at (%.1f %.1f %.1f), moved %.2f m", w.object, static_cast<unsigned long>(now - w.since), p[0], p[1], p[2], std::sqrt(D2(p, w.pos)));
            w.lastLog = now;
        }
        std::memcpy(w.pos, p, sizeof(p));
        if (now - w.since > 4000) w = Watch{};
    }
}
void Scan(DWORD now) {
    uint32_t sim = 0;
    if (!LocalCampaignPlayer() || !Read(base + phasing::kSimRva, &sim, 4) || !sim) { cystCount = prevCount = knownCount = 0; return; }
    std::memcpy(prevCysts, cysts, sizeof(cysts));
    prevCount = cystCount;
    cystCount = 0;
    // the cysts first
    for (int pass = 0; pass < 2; ++pass) {
        if (pass == 1 && !cystCount) { knownCount = 0; break; }
        for (uint32_t b = 0; b < 4096; ++b) {
            uint32_t node = 0;
            if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
            for (unsigned guard = 0; node && guard < 64; ++guard) {
                uint32_t object = 0, vt = 0;
                if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && vt >= base + gate::kRdataLo && vt < base + 0x1880000) {
                    float p[3]{};
                    if (pass == 0) {
                        if (vt == base + kCystVtableRva && cystCount < kMaxCysts && PosOf(object, p)) {
                            cysts[cystCount].object = object;
                            std::memcpy(cysts[cystCount].pos, p, sizeof(p));
                            ++cystCount;
                        }
                    } else if (cystCount && vt != base + kCystVtableRva && !Known(object) && PosOf(object, p)) {
                        const Cyst* by = nullptr;
                        for (int i = 0; i < cystCount && !by; ++i)
                            if (D2(p, cysts[i].pos) < kNear * kNear) by = &cysts[i];
                        if (by && object != stuck) {   // 0.1.3.241: not the TEST row's own copy
                            Remember(object);
                            // a cyst seen on the scan before: the object is new by it (else the cyst and its
                            // surroundings came in together, as the level streamed)
                            if (WasCyst(by->object) && !IsPlayerOrNecroEntity(object) && bot_sense::KindOf(vt) == coop_bot::EnemyKind::Unknown) Note(object, vt, p, *by, now);
                        }
                    }
                }
                if (!Read(node + 0x34, &node, 4)) break;
            }
        }
    }
    static int loggedCysts = -1;
    if (loggedCysts < 0 || (cystCount > 0) != (loggedCysts > 0)) {
        loggedCysts = cystCount;
        gate::Event("cyst mine: %d wall cyst(s) loaded; watching what turns up within %.0f m of them", cystCount, kNear);
    }
}
// the nearest living enemy to Isaac within 30 m
uint32_t NearestEnemy(const float* me, float* at) {
    uint32_t sim = 0, best = 0;
    float bestD = 30.0f * 30.0f;
    if (!Read(base + phasing::kSimRva, &sim, 4) || !sim) return 0;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vt = 0;
            float p[3]{};
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown && !IsPlayerOrNecroEntity(object) &&
                phasing::Alive(object) && PosOf(object, p) && D2(p, me) < bestD) {
                bestD = D2(p, me);
                best = object;
                std::memcpy(at, p, sizeof(p));
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
    return best;
}
bool StuckAlive() {
    uint32_t vt = 0;
    return stuck && Read(stuck, &vt, 4) && vt == stuckVtable;
}
void Unstick(const char* why) {
    if (StuckAlive()) debugmenu::spawntest::DeleteRaw(stuck);
    if (stuck) gate::Event("cyst mine: the copy %08X removed (%s) after %lu ms", stuck, why, static_cast<unsigned long>(GetTickCount() - stuckAt));
    stuck = target = 0;
}
bool Ready() { return kindCount > 0; }
bool Running() { return stuck != 0; }
// 0.1.3.241 (the user: the copy is "an invisible glowing item", the screenshot: a bare orange light
// on the slasher): a real pod of the same class still in the level, if any, compared with the copy
// dword by dword (the object's first 0x400 bytes, then each component's first 0x200), so the field
// that keeps the copy's model off shows. Pairs that are both heap pointers are only counted.
uint32_t FindReal(uint32_t vt, uint32_t notThis) {
    uint32_t sim = 0;
    if (!Read(base + phasing::kSimRva, &sim, 4) || !sim) return 0;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, v = 0;
            if (Read(node + 0x40, &object, 4) && object && object != notThis && Read(object, &v, 4) && v == vt) return object;
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
    return 0;
}
bool HeapLike(uint32_t v) { return v >= 0x01000000u && v < 0x80000000u && !(v >= base && v < base + 0x2000000u) && (v & 3u) == 0; }
void DiffWords(const char* what, const uint32_t* a, const uint32_t* c, uint32_t n, const uint32_t* aPv = nullptr);
// 0.1.3.243: the class (vtable RVA) of what a pointer field points at, 0 if none of the game's
uint32_t PointeeClass(uint32_t v) {
    uint32_t vt = 0;
    if (!HeapLike(v) || !Read(v, &vt, 4) || vt < base + gate::kRdataLo || vt >= base + 0x1880000) return 0;
    return vt - static_cast<uint32_t>(base);
}
void DiffBlock(const char* what, uint32_t real, uint32_t copy, uint32_t bytes) {
    static uint32_t a[0x100], c[0x100];
    const uint32_t n = bytes / 4 > 0x100 ? 0x100 : bytes / 4;
    if (!Read(real, a, n * 4) || !Read(copy, c, n * 4)) { gate::Event("cyst mine: diff %s: not readable (real %08X, copy %08X)", what, real, copy); return; }
    DiffWords(what, a, c, n);
}
// 0.1.3.242 (0.1.3.241's log: "no real pod of class 0174E0E8 in the level": a pod exists only once a
// cyst throws it, for a moment): the probe keeps a thrown pod's state as it first sees it (object
// 0x400 bytes, components 0x200 each), and the copy is compared with that
// 0.1.3.243: with the class each pointer field pointed at then (objPv, compPv)
struct Snap { bool have = false; uint32_t object = 0; DWORD at = 0; uint32_t obj[0x100]; uint32_t objPv[0x100]; uint32_t compVt[12]; uint32_t comp[12][0x80]; uint32_t compPv[12][0x80]; };
Snap snap{};
void TakeSnap(uint32_t object, DWORD now) {
    Snap s{};
    if (!Read(object, s.obj, sizeof(s.obj))) return;
    uint32_t list = 0;
    if (Read(object + 0x48, &list, 4) && list)
        for (uint32_t i = 0; i < 12; ++i) {
            uint32_t c = 0;
            if (Read(list + i * 4, &c, 4) && c && Read(c, &s.compVt[i], 4) && !Read(c, s.comp[i], sizeof(s.comp[i]))) s.compVt[i] = 0;
        }
    for (uint32_t i = 0; i < 0x100; ++i) s.objPv[i] = PointeeClass(s.obj[i]);
    for (uint32_t k = 0; k < 12; ++k)
        if (s.compVt[k]) for (uint32_t i = 0; i < 0x80; ++i) s.compPv[k][i] = PointeeClass(s.comp[k][i]);
    s.have = true;
    s.object = object;
    s.at = now;
    snap = s;
    gate::Event("cyst mine: a thrown pod's state kept (%08X): the TEST row's copy is compared with it", object);
}
void DiffWords(const char* what, const uint32_t* a, const uint32_t* c, uint32_t n, const uint32_t* aPv) {
    char line[1400];
    size_t at = 0;
    unsigned shown = 0, pointers = 0, same = 0;
    for (uint32_t i = 1; i < n; ++i) {
        if (a[i] == c[i]) { ++same; continue; }
        // 0.1.3.243: a pointer's class beside it ("[real/copy class]"); two pointers at the same class
        // are only counted, two at different classes (or one missing) are shown
        const uint32_t av = aPv ? aPv[i] : PointeeClass(a[i]), cv = PointeeClass(c[i]);
        if (HeapLike(a[i]) && HeapLike(c[i]) && av == cv) { ++pointers; continue; }
        if (shown < 40 && at + 48 < sizeof(line)) {
            at += std::snprintf(line + at, sizeof(line) - at, " +%03X %08X/%08X", i * 4, a[i], c[i]);
            if (av || cv) at += std::snprintf(line + at, sizeof(line) - at, "[%08X/%08X]", av, cv);
        }
        ++shown;
    }
    if (!at) std::snprintf(line, sizeof(line), " (none)");
    gate::Event("cyst mine: diff %s (real/copy): %u differ, %u both pointers, %u same:%s", what, shown, pointers, same, line);
}
void Compare(uint32_t copy, uint32_t vt) {
    const uint32_t real = FindReal(vt, copy);
    if (!real && snap.have) {   // 0.1.3.242: the kept state of a thrown pod
        gate::Event("cyst mine: comparing the copy %08X with the thrown pod %08X as it was %lu s ago", copy, snap.object, static_cast<unsigned long>((GetTickCount() - snap.at) / 1000));
        static uint32_t c[0x100];
        if (Read(copy, c, sizeof(c))) DiffWords("object (thrown pod)", snap.obj, c, 0x100, snap.objPv);
        uint32_t cl = 0;
        if (!Read(copy + 0x48, &cl, 4) || !cl) return;
        for (uint32_t i = 0; i < 12; ++i) {
            uint32_t cc = 0, cv = 0;
            static uint32_t cw[0x80];
            if (!snap.compVt[i] || !Read(cl + i * 4, &cc, 4) || !cc || !Read(cc, &cv, 4)) continue;
            char what[64];
            std::snprintf(what, sizeof(what), "component %u (%08X%s, thrown pod)", i, snap.compVt[i] - static_cast<uint32_t>(base), cv == snap.compVt[i] ? "" : ", NOT the same class");
            if (cv == snap.compVt[i] && Read(cc, cw, sizeof(cw))) DiffWords(what, snap.comp[i], cw, 0x80, snap.compPv[i]);
        }
        return;
    }
    if (!real) { gate::Event("cyst mine: no real pod of class %08X to compare the copy with (pull or let a cyst throw one first in this session)", vt - static_cast<uint32_t>(base)); return; }
    float rp[3]{};
    PosOf(real, rp);
    gate::Event("cyst mine: comparing the copy %08X with the real pod %08X at (%.1f %.1f %.1f)", copy, real, rp[0], rp[1], rp[2]);
    DiffBlock("object", real, copy, 0x400);
    uint32_t rl = 0, cl = 0;
    if (!Read(real + 0x48, &rl, 4) || !Read(copy + 0x48, &cl, 4) || !rl || !cl) return;
    for (uint32_t i = 0; i < 12; ++i) {
        uint32_t rc = 0, cc = 0, rv = 0, cv = 0;
        if (!Read(rl + i * 4, &rc, 4) || !Read(cl + i * 4, &cc, 4) || !rc || !cc || !Read(rc, &rv, 4) || !Read(cc, &cv, 4)) continue;
        char what[48];
        std::snprintf(what, sizeof(what), "component %u (%08X%s)", i, rv - static_cast<uint32_t>(base), rv == cv ? "" : ", NOT the same class");
        if (rv == cv) DiffBlock(what, rc, cc, 0x200);
        else gate::Event("cyst mine: diff %s: the copy's is %08X", what, cv - static_cast<uint32_t>(base));
    }
}
// 0.1.3.246 (the user: the DS2 Debug Menu 1.1's enemy spawner spawns enemy models "including the
// projectile"; its DS2_Enemy_Spawner.asi names the cyst's package: LANDMINELAUNCHER [HELPER],
// char_str\npc\landminelauncher_cct\landminelauncher.str): the TEST row asks for that package by
// name (as the menu Marker's: 0x0074BDD0 load, 0x0074AC80 lock, 0x0040DAA0 status 3 = in) on any
// map, logs every object it brings into the SimManager's table ("cyst package: new object ..."),
// and spawns the pod from the package's own pod (class 0174E0E8) when there is one, so the copy
// is the package's pod, not the level's placed one, and works where no cyst stands. The package
// is unlocked again when the level stops (0x0074ACB0).
const char* const kPodStream = "global_assets\\global_assets\\ds_assets\\char_str\\npc\\landminelauncher_cct\\landminelauncher";
uint32_t podHandle = 0;
bool podLocked = false, podWanted = false, podPending = false, havePkg = false;
DWORD podAskedAt = 0;
uint32_t pkgGuid[4]{};
uint32_t before[8192];
unsigned beforeCount = 0;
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
__declspec(noinline) int PodStatus() {
    const uint32_t m = debugmenu::spawntest::StreamManager();
    if (!m || !podHandle) return -1;
    __try {
        return reinterpret_cast<int(__thiscall*)(void*, uint32_t)>(base + 0xDAA0)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), podHandle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}
__declspec(noinline) bool PodRequest() {
    const uint32_t m = debugmenu::spawntest::StreamManager();
    if (!m) return false;
    __try {
        using Load = uint32_t(__thiscall*)(void*, const char*, float, unsigned, const void*, const char*);
        using Lock = bool(__thiscall*)(void*, uint32_t);
        podHandle = reinterpret_cast<Load>(base + 0x34BDD0)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), kPodStream, 0.0f, 2, nullptr, nullptr);
        if (podHandle) podLocked = reinterpret_cast<Lock>(base + 0x34AC80)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), podHandle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    gate::Event("cyst package: %s asked for: handle %08X, %s", kPodStream, podHandle, podLocked ? "held" : "NOT held");
    return podHandle != 0;
}
__declspec(noinline) bool PodUnlock() {
    const uint32_t m = debugmenu::spawntest::StreamManager();
    if (!m || !podHandle || !podLocked) return true;
    __try {
        return reinterpret_cast<bool(__thiscall*)(void*, uint32_t)>(base + 0x34ACB0)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), podHandle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void PodRelease(const char* why) {
    if (!podHandle) return;
    const bool unlocked = PodUnlock();
    gate::Event("cyst package: given back (%s): handle %08X %s", why, podHandle, unlocked ? "unlocked" : "NOT unlocked");
    podHandle = 0;
    podLocked = podWanted = podPending = havePkg = false;
}
void PodBefore() {
    beforeCount = 0;
    EachObject([](uint32_t o, uint32_t) { if (beforeCount < std::size(before)) before[beforeCount++] = o; });
}
// what the package brought: every object not there before it was asked for
void PodArrived() {
    unsigned n = 0;
    EachObject([&](uint32_t o, uint32_t vt) {
        for (unsigned i = 0; i < beforeCount; ++i) if (before[i] == o) return;
        uint32_t g[4]{}, attrs = 0, t[4]{};
        Read(o + 0x24, g, 16);
        if (Read(o + 0xC, &attrs, 4) && attrs) Read(attrs + 0xC, t, 16);
        float p[3]{};
        const bool hp = PosOf(o, p);
        if (n++ < 60)
            gate::Event("cyst package: new object %08X (vtable %08X) guid %08X-%08X-%08X-%08X template %08X-%08X-%08X-%08X %s(%.1f %.1f %.1f)", o, vt - static_cast<uint32_t>(base),
                        g[0], g[1], g[2], g[3], t[0], t[1], t[2], t[3], hp ? "" : "nopos ", p[0], p[1], p[2]);
        if (vt == base + kPodVtableRva && o != stuck && !havePkg && (g[0] | g[1] | g[2] | g[3])) {
            std::memcpy(pkgGuid, g, 16);
            havePkg = true;
        }
    });
    gate::Event("cyst package: %u new object(s) with it; its pod %s", n, havePkg ? "found" : "NOT among them");
    if (havePkg) gate::Event("cyst package: the pod copies come from %08X-%08X-%08X-%08X now", pkgGuid[0], pkgGuid[1], pkgGuid[2], pkgGuid[3]);
}
const char* Stick(char* out, size_t size);
const char* Pods(char* out, size_t size);   // below (0.1.3.430)
void PodTick(DWORD now) {
    if (podHandle && !LocalCampaignPlayer()) { PodRelease("the level stopped"); return; }
    if (!podWanted) return;
    const int status = PodStatus();
    if (status != 3) {
        if (now - podAskedAt > 30000) {
            podWanted = podPending = false;
            gate::Event("cyst package: status %d after 30 s: given up", status);
        }
        return;
    }
    podWanted = false;
    gate::Event("cyst package: in after %lu ms", static_cast<unsigned long>(now - podAskedAt));
    PodArrived();
    if (podPending) {
        podPending = false;
        char line[96];
        Pods(line, sizeof(line));   // 0.1.3.430: the pod test
        gate::Event("cyst pods: after the package came in: %s", line);
    }
}
const char* Stick(char* out, size_t size) {
    if (stuck) { Unstick("pressed again"); std::snprintf(out, size, "Cyst mine copy removed"); return out; }
    if (!podHandle && !podWanted) {   // 0.1.3.246: the cyst's package first
        PodBefore();
        if (PodRequest()) {
            podWanted = podPending = true;
            podAskedAt = GetTickCount();
            std::snprintf(out, size, "Loading the cyst package; the pod follows");
            return out;
        }
        gate::Event("cyst package: could not be asked for: the level's pod is used");
    }
    if (podWanted) { std::snprintf(out, size, "The cyst package is still loading"); return out; }
    LoadKinds();
    if (!kindCount) { std::snprintf(out, size, "No cyst mine recorded yet: let a wall cyst throw one first"); return out; }
    const uint32_t me = LocalCampaignPlayer();
    float mp[3]{}, ep[3]{};
    if (!me || !PosOf(me, mp)) { std::snprintf(out, size, "No Isaac here"); return out; }
    const uint32_t enemy = NearestEnemy(mp, ep);
    if (!enemy) { std::snprintf(out, size, "No living enemy within 30 m"); return out; }
    const Kind& k = kinds[0];
    uint32_t made = 0, vt = 0;
    const char* how = "";
    for (int g = 0; g < 3 && !made; ++g) {   // 0.1.3.246: the package's pod first
        const uint32_t* guid = g == 0 ? (havePkg ? pkgGuid : nullptr) : g == 1 ? k.tmpl : k.guid;
        if (!guid || !(guid[0] | guid[1] | guid[2] | guid[3])) continue;
        static const char* const names[] = {"the package's pod GUID", "the template GUID", "the own GUID"};
        const uint32_t e = debugmenu::spawntest::SpawnEntityRaw(guid);
        if (e && Read(e, &vt, 4) && vt == base + k.vtable) { made = e; how = names[g]; }
        else {
            gate::Event("cyst mine: SpawnEntity by %s %08X-%08X gave %08X (vtable %08X, wanted %08X)", names[g], guid[0], guid[3], e,
                        e && Read(e, &vt, 4) ? vt - static_cast<uint32_t>(base) : 0u, k.vtable);
            if (e) debugmenu::spawntest::DeleteRaw(e);
        }
    }
    // 0.1.3.247 (0.1.3.246's log: the package came in after 32 ms with no object of its own in the
    // table, and neither pod GUID spawned away from the cyst room): the package's template from the
    // DS2 Debug Menu 1.1 spawner's own table (LANDMINELAUNCHER [HELPER], "hidden_helper"):
    // 58CA22B1-E0A7D16D-3045454C-58373634, the pod's package tag. Probably the launcher that makes the
    // pods (a thrown pod's +0x1C points at class 0174C3D8): spawned whatever its class, logged, and
    // ridden on the enemy like the pod.
    uint32_t madeVt = base + k.vtable;
    if (!made) {
        static const uint32_t kLauncher[4] = {0x58CA22B1u, 0xE0A7D16Du, 0x3045454Cu, 0x58373634u};
        const uint32_t e = debugmenu::spawntest::SpawnEntityRaw(kLauncher);
        uint32_t lv = 0;
        if (e && Read(e, &lv, 4) && lv >= base + gate::kRdataLo && lv < base + 0x1880000) {
            made = e;
            madeVt = lv;
            how = "the cyst package's LANDMINELAUNCHER template";
            char comps[300];
            Components(e, comps, sizeof(comps));
            gate::Event("cyst mine: the landmine launcher template 58CA22B1-E0A7D16D spawned %08X, class %08X; components %s", e, lv - static_cast<uint32_t>(base), comps);
        } else {
            gate::Event("cyst mine: the landmine launcher template 58CA22B1-E0A7D16D gave %08X (class %08X)", e, e && lv ? lv - static_cast<uint32_t>(base) : 0u);
            if (e) debugmenu::spawntest::DeleteRaw(e);
        }
    }
    if (!made) { std::snprintf(out, size, "The cyst mine (vtable %08X) did not spawn: see the log", k.vtable); return out; }
    if (madeVt == base + k.vtable) Compare(made, base + k.vtable);   // 0.1.3.241: before anything is changed on it
    // 0.1.3.245 (the user: still only visible while paused, "can you restore the glow?"): the show
    // call and alpha of 0.1.3.241/242 are gone again; the copy is left as it spawns (its glow)
    stuck = made;
    stuckVtable = madeVt;
    target = enemy;
    stuckAt = stuckLog = GetTickCount();
    targetDeadLogged = false;
    char comps[300];
    Components(made, comps, sizeof(comps));
    uint32_t evt = 0;
    Read(enemy, &evt, 4);
    gate::Event("cyst mine: copy %08X (vtable %08X) by %s, on enemy %08X (vtable %08X) %.1f m away for 20 s; components %s", made, k.vtable, how, enemy,
                evt - static_cast<uint32_t>(base), std::sqrt(D2(mp, ep)), comps);
    std::snprintf(out, size, "Cyst mine %08X on the nearest enemy for 20 s", made);
    return out;
}
// 0.1.3.430 (the user: "replace the crawlers on enemy's with embedded cyst explosives"; "Build the
// test"): the pod a wall cyst throws (class 0174E0E8; its package landminelauncher.str holds one model,
// landmineLauncher, so the pod has a model of its own) drew as "an invisible glowing item", seen only
// while the game was paused (0.1.3.241-245). Paused, the game draws without updating: the guess to
// settle is that the pod's update puts its model somewhere other than where the mod puts the pod.
// The TEST row "Cyst pods on enemies" puts a pod on up to 6 of the nearest enemies (one each, on a limb
// as the crawler riders sit: rider::LimbPoint / rider::Place), each press the next way of holding it:
//  1 pinned: moved onto the limb every tick (as 0.1.3.241 did)
//  2 pinned and frozen: as 1, and its clock (+0x84) held near 0 as the riders' crawlers are, written
//    only where it reads as a clock (0 < x <= 10)
//  3 left alone: put on the limb once as it spawns, then not touched
//  then off (the pods removed).
// Logged ("cyst pods: ..."): each pod's spawn (where SpawnEntity put it, its components); then at
// 0.2, 0.5, 1, 2, 3 s and every 5 s after: its position, its clock, and which float triples in the
// object (0x400 bytes) and its components (0x200 each) still hold the spawn spot (stale: what is not
// moved with the pod) or hold where the pod is now (moved with it); when one is gone, after how long.
// This machine only (a test).
int podMode = 0;   // the mode running (0 none)
constexpr int kPodModes = 3, kMaxPods = 6;
struct Pod { uint32_t object, vtable, host; int joint; float spawn[3]; DWORD since; int logs; bool hostGone, frozeSaid; };
Pod pods[kMaxPods]{};
volatile LONG podLines = 0;
const char* PodModeName(int m) {
    return m == 1 ? "pinned" : m == 2 ? "pinned + frozen" : m == 3 ? "left alone" : "off";
}
int NextPodMode() { return podMode >= kPodModes ? 0 : podMode + 1; }
bool Near3(const float* a, const float* b, float d) {
    return std::fabs(a[0] - b[0]) < d && std::fabs(a[1] - b[1]) < d && std::fabs(a[2] - b[2]) < d;
}
// the float triples of `words` (n dwords) near `spawn` (stale) and near `now` (moved), as offsets
void Triples(const char* tag, const uint32_t* words, uint32_t n, const float* spawn, const float* now, bool apart, char* stale, size_t& sa, char* moved, size_t& ma) {
    for (uint32_t i = 1; i + 2 < n; ++i) {
        float t[3];
        std::memcpy(t, words + i, 12);
        if (!std::isfinite(t[0]) || !std::isfinite(t[1]) || !std::isfinite(t[2])) continue;
        if (std::fabs(t[0]) + std::fabs(t[1]) + std::fabs(t[2]) < 0.5f) continue;   // zeros and unit vectors say nothing
        if (apart && Near3(t, spawn, 0.05f)) { if (sa + 16 < 400) sa += std::snprintf(stale + sa, 400 - sa, " %s+%X", tag, i * 4); i += 2; }
        else if (Near3(t, now, 0.05f)) { if (ma + 16 < 400) ma += std::snprintf(moved + ma, 400 - ma, " %s+%X", tag, i * 4); i += 2; }
    }
}
void PodLook(Pod& p, DWORD now, const char* when) {
    float at[3]{}, clock = 0.0f;
    if (!PosOf(p.object, at)) return;
    Read(p.object + 0x84, &clock, 4);
    const bool apart = !Near3(at, p.spawn, 0.5f);
    char stale[400] = "", moved[400] = "";
    size_t sa = 0, ma = 0;
    static uint32_t w[0x100];
    if (Read(p.object, w, sizeof(w))) Triples("o", w, 0x100, p.spawn, at, apart, stale, sa, moved, ma);
    uint32_t list = 0;
    if (Read(p.object + 0x48, &list, 4) && list)
        for (uint32_t i = 0; i < 24; ++i) {
            uint32_t c = 0, owner = 0;
            if (!Read(list + i * 4, &c, 4) || !c || !Read(c + 0x10, &owner, 4) || owner != p.object || !Read(c, w, 0x200)) continue;
            char tag[8];
            std::snprintf(tag, sizeof(tag), "c%u", i);
            Triples(tag, w, 0x80, p.spawn, at, apart, stale, sa, moved, ma);
        }
    if (InterlockedIncrement(&podLines) <= 400)
        gate::Event("cyst pods: %08X (%s) %s: at (%.2f %.2f %.2f), %.1f m from its spawn spot, clock %.4f; spawn spot still in:%s; moved with it:%s", p.object, PodModeName(podMode), when,
                    at[0], at[1], at[2], std::sqrt(D2(at, p.spawn)), clock, sa ? stale : (apart ? " (none)" : " (not apart yet)"), ma ? moved : " (none)");
    (void)now;
}
void PodsClear(const char* why) {
    int removed = 0;
    for (Pod& p : pods) {
        uint32_t vt = 0;
        if (p.object && Read(p.object, &vt, 4) && vt == p.vtable && debugmenu::spawntest::DeleteRaw(p.object)) ++removed;
        p = Pod{};
    }
    if (podMode) gate::Event("cyst pods: mode %d (%s) ended (%s): %d pod(s) removed", podMode, PodModeName(podMode), why, removed);
    podMode = 0;
}
// up to kMaxPods living enemies nearest Isaac within 30 m, nearest first
int NearestEnemies(const float* me, uint32_t* out) {
    float d[kMaxPods];
    int n = 0;
    uint32_t sim = 0;
    if (!Read(base + phasing::kSimRva, &sim, 4) || !sim) return 0;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vt = 0;
            float p[3]{};
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown &&
                bot_sense::KindOf(vt) != coop_bot::EnemyKind::Swarm && !IsPlayerOrNecroEntity(object) && phasing::Alive(object) && PosOf(object, p)) {
                const float dd = D2(p, me);
                if (dd < 30.0f * 30.0f) {
                    int at = n < kMaxPods ? n++ : kMaxPods;
                    if (at == kMaxPods && dd >= d[kMaxPods - 1]) at = -1;
                    if (at == kMaxPods) at = kMaxPods - 1;
                    if (at >= 0) {
                        while (at > 0 && d[at - 1] > dd) { d[at] = d[at - 1]; out[at] = out[at - 1]; --at; }
                        d[at] = dd;
                        out[at] = object;
                    }
                }
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
    return n;
}
uint32_t SpawnPod(const char** how) {
    const Kind* k = kindCount ? &kinds[0] : nullptr;
    for (int g = 0; g < 3; ++g) {
        const uint32_t* guid = g == 0 ? (havePkg ? pkgGuid : nullptr) : !k ? nullptr : g == 1 ? k->tmpl : k->guid;
        if (!guid || !(guid[0] | guid[1] | guid[2] | guid[3])) continue;
        static const char* const names[] = {"the package's pod GUID", "the template GUID", "the own GUID"};
        uint32_t vt = 0;
        const uint32_t e = debugmenu::spawntest::SpawnEntityRaw(guid);
        if (e && Read(e, &vt, 4) && vt == base + kPodVtableRva) { *how = names[g]; return e; }
        if (InterlockedIncrement(&podLines) <= 400)
            gate::Event("cyst pods: SpawnEntity by %s %08X-%08X gave %08X (class %08X, not the pod's %08X)", names[g], guid[0], guid[3], e, e && vt ? vt - static_cast<uint32_t>(base) : 0u,
                        kPodVtableRva);
        if (e) debugmenu::spawntest::DeleteRaw(e);
    }
    return 0;
}
const char* Pods(char* out, size_t size) {
    const int next = NextPodMode();
    PodsClear("pressed again");
    if (!next) { std::snprintf(out, size, "Cyst pods off"); return out; }
    if (!podHandle && !podWanted) {   // the cyst's package first (0.1.3.246)
        PodBefore();
        if (PodRequest()) {
            podWanted = podPending = true;
            podAskedAt = GetTickCount();
            podMode = next - 1;   // the press after the package comes in starts `next`
            std::snprintf(out, size, "Loading the cyst package; the pods follow");
            return out;
        }
        gate::Event("cyst pods: the package could not be asked for: the recorded pod GUIDs are used");
    }
    if (podWanted) { podMode = next - 1; std::snprintf(out, size, "The cyst package is still loading"); return out; }
    LoadKinds();
    const uint32_t me = LocalCampaignPlayer();
    float mp[3]{};
    if (!me || !PosOf(me, mp)) { std::snprintf(out, size, "No Isaac here"); return out; }
    uint32_t hosts[kMaxPods]{};
    const int n = NearestEnemies(mp, hosts);
    if (!n) { std::snprintf(out, size, "No living enemy within 30 m"); return out; }
    podMode = next;
    int made = 0;
    const DWORD now = GetTickCount();
    for (int i = 0; i < n; ++i) {
        const char* how = "";
        const uint32_t e = SpawnPod(&how);
        if (!e) break;
        Pod& p = pods[made++];
        p = Pod{};
        p.object = e;
        Read(e, &p.vtable, 4);
        p.host = hosts[i];
        p.joint = -1;
        p.since = now;
        PosOf(e, p.spawn);
        char comps[300];
        Components(e, comps, sizeof(comps));
        coop_bot::Vec3 at{};
        const char* where = "";
        const bool limb = rider::LimbPoint(p.host, p.joint, at, &where, 0);
        const bool put = limb && rider::Place(e, p.host, p.joint, at);
        uint32_t hv = 0;
        Read(p.host, &hv, 4);
        gate::Event("cyst pods: pod %08X by %s, spawned at (%.2f %.2f %.2f); enemy %08X (class %08X, %s) joint %d via %s: %s; components %s", e, how, p.spawn[0], p.spawn[1], p.spawn[2],
                    p.host, hv - static_cast<uint32_t>(base), superk::KindName(bot_sense::KindOf(hv)), p.joint, limb ? where : "nothing", put ? "placed" : "NOT placed", comps);
    }
    if (!made) {
        podMode = 0;
        std::snprintf(out, size, "No pod spawned (see the log)");
        return out;
    }
    gate::Event("cyst pods: mode %d (%s): %d pod(s) on the nearest enemies", podMode, PodModeName(podMode), made);
    std::snprintf(out, size, "Cyst pods %d: %s, on %d enemies", podMode, PodModeName(podMode), made);
    return out;
}
void PodsTick(DWORD now) {
    if (!podMode) return;
    if (!LocalCampaignPlayer()) { PodsClear("the level stopped"); return; }
    static const float kHoldClock = 0.0001f;
    for (Pod& p : pods) {
        if (!p.object) continue;
        uint32_t vt = 0;
        if (!Read(p.object, &vt, 4) || vt != p.vtable) {
            if (InterlockedIncrement(&podLines) <= 400) gate::Event("cyst pods: %08X gone after %lu ms (it went off, or the game removed it)", p.object, static_cast<unsigned long>(now - p.since));
            p = Pod{};
            continue;
        }
        const bool alive = !p.hostGone && phasing::Alive(p.host);
        if (!alive && !p.hostGone) {
            p.hostGone = true;
            gate::Event("cyst pods: %08X: its enemy %08X died or went after %lu ms: left where it is", p.object, p.host, static_cast<unsigned long>(now - p.since));
        }
        if (alive && podMode != 3) {
            coop_bot::Vec3 at{};
            if (rider::LimbPoint(p.host, p.joint, at, nullptr, 0)) rider::Place(p.object, p.host, p.joint, at);
        }
        if (podMode == 2) {
            float clock = 0.0f;
            if (Read(p.object + 0x84, &clock, 4) && clock > 0.0f && clock <= 10.0f) {
                if (clock > 0.001f) WriteBytes(p.object + 0x84, &kHoldClock, 4);
            } else if (!p.frozeSaid) {
                p.frozeSaid = true;
                gate::Event("cyst pods: %08X: +0x84 reads %08X, not a clock: not frozen", p.object, *reinterpret_cast<uint32_t*>(&clock));
            }
        }
        static const DWORD kAt[] = {200, 500, 1000, 2000, 3000};
        const DWORD age = now - p.since;
        const bool due = p.logs < 5 ? age >= kAt[p.logs] : age >= 3000u + 5000u * static_cast<DWORD>(p.logs - 4);
        if (due) {
            char when[32];
            std::snprintf(when, sizeof(when), "after %lu ms", static_cast<unsigned long>(age));
            PodLook(p, now, when);
            ++p.logs;
        }
    }
}
void Tick(DWORD now) {
    if (now - lastScan >= 200) {   // 0.1.3.242: 200 ms (a pod lived 344 ms)
        lastScan = now;
        __try { Scan(now); } __except (EXCEPTION_EXECUTE_HANDLER) { cystCount = prevCount = 0; }
    }
    __try { Follow(now); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { PodTick(now); } __except (EXCEPTION_EXECUTE_HANDLER) { podWanted = podPending = false; }   // 0.1.3.246
    __try { PodsTick(now); } __except (EXCEPTION_EXECUTE_HANDLER) { podMode = 0; }   // 0.1.3.430
    if (!stuck) return;
    if (!StuckAlive()) {
        gate::Event("cyst mine: the copy %08X is gone by itself after %lu ms (it went off, or the game removed it)", stuck, static_cast<unsigned long>(now - stuckAt));
        stuck = target = 0;
        return;
    }
    if (now - stuckAt > 20000) { Unstick("20 s up"); return; }
    float ep[3]{}, sp[3]{};
    const bool alive = target && phasing::Alive(target) && PosOf(target, ep);
    if (!alive) {
        if (!targetDeadLogged) { targetDeadLogged = true; gate::Event("cyst mine: its enemy %08X died or went after %lu ms: the copy is left where it is", target, static_cast<unsigned long>(now - stuckAt)); }
        return;
    }
    const coop_bot::Vec3 to{ep[0], ep[1] + 1.2f, ep[2]};
    const bool moved = bot::MoveEntity(stuck, to, 0.0f);
    if (now - stuckLog >= 2000) {
        stuckLog = now;
        PosOf(stuck, sp);
        gate::Event("cyst mine: copy %08X %s, at (%.1f %.1f %.1f), %.2f m from the enemy's chest", stuck, moved ? "moved" : "NOT moved", sp[0], sp[1], sp[2],
                    std::sqrt((sp[0] - to.x) * (sp[0] - to.x) + (sp[1] - to.y) * (sp[1] - to.y) + (sp[2] - to.z) * (sp[2] - to.z)));
    }
}
void Install(const std::string& ini) {
    const size_t slash = ini.find_last_of("\\/");
    file = (slash == std::string::npos ? std::string() : ini.substr(0, slash + 1)) + "DS2CystMine.txt";
    LoadKinds();
}
}  // namespace cystmine
// 0.1.3.281 (the user: restore the unused Hunter, "start with the Hunter"; the DS2 Debug Menu's HUNTER
// spawns hunt_cct\hunter.str, the zombiehunter model, and it stood in a T-pose): the TEST row loads that
// stream by name (as the cyst package), logs every object it brings, tries each ID of its spawn file
// (hunter.simgroup.bin) and each new object's GUID against the game's spawn lookup (0x00776440, the
// one every spawner uses), and spawns the first that resolves THROUGH A LEVEL SPAWNER (the director's
// DS2Survival_SpawnTemplate: a FuncSpawn's own arrival, the path that starts an enemy's AI). If the
// director refuses, it is spawned raw instead (as the debug menu does) so the two can be compared. Its
// position is logged 3 and 8 s later (does it move?). A second press removes it and gives the stream back.
namespace hunterlook {
const char* const kStream = "global_assets\\global_assets\\ds_assets\\char_str\\npc\\hunt_cct\\hunter";
// the IDs in hunter.simgroup.bin (offsets 164, 232, 300, 368: 0.1.3.282 showed them a prop, its body piece
// and the two claws) and, 0.1.3.283, the second ID the DS2 Debug Menu's table gives its HUNTER (after
// TROSIN16; WREDE204 there for the slasher too: the enemy's own template, it seems)
const uint32_t kCandidates[5][4] = {{0x31C88660u, 0x55C30484u, 0x534D4954u, 0x39314E4Fu},
                                     {0x38C82665u, 0xBAAA6256u, 0x534F5254u, 0x36314E49u},
                                     {0x36CA3598u, 0xE04CA897u, 0x4E59414Du, 0x30445241u},
                                     {0x36CA3598u, 0xE7DA4536u, 0x4E59414Du, 0x30445241u},
                                     {0x36C88089u, 0x366BC2A0u, 0x44455257u, 0x34303245u}};
using SpawnTemplateFn = int(__cdecl*)(const uint32_t*, const float*);
using SpawnResultFn = int(__cdecl*)();
SpawnTemplateFn spawnFn = nullptr;
SpawnResultFn resultFn = nullptr;
SpawnTemplateFn swapFn = nullptr;   // 0.1.3.285: DS2Survival_SpawnSwapped
SpawnResultFn controlFn = nullptr;   // 0.1.3.287: DS2Survival_SpawnControl
// 0.1.3.285: the stream holds no enemy template (0.1.3.282/283: every ID a prop), so an Ubermorph is
// spawned with its record's model and model-stream IDs swapped for the Hunter's (the DS2 Debug Menu's
// table: UBERMORPH 32CB0923-34B8135D / 32CB092B-CDEF8A88 SMOLEN10, HUNTER TROSIN16 / WREDE204)
// 0.1.3.294 (read offline from the pool copy's record and the two character streams' SHDRs): the model is the
// MetaModel (ubermorph.meta.xml A9337145.. / zombiehunter.meta.xml 93A87861..), the stream the package root
// (SMOLEN10 / WREDE204), the dismemberment entity the pool copy's 32CB0923-34B8135D RNDM POOL / the Hunter's
// TROSIN16; rig and the eight animation banks are the same in both packages
const uint32_t kSwapIds[24] = {0xA9337145u, 0xA9337145u, 0xA9337145u, 0xAD81D369u,   0x32CB092Bu, 0xCDEF8A88u, 0x4C4F4D53u, 0x30314E45u,
                               0x93A87861u, 0x93A87861u, 0x93A87861u, 0x606C07DFu,   0x36C88089u, 0x366BC2A0u, 0x44455257u, 0x34303245u,
                               0x32CB0923u, 0x34B8135Du, 0x4D444E52u, 0x4C4F4F50u,   0x38C82665u, 0xBAAA6256u, 0x534F5254u, 0x36314E49u};
bool swapping = false;
DWORD pinAt = 0;      // 0.1.3.291
unsigned pins = 0;
uint32_t handle = 0, actor = 0;
bool locked = false, wanted = false, asked = false;
DWORD askedAt = 0, spawnedAt = 0;
int looks = 0;
uint32_t templ[4]{};
uint32_t order[8][4]{};   // 0.1.3.282: the IDs that resolve, in the order they are tried
unsigned orderCount = 0, tryAt = 0;
void AskNext();
bool Took(uint32_t made, const char* way);
uint32_t before[8192];
unsigned beforeCount = 0;
float spot[3]{}, spawnedPos[3]{};
const char* how = "";
bool Running() { return actor != 0; }   // 0.1.3.286: the stream stays loaded; a press removes the Hunter
const char* State() { return actor ? "REMOVE" : wanted ? "LOADING" : asked ? "SPAWNING" : "LOAD"; }
__declspec(noinline) int Status() {
    const uint32_t m = debugmenu::spawntest::StreamManager();
    if (!m || !handle) return -1;
    __try {
        return reinterpret_cast<int(__thiscall*)(void*, uint32_t)>(base + 0xDAA0)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), handle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}
__declspec(noinline) bool Request() {
    const uint32_t m = debugmenu::spawntest::StreamManager();
    if (!m) return false;
    __try {
        using Load = uint32_t(__thiscall*)(void*, const char*, float, unsigned, const void*, const char*);
        using Lock = bool(__thiscall*)(void*, uint32_t);
        handle = reinterpret_cast<Load>(base + 0x34BDD0)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), kStream, 0.0f, 2, nullptr, nullptr);
        if (handle) locked = reinterpret_cast<Lock>(base + 0x34AC80)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), handle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    gate::Event("hunter test: %s asked for: handle %08X, %s", kStream, handle, locked ? "held" : "NOT held");
    return handle != 0;
}
__declspec(noinline) bool Unlock() {
    const uint32_t m = debugmenu::spawntest::StreamManager();
    if (!m || !handle || !locked) return true;
    __try {
        return reinterpret_cast<bool(__thiscall*)(void*, uint32_t)>(base + 0x34ACB0)(reinterpret_cast<void*>(static_cast<uintptr_t>(m)), handle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// Does the game's spawn lookup know this ID? (the first half of SpawnEntityRaw: no entity made)
__declspec(noinline) bool Resolves(const uint32_t* guid, uint32_t& record) {
    uint32_t sim = 0;
    record = 0;
    if (!Read(base + 0x1C1C0A0, &sim, 4) || !sim) return false;
    __try {
        alignas(16) unsigned char info[0x40]{};
        using GetSpawnInfo = void* (__thiscall*)(void*, void*, const uint32_t*, bool);
        reinterpret_cast<GetSpawnInfo>(base + 0x376440)(reinterpret_cast<void*>(static_cast<uintptr_t>(sim)), info, guid, false);
        std::memcpy(&record, info + 0x10, 4);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    return record != 0;
}
void Release(const char* why) {
    if (actor) {
        const bool gone = debugmenu::spawntest::DeleteRaw(actor);
        gate::Event("hunter test: %08X removed (%s): %s", actor, why, gone ? "deleted" : "NOT deleted");
        actor = 0;
    }
    // 0.1.3.286: the stream stays loaded until the level stops (a press only removes the Hunter)
    const bool levelStops = std::strcmp(why, "the level stopped") == 0;
    if (handle && levelStops) {
        const bool unlocked = Unlock();
        gate::Event("hunter test: stream given back (%s): handle %08X %s", why, handle, unlocked ? "unlocked" : "NOT unlocked");
        handle = 0;
        locked = false;
    }
    wanted = asked = swapping = false;
    looks = 0;
}
void LookUp() {
    if (spawnFn) return;
    if (const HMODULE observer = ds2coop::PartnerModule("DS2RandomizerObserver.asi")) {
        spawnFn = reinterpret_cast<SpawnTemplateFn>(GetProcAddress(observer, "DS2Survival_SpawnTemplate"));
        resultFn = reinterpret_cast<SpawnResultFn>(GetProcAddress(observer, "DS2Survival_SpawnTemplateResult"));
        swapFn = reinterpret_cast<SpawnTemplateFn>(GetProcAddress(observer, "DS2Survival_SpawnSwapped"));
        controlFn = reinterpret_cast<SpawnResultFn>(GetProcAddress(observer, "DS2Survival_SpawnControl"));
    }
}
void Describe(uint32_t o, const char* what) {
    uint32_t vt = 0;
    float p[3]{};
    Read(o, &vt, 4);
    const bool hp = cystmine::PosOf(o, p);
    const auto kind = bot_sense::KindOf(vt);
    const uint32_t hc = hits::FindHealthComponent(o);
    float h = -1.0f;
    if (hc) Read(hc + hits::kHealthCurrent, &h, 4);
    gate::Event("hunter test: %s %08X class %08X (%s), health %.0f, at %s(%.1f %.1f %.1f)", what, o, vt ? vt - static_cast<uint32_t>(base) : 0u,
                kind == coop_bot::EnemyKind::Hunter ? "the Ubermorph's class" : kind == coop_bot::EnemyKind::Slasher ? "a slasher's class" : kind == coop_bot::EnemyKind::Unknown ? "no enemy class" : "another enemy class",
                h, hp ? "" : "no position ", p[0], p[1], p[2]);
}
void Arrived() {
    unsigned n = 0;
    uint32_t newGuids[64][4]{};
    unsigned guidCount = 0;
    cystmine::EachObject([&](uint32_t o, uint32_t vt) {
        for (unsigned i = 0; i < beforeCount; ++i) if (before[i] == o) return;
        uint32_t g[4]{};
        Read(o + 0x24, g, 16);
        if (n++ < 40)
            gate::Event("hunter test: new object %08X (class %08X%s) guid %08X-%08X-%08X-%08X", o, vt - static_cast<uint32_t>(base),
                        bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown ? ", an enemy class" : "", g[0], g[1], g[2], g[3]);
        if ((g[0] | g[1] | g[2] | g[3]) && guidCount < 64) std::memcpy(newGuids[guidCount++], g, 16);
    });
    gate::Event("hunter test: the stream brought %u new object(s)", n);
    // 0.1.3.282: every ID resolves, and the first (TIMSON19) spawned a ScriptableProp (0.1.3.281's log):
    // the IDs are tried in turn, TROSIN16 first (where the slasher's spawn file has its own body), and
    // whatever is no enemy is deleted again before the next is tried
    orderCount = 0;
    tryAt = 0;
    for (const int i : {4, 1, 0, 2, 3}) {   // 0.1.3.283: the debug menu's second ID first
        uint32_t rec = 0;
        const bool ok = Resolves(kCandidates[i], rec);
        gate::Event("hunter test: spawn file ID %08X-%08X-%08X-%08X: %s (record %08X)", kCandidates[i][0], kCandidates[i][1], kCandidates[i][2], kCandidates[i][3],
                    ok ? "RESOLVES" : "unknown to the lookup", rec);
        if (ok && orderCount < 8) std::memcpy(order[orderCount++], kCandidates[i], 16);
    }
    for (unsigned i = 0; i < guidCount; ++i) {
        uint32_t rec = 0;
        if (Resolves(newGuids[i], rec)) {
            gate::Event("hunter test: new object's ID %08X-%08X-%08X-%08X RESOLVES (record %08X)", newGuids[i][0], newGuids[i][1], newGuids[i][2], newGuids[i][3], rec);
            if (orderCount < 8) std::memcpy(order[orderCount++], newGuids[i], 16);
        }
    }
    if (!orderCount) { gate::Event("hunter test: no ID of the stream resolves: nothing to spawn (send the log)"); return; }
    const uint32_t me = LocalCampaignPlayer();
    float mp[3]{}, fwd[3]{};
    if (!me || !cystmine::PosOf(me, mp)) return;
    float heading = 0.0f, pitch = 0.0f;
    if (bot::AimAngles(me, bot::kGunAim, heading, pitch)) { const auto d = bot::Direction(heading, 0.0f); fwd[0] = d.x; fwd[1] = d.y; fwd[2] = d.z; }
    spot[0] = mp[0] + fwd[0] * 5.0f; spot[1] = mp[1] + 0.1f; spot[2] = mp[2] + fwd[2] * 5.0f;
    {   // 0.1.3.293 (the user: "it always spawns at the same angle from me", into a wall): where the crosshair points,
        // 1.5 m back toward Isaac, at his height (the aim angles can be far off, superk's note)
        uint32_t cpa = 0;
        float cp[3]{};
        if (Read(base + bot::kCenterPointRva, &cpa, 4) && cpa && Read(cpa + bot::kCenterPoint, cp, sizeof(cp)) && std::isfinite(cp[0]) && std::isfinite(cp[2])) {
            const float dx = cp[0] - mp[0], dz = cp[2] - mp[2], d = std::sqrt(dx * dx + dz * dz);
            if (d > 2.5f && d < 60.0f) {
                const float k = (d - 1.5f) / d;
                spot[0] = mp[0] + dx * k; spot[1] = mp[1] + 0.1f; spot[2] = mp[2] + dz * k;
                gate::Event("hunter test: the spot is where the crosshair points, %.1f m away (1.5 m short of it)", d - 1.5f);
            } else gate::Event("hunter test: the crosshair point is %.1f m away: 5 m along the aim instead", d);
        }
    }
    LookUp();
    if (swapFn && swapFn(kSwapIds, spot) == 1) {   // 0.1.3.285: an Ubermorph wearing the Hunter
        swapping = asked = true;
        askedAt = GetTickCount();
        gate::Event("hunter test: an Ubermorph asked of the director with the Hunter's model and stream (DS2RandomizerObserver's 'swap:' lines say what was found)");
        return;
    }
    gate::Event("hunter test: the director's DS2Survival_SpawnSwapped is missing: nothing spawned");   // 0.1.3.286: no props test
}
bool IsEnemy(uint32_t o) {
    uint32_t vt = 0;
    return o && Read(o, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown;
}
// the next ID: through a level spawner, raw when the director refuses
void AskNext() {
    while (tryAt < orderCount) {
        std::memcpy(templ, order[tryAt++], 16);
        if (spawnFn && spawnFn(templ, spot) == 1) {
            asked = true;
            askedAt = GetTickCount();
            gate::Event("hunter test: try %u of %u: %08X-%08X-%08X-%08X asked of the director, through a level spawner, 5 m in front of Isaac", tryAt, orderCount, templ[0], templ[1],
                        templ[2], templ[3]);
            return;
        }
        gate::Event("hunter test: the director's DS2Survival_SpawnTemplate is %s: %08X-%08X-%08X-%08X spawned raw instead", spawnFn ? "refusing" : "missing", templ[0], templ[1], templ[2], templ[3]);
        if (Took(debugmenu::spawntest::SpawnEntityRaw(templ), "raw (as the debug menu)")) return;
    }
    gate::Event("hunter test: none of the %u IDs made an enemy (send the log)", orderCount);
}
// a spawn's result: kept when it is an enemy, else deleted (false)
bool Took(uint32_t made, const char* way) {
    if (!made) { gate::Event("hunter test: %08X-%08X-%08X-%08X: nothing made (%s)", templ[0], templ[1], templ[2], templ[3], way); return false; }
    // 0.1.3.290 (0.1.3.289: the spawner's Ubermorph stood at the spawner, 49 m away, unseen): every way, moved
    // to the spot 5 m in front of Isaac
    bot::MoveEntity(made, coop_bot::Vec3{spot[0], spot[1], spot[2]});
    char what[96];
    std::snprintf(what, sizeof(what), "%08X-%08X-%08X-%08X made (%s):", templ[0], templ[1], templ[2], templ[3], way);
    Describe(made, what);
    if (!IsEnemy(made)) {
        const bool gone = debugmenu::spawntest::DeleteRaw(made);
        gate::Event("hunter test: that is no enemy: %s, the next ID", gone ? "deleted" : "NOT deleted");
        return false;
    }
    actor = made;
    pins = 0;
    how = way;
    spawnedAt = GetTickCount();
    looks = 0;
    cystmine::PosOf(actor, spawnedPos);
    if (swapping || std::strstr(way, "Ubermorph")) gate::Event("hunter test: the Ubermorph with the Hunter's stream is %08X, moved 5 m in front of Isaac: which look has it?", made);
    else gate::Event("hunter test: the Hunter is %08X-%08X-%08X-%08X", templ[0], templ[1], templ[2], templ[3]);
    return true;
}
void Tick(DWORD now) {
    if ((handle || actor) && !LocalCampaignPlayer()) { Release("the level stopped"); return; }
    if (wanted) {
        const int status = Status();
        if (status != 3) {
            if (now - askedAt > 30000) { wanted = false; gate::Event("hunter test: stream status %d after 30 s: given up", status); }
            return;
        }
        wanted = false;
        gate::Event("hunter test: stream in after %lu ms", static_cast<unsigned long>(now - askedAt));
        Arrived();
        return;
    }
    if (asked && resultFn) {
        const int r = resultFn();
        if (r == 0 && now - askedAt < 10000) return;
        asked = false;
        bool kept = false;
        if (swapping) {   // 0.1.3.285
            swapping = false;
            if (r > 0) kept = Took(static_cast<uint32_t>(r), "an Ubermorph with the Hunter's model");
            // 0.1.3.286: no fallback to the stream's own IDs any more (0.1.3.285: crash 22624 at exe+376787 on the
            // way to the main menu after those props went through a level spawner)
            else if (r == -3 && controlFn) {   // 0.1.3.287: the control was made: shown in the log, then removed
                const uint32_t c = static_cast<uint32_t>(controlFn());
                Describe(c, "control (an ordinary Ubermorph, the same spawner):");
                gate::Event("hunter test: so the swap stopped the spawn; the control %s", c && debugmenu::spawntest::DeleteRaw(c) ? "removed" : "NOT removed");
            } else gate::Event("hunter test: the swapped Ubermorph was not made (result %d: -2 the Ubermorph's IDs not found in its record, -1 refused, the control not made either; see DS2Randomizer.log 'swap:')", r);
            return;
        }
        if (r > 0) kept = Took(static_cast<uint32_t>(r), "through a level spawner");
        else {
            gate::Event("hunter test: the director could not spawn %08X-%08X-%08X-%08X through a spawner (result %d): raw instead", templ[0], templ[1], templ[2], templ[3], r);
            kept = Took(debugmenu::spawntest::SpawnEntityRaw(templ), "raw (as the debug menu)");
        }
        if (!kept) AskNext();
        return;
    }
    // 0.1.3.291 (0.1.3.290: moved in front of Isaac, it stood 49 m off again at once, at its own fixed point):
    // for 3 s after the spawn it is put back on the spot four times a second whenever it is over 2 m off
    if (actor && now - spawnedAt < 3000 && now - pinAt >= 250) {
        pinAt = now;
        float p[3]{};
        if (cystmine::PosOf(actor, p)) {
            const float dx = p[0] - spot[0], dz = p[2] - spot[2];
            if (dx * dx + dz * dz > 4.0f) {
                ++pins;
                bot::MoveEntity(actor, coop_bot::Vec3{spot[0], spot[1], spot[2]});
                if (pins <= 6) gate::Event("hunter test: it stood at (%.1f %.1f %.1f), %.1f m off the spot: put back (%u)", p[0], p[1], p[2], std::sqrt(dx * dx + dz * dz), pins);
            }
        }
    }
    if (actor && looks < 2 && now - spawnedAt >= (looks ? 8000u : 3000u)) {
        ++looks;
        float p[3]{};
        const bool hp = cystmine::PosOf(actor, p);
        const float d = hp ? std::sqrt((p[0] - spawnedPos[0]) * (p[0] - spawnedPos[0]) + (p[2] - spawnedPos[2]) * (p[2] - spawnedPos[2])) : -1.0f;
        gate::Event("hunter test: %lu s after the spawn (%s): moved %.1f m since it appeared", static_cast<unsigned long>((now - spawnedAt) / 1000), how, d);
        Describe(actor, "now:");
    }
}
void SafeTick(DWORD now) {
    __try { Tick(now); } __except (EXCEPTION_EXECUTE_HANDLER) { wanted = asked = false; }
}
const char* Press(char* out, size_t size) {
    if (Running()) { Release("pressed again"); std::snprintf(out, size, "Hunter removed (its stream stays until the level ends)"); return out; }
    if (!LocalCampaignPlayer()) { std::snprintf(out, size, "No Isaac here"); return out; }
    beforeCount = 0;
    cystmine::EachObject([](uint32_t o, uint32_t) { if (beforeCount < std::size(before)) before[beforeCount++] = o; });
    if (!handle && !Request()) { std::snprintf(out, size, "The Hunter stream could not be asked for"); return out; }   // 0.1.3.286: asked for once a level
    wanted = true;
    askedAt = GetTickCount();
    std::snprintf(out, size, "Loading the Hunter stream; it comes 5 m in front of you");
    return out;
}
}  // namespace hunterlook
// The curse announcements keep their native text boxes. The icons use the
// overlay atlas so a native VFX slot or an external stream is unnecessary.
namespace curseicons {
bool cardOn = true, storeTest = false, running = false, wasPlaying = false;
DWORD shownAt = 0;
constexpr DWORD kPreviewMs = 20000;

void ShowOnCard(const int* curses, int count, DWORD ms) {
    if (cardOn) overlay::ShowCurseIcons(curses, count, ms, false);
}

const char* Start(char* out, size_t size) {
    if (running) {
        overlay::ShowCurseIcons(nullptr, 0, 0, true);
        running = false;
        std::snprintf(out, size, "Curse icon preview stopped");
    } else if (!LocalCampaignPlayer() || !overlay::ready) {
        std::snprintf(out, size, "Curse icon preview needs an active game and the overlay");
    } else {
        int curses[curse_icon_atlas::kCount];
        for (int i = 0; i < curse_icon_atlas::kCount; ++i) curses[i] = i + 1;
        overlay::ShowCurseIcons(curses, curse_icon_atlas::kCount, kPreviewMs, true);
        shownAt = GetTickCount();
        running = true;
        std::snprintf(out, size, "Showing all 13 curse icons for 20 seconds");
    }
    return out;
}

const char* StoreToggle(char* out, size_t size) {
    storeTest = !storeTest;
    std::snprintf(out, size, "RIG store curse icon preview: %s", storeTest ? "ON (open the store)" : "OFF");
    return out;
}

void Tick(DWORD now) {
    const bool playing = inLevel && mpmap::LmState(nullptr) == coop_mpmap::kRunning && !debugmenu::InMainMenu();
    InterlockedExchange(&overlay::curseStorePreview, playing && storeTest && (shop::open || (shop::dbMay && shop::DbPageOpen())));
    if (!playing) {
        if (running) overlay::ShowCurseIcons(nullptr, 0, 0, true);
        running = false;
        if (wasPlaying) overlay::ShowCurseIcons(nullptr, 0, 0, false);
    } else if (running && now - shownAt >= kPreviewMs) {
        running = false;
    }
    wasPlaying = playing;
}
}  // namespace curseicons
// Crawler rider test (28.11., the user: "a crawler body attached"; (2): "place a crawler on every
// enemy during the test"): while the debug menu's row is on, every enemy but crawlers gets one: each
// 2 s the host's director is asked for as many crawlers as enemies still ride none (10 at most a
// time), and every new crawler rides the nearest enemy without one: frozen (its time multiplier
// +0x84 near 0 every tick, as Super Stasis holds them) and put on that enemy's first limb joint every
// tick (its position +0xC0 and its matrix's +0x100). Shot, it bursts as crawlers do, its blast on the
// carrier. Logged: how far it had drifted before each placing (whether the game's movement fights it).
namespace rider {
// 0.1.3.253 (the user: the crawler "didnt show" before, "can it have disabled colission?"): the
// crawler and its carrier are put on each other's no-collision list, the one [Bot] PlayerCollision=0
// uses for the players (CharacterMovementComponent +0x248, its own id +0x230; the engine's
// AddCollisionExcludeUID 0x00F61BE0 / RemoveCollisionExcludeUID 0x00F61C20), checked twice a second
// (the game drops ids of its own), taken off again when the ride ends. Bullets are not movement
// collision: the crawler can still be shot. Every 2 s each ride logs where the crawler is against
// the limb, and whether the lists still hold.
// 0.1.3.258: slot (the n-th crawler on its carrier: the n-th limb zone), oldMode (the crawler's collision
// mode before it went to 0, given back when the ride ends; -1 untouched)
struct Ride { uint32_t crawler, host; int joint; float maxDrift; unsigned placed; uint32_t crawlerCmc, hostCmc, crawlerId, hostId; DWORD apartAt, logAt; bool apartSaid; int slot; int oldMode; };
Ride rides[48]{};
int riders = 0;
struct ServedHost { uint32_t host; int count; };   // 0.1.3.258: how many crawlers each enemy had
ServedHost served[512]{};   // 0.1.3.254: the enemies that had a crawler (Served, below)
unsigned servedCount = 0;
int onTheirWay = 0;
volatile LONG servedFull = 0;
bool on = false;
int family = -1;   // the director's crawler family (the debug menu finds it)
uint32_t known[128]{};   // crawlers there when the test began (never riders)
unsigned knownCount = 0;
DWORD askedAt = 0;
volatile LONG pins = 0, drifts = 0, asked = 0, moveFails = 0;
template <typename F> void EachEnemy(F f) {
    uint32_t sim = 0;
    if (!Read(base + phasing::kSimRva, &sim, 4) || !sim) return;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vt = 0;
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown && !IsPlayerOrNecroEntity(object) &&
                phasing::Alive(object))
                f(object, bot_sense::KindOf(vt));
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
}
constexpr float kHold = 0.0001f, kBack = 1.0f;
volatile LONG apartAdds = 0, apartReadds = 0, apartNone = 0, apartLines = 0, whereLines = 0;
void Noclip(Ride& r);   // below (0.1.3.258)
// both on each other's no-collision list; false: one of them has no movement component (logged once)
bool KeepApart(Ride& r) {
    if (!r.crawlerCmc) r.crawlerCmc = necro::FindCmc(r.crawler);
    if (!r.hostCmc) r.hostCmc = necro::FindCmc(r.host);
    if (!r.crawlerCmc || !r.hostCmc) {
        if (!r.apartSaid) {
            r.apartSaid = true;
            InterlockedIncrement(&apartNone);
            if (InterlockedIncrement(&apartLines) <= 40)
                gate::Event("crawler rider: %08X / %08X: no movement component on the %s (cmc %08X / %08X): collision left as it is", r.crawler, r.host,
                            !r.crawlerCmc && !r.hostCmc ? "both" : !r.crawlerCmc ? "crawler" : "carrier", r.crawlerCmc, r.hostCmc);
        }
        return false;
    }
    Noclip(r);   // 0.1.3.258
    Read(r.crawlerCmc + bot::kCmcOwnId, &r.crawlerId, 4);
    Read(r.hostCmc + bot::kCmcOwnId, &r.hostId, 4);
    if (!r.crawlerId || !r.hostId) return false;
    uint32_t nc = 0, nh = 0;
    const bool a = bot::Excludes(r.crawlerCmc, r.hostId, &nc), b = bot::Excludes(r.hostCmc, r.crawlerId, &nh);
    bool added = false;
    if (!a && nc < bot::kCmcExcludeMax) added |= bot::CallExclude(bot::kAddExcludeRva, r.crawlerCmc, r.hostId);
    if (!b && nh < bot::kCmcExcludeMax) added |= bot::CallExclude(bot::kAddExcludeRva, r.hostCmc, r.crawlerId);
    if (added) {
        const bool again = r.apartSaid;
        InterlockedIncrement(again ? &apartReadds : &apartAdds);
        if (InterlockedIncrement(&apartLines) <= 40)
            gate::Event("crawler rider: %08X and %08X %s: cmc %08X / %08X, ids %08X / %08X, lists %u / %u before", r.crawler, r.host,
                        again ? "put apart AGAIN (the game had taken an id off)" : "no longer collide", r.crawlerCmc, r.hostCmc, r.crawlerId, r.hostId, nc, nh);
        r.apartSaid = true;
    } else if ((!a && nc >= bot::kCmcExcludeMax) || (!b && nh >= bot::kCmcExcludeMax)) {
        if (!r.apartSaid && InterlockedIncrement(&apartLines) <= 40) gate::Event("crawler rider: %08X / %08X: a no-collision list is full (%u / %u)", r.crawler, r.host, nc, nh);
        r.apartSaid = true;
    }
    return true;
}
// 0.1.3.258 (the user: "do they collide with the world?" (they did: only the carrier was left out),
// carriers seemed slowed): the crawler's controller goes to collision mode 0 (none, as a ghost's noclip:
// CharacterMovementComponent::SetCollisionMode 0x00F712A0), its old mode given back when it is freed
volatile LONG noclips = 0;
void Noclip(Ride& r) {
    if (r.oldMode >= 0 || !r.crawlerCmc || !necro::setCollisionModeOk) return;
    uint32_t mode = 0;
    if (!Read(r.crawlerCmc + necro::kCmcModeOffset, &mode, 4) || mode > 3) return;
    __try {
        reinterpret_cast<void(__thiscall*)(uint32_t, uint32_t, int)>(base + necro::kSetCollisionModeRva)(r.crawlerCmc, 0, 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return;
    }
    r.oldMode = static_cast<int>(mode);
    if (InterlockedIncrement(&noclips) <= 20) gate::Event("crawler rider: %08X collides with nothing now (collision mode %u -> 0)", r.crawler, mode);
}
void Rejoin(Ride& r) {
    uint32_t vt = 0;
    if (r.oldMode > 0 && r.crawlerCmc && necro::setCollisionModeOk && Read(r.crawlerCmc, &vt, 4) && vt == base + bot::kCmcVtableRva) {
        __try {
            reinterpret_cast<void(__thiscall*)(uint32_t, uint32_t, int)>(base + necro::kSetCollisionModeRva)(r.crawlerCmc, static_cast<uint32_t>(r.oldMode), 1);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
    }
    if (r.crawlerCmc && r.hostId && Read(r.crawlerCmc, &vt, 4) && vt == base + bot::kCmcVtableRva && bot::Excludes(r.crawlerCmc, r.hostId))
        bot::CallExclude(bot::kRemoveExcludeRva, r.crawlerCmc, r.hostId);
    if (r.hostCmc && r.crawlerId && Read(r.hostCmc, &vt, 4) && vt == base + bot::kCmcVtableRva && bot::Excludes(r.hostCmc, r.crawlerId))
        bot::CallExclude(bot::kRemoveExcludeRva, r.hostCmc, r.crawlerId);
}
void Free(Ride& r, const char* why) {
    uint32_t vt = 0;
    Rejoin(r);   // 0.1.3.253
    if (Read(r.crawler, &vt, 4) && bot_sense::KindOf(vt) == coop_bot::EnemyKind::TubeBeetle) WriteBytes(r.crawler + gadgets::kTimeMultiplier, &kBack, 4);
    gate::Event("crawler rider: %08X off %08X: %s after %u placings (largest drift %.2f m)", r.crawler, r.host, why, r.placed, r.maxDrift);
    r = Ride{};
    --riders;
}
// The debug menu's row: on (the crawlers there now are never riders) or off (every rider freed).
bool Toggle(int crawlerFamily, char* out, size_t size) {
    on = !on;
    family = crawlerFamily;
    if (on) {
        knownCount = 0;
        EachEnemy([&](uint32_t e, coop_bot::EnemyKind k) { if (k == coop_bot::EnemyKind::TubeBeetle && knownCount < 128) known[knownCount++] = e; });
        askedAt = 0;
        servedCount = 0;   // 0.1.3.254
        onTheirWay = 0;
        std::snprintf(out, size, "%s", "Crawler riders ON: every enemy gets a crawler");
    } else {
        for (Ride& r : rides) if (r.crawler) Free(r, "the test is off");
        std::snprintf(out, size, "%s", "Crawler riders OFF");
    }
    gate::Event("crawler rider: %s (family %d)", on ? "on" : "off", family);
    return on;
}
// 0.1.3.256 (the user: the crawlers "were offset from the body"; 0.1.3.255's log: placed at a steady
// height, 1.4 m over the feet or at a ragdoll body's stale spot): the limb's place is its bone in the
// animated skeleton (the joint map's bone, the entity's own WorldBonePos, vtable +0xA0, as the limb
// bombs' blast finds it); the ragdoll body (JointWorld, not moved while the enemy is animated) and
// the back (1.4 m over the feet) only when that cannot be read. `how` says which.
// 0.1.3.258 (the user: they "hover above pack, puckers, leapers, slashers, pregnants, stalkers";
// 0.1.3.257's log: 41 of 60 placings fell back to the back, 1.4 m over the feet: the zone's first joint
// (JointOf: 33, 36, 37) had neither a bone position nor a body): a joint's place is its bone in the
// animated skeleton, else the middle of its hit volume (the ragdoll body's shape, where bullets land,
// bot_sense::HitVolume), else the body's origin. The joint is picked among all of a zone's joints
// (JointsOfZone, the outermost first) for one with a place; the n-th crawler on an enemy takes the
// n-th limb zone that has one. An infector's zone 1 (its proboscis, 0.1.3.257) is left out.
volatile LONG viaBone = 0, viaVolume = 0, viaBody = 0, viaBack = 0;
bool JointPos(uint32_t host, int joint, coop_bot::Vec3& at, const char** how) {
    uint32_t vtable = 0, ragdollAt = 0, healthAt = 0, maps = 0, count = 0, bone = 0, fn = 0, body = 0;
    if (joint < 0 || !Read(host, &vtable, 4) || !bot_sense::ComponentOffsets(host, vtable, ragdollAt, healthAt)) return false;
    const uint32_t ragdoll = bot_sense::ComponentAt(host, ragdollAt, bot_sense::kRagdollVtableRva);
    if (!ragdoll || !Read(ragdoll + bot_sense::kJointMaps, &maps, 4) || !maps || !Read(ragdoll + bot_sense::kJointMapCount, &count, 4) ||
        static_cast<uint32_t>(joint) >= count || count > bot_sense::kMaxJoints)
        return false;
    const uint32_t map = maps + joint * bot_sense::kJointMapSize;
    alignas(16) float p[4]{};
    if (Read(map + bot_sense::kJointBone, &bone, 4) && bone <= 0xFFFF && Read(vtable + bot_sense::kWorldBonePosSlot, &fn, 4) && fn >= base + 0x1000 &&
        fn < base + gate::kRdataLo && bot_sense::WorldBonePos(host, fn, bone >> 2, p)) {
        at = {p[0], p[1], p[2]};
        InterlockedIncrement(&viaBone);
        if (how) *how = "bone";
        return true;
    }
    coop_bot::Vec3 feet{}, c{};
    float size = 0.0f;
    if (Read(map + bot_sense::kJointBody, &body, 4) && body && bot_sense::Pos(host, feet) && bot_sense::HitVolume(body, feet, c, size)) {
        at = c;
        InterlockedIncrement(&viaVolume);
        if (how) *how = "hit volume";
        return true;
    }
    if (superk::JointWorld(host, joint, at)) {
        InterlockedIncrement(&viaBody);
        if (how) *how = "ragdoll body";
        return true;
    }
    return false;
}
// the slot-th zone (in this kind's order) with a joint that has a place; -1 none
int PickJoint(uint32_t host, int slot) {
    uint32_t hv = 0;
    const bool infector = Read(host, &hv, 4) && bot_sense::KindOf(hv) == coop_bot::EnemyKind::Infector;
    static const uint32_t kAll[] = {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u}, kInfector[] = {3u, 4u, 2u, 5u, 6u, 7u, 8u, 9u};
    const uint32_t* zones = infector ? kInfector : kAll;
    const int n = infector ? 8 : 9;
    int found = 0;
    for (int i = 0; i < n; ++i) {
        int js[6]{};
        const int m = superk::JointsOfZone(host, zones[i], js, 6, nullptr);
        for (int k = 0; k < m; ++k) {
            coop_bot::Vec3 at{};
            if (!JointPos(host, js[k], at, nullptr)) continue;
            if (found++ == slot) return js[k];
            break;   // one joint per zone
        }
    }
    return -1;
}
bool LimbPoint(uint32_t host, int& joint, coop_bot::Vec3& at, const char** how = nullptr, int slot = 0) {
    if (joint < 0) joint = PickJoint(host, slot);
    if (joint >= 0 && JointPos(host, joint, at, how)) return true;
    if (!bot_sense::Pos(host, at)) return false;   // no limb: on its back
    at.y += 1.4f;
    InterlockedIncrement(&viaBack);
    if (how) *how = "back";
    return true;
}
// 0.1.3.257 (the user: "i want them embedded in a limb", "placed in such a way that looks like there
// growing out of them"): the crawler is turned along the limb (the limb's bone minus its parent
// joint's bone, both from the animated skeleton) and sunk into it. Which axis of the crawler is its
// "out" is not known, so the TEST tab's "Crawler rider pose" row steps through the poses:
//  0 upright (as before: its own turn, on the bone)
//  1 growing out: its up along the limb, sunk 0.08 m
//  2 lying along: its forward along the limb, up kept up
//  3 growing out, deep: its up along the limb, sunk 0.2 m
//  4 head first: its forward along the limb, sunk 0.15 m
int pose = 1;
constexpr int kPoses = 5;
const char* PoseName(int p) {
    static const char* const k[kPoses] = {"upright", "growing out", "lying along", "growing out, deep", "head first"};
    return p >= 0 && p < kPoses ? k[p] : "?";
}
const char* NextPose(char* out, size_t size) {
    pose = (pose + 1) % kPoses;
    std::snprintf(out, size, "Crawler rider pose %d: %s", pose, PoseName(pose));
    gate::Event("crawler rider: pose %d (%s)", pose, PoseName(pose));
    return out;
}
// the limb's direction, its parent joint's bone to its own (outward), from the animated skeleton
bool LimbDir(uint32_t host, int joint, coop_bot::Vec3& dir) {
    uint32_t vtable = 0, ragdollAt = 0, healthAt = 0, maps = 0, count = 0, bone = 0, pbone = 0, fn = 0;
    int32_t parent = -1;
    if (joint < 0 || !Read(host, &vtable, 4) || !bot_sense::ComponentOffsets(host, vtable, ragdollAt, healthAt)) return false;
    const uint32_t ragdoll = bot_sense::ComponentAt(host, ragdollAt, bot_sense::kRagdollVtableRva);
    if (!ragdoll || !Read(ragdoll + bot_sense::kJointMaps, &maps, 4) || !maps || !Read(ragdoll + bot_sense::kJointMapCount, &count, 4) ||
        static_cast<uint32_t>(joint) >= count || count > bot_sense::kMaxJoints)
        return false;
    const uint32_t map = maps + joint * bot_sense::kJointMapSize;
    (void)bone; (void)pbone; (void)fn;
    if (!Read(map + bot_sense::kJointParent, &parent, 4) || parent < 0 || static_cast<uint32_t>(parent) >= count) return false;
    coop_bot::Vec3 a{}, b{};   // 0.1.3.258: wherever each place comes from (bone, hit volume, body)
    if (!JointPos(host, parent, a, nullptr) || !JointPos(host, joint, b, nullptr)) return false;
    dir = coop_bot::Sub(b, a);
    const float len = coop_bot::Length(dir);
    if (!(len > 0.02f) || len > 2.0f) return false;
    dir = coop_bot::Scale(dir, 1.0f / len);
    return true;
}
coop_bot::Vec3 Cross(const coop_bot::Vec3& a, const coop_bot::Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
coop_bot::Vec3 Unit(const coop_bot::Vec3& v) {
    const float l = coop_bot::Length(v);
    return l > 1e-5f ? coop_bot::Scale(v, 1.0f / l) : coop_bot::Vec3{0.0f, 1.0f, 0.0f};
}
// the entity's whole matrix (rows: right, up, forward, position), set as bot::MoveEntity sets it
__declspec(noinline) bool SetMatrix(uint32_t entity, const coop_bot::Vec3& right, const coop_bot::Vec3& up, const coop_bot::Vec3& fwd, const coop_bot::Vec3& pos) {
    alignas(16) float m[16];
    if (!Read(entity + necro::kEntityMatrix, m, sizeof(m))) return false;
    m[0] = right.x; m[1] = right.y; m[2] = right.z;
    m[4] = up.x; m[5] = up.y; m[6] = up.z;
    m[8] = fwd.x; m[9] = fwd.y; m[10] = fwd.z;
    m[12] = pos.x; m[13] = pos.y; m[14] = pos.z;
    __try {
        uint32_t vtable = 0, setMatrix = 0;
        if (!Read(entity, &vtable, 4) || !Read(vtable + necro::kEntitySetMatrixSlot, &setMatrix, 4) || !setMatrix) return false;
        using MatrixCall = void(__thiscall*)(uint32_t, const float*);
        reinterpret_cast<MatrixCall>(setMatrix)(entity, m);
        if (const uint32_t cmc = necro::FindCmc(entity)) reinterpret_cast<MatrixCall>(base + necro::kCmcSetMatrixRva)(cmc, m);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
volatile LONG posed = 0, poseNoDir = 0;
// the crawler on the limb in the chosen pose; no direction to the limb: upright on the bone
bool Place(uint32_t crawler, uint32_t host, int joint, const coop_bot::Vec3& at) {
    coop_bot::Vec3 dir{};
    if (pose == 0 || !LimbDir(host, joint, dir)) {
        if (pose != 0) InterlockedIncrement(&poseNoDir);
        return bot::MoveEntity(crawler, at, 0.0f);
    }
    const coop_bot::Vec3 worldUp{0.0f, 1.0f, 0.0f};
    coop_bot::Vec3 right{}, up{}, fwd{};
    float sink = 0.0f;
    if (pose == 1 || pose == 3) {   // its up along the limb
        up = dir;
        const coop_bot::Vec3 ref = std::fabs(coop_bot::Dot(up, worldUp)) > 0.9f ? coop_bot::Vec3{1.0f, 0.0f, 0.0f} : worldUp;
        right = Unit(Cross(up, ref));
        fwd = Unit(Cross(right, up));
        sink = pose == 1 ? 0.08f : 0.2f;
    } else {   // its forward along the limb
        fwd = dir;
        const coop_bot::Vec3 ref = std::fabs(coop_bot::Dot(fwd, worldUp)) > 0.9f ? coop_bot::Vec3{1.0f, 0.0f, 0.0f} : worldUp;
        right = Unit(Cross(ref, fwd));
        up = Unit(Cross(fwd, right));
        sink = pose == 4 ? 0.15f : 0.0f;
    }
    const coop_bot::Vec3 pos = coop_bot::Sub(at, coop_bot::Scale(dir, sink));
    if (!SetMatrix(crawler, right, up, fwd, pos)) return false;
    InterlockedIncrement(&posed);
    return true;
}
bool Riding(uint32_t e) {
    for (const Ride& r : rides) if (r.crawler && (r.crawler == e || r.host == e)) return true;
    return false;
}
// 0.1.3.254 (the user: "it kept spawning alot of crawlers ... if an enemy looses there crawler then
// they get spawned another"; 0.1.3.253's log: 94 rides, the director asked for 5 more every 2 s while
// the ones asked for were still on their way): an enemy gets a crawler once (served, never again
// after losing it), and the director is asked again only when the crawlers asked for came (or 15 s
// passed): it is asked for the enemies waiting minus those on their way.
// 0.1.3.258 (the user: "they should not spawn on swarmers. brutes and pregnants should have several"):
// how many crawlers an enemy carries over its life; Served: how many it had so far.
constexpr uint32_t kPregnantVtableRva = 0x176EFF8;   // a slasher kind of its own class (0.223)
int Capacity(uint32_t e, coop_bot::EnemyKind k) {
    using EK = coop_bot::EnemyKind;
    if (k == EK::Swarm || k == EK::TubeBeetle) return 0;
    uint32_t vt = 0;
    if (k == EK::Brute || (Read(e, &vt, 4) && vt == base + kPregnantVtableRva)) return 3;
    return 1;
}
int Served(uint32_t e) {
    for (unsigned i = 0; i < servedCount; ++i) if (served[i].host == e) return served[i].count;
    return 0;
}
void Serve(uint32_t e) {
    for (unsigned i = 0; i < servedCount; ++i) if (served[i].host == e) { ++served[i].count; return; }
    if (servedCount < std::size(served)) served[servedCount++] = ServedHost{e, 1};
    else InterlockedIncrement(&servedFull);
}
// 28.11.: a rider shot: let go (its clock back), and killed on the next tick (not inside the health
// hook): it bursts as crawlers do. Super Kinesis lets go of one before it takes it (Release).
uint32_t shotQueue[16]{};
volatile LONG shotCount = 0, shotKills = 0;
bool Release(uint32_t crawler) {
    for (Ride& r : rides)
        if (r.crawler && r.crawler == crawler) { Free(r, "taken (Super Kinesis)"); return true; }
    return false;
}
void QueueKill(uint32_t crawler) {
    const LONG n = InterlockedIncrement(&shotCount);
    shotQueue[(n - 1) & 15] = crawler;
}
bool popNow = false;   // 0.1.3.275: POP!'s riders run (Tick)
bool Shot(uint32_t victim) {
    if ((!on && !popNow) || !victim) return false;
    for (Ride& r : rides)
        if (r.crawler && (r.crawler == victim || r.crawler == victim - 0x10)) {
            const uint32_t c = r.crawler;
            Free(r, "shot");
            const LONG n = InterlockedIncrement(&shotCount);
            shotQueue[(n - 1) & 15] = c;
            return true;
        }
    return false;
}
void KillShot() {
    for (uint32_t& c : shotQueue) {
        if (!c) continue;
        const uint32_t hc = hits::FindHealthComponent(c);
        float h = 0.0f;
        if (hc && Read(hc + hits::kHealthCurrent, &h, 4) && h > 0.0f && hits::CallSetHealth(hc, 0.0f)) {
            InterlockedIncrement(&shotKills);
            if (InterlockedCompareExchange(&shotKills, 0, 0) <= 40) gate::Event("crawler %08X shot: killed, its body there for Super Kinesis", c);
        }
        c = 0;
    }
}
bool Known(uint32_t e) {
    for (unsigned i = 0; i < knownCount; ++i) if (known[i] == e) return true;
    return false;
}
// 0.1.3.275 (the user: "change POP! to be the amount of enemy's spawned with a crawler attached"): while
// a survival wave runs with the curse POP! (its share, escalation::Share), the host (or a solo game)
// puts one crawler on each enemy picked for it (escalation::Picked, POP!'s share of the wave), as the
// TEST tab's riders do; the crawlers are asked from the director (its crawler family) and taken only
// while some are on their way, never the wave's own crawlers there when POP! began. A carrier's death
// frees its crawler.
volatile LONG popWaves = 0;
int FindCrawlerFamily() {
    for (int i = 0; i < debugmenu::familyCount; ++i)
        if (std::strstr(debugmenu::familyNames[i], "TubeBeetle") || std::strstr(debugmenu::familyNames[i], "Crawler") || std::strstr(debugmenu::familyNames[i], "crawler")) return i;
    return -1;
}
bool PopWanted() {
    return escalation::Share(survival_curses::kPop) > 0 && InterlockedCompareExchange(&survmusic::state, 0, 0) == 2 && (!network || IsHost());
}
void Tick(DWORD now) {
    KillShot();
    const bool pop = !on && PopWanted();
    if (pop != popNow) {
        popNow = pop;
        if (pop) {
            knownCount = 0;
            EachEnemy([&](uint32_t e, coop_bot::EnemyKind k) { if (k == coop_bot::EnemyKind::TubeBeetle && knownCount < 128) known[knownCount++] = e; });
            askedAt = 0;
            servedCount = 0;
            onTheirWay = 0;
            debugmenu::LookUpDirector(now);
            family = FindCrawlerFamily();
            InterlockedIncrement(&popWaves);
            gate::Event("crawler rider: POP! on (%ld%% of the enemies, crawler family %d, %u crawlers already there left alone)", escalation::Share(survival_curses::kPop), family, knownCount);
        } else {
            gate::Event("crawler rider: POP! off (%d riding): every crawler goes free", riders);
            for (Ride& r : rides) if (r.crawler) Free(r, "POP! is over");
        }
    }
    if (pop && family < 0) {   // the director's list may come later
        static DWORD lookAt = 0;
        if (now - lookAt >= 3000) { lookAt = now; debugmenu::LookUpDirector(now); family = FindCrawlerFamily(); }
    }
    if (!on && !pop) return;
    // the riders: frozen, on their limb; gone or freed
    for (Ride& r : rides) {
        if (!r.crawler) continue;
        uint32_t vt = 0;
        const bool crawlerOk = Read(r.crawler, &vt, 4) && bot_sense::KindOf(vt) == coop_bot::EnemyKind::TubeBeetle && phasing::Alive(r.crawler);
        const bool hostOk = Read(r.host, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown && phasing::Alive(r.host);
        if (!crawlerOk) { Free(r, "the crawler is gone (shot?)"); continue; }
        if (!hostOk) { Free(r, "the carrier died: the crawler goes free"); continue; }
        WriteBytes(r.crawler + gadgets::kTimeMultiplier, &kHold, 4);
        coop_bot::Vec3 at{}, was{};
        const char* how = "";
        if (!LimbPoint(r.host, r.joint, at, &how, r.slot)) continue;
        if (bot_sense::Pos(r.crawler, was) && r.placed) {
            const float d = coop_bot::Distance(was, at);
            if (d > r.maxDrift) r.maxDrift = d;
            if (d > 0.5f && InterlockedIncrement(&drifts) <= 30) gate::Event("crawler rider: %08X was %.2f m off the limb before placing (placing %u)", r.crawler, d, r.placed);
        }
        // 0.176: the crawler is moved as the mod moves bots and players (its matrix and its character
        // controller together, bot::MoveEntity). Writing its position fields (+0xC0, +0x100) alone
        // left it standing where it spawned: no crawler was ever seen on an enemy.
        if (!Place(r.crawler, r.host, r.joint, at)) {   // 0.1.3.257: in the chosen pose
            if (InterlockedIncrement(&moveFails) <= 20) gate::Event("crawler rider: %08X could not be moved onto %08X", r.crawler, r.host);
            continue;
        }
        if (!r.placed) {
            coop_bot::Vec3 feet{};
            bot_sense::Pos(r.host, feet);
            gate::Event("crawler rider: %08X placed on %08X joint %d at (%.1f %.1f %.1f), by its %s, %.2f m over the feet", r.crawler, r.host, r.joint, at.x, at.y, at.z, how,
                        at.y - feet.y);
        }
        if (now - r.apartAt >= 500) { r.apartAt = now; KeepApart(r); }   // 0.1.3.253
        if (now - r.logAt >= 2000 && InterlockedIncrement(&whereLines) <= 60) {   // 0.1.3.253: where it is against the limb
            r.logAt = now;
            coop_bot::Vec3 c{};
            float tm = 0.0f;
            const bool hc = bot_sense::Pos(r.crawler, c);
            Read(r.crawler + gadgets::kTimeMultiplier, &tm, 4);
            gate::Event("crawler rider: %08X on %08X: crawler at (%.1f %.1f %.1f), limb at (%.1f %.1f %.1f) by its %s, %.2f m apart, time %.4f, apart %s, placings %u", r.crawler, r.host,
                        c.x, c.y, c.z, at.x, at.y, at.z, how, hc ? coop_bot::Distance(c, at) : -1.0f, tm,
                        r.crawlerId && bot::Excludes(r.crawlerCmc, r.hostId) && bot::Excludes(r.hostCmc, r.crawlerId) ? "yes" : "no", r.placed);
        }
        ++r.placed;
        InterlockedIncrement(&pins);
    }
    // new crawlers onto the nearest enemy without one; how many are still wanted
    uint32_t hosts[64]{};
    unsigned hostCount = 0;
    EachEnemy([&](uint32_t e, coop_bot::EnemyKind k) {
        // 0.1.3.275: POP!: one crawler, only on the enemies of its share
        const int cap = on ? Capacity(e, k) : (Capacity(e, k) > 0 && escalation::Picked(e, survival_curses::kPop) ? 1 : 0);
        for (int n = cap - Served(e); n > 0 && hostCount < 64; --n) hosts[hostCount++] = e;   // 0.1.3.258: Capacity each, ever
    });
    EachEnemy([&](uint32_t e, coop_bot::EnemyKind k) {
        if (k != coop_bot::EnemyKind::TubeBeetle || Riding(e) || Known(e) || !hostCount) return;
        if (!on && onTheirWay <= 0) return;   // 0.1.3.275: POP! takes only the crawlers it asked for
        coop_bot::Vec3 c{};
        if (!bot_sense::Pos(e, c)) return;
        unsigned best = hostCount;
        float bestD = 1e9f;
        for (unsigned i = 0; i < hostCount; ++i) {
            coop_bot::Vec3 h{};
            if (!hosts[i] || !bot_sense::Pos(hosts[i], h)) continue;
            const float d = coop_bot::Distance(c, h);
            if (d < bestD) { bestD = d; best = i; }
        }
        if (best == hostCount) return;
        for (Ride& r : rides)
            if (!r.crawler) {
                r = Ride{e, hosts[best], -1, 0.0f, 0, 0, 0, 0, 0, 0, 0, false, Served(hosts[best]), -1};
                Serve(hosts[best]);   // 0.1.3.254
                if (onTheirWay > 0) --onTheirWay;
                KeepApart(r);   // 0.1.3.253: before the first placing
                ++riders;
                if (InterlockedIncrement(&asked) <= 200) gate::Event("crawler rider: crawler %08X rides %08X (%.1f m away)", e, hosts[best], bestD);
                hosts[best] = 0;
                break;
            }
    });
    unsigned want = 0;
    for (unsigned i = 0; i < hostCount; ++i) want += hosts[i] ? 1u : 0u;
    if (askedAt && now - askedAt >= 15000) onTheirWay = 0;   // 0.1.3.254: the ones that never came are not waited for
    const int ask = static_cast<int>(want) - onTheirWay;
    if (ask > 0 && family >= 0 && (!askedAt || now - askedAt >= 2000)) {
        const int n = ask > 10 ? 10 : ask;
        askedAt = now;
        onTheirWay += n;
        debugmenu::AskDirector(4, coop_debug::SpawnValue(family, n), "Crawler riders");
        static volatile LONG askLines = 0;
        if (InterlockedIncrement(&askLines) <= 30)
            gate::Event("crawler rider: asked the director for %d crawler(s) (%u enemies without one, %d on their way, %d riding, %u served)", n, want, onTheirWay, riders, servedCount);
    }
}
}  // namespace rider
// 0.1.3.271 (the user: "add option to let buffs drop in campaign"): the director tracks only its own
// spawns, so in the campaign it learns the deaths here: four times a second every living enemy of
// the SimManager's table is noted with where it stands; one seen alive that is now at health 0
// counts as a death there, once. Gone without dying (streamed out) counts nothing. The director
// takes them with DS2Coop_CampaignDeaths (-1: not in the campaign). Only while a story level runs.
namespace campaigndeaths {
struct Seen { uint32_t entity; float pos[3]; bool alive; DWORD at; };
Seen seen[160]{};
float ring[64][3]{};
unsigned ringHead = 0, ringTail = 0;
SRWLOCK lock = SRWLOCK_INIT;
volatile LONG deaths = 0, scans = 0, droughtKept = 0;
volatile LONG campaignNow = 0;
void Note(uint32_t object, const float* p, bool alive, DWORD now) {
    Seen* free = nullptr;
    for (Seen& s : seen) {
        if (s.entity == object) {
            if (s.alive && !alive && escalation::Picked(object, survival_curses::kDrought)) {   // the campaign curse DROUGHT: no power-up
                InterlockedIncrement(&droughtKept);
            } else if (s.alive && !alive) {
                AcquireSRWLockExclusive(&lock);
                if (ringHead - ringTail < 64) { std::memcpy(ring[ringHead % 64], s.pos, sizeof(s.pos)); ++ringHead; }
                ReleaseSRWLockExclusive(&lock);
                InterlockedIncrement(&deaths);
            }
            s.alive = alive;
            if (alive) std::memcpy(s.pos, p, sizeof(s.pos));
            s.at = now;
            return;
        }
        if (!free && (!s.entity || now - s.at > 5000)) free = &s;
    }
    if (free && alive) { *free = Seen{object, {p[0], p[1], p[2]}, true, now}; }
}
void Tick(DWORD now) {
    static DWORD at = 0;
    const bool story = play::StoryCoop() && !debugmenu::InMainMenu();
    InterlockedExchange(&campaignNow, story ? 1 : 0);
    InterlockedExchange(&escalation::campaigncurse::storyNow, story ? 1 : 0);   // the campaign curse runs there too
    if (!story) { for (Seen& s : seen) s = Seen{}; return; }
    if (now - at < 250) return;
    at = now;
    InterlockedIncrement(&scans);
    uint32_t sim = 0;
    if (!Read(base + phasing::kSimRva, &sim, 4) || !sim) return;
    for (uint32_t b = 0; b < 4096; ++b) {
        uint32_t node = 0;
        if (!Read(sim + 0x70 + b * 4, &node, 4)) break;
        for (unsigned guard = 0; node && guard < 64; ++guard) {
            uint32_t object = 0, vt = 0;
            float p[3]{};
            if (Read(node + 0x40, &object, 4) && object && Read(object, &vt, 4) && bot_sense::KindOf(vt) != coop_bot::EnemyKind::Unknown && !IsPlayerOrNecroEntity(object) &&
                !phantom::Is(object) && Read(object + 0xC0, p, 12) && std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2])) {
                const uint32_t hc = hits::FindHealthComponent(object);
                float h = 0.0f;
                if (hc && Read(hc + hits::kHealthCurrent, &h, 4)) Note(object, p, h > 0.0f, now);
            }
            if (!Read(node + 0x34, &node, 4)) break;
        }
    }
}
// the deaths since the last call (xyz triples), -1 when no story level runs
int Take(float* xyz, int max) {
    if (!InterlockedCompareExchange(&campaignNow, 0, 0)) return -1;
    int n = 0;
    AcquireSRWLockExclusive(&lock);
    while (ringTail != ringHead && n < max) { std::memcpy(xyz + n * 3, ring[ringTail % 64], 12); ++ringTail; ++n; }
    ReleaseSRWLockExclusive(&lock);
    return n;
}
void SafeTick(DWORD now) {
    __try { Tick(now); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
}  // namespace campaigndeaths
void Tick(DWORD now) {
    PauseTick(now);
    campaigndeaths::SafeTick(now);   // 0.1.3.271
    superstasis::Tick(now);   // 0.1.3.459: the players' own stasis freezes outright, longer, 3x the reach
    coat::Tick(now);   // 0.230: the player's shots freeze the ones they hit
    limbglow::Tick(now);
    rider::Tick(now);
    beacon::Tick(now);
    fxtest::Tick(now);
    fxlook::Tick(now);   // 0.1.3.363: the picked effects on mines, pushed enemies and buff markers
    limbbomb::SafeTick(now);   // 0.1.3.248
    scriptfx::SafeTick(now);   // 0.1.3.431
    twitchspot::SafeTick(now);   // 0.1.3.386: the TWITCHY curse's blue stasis spot
    cystmine::Tick(now);   // 0.1.3.240
    hunterlook::SafeTick(now);   // 0.1.3.281: the Hunter test
    curseicons::Tick(now);
    ghostair::Tick(now);
    NodeNoticeTick();
    BerserkHealTick();
    BerserkMeleeTick();
    ChaosBrawlTick(now);
    MarkerSkinTick(now);
    hide::Tick(now);
    killstats::accuracy::Shots(now);   // before Endless Mag puts the clip back
    ClipTick(now);
    CheatHoldTick(now);
    QueueTick(now);   // 0.1.3.232: boxes one after another (a wave's curses)
    BoxTick(now);
    WaveStatsTick(now);
    CannonTick(now);
    superk::Tick();
    repel::Tick(GetTickCount());   // 0.222: Repellant
    grab_prompt::Tick(GetTickCount());   // 0.1.3.380: before the probe, which then still prints what it caught
    fxprobe::Tick(GetTickCount());   // 0.1.3.234: the effect probe
    VignetteTick(now);
    TimerTick(now);
    AirTick(now);
    probe::Tick(now);
    for (int b = survival_buffs::kMaxAmmo; b < survival_buffs::kBuffEnd; ++b) {
        if (!survival_buffs::Timed(b)) continue;
        AcquireSRWLockShared(&lock);
        const bool started = active.until[b] != 0, on = active.On(b, now), shown = endShown[b];
        ReleaseSRWLockShared(&lock);
        if (!started || on || shown) continue;
        AcquireSRWLockExclusive(&lock);
        endShown[b] = true;
        ReleaseSRWLockExclusive(&lock);
        // no "... IS OVER" note any more (the timer running out says it); the log keeps it
        gate::Event("buffs: %s is over", survival_buffs::Name(b));
    }
}
void WriteAirDiagnostics(FILE* log) {
    static LONG last = -1;
    const LONG sum = airTakes + airReleases * 3 + airYields * 7 + airWriteFaults * 11 + airShown * 13 + (airTimer ? 1000 : 0) + ownShows * 17 + ownUpdates / 50 +
                     ownHides * 19 + ownYields * 23 + ownFaults * 29;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "buffs air counter timer=%d takes=%ld shown=%ld releases=%ld yields=%ld write_faults=%ld holding=%d | timer bars=%d\n", airTimer ? 1 : 0,
                 airTakes, airShown, airReleases, airYields, airWriteFaults, airClock.Holding() ? 1 : 0, timerBars ? 1 : 0);
    if (airMode == 3)
        std::fprintf(log, "buffs own timer box (AirTimer=3) shows=%ld digit_updates=%ld hides=%ld yields_to_vacuum=%ld faults=%ld up=%d beeps_muted=%ld\n", ownShows,
                     ownUpdates, ownHides, ownYields, ownFaults, ownShown ? 1 : 0, soundsMuted);
}
void WriteDiagnostics(FILE* log) {
    {
        static LONG last = -1;
        const LONG sum = superk::presses + superk::armsCut * 7 + superk::killed * 13 + superk::missed * 17 + superk::faults * 19 + clipRestores / 10;
        if (sum != last) {
            last = sum;
            std::fprintf(log, "hide leaves=%ld rejoins=%ld lists_cleared=%ld faults=%ld | endless_mag restores=%ld | super kinesis on living enemies: presses=%ld arms_cut=%ld staggered=%ld regrabs=%ld bodies_taken=%ld other_taken=%ld killed=%ld no_target=%ld sac_joints_cut=%ld faults=%ld paused_ms_kept=%ld (pull %d, kill small %d, %.0f m)\n",
                         hide::leaves, hide::rejoins, hide::listsCleared, hide::faults, clipRestores, superk::presses, superk::armsCut, superk::staggered + superk::hitReacts, superk::regrabs, superk::regrabTaken, superk::regrabOther, superk::killed, superk::missed, superk::sacJointCuts, superk::faults, pausedMsKept, superk::pull ? 1 : 0, superk::killSmall ? 1 : 0, superk::range);
        }
    }
    {
        static LONG last = -1;
        AcquireSRWLockShared(&killstats::lock);
        const killstats::accuracy::Count run = killstats::accuracy::run;
        ReleaseSRWLockShared(&killstats::lock);
        const LONG sum = pick::picks + pick::bladesPreferred * 3 + pick::canistersPreferred * 13 + pick::bodies * 5 + static_cast<LONG>(run.shots) * 7 + static_cast<LONG>(run.hits) * 11;
        if (sum != last) {
            last = sum;
            char acc[64];
            killstats::accuracy::Text(run, acc, sizeof(acc));
            std::fprintf(log, "kinesis picks=%ld blades_preferred=%ld canisters_preferred=%ld bodies_preferred=%ld (%s)  | run %s\n",
                         pick::picks, pick::bladesPreferred, pick::canistersPreferred, pick::bodies, pick::on ? "blades and canisters first" : "the game's choice", acc[0] ? acc : "accuracy: no shots yet");
        }
    }
    {   // 0.1.3.459: Super Stasis
        namespace ss = superstasis;
        static LONG last = -1;
        const LONG sum = ss::superHits + ss::spreadHits * 3 + ss::released * 5 + ss::sent * 7 + ss::received * 11 + ss::receivedFrozen * 13 + ss::missing * 17 + ss::refused * 19;
        if (sum != last) {
            last = sum;
            std::fprintf(log, "super stasis hooked=%d game_hits=%ld super_hits=%ld spread_passes=%ld spread_frozen=%ld held_now=%u released=%ld sent=%ld received=%ld received_frozen=%ld missing=%ld refused=%ld (x%u%%, %.1f m)\n",
                         ss::hooked ? 1 : 0, ss::gameHits, ss::superHits, ss::spreadPasses, ss::spreadHits, ss::held.count, ss::released, ss::sent, ss::received,
                         ss::receivedFrozen, ss::missing, ss::refused, ss::cfg.lengthPercent, ss::cfg.radiusMeters);
        }
    }
    WriteAirDiagnostics(log);
    static LONG last = -1;
    const LONG sum = activations + remoteActivations * 3 + marksSets / 20 + remoteMarks / 20 + ammoAsks * 7 + shieldHits / 10 + aimMuted / 50 + hookMissing * 11 +
                     meleeSeen * 13 + otherKillsSeen * 17 + cannonsGiven * 19 + cannonsTaken * 23 + cannonFailures * 29;
    if (sum == last) return;
    last = sum;
    std::fprintf(log, "buffs taken=%ld from_host=%ld marks_set=%ld marks_from_host=%ld ammo_asks=%ld shield_hits=%ld aim_muted=%ld hook_missing=%ld "
                      "kills melee=%ld other=%ld hand_cannons given=%ld taken_back=%ld failed=%ld\n",
                 activations, remoteActivations, marksSets, remoteMarks, ammoAsks, shieldHits, aimMuted, hookMissing, meleeSeen, otherKillsSeen, cannonsGiven,
                 cannonsTaken, cannonFailures);
}
}  // namespace buffs
