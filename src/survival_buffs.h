// Dead Space 2 United by Richard Hafer.
#pragma once
// Power-up drops in the game modes ([Buffs] in DS2Survival.ini), as in CoD zombies: pure logic,
// no game memory. A player's kill may leave a buff where the enemy fell, shown as a glowing
// person-tall beacon (the overlay, kMarkBuff); a human walking into it takes it for the team.
//   Max Ammo       every player gets ammo for each gun carried (at his own feet)
//   Nuke           every enemy of the run dies, heavies and bosses excepted
//   Double Points  kills pay twice (survival XP; Mercenaries kill time) for DurationSeconds
//   Invulnerable   no damage reaches any player's Isaac for DurationSeconds
//   Hand Cannon    the player who took it (only him) gets the Hand Cannon, the Foam Finger
//                  ("BANG!"), for HandCannonSeconds; then it goes to his safe. Never in Versus.
//   Berserk        the player who took it (only him) hits 8x as hard in melee (a punch, a stomp,
//                  a swing: [Buffs] BerserkMeleeDamage) for DurationSeconds. Melee kills of the
//                  others drop power-ups more often ([Buffs] MeleeDropBoost); a berserker's not.
//   Super Kinesis  the player who took it (only him) does 8x damage with what he throws by
//                  kinesis ([Buffs] SuperKinesisDamage; the hit's INFLICTOR_TK_DAMAGE flag)
//                  for DurationSeconds.
//   Repellant      the player who took it (only him): every enemy within 3 m of his Isaac dies and
//                  its body is thrown off away from him (0.1.3.349: a real launch, RepellantForce
//                  scales the speed; before that the hit's push words never moved a body)
//                  ([Buffs] RepellantMeters, RepellantForce), for DurationSeconds (0.222).
//   Power Node     the player who took it (only him) gets one weapon upgrade free at the store
//                  (a real power node in his inventory). Not one of the random power-ups: any enemy's death
//                  may leave one ([Buffs] PowerNodePercent, 0.5).
// The host's (or a solo) director rolls, holds and hands out the drops; the partners see the
// beacons and get the activations over the survival channel.
#include <cstdint>
#include <cstring>

