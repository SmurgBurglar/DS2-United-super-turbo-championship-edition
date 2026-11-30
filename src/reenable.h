// Dead Space 2 United by Richard Hafer.
// Spawn points that come back (ReenableSpawns): the decision part, free of the game.
//
// An authored arrival that produced an enemy is remembered as a spot. When the
// player has gone away from it and later comes back into a ring around it,
// the spot may spawn another enemy where the first one arrived, so walking back
// through a cleared stretch is not always safe. One roll per return: a miss or a
// hit both disarm the spot until the player has left again.
#pragma once
#include "policy.h"
#include <cmath>
#include <cstdint>

namespace ds2 {

struct ReenableSettings {
    bool enabled = false;
    bool vents = false;              // vent arrivals too (their spawners are kept alive and fired again)
    uint32_t seed = 0x00D5A11u;
    unsigned chance = 25;            // percent per return into the ring
    float minDistance = 10.0f;       // nearer than this nothing appears in the player's face
    float radius = 25.0f;            // the ring's outer edge; the player must have been beyond it
    unsigned cooldownMs = 45000;     // after the authored arrival, before the spot can arm
    unsigned gapMs = 15000;          // between any two re-enabled spawns
    unsigned maxPerSpot = 2;         // re-enabled spawns one spot can make in a level
};

struct ReenableSpot {
    Guid source{};                   // the spawner's identity, for the roll
    float position[3]{};
    float yaw = 0.0f;
    unsigned rounds = 0;             // spawns made here
    unsigned attempts = 0;           // rolls made here
    bool armed = false;
    uint32_t firedAt = 0;            // tick of the authored arrival (or the last re-enabled spawn)
};

enum class ReenableVerdict { Wait, Armed, Missed, Fire };

inline float reenableDistance(const ReenableSpot& spot, const float player[3]) {
    const float dx = spot.position[0] - player[0], dy = spot.position[1] - player[1], dz = spot.position[2] - player[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// One look at one spot. `lastAnyFire` is the tick of the newest re-enabled spawn anywhere (0 = none).
// Ticks are unsigned milliseconds that may wrap, so differences are taken unsigned.
inline ReenableVerdict reenableStep(const ReenableSettings& settings, ReenableSpot& spot, const float player[3],
                                    uint32_t now, uint32_t lastAnyFire) {
    if (!settings.enabled || settings.chance == 0 || spot.rounds >= settings.maxPerSpot) return ReenableVerdict::Wait;
    const float distance = reenableDistance(spot, player);
    if (!spot.armed) {
        // armed by going away: beyond the ring, and long enough after the last arrival here
        if (distance > settings.radius && static_cast<uint32_t>(now - spot.firedAt) >= settings.cooldownMs) {
            spot.armed = true;
            return ReenableVerdict::Armed;
        }
        return ReenableVerdict::Wait;
    }
    if (distance > settings.radius || distance < settings.minDistance) return ReenableVerdict::Wait;
    if (lastAnyFire && static_cast<uint32_t>(now - lastAnyFire) < settings.gapMs) return ReenableVerdict::Wait;
    ++spot.attempts;
    spot.armed = false;   // one roll per return, win or lose
    const bool hit = stableHash(settings.seed, spot.source, spot.source, 0x52454E41u + spot.attempts * 0x9E3779B1u) % 100 < std::min(settings.chance, 100u);
    return hit ? ReenableVerdict::Fire : ReenableVerdict::Missed;
}

}  // namespace ds2
