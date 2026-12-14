// Dead Space 2 United by Richard Hafer.
#pragma once
#include <cstdint>
#include <cmath>

namespace coop_ds3 {
struct State {
    int slot = 0;
    uint32_t last[3]{};
    bool fired[3]{};
    void Select(int choice) {
        if (choice >= 0 && choice <= 2) slot = choice == slot ? 0 : choice;
    }
    void Cycle() { slot = (slot + 1) % 3; }
    uint32_t Period() const { return slot == 1 ? 240u : 1450u; }
    uint32_t Remaining(uint32_t now) const {
        const uint32_t dt = now - last[slot];
        return fired[slot] && dt < Period() ? Period() - dt : 0;
    }
    bool Fire(uint32_t now) {
        if (!slot || Remaining(now)) return false;
        last[slot] = now;
        fired[slot] = true;
        return true;
    }
};
inline float Score(float x, float y, float z) {
    if (!(z > 0.1f && z < 45.0f)) return -1;
    const float r = 0.65f + 0.055f * z;
    const float d2 = x*x + y*y;
    return d2 <= r*r ? d2 / (z*z) + z * 0.00004f : -1;
}
inline float Damage(int slot, int bounce) {
    return slot == 1 ? 9999.0f : 60.0f - 10.0f * bounce;
}
}
