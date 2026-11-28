// Dead Space 2 United by Richard Hafer.
#pragma once
// A Pregnant's brood ([DS2Randomizer] PregnantBrood*, runtime_pregnant_brood.inc): pure logic,
// no game memory. With BroodChance percent a Pregnant's swarmers are replaced: the
// randomizer spawns Lurkers, crawlers (the exploding babies, family TubeBeetle) or a pack
// where they came out and the swarmers die at once.
// - A Pregnant is known from its creation (a spawner built it: the post-create observer).
// - A swarmer is its brood when it first shows up within `radius` of a known Pregnant (alive,
//   or gone for less than kMotherGraceMs: the burst can come with the death) and no spawner
//   built it (an authored swarm, a MoreEnemies horde).
// - The roll is made once per Pregnant, at its first swarmer; every swarmer of the next
//   `windowMs` follows it. The replacements are spawned once, before any swarmer dies:
//   when none can be made the swarmers live, so a Pregnant never comes out empty.
#include <cstdint>
#include <cstring>

namespace ds2_brood {

constexpr uint32_t kMotherGraceMs = 2000;
constexpr unsigned kMaxMothers = 32;

struct Settings {
    unsigned chance = 25;       // percent of the Pregnants whose brood is replaced; 0 = off
    unsigned lurkerShare = 40;  // of those, percent that become Lurkers
    unsigned crawlerShare = 30; // and percent that become crawlers (the rest a pack)
    unsigned lurkers = 2;       // Lurkers per replaced brood
    unsigned crawlers = 3;      // crawlers per replaced brood
    unsigned pack = 4;          // pack enemies per replaced brood
    float radius = 4.0f;        // a swarmer this close to a Pregnant is its brood
    uint32_t windowMs = 8000;   // swarmers of one burst arrive within this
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

struct Mother {
    uint32_t entity = 0, vtable = 0;
    uint32_t guid[4]{};
    float pos[3]{};
    bool havePos = false;
    uint32_t goneAt = 0;        // 0 = still there
    Kind kind = Kind::Undecided;
    uint32_t firstAt = 0;       // its first swarmer
    bool spawned = false;       // the replacements are out
    unsigned made = 0, killed = 0;
    bool Used() const { return entity != 0; }
};

inline float Dist2(const float a[3], const float b[3]) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return dx * dx + dy * dy + dz * dz;
}
// The mother of a new swarmer at `pos`, or -1. A mother past her window or gone for longer
// than the grace has no more brood.
inline int MotherOf(const Mother* m, unsigned n, const float pos[3], float radius, uint32_t now, uint32_t windowMs) {
    int best = -1;
    float bestD = radius * radius;
    for (unsigned i = 0; i < n; ++i) {
        const Mother& x = m[i];
        if (!x.Used() || !x.havePos) continue;
        if (x.goneAt && now - x.goneAt > kMotherGraceMs) continue;
        if (x.firstAt && now - x.firstAt > windowMs) continue;
        const float d = Dist2(x.pos, pos);
        if (d <= bestD) { bestD = d; best = static_cast<int>(i); }
    }
    return best;
}
// May this slot be forgotten?
inline bool Expired(const Mother& m, uint32_t now, uint32_t windowMs) {
    if (!m.Used()) return true;
    if (m.goneAt && now - m.goneAt > kMotherGraceMs && (!m.firstAt || now - m.firstAt > windowMs)) return true;
    return m.firstAt && now - m.firstAt > windowMs + kMotherGraceMs && m.goneAt != 0;
}
// Where replacement n of `count` stands: a ring of 1.2 m around the burst (the first in the middle).
inline void Spot(const float at[3], unsigned n, unsigned count, float out[3]) {
    out[0] = at[0];
    out[1] = at[1];
    out[2] = at[2];
    if (n == 0 || count < 2) return;
    static const float kRing[8][2] = {{1.2f, 0.0f}, {0.0f, 1.2f}, {-1.2f, 0.0f}, {0.0f, -1.2f},
                                      {0.85f, 0.85f}, {-0.85f, 0.85f}, {-0.85f, -0.85f}, {0.85f, -0.85f}};
    out[0] += kRing[(n - 1) % 8][0];
    out[2] += kRing[(n - 1) % 8][1];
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
