// Dead Space 2 United by Richard Hafer.
#pragma once
// 0.1.3.412: did an area enemy stay where it was put?
//
// A More Enemies point (and the Spawn Editor's TEST, and a spawn point that
// comes back) has no spawner of its own: it borrows a live one and moves the
// new enemy to its spot. In ds_2 (14.12.) every point in the first room
// borrowed the room's Pack spawner, a vent: Leapers and the Pack climbed out
// of its vent, the Brute and the Infector were heard under the floor and never
// came up. These are the rules that notice it: the enemy is looked at twice
// after the spawn, and a spawner whose enemies keep ending up elsewhere is not
// borrowed again.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ds2 {

// The enemy is looked at this many times after the spawn: 100, 300, 700 and 1200 ms. Off its
// spot at one of the first three, it is put back (0.1.3.418: in ds_2 Leapers and Exploders were
// back near their spawner 300 ms after the teleport and again after one more; the survival
// director, whose engines do the same, places again up to four times in two seconds).
constexpr unsigned kAreaPlaceChecks = 4;
inline unsigned areaPlaceCheckDue(unsigned checksDone) {
    static constexpr unsigned kDue[kAreaPlaceChecks] = {100u, 300u, 700u, 1200u};
    return kDue[checksDone < kAreaPlaceChecks ? checksDone : kAreaPlaceChecks - 1];
}
// Put back at most this many times (at the checks before the last).
constexpr unsigned kAreaPlaceAgainMax = kAreaPlaceChecks - 1;

// How far an enemy may have gone from its spot on its own `ms` after the spawn:
// a Slasher runs about 7 m a second. The survival director allows the same.
inline float areaPlaceReach(unsigned ms) {
    const float reach = 2.0f + 7.0f * static_cast<float>(ms) / 1000.0f;
    return reach < 5.0f ? 5.0f : reach;
}

inline float areaPlaceDistance(const float a[3], const float b[3]) {
    const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// True when the enemy is farther from its spot than it could have walked.
inline bool areaPlaceOff(const float spot[3], const float position[3], unsigned ms) {
    return areaPlaceDistance(spot, position) > areaPlaceReach(ms);
}

// 0.1.3.418: a spawner whose enemies end up off their spots is no longer dropped for it. In
// ds_2 Brutes and Infectors stayed through the same spawners whose Leapers and Exploders did not:
// it is the kind, not the spawner, and dropping five good spawners left only a blocked one.
// The count is logged.

// 0.1.3.414: a spawn the spawner itself spoiled retires it at once and the next spawner is
// tried, at most this many in one go.
constexpr unsigned kAreaEngineTries = 4;

// How the area spawner picker ranks a spawner by its own target. A vent is the
// last resort; a target the enemy catalog does not know used to rank first (a
// prop: nothing of its arrival applies), but the Pack spawner in ds_2 was
// unknown and was a vent. It now ranks below an enemy that arrives plainly.
inline int areaEngineScore(bool knownTarget, bool ventArrival, bool directArrival) {
    if (!knownTarget) return 2;
    if (ventArrival) return 0;
    return directArrival ? 3 : 1;
}
constexpr int kAreaEngineBestScore = 3;

// 0.1.3.417 (the user: "the spawner always spawns the same slasher variant"): a placed enemy's
// template among several of its kind. Each distinct look (model) is as likely as the others,
// however many templates share it; `looks[i]` is candidate i's look. SIZE_MAX when empty.
template <class Look>
size_t pickByLook(const std::vector<Look>& looks, uint32_t roll) {
    if (looks.empty()) return SIZE_MAX;
    std::vector<Look> distinct;
    for (const auto& look : looks) {
        bool seen = false;
        for (const auto& d : distinct) if (d == look) { seen = true; break; }
        if (!seen) distinct.push_back(look);
    }
    const Look& chosen = distinct[roll % distinct.size()];
    size_t sharing = 0;
    for (const auto& look : looks) sharing += look == chosen ? 1 : 0;
    size_t nth = (roll / static_cast<uint32_t>(distinct.size())) % sharing;
    for (size_t i = 0; i < looks.size(); ++i)
        if (looks[i] == chosen && nth-- == 0) return i;
    return SIZE_MAX;
}
// A well mixed 32-bit value from a counter (splitmix32-like).
inline uint32_t mixRoll(uint32_t x) {
    x += 0x9E3779B9u;
    x ^= x >> 16; x *= 0x7FEB352Du;
    x ^= x >> 15; x *= 0x846CA68Bu;
    x ^= x >> 16;
    return x;
}

}  // namespace ds2
