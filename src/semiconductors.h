// Dead Space 2 United by Richard Hafer.
#pragma once
// Semiconductors: an enemy's loot can come out as a semiconductor that pays
// credits instead of going into the inventory. Pure logic, no game memory: the
// drop roll, the rarity weights, the payout table, the per-machine "this drop id
// has been paid" memory and the side-channel wire. runtime_coop_semis.inc puts
// it against the game.
//
// The chance is in basis points (a hundredth of a percent): 50 = 0.5%.
//
// The rarity weights are the mod's own choice, disclosed: among 100 semiconductor
// drops, 60 Bronze, 27 Gold, 10 Ruby, 3 Diamond (Bronze 6 : Gold 27 : Ruby 10 :
// Diamond 3 out of 100). Nothing in the game says these four tiers exist; the
// tiers and their credit values are the mod's, and [Semiconductors] can change
// all of it.
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace coop_semis {

constexpr int kBronze = 0, kGold = 1, kRuby = 2, kDiamond = 3, kTiers = 4;
constexpr int kBasisFull = 10000;                 // 100.00%
constexpr int kDefaultBasis = 50;                 // 0.50%
constexpr int kDefaultWeights[kTiers] = {60, 27, 10, 3};
constexpr int kDefaultCredits[kTiers] = {1000, 3000, 10000, 25000};
constexpr int kMaxCredits = 99999999;             // the wallet's own ceiling (runtime_coop_shop.inc Credits)
constexpr int kMaxBasis = 10000, kMaxWeight = 1000000;
constexpr int kDefaultRadiusCm = 120;             // how close the player has to come to collect it
constexpr int kDefaultExpireSeconds = 180;        // what nobody collects is taken off the floor after

inline const char* TierName(int tier) {
    static const char* const kNames[kTiers] = {"Bronze", "Gold", "Ruby", "Diamond"};
    return tier >= 0 && tier < kTiers ? kNames[tier] : "?";
}

// The settings as the module holds them. The INI reading is in the runtime; the
// clamping rules live here so the tests can check them.
struct Settings {
    int basis = kDefaultBasis;
    int weight[kTiers] = {kDefaultWeights[0], kDefaultWeights[1], kDefaultWeights[2], kDefaultWeights[3]};
    int credits[kTiers] = {kDefaultCredits[0], kDefaultCredits[1], kDefaultCredits[2], kDefaultCredits[3]};
    uint32_t guid[kTiers][4]{};
    int radiusCm = kDefaultRadiusCm;
    int expireSeconds = kDefaultExpireSeconds;
};

// Values from the INI, kept usable: a negative weight is 0, an over-large one is
// capped, a credit value outside the wallet is clamped into it, a radius of 0
// would make the pickup uncollectable.
inline void ClampSettings(Settings& s) {
    s.basis = s.basis < 0 ? 0 : (s.basis > kMaxBasis ? kMaxBasis : s.basis);
    for (int i = 0; i < kTiers; ++i) {
        s.weight[i] = s.weight[i] < 0 ? 0 : (s.weight[i] > kMaxWeight ? kMaxWeight : s.weight[i]);
        s.credits[i] = s.credits[i] < 0 ? 0 : (s.credits[i] > kMaxCredits ? kMaxCredits : s.credits[i]);
    }
    s.radiusCm = s.radiusCm < 10 ? 10 : (s.radiusCm > 1000 ? 1000 : s.radiusCm);
    s.expireSeconds = s.expireSeconds < 5 ? 5 : (s.expireSeconds > 3600 ? 3600 : s.expireSeconds);
}
// A tier with no GUID cannot be spawned: it is taken out of the roll, so a
// half-filled table pays instead of faulting every drop.
inline bool Spawns(const Settings& s, int tier) {
    return tier >= 0 && tier < kTiers && s.guid[tier][0] && s.weight[tier] > 0;
}

// splitmix64: each machine rolls its own, from the numbers of the drop it is
// looking at, so two machines never share a coin and a run can be repeated from
// the log.
inline uint64_t NextRandom(uint64_t& state) {
    state += 0x9E3779B97F4A7C15ull;
    uint64_t z = state;
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// Does this drop make a semiconductor at all: `basis` of every 10000.
inline bool WinsBasis(uint32_t value, int basis) {
    return basis > 0 && value % static_cast<uint32_t>(kBasisFull) < static_cast<uint32_t>(basis);
}
// Which tier, out of the weights (their sum is the denominator; a zero weight
// leaves its tier out). -1 when no tier can be drawn.
inline int TierFor(uint32_t value, const Settings& s) {
    uint32_t total = 0;
    for (int i = 0; i < kTiers; ++i) if (Spawns(s, i)) total += static_cast<uint32_t>(s.weight[i]);
    if (!total) return -1;
    uint32_t pick = value % total;
    for (int i = 0; i < kTiers; ++i) {
        if (!Spawns(s, i)) continue;
        if (pick < static_cast<uint32_t>(s.weight[i])) return i;
        pick -= static_cast<uint32_t>(s.weight[i]);
    }
    return -1;
}
// One drop: the coin decides both, on two different values so the chance of a
// semiconductor and the mix of tiers do not lean on each other.
inline int Roll(uint32_t coinWin, uint32_t coinTier, const Settings& s) {
    return WinsBasis(coinWin, s.basis) ? TierFor(coinTier, s) : -1;
}

// The wallet's own ceiling: a payout that would pass it lands on it.
inline int32_t CreditsAfter(int32_t before, int credits) {
    if (before < 0) return before;
    const long long sum = static_cast<long long>(before) + (credits < 0 ? 0 : credits);
    return sum > kMaxCredits ? kMaxCredits : static_cast<int32_t>(sum);
}

// --- one payout per drop id, on this machine ---
// The side channel sends each drop three times, and a held pickup can be touched
// by two ticks in a row: the id is claimed once, whoever gets there first.
constexpr unsigned kPaidMemory = 64;
class Paid {
    uint32_t ids[kPaidMemory]{};
    unsigned next = 0;
public:
    // true when this id is new here (and is now taken); false when it was
    // claimed before or is not an id at all.
    bool Claim(uint32_t id) {
        if (!id) return false;
        for (uint32_t x : ids) if (x == id) return false;
        ids[next % kPaidMemory] = id;
        ++next;
        return true;
    }
    bool Seen(uint32_t id) const {
        if (!id) return false;
        for (uint32_t x : ids) if (x == id) return true;
        return false;
    }
    void Reset() { for (uint32_t& x : ids) x = 0; next = 0; }
};

// --- the side channel (survnet kind 18): the machine that rolled the drop says
// where it is, what tier it is and which item stands for it, so every machine
// puts its own copy on its own floor for its own player ---
#pragma pack(push, 1)
struct Wire {
    uint32_t dropId = 0;
    int32_t tier = -1;
    uint32_t guid[4]{};
    float pos[3]{};
};
#pragma pack(pop)
static_assert(sizeof(Wire) == 36, "semiconductor wire size");   // id, tier, guid, xyz

// A position the game could really have: not NaN, not a wild number. A garbage
// position read must never be treated as "at the origin", which is where a player
// standing at the origin would then be paid for an item they never touched.
inline bool FinitePos(const float pos[3]) {
    for (int i = 0; i < 3; ++i) if (pos[i] != pos[i] || pos[i] > 1e7f || pos[i] < -1e7f) return false;
    return true;
}

// Is `at` within `maxMetres` of `from`? Used to decide whether a position read
// from a held item is still the place the item was put down.
inline bool NearPoint(const float at[3], const float from[3], float maxMetres) {
    const float dx = at[0] - from[0], dy = at[1] - from[1], dz = at[2] - from[2];
    return dx * dx + dy * dy + dz * dz <= maxMetres * maxMetres;
}

inline bool ValidWire(const Wire& w) {
    if (w.dropId == 0 || w.tier < 0 || w.tier >= kTiers) return false;
    if (!w.guid[0] || !w.guid[1] || !w.guid[2] || !w.guid[3]) return false;
    return FinitePos(w.pos);   // a NaN or a wild position
}

// --- the item's own name, as the log reads it ---
// A pickup's GUID ends in the eight characters its author typed (the arena
// records of src/generated_arenas.h carry 0x54524542,0x314D4152 = BERTRAM1,
// 0x4B4C4157,0x32345245 = WALKER42, 0x4E484F4A,0x324E4F53 = JOHNSON2,
// 0x4E415548,0x38343147 = HUANG148): stored little endian, so each word reads
// byte by byte. It is not the display name, but it names the item in the log.
inline void GuidTag(const uint32_t guid[4], char* out, size_t size) {
    if (!out || !size) return;
    char text[16]{};
    int n = 0;
    for (int w = 2; w < 4; ++w)
        for (int b = 0; b < 4; ++b) {
            const char c = static_cast<char>((guid[w] >> (8 * b)) & 0xFFu);
            if (c >= '0' && c <= '9') text[n++] = c;
            else if (c >= 'A' && c <= 'Z') text[n++] = c;
            else text[n++] = '.';
        }
    text[n] = 0;
    std::snprintf(out, size, "%s", text);
}
inline void FormatGuid(const uint32_t guid[4], char* out, size_t size) {
    if (!out || !size) return;
    std::snprintf(out, size, "%08X-%08X-%08X-%08X", guid[0], guid[1], guid[2], guid[3]);
}
// "30C8A723-CBB05BE2-4E484F4A-324E4F53" in the INI; the dashes are optional.
inline bool ParseGuid(const char* text, uint32_t out[4]) {
    if (!text || !out) return false;
    uint32_t words[4]{};
    int word = 0, digits = 0;
    for (const char* p = text; *p; ++p) {
        if (*p == '-' || *p == ' ' || *p == '\t') continue;
        unsigned value = 0;
        if (*p >= '0' && *p <= '9') value = static_cast<unsigned>(*p - '0');
        else if (*p >= 'A' && *p <= 'F') value = static_cast<unsigned>(*p - 'A' + 10);
        else if (*p >= 'a' && *p <= 'f') value = static_cast<unsigned>(*p - 'a' + 10);
        else return false;
        if (word >= 4 || digits >= 8) return false;
        words[word] = words[word] * 16u + value;
        if (++digits == 8) { ++word; digits = 0; }
    }
    if (word != 4 || digits != 0) return false;
    for (int i = 0; i < 4; ++i) out[i] = words[i];
    return true;
}
// "25,000": the payout as the player reads it.
inline void FormatCredits(int credits, char* out, size_t size) {
    if (!out || !size) return;
    char digits[16]{};
    std::snprintf(digits, sizeof(digits), "%d", credits < 0 ? 0 : credits);
    const size_t n = std::strlen(digits);
    char grouped[24]{};
    size_t used = 0;
    for (size_t i = 0; i < n; ++i) {
        if (i && (n - i) % 3 == 0 && used + 1 < sizeof(grouped)) grouped[used++] = ',';
        if (used + 1 < sizeof(grouped)) grouped[used++] = digits[i];
    }
    grouped[used] = 0;
    std::snprintf(out, size, "%s", grouped);
}

}  // namespace coop_semis
