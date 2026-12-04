// Dead Space 2 United by Richard Hafer.
#pragma once
// Pure rules for the Pregnant's native burst and the staged replacement brood.
#include <cstdint>
#include <cmath>

namespace ds2_brood {

constexpr unsigned kMaxMothers = 32;
constexpr uint32_t kEmergeMs = 400, kBetweenChildrenMs = 850;

struct Settings {
    unsigned chance = 25;       // percent of the Pregnants whose brood is replaced; 0 = off
    unsigned lurkerShare = 40;  // of those, percent that become Lurkers
    unsigned crawlerShare = 30; // and percent that become crawlers (the rest a pack)
    unsigned lurkers = 2;       // Lurkers per replaced brood
    unsigned crawlers = 3;      // crawlers per replaced brood
    unsigned pack = 4;          // pack enemies per replaced brood
};
inline unsigned Clamp(int v, unsigned lo, unsigned hi) {
    return v < static_cast<int>(lo) ? lo : static_cast<unsigned>(v) > hi ? hi : static_cast<unsigned>(v);
}
// The shares are taken in order: Lurkers first, crawlers from what is left, the pack the rest.
inline Settings Make(int chance, int lurkerShare, int lurkers, int pack, int crawlerShare = 30, int crawlers = 3) {
    Settings s;
    s.chance = Clamp(chance, 0, 100);
    s.lurkerShare = Clamp(lurkerShare, 0, 100);
    s.crawlerShare = Clamp(crawlerShare, 0, 100 - s.lurkerShare);
    s.lurkers = Clamp(lurkers, 1, 6);
    s.crawlers = Clamp(crawlers, 1, 8);
    s.pack = Clamp(pack, 1, 8);
    return s;
}

enum class Kind : uint8_t { Undecided, Swarm, Lurker, Pack, Crawler };
inline const char* KindName(Kind k) {
    switch (k) {
    case Kind::Swarm: return "swarmers";
    case Kind::Lurker: return "Lurker";
    case Kind::Pack: return "PackEnemy";
    case Kind::Crawler: return "crawler";
    default: return "undecided";
    }
}
// The pool donors to try for a kind, by global package name first, then by family.
inline const char* DonorKind(Kind k, int attempt) {
    if (k == Kind::Crawler) return attempt == 0 ? "crawler" : attempt == 1 ? "TubeBeetle" : nullptr;
    return attempt == 0 ? KindName(k) : nullptr;
}
inline bool Replaces(Kind k) { return k == Kind::Lurker || k == Kind::Pack || k == Kind::Crawler; }
// Two rolls in 0..99.
inline Kind Decide(const Settings& s, unsigned rollChance, unsigned rollShare) {
    if (rollChance >= s.chance) return Kind::Swarm;
    if (rollShare < s.lurkerShare) return Kind::Lurker;
    if (rollShare < s.lurkerShare + s.crawlerShare) return Kind::Crawler;
    return Kind::Pack;
}
inline unsigned CountFor(const Settings& s, Kind k) {
    return k == Kind::Lurker ? s.lurkers : k == Kind::Pack ? s.pack : k == Kind::Crawler ? s.crawlers : 0;
}

inline float Dist2(const float a[3], const float b[3]) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return dx * dx + dy * dy + dz * dz;
}
inline bool ValidPoint(const float point[3]) {
    return std::isfinite(point[0]) && std::isfinite(point[1]) && std::isfinite(point[2]);
}
inline void ExitPoint(const float joint[3], const float feet[3], const float forward[3], const float clear[3], bool haveClear, float out[3]) {
    const float d2 = haveClear ? Dist2(joint, clear) : 0.0f;
    if (d2 >= 0.16f && d2 <= 4.0f) {
        for (unsigned i = 0; i < 3; ++i) out[i] = clear[i];
        return;
    }
    const float dx = joint[0] - feet[0], dz = joint[2] - feet[2];
    const bool bellyDirection = dx * dx + dz * dz > 0.04f;
    const float x = bellyDirection ? dx : forward[0], z = bellyDirection ? dz : forward[2];
    const float length = std::sqrt(x * x + z * z);
    out[0] = joint[0] + (length > 0.01f ? 0.85f * x / length : 0.0f);
    out[1] = feet[1];
    out[2] = joint[2] + (length > 0.01f ? 0.85f * z / length : 0.0f);
}
inline void EmergePoint(const float joint[3], const float exit[3], uint32_t elapsed, float out[3]) {
    const float t = elapsed >= kEmergeMs ? 1.0f : static_cast<float>(elapsed) / kEmergeMs;
    const float ease = t * t * (3.0f - 2.0f * t);
    for (unsigned i = 0; i < 3; ++i) out[i] = joint[i] + ease * (exit[i] - joint[i]);
    out[1] += 0.18f * 4.0f * t * (1.0f - t);
}

// A small deterministic generator for the rolls (xorshift32).
struct Rng {
    uint32_t s = 0x9E3779B9u;
    void Seed(uint32_t v) { s = v ? v : 0x9E3779B9u; }
    unsigned Percent() {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s % 100u;
    }
};

}  // namespace ds2_brood
