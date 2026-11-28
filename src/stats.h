// Dead Space 2 United by Richard Hafer.
// Weapon and suit stats ([PlayerStats]): the part that is free of the game.
//
// The stats live in objects the game owns and sometimes writes again (a switch of weapon or
// suit, a recalculation after an upgrade). A tracker keeps the game's own value as the base,
// writes base x factor, and takes a different value than the one it wrote as the game's new
// base, so the factor is applied once however often the stat is looked at.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ds2 {

struct StatTrack { bool have = false; float base = 0.0f, written = 0.0f; };
struct IntTrack { bool have = false; int base = 0, written = 0; };

// Returns true and sets `out` when the stat is to be written. A factor of exactly 1 never
// writes and never clamps: the stat stays whatever the game has it at.
inline bool statStep(StatTrack& track, float current, float factor, float lo, float hi, float& out) {
    if (!std::isfinite(current) || !std::isfinite(factor)) return false;
    if (!track.have || current != track.written) {   // the game set it (again): its value is the base
        track.base = current;
        track.written = current;
        track.have = true;
    }
    float wanted = track.base;
    if (factor != 1.0f) wanted = std::min(std::max(track.base * factor, lo), hi);
    if (wanted == current) return false;
    track.written = wanted;
    out = wanted;
    return true;
}

inline bool statStepInt(IntTrack& track, int current, float factor, int lo, int hi, int& out) {
    if (!std::isfinite(factor)) return false;
    if (!track.have || current != track.written) {
        track.base = current;
        track.written = current;
        track.have = true;
    }
    int wanted = track.base;
    if (factor != 1.0f) {
        const double scaled = std::floor(static_cast<double>(track.base) * factor + 0.5);
        wanted = static_cast<int>(std::min(std::max(scaled, static_cast<double>(lo)), static_cast<double>(hi)));
    }
    if (wanted == current) return false;
    track.written = wanted;
    out = wanted;
    return true;
}

// The guns, in the order of the progression feature's table (coop_progress.h kGuns), by the
// key the INI files use.
inline constexpr const char* kStatGunKeys[] = {
    "PlasmaCutter", "PulseRifle", "LineGun", "Flamethrower", "ContactBeam", "Ripper",
    "ForceGun", "Javelin", "Detonator", "RivetGun", "SeekerRifle",
};
inline constexpr int kStatGuns = static_cast<int>(sizeof(kStatGunKeys) / sizeof(kStatGunKeys[0]));
enum GunStat { StatClip = 0, StatDamage = 1, StatReload = 2, StatFire = 3, StatGunStats = 4 };

// Percent: 100 leaves a stat alone. A gun's own value (-1 = none) replaces the one for all guns.
struct StatSettings {
    bool enabled = false;
    int allGuns[StatGunStats] = {100, 100, 100, 100};
    int perGun[StatGunStats][kStatGuns]{};
    int suitHealth = 100, suitStasis = 100, suitAir = 100;
    StatSettings() {
        for (auto& row : perGun) for (int& cell : row) cell = -1;
    }
};

inline int gunPercent(const StatSettings& settings, int stat, int gun) {
    if (stat < 0 || stat >= StatGunStats) return 100;
    const int own = gun >= 0 && gun < kStatGuns ? settings.perGun[stat][gun] : -1;
    return own >= 0 ? own : settings.allGuns[stat];
}

// Any stat that is not left at 100.
inline bool statsActive(const StatSettings& settings) {
    if (!settings.enabled) return false;
    if (settings.suitHealth != 100 || settings.suitStasis != 100 || settings.suitAir != 100) return true;
    for (int stat = 0; stat < StatGunStats; ++stat) {
        if (settings.allGuns[stat] != 100) return true;
        for (int gun = 0; gun < kStatGuns; ++gun)
            if (settings.perGun[stat][gun] >= 0 && settings.perGun[stat][gun] != 100) return true;
    }
    return false;
}

// Percent to the factor a stat is multiplied by. Fire rate is a speed: the game holds the time
// between shots, so a faster gun has a smaller value.
inline float statFactor(int stat, int percent) {
    if (percent <= 0) percent = 100;
    return stat == StatFire ? 100.0f / static_cast<float>(percent) : static_cast<float>(percent) / 100.0f;
}

}  // namespace ds2
