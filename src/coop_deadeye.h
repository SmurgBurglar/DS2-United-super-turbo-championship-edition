// Dead Space 2 United by Richard Hafer.
#pragma once
#include <cstdint>

namespace coop_deadeye {

constexpr uint32_t kImpactWindowMs = 300;

// Ammo consumption opens a shot. Accepted limb contacts share the shot's
// original multiplier and can add only one stack, even for a cone or volley.
struct Streak {
    unsigned consecutive = 0, shotBonus = 0;
    uint32_t firedAt = 0;
    bool open = false, hit = false;

    void Close() {
        if (open && !hit) consecutive = 0;
        open = false;
    }
    void Expire(uint32_t now) {
        if (open && now - firedAt >= kImpactWindowMs) Close();
    }
    void Fired(uint32_t now, unsigned rounds) {
        Close();
        if (rounds != 1) {
            consecutive = 0;   // Multiple unobserved shots cannot be matched to contacts.
            return;
        }
        firedAt = now;
        shotBonus = consecutive;
        open = true;
        hit = false;
    }
    float Factor() const { return 1.0f + 0.05f * static_cast<float>(open ? shotBonus : 0); }
    void LimbHit() {
        if (!open || hit) return;
        hit = true;
        ++consecutive;
    }
};

}  // namespace coop_deadeye
