// Dead Space 2 United by Richard Hafer.
#pragma once
// Player Stats in co-op ([PlayerStats], runtime_stats.inc): the host decides. The host's
// co-op plugin reads its randomizer half's settings (DS2Stats_Settings) and sends them to the
// partners (survnet kind 17); a partner's randomizer half uses them in place of its own while it
// is connected (DS2Stats_UseHost) and its own again afterwards. Pure logic: the wire, its checks,
// and the line a player is shown when he joins.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include "stats.h"

namespace coop_stats_sync {

constexpr uint8_t kVersion = 1;
constexpr uint32_t kHostFreshMs = 10000;   // a partner falls back to "no stats" this long after the host's last copy

#pragma pack(push, 1)
struct Wire {
    uint8_t version = kVersion, enabled = 0;
    int16_t allGuns[ds2::StatGunStats]{};
    int16_t suit[3]{};   // health, stasis, air
    int16_t perGun[ds2::StatGunStats][ds2::kStatGuns]{};
};
#pragma pack(pop)
static_assert(sizeof(Wire) == 2 + 2 * ds2::StatGunStats + 6 + 2 * ds2::StatGunStats * ds2::kStatGuns, "stats wire size");
static_assert(sizeof(Wire) <= 136, "fits a survival packet");

inline Wire Pack(const ds2::StatSettings& s) {
    Wire w;
    w.enabled = s.enabled ? 1 : 0;
    for (int i = 0; i < ds2::StatGunStats; ++i) {
        w.allGuns[i] = static_cast<int16_t>(s.allGuns[i]);
        for (int g = 0; g < ds2::kStatGuns; ++g) w.perGun[i][g] = static_cast<int16_t>(s.perGun[i][g]);
    }
    w.suit[0] = static_cast<int16_t>(s.suitHealth);
    w.suit[1] = static_cast<int16_t>(s.suitStasis);
    w.suit[2] = static_cast<int16_t>(s.suitAir);
    return w;
}
// The same ranges runtime_stats.inc reads from the INI; anything else is refused whole.
inline bool Unpack(const Wire& w, ds2::StatSettings& out) {
    if (w.version != kVersion || w.enabled > 1) return false;
    ds2::StatSettings s;
    s.enabled = w.enabled != 0;
    auto inRange = [](int v, int lo, int hi) { return v >= lo && v <= hi; };
    for (int i = 0; i < ds2::StatGunStats; ++i) {
        if (!inRange(w.allGuns[i], 10, 1000)) return false;
        s.allGuns[i] = w.allGuns[i];
        for (int g = 0; g < ds2::kStatGuns; ++g) {
            if (!inRange(w.perGun[i][g], -1, 1000)) return false;
            s.perGun[i][g] = w.perGun[i][g];
        }
    }
    for (int k = 0; k < 3; ++k)
        if (!inRange(w.suit[k], 10, 1000)) return false;
    s.suitHealth = w.suit[0];
    s.suitStasis = w.suit[1];
    s.suitAir = w.suit[2];
    out = s;
    return true;
}
inline bool Same(const ds2::StatSettings& a, const ds2::StatSettings& b) {
    const Wire x = Pack(a), y = Pack(b);
    return std::memcmp(&x, &y, sizeof(x)) == 0;
}

// What is changed, for the join message: "damage 200%, magazine 150%, health 300%, per-gun changes".
// Empty when nothing is (Player Stats off, or everything at 100).
inline std::string Summary(const ds2::StatSettings& s) {
    if (!ds2::statsActive(s)) return std::string();
    static const char* const kGunNames[ds2::StatGunStats] = {"magazine", "damage", "reload", "fire rate"};
    std::string out;
    char part[48];
    auto add = [&](const char* name, int percent) {
        if (percent == 100) return;
        std::snprintf(part, sizeof(part), "%s%s %d%%", out.empty() ? "" : ", ", name, percent);
        out += part;
    };
    add(kGunNames[ds2::StatDamage], s.allGuns[ds2::StatDamage]);
    add(kGunNames[ds2::StatClip], s.allGuns[ds2::StatClip]);
    add(kGunNames[ds2::StatReload], s.allGuns[ds2::StatReload]);
    add(kGunNames[ds2::StatFire], s.allGuns[ds2::StatFire]);
    add("health", s.suitHealth);
    add("stasis", s.suitStasis);
    add("air", s.suitAir);
    bool perGun = false;
    for (int i = 0; i < ds2::StatGunStats; ++i)
        for (int g = 0; g < ds2::kStatGuns; ++g) perGun = perGun || (s.perGun[i][g] >= 0 && s.perGun[i][g] != s.allGuns[i]);
    if (perGun) out += out.empty() ? "per-gun changes" : ", per-gun changes";
    return out;
}

}  // namespace coop_stats_sync
