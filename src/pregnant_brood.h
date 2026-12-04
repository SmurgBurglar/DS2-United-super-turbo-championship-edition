// Dead Space 2 United by Richard Hafer.
#pragma once
// Pure rules for the Pregnant's native burst and the staged replacement brood.
#include <cstdint>
#include <cmath>

namespace ds2_brood {

constexpr unsigned kMaxMothers = 32;
constexpr unsigned kMinChildren = 2, kMaxChildren = 5, kSwarmShare = 25;
constexpr uint32_t kEmergeMs = 400, kBetweenChildrenMs = 850;

struct Settings {
    unsigned chance = 25;       // percent of the Pregnants whose brood is replaced; 0 = off
    unsigned lurkerShare = 40;  // of those, percent that become Lurkers
    unsigned crawlerShare = 30; // and percent that become crawlers (the rest a pack)
    unsigned lurkers = 2;       // per-family caps for a mixed brood
    unsigned crawlers = 3;
    unsigned pack = 4;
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
    case Kind::Swarm: return "Swarmer";
    case Kind::Lurker: return "Lurker";
    case Kind::Pack: return "PackEnemy";
    case Kind::Crawler: return "crawler";
    default: return "undecided";
    }
}
// The pool donors to try for a kind, by global package name first, then by family.
inline const char* DonorKind(Kind k, int attempt) {
    if (k == Kind::Swarm) return attempt == 0 ? "swarm" : attempt == 1 ? "SwarmEnemy" : nullptr;
    if (k == Kind::Crawler) return attempt == 0 ? "crawler" : attempt == 1 ? "TubeBeetle" : nullptr;
    return attempt == 0 ? KindName(k) : nullptr;
}

inline float Dist2(const float a[3], const float b[3]) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return dx * dx + dy * dy + dz * dz;
}
inline bool ValidPoint(const float point[3]) {
    return std::isfinite(point[0]) && std::isfinite(point[1]) && std::isfinite(point[2]);
}
inline void ExitPoint(const float joint[3], const float feet[3], const float forward[3], const float clear[3], bool haveClear,
                      unsigned child, float out[3]) {
    const float cx = clear[0] - feet[0], cz = clear[2] - feet[2];
    const float clearDist2 = cx * cx + cz * cz;
    const bool clearDirection = haveClear && clearDist2 > 0.16f && clearDist2 <= 4.0f;
    const float dx = joint[0] - feet[0], dz = joint[2] - feet[2];
    const bool bellyDirection = dx * dx + dz * dz > 0.04f;
    const float x = clearDirection ? cx : bellyDirection ? dx : forward[0];
    const float z = clearDirection ? cz : bellyDirection ? dz : forward[2];
    const float length = std::sqrt(x * x + z * z);
    const float ux = length > 0.01f ? x / length : 0.0f, uz = length > 0.01f ? z / length : 0.0f;
    constexpr float spread[kMaxChildren] = {0.0f, 0.24f, -0.24f, 0.42f, -0.42f};
    const float side = spread[child % kMaxChildren];
    out[0] = feet[0] + 0.9f * ux - side * uz;
    out[1] = feet[1];
    out[2] = feet[2] + 0.9f * uz + side * ux;
}
inline void StartPoint(Kind kind, const float joint[3], const float exit[3], float out[3]) {
    const float maxRise = kind == Kind::Pack || kind == Kind::Lurker ? 0.10f : 0.38f;
    out[0] = joint[0] * 0.75f + exit[0] * 0.25f;
    out[1] = joint[1] < exit[1] ? exit[1] : joint[1] > exit[1] + maxRise ? exit[1] + maxRise : joint[1];
    out[2] = joint[2] * 0.75f + exit[2] * 0.25f;
}
inline uint32_t EmergeMs(Kind kind) { return kind == Kind::Crawler ? 280u : kEmergeMs; }
inline void EmergePoint(Kind kind, const float start[3], const float exit[3], uint32_t elapsed, float out[3]) {
    const uint32_t duration = EmergeMs(kind);
    const float t = elapsed >= duration ? 1.0f : static_cast<float>(elapsed) / duration;
    const float ease = t * t * (3.0f - 2.0f * t);
    for (unsigned i = 0; i < 3; ++i) out[i] = start[i] + ease * (exit[i] - start[i]);
}

// A small deterministic generator for the rolls (xorshift32).
struct Rng {
    uint32_t s = 0x9E3779B9u;
    void Seed(uint32_t v) { s = v ? v : 0x9E3779B9u; }
    unsigned Below(unsigned bound) {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s % bound;
    }
};

struct Plan {
    Kind children[kMaxChildren]{};
    unsigned count = 0;
};
inline Plan MakePlan(const Settings& settings, Rng& rng) {
    if (rng.Below(100) >= settings.chance) return {};
    constexpr Kind kinds[] = {Kind::Swarm, Kind::Lurker, Kind::Crawler, Kind::Pack};
    constexpr unsigned nonSwarmShare = 100 - kSwarmShare;
    const unsigned weights[] = {kSwarmShare * 100, nonSwarmShare * settings.lurkerShare, nonSwarmShare * settings.crawlerShare,
                                nonSwarmShare * (100 - settings.lurkerShare - settings.crawlerShare)};
    const unsigned caps[] = {kMaxChildren, settings.lurkers, settings.crawlers, settings.pack};
    unsigned used[4]{}, first = 0;
    Plan plan;
    plan.count = kMinChildren + rng.Below(kMaxChildren - kMinChildren + 1);
    for (unsigned child = 0; child < plan.count; ++child) {
        unsigned active[4]{}, total = 0;
        for (unsigned i = 0; i < 4; ++i) {
            if (used[i] >= caps[i] || (child == 1 && i == first)) continue;
            active[i] = weights[i];
            total += active[i];
        }
        unsigned roll = rng.Below(total);
        unsigned chosen = 0;
        while (roll >= active[chosen]) roll -= active[chosen++];
        if (child == 0) first = chosen;
        ++used[chosen];
        plan.children[child] = kinds[chosen];
    }
    return plan;
}

}  // namespace ds2_brood