namespace survival_buffs {

enum Buff : uint8_t { kNone = 0, kMaxAmmo = 1, kNuke = 2, kDoublePoints = 3, kInvulnerable = 4, kBerserk = 5, kHandCannon = 6, kSuperKinesis = 7, kPowerNode = 8, kChaos = 9, kCloak = 10, kRepellant = 11, kStasisCoat = 12, kBuffEnd = 13 };
// the random power-ups (Pick, the weights; weight i is buff i+1); the Power Node (8) drops on its own
// roll: its weight stays 0
constexpr unsigned kBuffCount = 12;   // 0.230: + Stasis Coating
constexpr unsigned kMaxDrops = 8;

inline bool Valid(int b) { return b >= kMaxAmmo && b < kBuffEnd; }
inline const char* Name(int b) {
    switch (b) {
    case kMaxAmmo: return "ENDLESS MAG";   // was Max Ammo (26.11.): the same slot, weight key EndlessMag
    case kNuke: return "SUPER STASIS";   // 27.11. (13): in the Nuke's slot
    case kDoublePoints: return "DOUBLE POINTS";
    case kInvulnerable: return "INVULNERABLE";
    case kBerserk: return "BERSERK";
    case kHandCannon: return "HAND CANNON";
    case kSuperKinesis: return "SUPER KINESIS";
    case kPowerNode: return "POWER NODE";
    case kChaos: return "CHAOS";
    case kCloak: return "SEE NO EVIL";
    case kRepellant: return "REPELLANT";
    case kStasisCoat: return "STASIS COATING";
    default: return "?";
    }
}
inline const char* Line(int b) {
    switch (b) {
    case kMaxAmmo: return "Your mag never runs dry";
    case kNuke: return "Your stasis freezes solid, 3x longer, 3x the reach";
    case kDoublePoints: return "Kills pay twice";
    case kInvulnerable: return "Nothing can hurt you";
    case kBerserk: return "8x melee damage: punch and stomp";
    case kHandCannon: return "Bang, Bang,Bang, Pew,Pew,Pew, Bang";
    case kSuperKinesis: return "Rip and tear, until it is done.";
    case kPowerNode: return "One free weapon upgrade at the store";
    case kChaos: return "The enemies turn on each other";
    case kCloak: return "The enemies cannot see you...Mostly";
    case kRepellant: return "Nothing gets within 3 m of you";
    case kStasisCoat: return "Your shots freeze the ones they hit";
    default: return "";
    }
}
// ARGB, the beacon's colour.
inline uint32_t Color(int b) {
    switch (b) {
    case kMaxAmmo: return 0xFF46F06Au;
    case kNuke: return 0xFF4FB8FFu;   // stasis blue
    case kDoublePoints: return 0xFFFFD23Au;
    case kInvulnerable: return 0xFF46D2FFu;
    case kBerserk: return 0xFFFF3030u;
    case kHandCannon: return 0xFFFF5AC8u;
    case kSuperKinesis: return 0xFF2EC4B6u;   // teal
    case kPowerNode: return 0xFF7FD8FFu;
    case kChaos: return 0xFF8E2DE2u;   // purple
    case kCloak: return 0xFFB8C4D0u;   // pale steel
    case kRepellant: return 0xFFFF8C1Au;   // orange
    case kStasisCoat: return 0xFF4FB8FFu;   // stasis blue
    default: return 0xFFFFFFFFu;
    }
}
inline bool Timed(int b) { return b == kRepellant || b == kNuke || b == kCloak || b == kChaos || b == kMaxAmmo || b == kDoublePoints || b == kInvulnerable || b == kBerserk || b == kHandCannon || b == kSuperKinesis || b == kStasisCoat; }
// Only the player who took it gets it; the others are told who did.
inline bool Personal(int b) { return b == kRepellant || b == kCloak || b == kHandCannon || b == kBerserk || b == kSuperKinesis || b == kPowerNode || b == kStasisCoat; }
// No damage reaches the player while one of these runs.
inline bool Shields(int b) { return b == kInvulnerable; }

struct Config {
    bool enabled = true;
    float dropPercent = 3.0f;      // per player kill
    unsigned cooldownMs = 20000;   // at least this between two drops
    unsigned maxOnMap = 2;         // drops standing at once
    unsigned lifeMs = 30000;       // a drop nobody takes goes
    float pickupMeters = 1.6f;
    unsigned durationMs = 30000;   // Double Points, Invulnerable, Berserk, Super Kinesis
    unsigned ammoPerGun = 4;       // Max Ammo: ammo pickups per gun carried
    unsigned handCannonMs = 30000; // Hand Cannon: how long the taker keeps it
    unsigned superStasisMs = 20000; // Super Stasis: how long the players' stasis stays super (0.1.3.459)
    unsigned stasisCoatMs = 20000;  // Stasis Coating: how long the shots keep freezing the ones they hit
    unsigned weights[kBuffCount] = {2, 2, 3, 0, 2, 2, 2, 0, 2, 2, 2, 2};   // 0.222: Repellant 2   // Super Stasis (Nuke's slot) 2, 27.11. (13)   // ..., Chaos, Cloak   // ... Super Kinesis, (Power Node: own roll), Chaos   // Endless Mag in Max Ammo's slot (26.11.)   // Max Ammo, Nuke, Invulnerable off (25.11.)   // Max Ammo, Nuke, Double Points, Invulnerable, Berserk, Hand Cannon, Super Kinesis
    float berserkMelee = 8.0f;     // Berserk: melee damage times this
    float meleeDropBoost = 3.0f;   // a melee kill's drop chance times this (not a berserker's)
    float superKinesis = 8.0f;     // Super Kinesis: kinesis damage times this
    float powerNodePercent = 0.5f; // per enemy death: a Power Node (no cooldown; the drops on the map still count)
    bool versus = false;           // drops in Versus too
    bool campaign = true;          // 0.1.3.271: drops in the campaign too ([Buffs] Campaign, on by default)
    bool meleeOnly = false;        // only melee kills (a punch, a stomp, the gun's swing) drop
    // 0.1.3.387: [Buffs] CampaignChance<weight key>, 0 to 100 in steps of 5 (the Extra page's Campaign
    // Buffs rows): in the campaign a buff at 0 is never picked, and a picked one drops with this chance.
    unsigned campaignChance[kBuffCount] = {100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100, 100};
};

// A melee kill: the killing hit's attacker is a human player's own body (a punch, a stomp, a
// swing), not a projectile, a thrown object, a mine or a blast he owns, and the hit names no gun
// (DamageData+0x94: the guns' inflictor bits 0x20 .. 0x8000, coop_progress.h).
constexpr uint32_t kGunInflictorBits = 0xFFE0u;
// A swing with the gun names the gun and HAND_TO_HAND (bit 0x1) both (25.11.: 0x21 for the plasma
// cutter's swing): HAND_TO_HAND makes it melee whatever gun comes with it.
inline bool MeleeHit(bool attackerIsHumanBody, uint32_t inflictor) { return attackerIsHumanBody && ((inflictor & 0x1u) || !(inflictor & kGunInflictorBits)); }
// Berserk: a melee kill adds this much to the time left (and to the run's length, for the timer).
inline void Extend(uint32_t& until, uint32_t& total, uint32_t now, uint32_t ms) {
    if (!until || static_cast<int32_t>(until - now) <= 0 || !ms) return;
    until += ms;
    total += ms;
}

// The melee kills of the last few seconds (the co-op plugin's health hook notes them; the
// director asks when it counts the kill, up to half a second later).
struct MeleeKills {
    static constexpr unsigned kSlots = 32;
    static constexpr uint32_t kKeepMs = 3000;
    uint32_t entity[kSlots]{}, at[kSlots]{};
    unsigned next = 0;
    void Note(uint32_t e, uint32_t now) {
        if (!e) return;
        entity[next % kSlots] = e;
        at[next % kSlots] = now ? now : 1;
        ++next;
    }
    bool Was(uint32_t e, uint32_t now) const {
        if (!e) return false;
        for (unsigned i = 0; i < kSlots; ++i)
            if (entity[i] == e && at[i] && now - at[i] <= kKeepMs) return true;
        return false;
    }
};

// May this kill leave a drop? roll in [0, 100).
inline bool DropDue(const Config& c, float roll, uint32_t now, uint32_t lastDropAt, unsigned standing) {
    if (!c.enabled || c.dropPercent <= 0.0f || standing >= c.maxOnMap) return false;
    if (lastDropAt && static_cast<int32_t>(now - lastDropAt) < static_cast<int32_t>(c.cooldownMs)) return false;
    return roll < c.dropPercent;
}
// May this death leave a Power Node? roll in [0, 100).
inline bool PowerNodeDue(const Config& c, float roll, unsigned standing) {
    return c.enabled && c.powerNodePercent > 0.0f && standing < c.maxOnMap && roll < c.powerNodePercent;
}
// Which buff, weighted; `allowed` masks out what the mode cannot use (bit b-1). kNone when nothing.
inline Buff Pick(const Config& c, unsigned roll, unsigned allowed = (1u << kBuffCount) - 1u) {
    unsigned total = 0;
    for (unsigned i = 0; i < kBuffCount; ++i)
        if (allowed >> i & 1u) total += c.weights[i];
    if (!total) return kNone;
    unsigned r = roll % total;
    for (unsigned i = 0; i < kBuffCount; ++i) {
        if (!(allowed >> i & 1u)) continue;
        if (r < c.weights[i]) return static_cast<Buff>(i + 1);
        r -= c.weights[i];
    }
    return kNone;
}

// 0.1.3.387: the campaign's per-buff chances. The buffs at 0 leave `allowed`; Lands says whether the
// buff Pick chose drops after all (roll in [0, 100)).
inline unsigned CampaignAllowed(const Config& c, unsigned allowed) {
    for (unsigned i = 0; i < kBuffCount; ++i)
        if (!c.campaignChance[i]) allowed &= ~(1u << i);
    return allowed;
}
inline bool CampaignLands(const Config& c, Buff b, unsigned roll) {
    return b != kNone && static_cast<unsigned>(b) <= kBuffCount && roll % 100u < c.campaignChance[static_cast<unsigned>(b) - 1u];
}

struct Drop {
    uint32_t id = 0;
    Buff buff = kNone;
    float pos[3]{};
    uint32_t bornAt = 0;
};
inline float FlatDist2(const float a[3], const float b[3]) {
    const float dx = a[0] - b[0], dz = a[2] - b[2];
    return dx * dx + dz * dz;
}
// Taken by someone standing at `who`: within pickupMeters on the floor and 2 m in height.
inline bool Takes(const Config& c, const Drop& d, const float who[3]) {
    const float dy = who[1] - d.pos[1];
    return dy > -2.0f && dy < 2.0f && FlatDist2(d.pos, who) <= c.pickupMeters * c.pickupMeters;
}
inline bool Expired(const Config& c, const Drop& d, uint32_t now) { return now - d.bornAt >= c.lifeMs; }

// The timed buffs running on one machine.
struct Active {
    uint32_t until[kBuffEnd]{};
    uint32_t total[kBuffEnd]{};   // the length of the run in progress (the timer's full bar)
    void Start(int b, uint32_t now, uint32_t ms) {
        if (!Valid(b)) return;
        const uint32_t end = (now + ms) | 1u;
        // a second pickup while it runs starts the time again (never shortens it)
        if (!until[b] || !On(b, now) || static_cast<int32_t>(end - until[b]) > 0) {
            until[b] = end;
            total[b] = ms;
        }
    }
    bool On(int b, uint32_t now) const { return Valid(b) && until[b] && static_cast<int32_t>(until[b] - now) > 0; }
    uint32_t LeftMs(int b, uint32_t now) const { return On(b, now) ? until[b] - now : 0; }
    void Clear() {
        std::memset(until, 0, sizeof(until));
        std::memset(total, 0, sizeof(total));
    }
};

// The timers on the screen: one row per timed buff that runs, the longest left first.
struct TimerRow { int buff; uint32_t leftMs, totalMs; };
inline int Timers(const Active& a, uint32_t now, TimerRow* out, int cap) {
    TimerRow all[kBuffEnd];
    int n = 0;
    for (int b = kMaxAmmo; b < kBuffEnd; ++b) {
        if (!Timed(b) || !a.On(b, now)) continue;
        const uint32_t left = a.LeftMs(b, now);
        all[n++] = {b, left, a.total[b] >= left ? a.total[b] : left};
    }
    for (int i = 1; i < n; ++i)   // a handful of rows: insertion sort
        for (int j = i; j > 0 && all[j].leftMs > all[j - 1].leftMs; --j) {
            const TimerRow t = all[j];
            all[j] = all[j - 1];
            all[j - 1] = t;
        }
    const int m = n < cap ? n : cap;
    for (int i = 0; i < m; ++i) out[i] = all[i];
    return m;
}

// The beacons for the partners: count, then {x y z, buff} per drop. Fits a survival packet.
#pragma pack(push, 1)
struct MarksWire {
    uint8_t count = 0, pad[3]{};
    struct Item { float pos[3]; uint8_t buff; } items[kMaxDrops]{};
};
// target: the machine that gets a personal buff (0 the host, 1.. the partners), -1 = everybody.
struct ActivationWire { int32_t buff = 0, ms = 0, target = -1; };
#pragma pack(pop)
static_assert(sizeof(MarksWire) == 4 + 13 * kMaxDrops, "buff marks wire size");
inline bool Valid(const MarksWire& w) {
    if (w.count > kMaxDrops) return false;
    for (unsigned i = 0; i < w.count; ++i) {
        if (!Valid(w.items[i].buff)) return false;
        float pos[3];   // packed: copied out, never read in place
        std::memcpy(pos, &w.items[i].pos, sizeof(pos));
        for (float v : pos)
            if (!(v == v) || v > 1e6f || v < -1e6f) return false;
    }
    return true;
}
inline bool Valid(const ActivationWire& w) {
    return Valid(w.buff) && w.ms >= 0 && w.ms <= 600000 && w.target >= -1 && w.target <= 15 && (w.target >= 0) == Personal(w.buff);
}
// The timed buffs that start on this machine: a personal one only on its taker's.
inline bool AppliesHere(int buff, int target, int machine) { return !Personal(buff) || target == machine; }

// Berserk takes the aim away, wherever the game reads it (runtime_coop_focus.inc's gates).
// DIMOUSESTATE (16 bytes) and DIMOUSESTATE2 (20): lX lY lZ, then the buttons; button 1 (the
// right one) aims.
constexpr uint32_t kMouseAimButton = 13;   // DIMOFS_BUTTON1
inline bool MuteAimMouse(void* data, uint32_t size) {
    if (!data || (size != 16 && size != 20)) return false;
    uint8_t& b = static_cast<uint8_t*>(data)[kMouseAimButton];
    const bool was = b != 0;
    b = 0;
    return was;
}
// DIDEVICEOBJECTDATA events (dwOfs, dwData, ...): a right button event reads "up".
inline unsigned MuteAimEvents(void* items, uint32_t objectSize, uint32_t count) {
    if (!items || objectSize < 8) return 0;
    unsigned muted = 0;
    for (uint32_t i = 0; i < count; ++i) {
        uint8_t* e = static_cast<uint8_t*>(items) + static_cast<size_t>(i) * objectSize;
        uint32_t ofs = 0, value = 0;
        std::memcpy(&ofs, e, 4);
        std::memcpy(&value, e + 4, 4);
        if (ofs != kMouseAimButton || !value) continue;
        value = 0;
        std::memcpy(e + 4, &value, 4);
        ++muted;
    }
    return muted;
}
// XINPUT_STATE: dwPacketNumber, then XINPUT_GAMEPAD {wButtons, bLeftTrigger, ...}: the left trigger aims.
constexpr uint32_t kPadLeftTrigger = 6;
inline bool MuteAimPad(void* state) {
    if (!state) return false;
    uint8_t& t = static_cast<uint8_t*>(state)[kPadLeftTrigger];
    const bool was = t != 0;
    t = 0;
    return was;
}

}  // namespace survival_buffs
