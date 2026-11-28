// Dead Space 2 United by Richard Hafer.
#pragma once
// [Suits] DlcLikeEngineering: the DLC and bonus suits get the campaign Engineering Suit's armour
// and inventory size. Pure logic, no game memory: runtime_coop_suitstats.inc reads and writes.
// A suit's data (Uniform +0xC) holds its inventory size at +0x2F0 (int slots) and its armour at
// +0x2F4 (the damage factor: 0.85 takes 85% of a hit). The suit change (0x00EB4E10) raises the
// player's inventory to the new suit's size (never lowers it: the game's own rule) and damage reads
// the worn suit's factor on every hit (0x0087D0BE), so the data is all that needs to change.
#include <cmath>
#include <cstdint>
#include <cstring>

namespace coop_suit_stats {

struct Guid { uint32_t w[4]; };
// The campaign Engineering Suit (the values every DLC suit gets).
constexpr Guid kEngineering{{0x30C9B946, 0xE243D95F, 0x54544950, 0x32303153}};
// The DLC and bonus suits (pre-order, PSN/store packs, Severed); the campaign suits (Patient,
// Engineering, Security, Vintage, Advanced and the four Elite ones of New Game+) are not here.
struct Named { const char* name; Guid guid; };
constexpr Named kDlc[] = {
    {"Arctic Security Suit", {{0x38CB666F, 0xE989A6F7, 0x54524542, 0x314D4152}}},
    {"Riot Security Suit", {{0x38CB666F, 0xF99BFFA1, 0x54524542, 0x314D4152}}},
    {"Soldier Suit", {{0x38CB666F, 0xF2B9B9FB, 0x54524542, 0x314D4152}}},
    {"Patrol Suit", {{0x31CB7561, 0x1B516549, 0x534F5254, 0x30314E49}}},
    {"Zealot Suit", {{0x58CB5F60, 0x4BF6F5A0, 0x574F4843, 0x39323031}}},
    {"Shockpoint Suit", {{0x38CB63F1, 0xFA62DA20, 0x54524542, 0x314D4152}}},
    {"Bloody Vintage Suit", {{0x38CB63F2, 0x5D6D2A6A, 0x54524542, 0x314D4152}}},
    {"Forged Engineering Suit", {{0x38CB63F2, 0x508D4590, 0x54524542, 0x314D4152}}},
    {"EarthGov Security Suit", {{0x38CB63F2, 0x42052D6A, 0x54524542, 0x314D4152}}},
    {"Heavy Duty Vintage Suit", {{0x38CB63F2, 0x1C0C50E0, 0x54524542, 0x314D4152}}},
    {"Hazard Suit", {{0x38CB63F1, 0xDECD957E, 0x54524542, 0x314D4152}}},
    {"Agility Advanced Suit", {{0x38CB63F2, 0x2BE46F24, 0x54524542, 0x314D4152}}},
    {"Triage Suit", {{0x38CB63F1, 0xED1EDDAA, 0x54524542, 0x314D4152}}},
    {"Hacker Suit", {{0x58CB43ED, 0xEDE44FA8, 0x4E4F574B, 0x35373230}}},
};
constexpr int kDlcCount = static_cast<int>(sizeof(kDlc) / sizeof(kDlc[0]));

inline bool Same(const uint32_t* a, const Guid& b) { return a && std::memcmp(a, b.w, 16) == 0; }
inline bool IsEngineering(const uint32_t* guid) { return Same(guid, kEngineering); }
// The DLC suit's index in kDlc, or -1.
inline int DlcIndex(const uint32_t* guid) {
    for (int i = 0; i < kDlcCount; ++i)
        if (Same(guid, kDlc[i].guid)) return i;
    return -1;
}

struct Stats { int32_t slots = 0; float armour = 0.0f; };
// What a suit's data may sensibly hold: a few to 50 slots, a damage factor from 0.05 to 1.5.
inline bool Valid(const Stats& s) { return s.slots >= 1 && s.slots <= 50 && std::isfinite(s.armour) && s.armour >= 0.05f && s.armour <= 1.5f; }
inline bool Equal(const Stats& a, const Stats& b) { return a.slots == b.slots && std::fabs(a.armour - b.armour) < 1e-5f; }
// The armour as the store shows it: 0.85 -> 15 (%).
inline int ArmourPercent(float factor) { return static_cast<int>(std::lround((1.0f - factor) * 100.0f)); }

}  // namespace coop_suit_stats
