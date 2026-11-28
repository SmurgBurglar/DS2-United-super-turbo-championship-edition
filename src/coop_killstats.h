// Dead Space 2 United by Richard Hafer.
#pragma once
// Kill statistics: this machine's player's kills in the current wave and the whole run, by what
// killed: each gun, melee (a punch, a stomp, a swing with the gun), kinesis (a thrown object) or
// something else (a blast, the environment). Pure logic, no game memory: the co-op plugin's kill
// detection (runtime_coop_buffs.inc OnHit) hands each kill's inflictor flags here.
// The inflictor flags (DamageData +0x94, docs/DS2_UI_NOTES.md section 10): 0x1 HAND_TO_HAND,
// 0x20 .. 0x8000 the guns in kGunNames' order, 0x20000 DETONATOR_DEPLOYED (a laid mine: the
// Detonator), 0x40000 TK_DAMAGE (a kinesis throw's impact).
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace coop_killstats {

// The eleven guns the inflictor flags name, then the Hand Cannon (Survival's power-up): its shots
// carry the Contact Beam's flag, so the plugin counts a gun kill made with it in hand as kHandCannon.
constexpr int kFlagGuns = 11, kHandCannon = 11, kGuns = 12;
inline const char* GunName(int i) {
    static const char* const kGunNames[kGuns] = {"Plasma Cutter", "Pulse Rifle", "Line Gun", "Flamethrower", "Contact Beam", "Ripper",
                                                 "Force Gun", "Javelin Gun", "Detonator", "Rivet Gun", "Seeker Rifle", "Hand Cannon"};
    return i >= 0 && i < kGuns ? kGunNames[i] : "?";
}
constexpr uint32_t kHandToHand = 0x1u, kGunBits = 0xFFE0u, kDetonatorDeployed = 0x20000u, kTk = 0x40000u;
enum Way : int { kMelee = -1, kKinesis = -2, kOther = -3 };   // 0 .. kGuns-1: a gun

// What killed: kinesis before anything (a thrown object), then melee (HAND_TO_HAND, whatever gun
// is named with it: a swing), then the gun named, a laid mine as the Detonator, else melee when
// the player's own body struck with nothing named, else other.
inline int Classify(uint32_t inflictor, bool byBody) {
    if (inflictor & kTk) return kKinesis;
    if (inflictor & kHandToHand) return kMelee;
    if (const uint32_t guns = inflictor & kGunBits) {
        for (int i = 0; i < kFlagGuns; ++i)
            if (guns & (0x20u << i)) return i;
    }
    if (inflictor & kDetonatorDeployed) return 8;   // the Detonator
    return byBody ? kMelee : kOther;
}

struct Tally {
    unsigned total = 0, melee = 0, kinesis = 0, other = 0;
    unsigned gun[kGuns]{};
    // chain reactions (26.11.): kills by something this player hit and did not kill himself (an
    // exploder's sac, a canister, a body his chain blew up), and the most of them in one chain
    unsigned chain = 0, longestChain = 0;
    void Chain(unsigned length) {
        ++chain;
        if (length > longestChain) longestChain = length;
    }
    void Add(int way) {
        ++total;
        if (way == kMelee) ++melee;
        else if (way == kKinesis) ++kinesis;
        else if (way >= 0 && way < kGuns) ++gun[way];
        else ++other;
    }
    void Clear() { *this = Tally{}; }
};

// "23 kills: Plasma Cutter 12, Melee 5, Kinesis 3, Other 3": the largest first, at most `most`
// parts (the rest summed as "more"). "No kills" without any.
inline void Summary(const Tally& t, char* out, size_t size, int most = 4) {
    if (!out || !size) return;
    if (!t.total) { std::snprintf(out, size, "%s", "No kills"); return; }
    struct Part { const char* name; unsigned n; };
    Part parts[kGuns + 3];
    int count = 0;
    for (int i = 0; i < kGuns; ++i) if (t.gun[i]) parts[count++] = {GunName(i), t.gun[i]};
    if (t.melee) parts[count++] = {"Melee", t.melee};
    if (t.kinesis) parts[count++] = {"Kinesis", t.kinesis};
    if (t.other) parts[count++] = {"Other", t.other};
    for (int i = 1; i < count; ++i)   // a handful: insertion sort, largest first (stable)
        for (int j = i; j > 0 && parts[j].n > parts[j - 1].n; --j) { const Part p = parts[j]; parts[j] = parts[j - 1]; parts[j - 1] = p; }
    size_t used = static_cast<size_t>(std::snprintf(out, size, "%u kill%s: ", t.total, t.total == 1 ? "" : "s"));
    unsigned rest = 0;
    for (int i = 0; i < count; ++i) {
        if (i >= most) { rest += parts[i].n; continue; }
        if (used < size) used += static_cast<size_t>(std::snprintf(out + used, size - used, "%s%s %u", i ? ", " : "", parts[i].name, parts[i].n));
    }
    if (rest && used < size) used += static_cast<size_t>(std::snprintf(out + used, size - used, ", more %u", rest));
    if (t.chain && used < size) std::snprintf(out + used, size - used, "; chain reactions %u (longest %u)", t.chain, t.longestChain);
}

// --- a wave's stats from every player (each machine sends its own at the wave's end) ---
constexpr uint32_t kStatsMagic = 0x41545357u;   // 'WSTA'
#pragma pack(push, 1)
struct StatsPacket {
    uint32_t magic = kStatsMagic;
    uint8_t version = 3, pad[3]{};   // 2: the Hand Cannon's count added; 3: chain reactions
    uint32_t token = 0;   // the sender's peer token
    uint32_t wave = 0;
    char name[24]{};
    uint16_t total = 0, melee = 0, kinesis = 0, other = 0;
    uint16_t gun[kGuns]{};
    float damage = 0.0f;  // health this player lost in the wave
    uint16_t chain = 0, longestChain = 0;
};
#pragma pack(pop)
static_assert(sizeof(StatsPacket) == 80, "stats packet size");
inline uint16_t Clamp16(unsigned v) { return static_cast<uint16_t>(v > 65535u ? 65535u : v); }
inline StatsPacket MakeStats(uint32_t token, uint32_t wave, const char* name, const Tally& t, float damage) {
    StatsPacket p;
    p.token = token;
    p.wave = wave;
    std::snprintf(p.name, sizeof(p.name), "%s", name ? name : "?");
    p.total = Clamp16(t.total);
    p.melee = Clamp16(t.melee);
    p.kinesis = Clamp16(t.kinesis);
    p.other = Clamp16(t.other);
    for (int i = 0; i < kGuns; ++i) p.gun[i] = Clamp16(t.gun[i]);
    p.chain = Clamp16(t.chain);
    p.longestChain = Clamp16(t.longestChain);
    p.damage = damage >= 0.0f && damage < 1e7f ? damage : 0.0f;
    return p;
}
inline bool Valid(const StatsPacket& p) {
    return p.magic == kStatsMagic && p.version == 3 && p.token && p.wave && std::memchr(p.name, 0, sizeof(p.name)) && p.damage == p.damage;
}
// The guns' short names for the tutorial box's stat line (26.11.: "PLASMA CUTTER: name 12" wrapped
// onto a third line the box does not show).
inline const char* GunShort(int i) {
    static const char* const kShort[kGuns] = {"CUTTER", "PULSE", "LINE GUN", "FLAMER", "BEAM", "RIPPER", "FORCE", "JAVELIN", "DETONATOR", "RIVET", "SEEKER", "CANNON"};
    return i >= 0 && i < kGuns ? kShort[i] : "?";
}
// One line about the wave, short enough for the tutorial box (two lines of about 13 characters,
// broken at the spaces: at most 22 characters with a name of 8): the highest kill count of the wave
// (26.11.: always the highest, never a fewest or least), among everyone's total, melee, kinesis and
// each gun; the total wins a tie. `seed` is kept for the callers (every machine shows the same).
// Up to `cap` lines about the wave (26.11.: four after a round, 2.5 s each), highest first: each
// category (total, melee, kinesis, each gun) once, with its best player; equal values keep that
// order (the total first). 0 when nobody killed anything.
inline int PickStats(const StatsPacket* players, int n, char (*out)[64], int cap) {
    if (!out || cap <= 0 || n <= 0) return 0;
    struct Cand { const char* what; const char* who; unsigned v; };
    Cand c[kGuns + 5];
    int count = 0;
    auto best = [&](const char* label, auto value) {
        Cand k{label, nullptr, 0};
        for (int i = 0; i < n; ++i)
            if (value(players[i]) > k.v) { k.v = value(players[i]); k.who = players[i].name; }
        if (k.v) c[count++] = k;
    };
    best("MOST KILLS", [](const StatsPacket& p) { return static_cast<unsigned>(p.total); });
    best("MELEE", [](const StatsPacket& p) { return static_cast<unsigned>(p.melee); });
    best("KINESIS", [](const StatsPacket& p) { return static_cast<unsigned>(p.kinesis); });
    best("CHAIN KILLS", [](const StatsPacket& p) { return static_cast<unsigned>(p.chain); });
    best("BEST CHAIN", [](const StatsPacket& p) { return static_cast<unsigned>(p.longestChain > 1 ? p.longestChain : 0); });
    for (int g = 0; g < kGuns; ++g) {
        Cand k{GunShort(g), nullptr, 0};
        for (int i = 0; i < n; ++i)
            if (players[i].gun[g] > k.v) { k.v = players[i].gun[g]; k.who = players[i].name; }
        if (k.v) c[count++] = k;
    }
    for (int i = 1; i < count; ++i)   // stable: equal values keep their order
        for (int j = i; j > 0 && c[j].v > c[j - 1].v; --j) { const Cand t = c[j]; c[j] = c[j - 1]; c[j - 1] = t; }
    const int lines = count < cap ? count : cap;
    for (int i = 0; i < lines; ++i) std::snprintf(out[i], 64, "%s: %s %u", c[i].what, c[i].who, c[i].v);
    return lines;
}
inline bool PickStat(const StatsPacket* players, int n, uint32_t seed, char* out, size_t size) {
    (void)seed;
    if (!out || !size || n <= 0) return false;
    const char* what = nullptr;
    const char* who = nullptr;
    unsigned best = 0;
    auto offer = [&](const char* label, const StatsPacket& p, unsigned v) {
        if (v > best) { best = v; what = label; who = p.name; }
    };
    for (int i = 0; i < n; ++i) offer("MOST KILLS", players[i], players[i].total);
    for (int i = 0; i < n; ++i) {
        offer("MELEE", players[i], players[i].melee);
        offer("KINESIS", players[i], players[i].kinesis);
        for (int g = 0; g < kGuns; ++g) offer(GunShort(g), players[i], players[i].gun[g]);
    }
    if (!what) { std::snprintf(out, size, "%s", "NO KILLS THIS WAVE"); return true; }
    std::snprintf(out, size, "%s: %s %u", what, who, best);
    return true;
}

}  // namespace coop_killstats
