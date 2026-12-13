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

namespace ds2 {

// The enemy is looked at this many times: 300 ms after the spawn (too soon to
// have walked anywhere) and 1200 ms (a vent or an entrance has had its turn).
constexpr unsigned kAreaPlaceChecks = 2;
inline unsigned areaPlaceCheckDue(unsigned checksDone) { return checksDone == 0 ? 300u : 1200u; }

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

// A spawner that left this many of its enemies off their spots is not borrowed
// again this run (the survival director retires its engines the same way).
constexpr unsigned kAreaEngineMisses = 2;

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

}  // namespace ds2
