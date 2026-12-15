// Dead Space 2 United by Richard Hafer.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>

// Super Stasis (0.1.3.459): the arithmetic without a game. While the power-up runs, a human
// player's own stasis shot freezes outright, lasts LengthPercent of the player's own stasis
// duration and reaches RadiusMeters around the first enemy it caught. Which enemies stay frozen
// until when (Held), and the co-op packet that tells the other machines (Packet).
// runtime_coop_buffs.inc (namespace buffs::superstasis) reads the world and calls these.
namespace coop_superstasis {

constexpr float kMaxSeconds = 120.0f;          // longest freeze, as [Buffs] SuperStasisSeconds
constexpr float kFallbackSeconds = 8.0f;       // the player's duration when it can't be read
constexpr float kGameBurstMeters = 2.0f;       // assumed reach of the game's own stasis burst
constexpr float kHoldMultiplier = 0.0001f;     // the time multiplier (+0x84) while frozen
constexpr uint32_t kShotGroupMs = 150;         // the game's hits this close together are one shot

struct Config {
    unsigned lengthPercent = 300;              // [Buffs] SuperStasisLengthPercent
    float radiusMeters = 3.0f * kGameBurstMeters;   // [Buffs] SuperStasisRadiusMeters (3x)
};
inline Config Sanitized(Config c) {
    if (c.lengthPercent < 100) c.lengthPercent = 100;
    if (c.lengthPercent > 1000) c.lengthPercent = 1000;
    if (!std::isfinite(c.radiusMeters)) c.radiusMeters = 3.0f * kGameBurstMeters;
    if (c.radiusMeters < 0.0f) c.radiusMeters = 0.0f;
    if (c.radiusMeters > 15.0f) c.radiusMeters = 15.0f;
    return c;
}

// The freeze's length in seconds: the player's own stasis duration times LengthPercent.
inline float SuperSeconds(float playerSeconds, unsigned lengthPercent) {
    const float base = std::isfinite(playerSeconds) && playerSeconds > 0.0f && playerSeconds <= kMaxSeconds ? playerSeconds : kFallbackSeconds;
    const float s = base * static_cast<float>(lengthPercent) / 100.0f;
    return s > kMaxSeconds ? kMaxSeconds : s;
}
inline uint32_t Ms(float seconds) {
    return std::isfinite(seconds) && seconds > 0.0f ? static_cast<uint32_t>(seconds * 1000.0f + 0.5f) : 0u;
}

struct V3 { float x = 0.0f, y = 0.0f, z = 0.0f; };
inline bool Finite(V3 a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }
inline float Distance(V3 a, V3 b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}
// Inside the sphere of the shot's reach (the edge is in).
inline bool InReach(V3 center, V3 at, float radius) {
    return Finite(center) && Finite(at) && radius >= 0.0f && Distance(center, at) <= radius;
}

// The enemies held frozen, each until its own time (GetTickCount). A second freeze on one
// already held keeps the later end.
struct Held { uint32_t entity = 0; uint32_t until = 0; };
constexpr unsigned kMaxHeld = 128;
struct HeldList {
    Held items[kMaxHeld]{};
    unsigned count = 0;
    // true: a new one (or a longer hold); false: full or nothing changed
    bool Add(uint32_t entity, uint32_t until) {
        if (!entity) return false;
        for (unsigned i = 0; i < count; ++i) {
            if (items[i].entity != entity) continue;
            if (static_cast<int32_t>(until - items[i].until) <= 0) return false;
            items[i].until = until;
            return true;
        }
        if (count >= kMaxHeld) return false;
        items[count++] = Held{entity, until};
        return true;
    }
    bool Has(uint32_t entity) const {
        for (unsigned i = 0; i < count; ++i) if (items[i].entity == entity) return true;
        return false;
    }
    uint32_t LeftMs(uint32_t entity, uint32_t now) const {
        for (unsigned i = 0; i < count; ++i)
            if (items[i].entity == entity) return static_cast<int32_t>(items[i].until - now) > 0 ? items[i].until - now : 0u;
        return 0u;
    }
    bool Expired(unsigned i, uint32_t now) const { return i < count && static_cast<int32_t>(now - items[i].until) >= 0; }
    void RemoveAt(unsigned i) {
        if (i >= count) return;
        items[i] = items[--count];
        items[count] = Held{};
    }
    void Clear() { count = 0; }
};

// Co-op: the shooter's machine names the enemies it froze (by GUID) and the time left.
constexpr uint32_t kMagic = 0x31545353u;   // "SST1"
constexpr unsigned kMaxGuids = 16;
struct Packet {
    uint32_t magic, token, sequence, map, generation, durationMs, count;
    uint32_t guid[kMaxGuids][4];
};
static_assert(sizeof(Packet) == 284, "Super Stasis wire layout");
inline bool GuidSet(const uint32_t* g) { return (g[0] | g[1] | g[2] | g[3]) != 0; }
inline bool Valid(const Packet& p) {
    if (p.magic != kMagic || !p.token || !p.sequence || !p.map || !p.generation) return false;
    if (p.count == 0 || p.count > kMaxGuids) return false;
    if (p.durationMs < 100 || p.durationMs > Ms(kMaxSeconds)) return false;
    for (unsigned i = 0; i < p.count; ++i) if (!GuidSet(p.guid[i])) return false;
    return true;
}
inline bool Newer(uint32_t sequence, uint32_t seen) { return static_cast<int32_t>(sequence - seen) > 0; }

}  // namespace coop_superstasis
