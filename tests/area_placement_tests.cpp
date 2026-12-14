// Dead Space 2 United by Richard Hafer.
// 0.1.3.412: the rules that decide whether an area enemy stayed on its spot
// and how the area spawner picker ranks spawners (src/area_placement.h).
#include "../src/area_placement.h"
#include <cassert>
#include <cstdio>

int main() {
    using namespace ds2;
    // the two looks: 300 ms, then 1200 ms
    assert(kAreaPlaceChecks == 4 && kAreaPlaceAgainMax == 3);
    assert(areaPlaceCheckDue(0) == 100u && areaPlaceCheckDue(1) == 300u && areaPlaceCheckDue(2) == 700u && areaPlaceCheckDue(3) == 1200u);
    assert(areaPlaceCheckDue(9) == 1200u);
    // never less than 5 m; a runner's 7 m a second after that
    assert(areaPlaceReach(0) == 5.0f && areaPlaceReach(300) == 5.0f);
    assert(areaPlaceReach(1200) > 10.3f && areaPlaceReach(1200) < 10.5f);
    const float spot[3] = {53.3f, -225.0f, 113.5f};
    // standing on it, or a few metres off having started to run: stayed
    const float onSpot[3] = {53.5f, -225.0f, 113.0f};
    const float ran[3] = {60.0f, -225.0f, 113.5f};   // 6.7 m
    assert(!areaPlaceOff(spot, onSpot, 300));
    assert(areaPlaceOff(spot, ran, 300));             // too far for 300 ms
    assert(!areaPlaceOff(spot, ran, 1200));           // a run at 1200 ms
    // the Brute under the floor of ds_2 (heard, never seen): off at both looks
    const float underFloor[3] = {53.3f, -240.0f, 113.5f};
    assert(areaPlaceOff(spot, underFloor, 300) && areaPlaceOff(spot, underFloor, 1200));
    assert(areaPlaceDistance(spot, underFloor) > 14.9f && areaPlaceDistance(spot, underFloor) < 15.1f);
    // ranking: an enemy that arrives plainly first, then an unknown target, then the rest, a vent last
    const int direct = areaEngineScore(true, false, true), unknown = areaEngineScore(false, false, false),
              other = areaEngineScore(true, false, false), vent = areaEngineScore(true, true, false);
    assert(direct == kAreaEngineBestScore);
    assert(direct > unknown && unknown > other && other > vent);
    // a vent context outranks a direct one on the same record: it is still a vent
    assert(areaEngineScore(true, true, true) == vent);
    assert(kAreaEngineTries >= 2);   // 0.1.3.414: at least one other spawner is tried
    // 0.1.3.417: every look is picked, each about as often, however many templates share one
    {
        const std::vector<int> looks = {7, 7, 7, 7, 7, 7, 3, 9};   // six templates of look 7
        int seen[10]{};
        for (uint32_t n = 0; n < 3000; ++n) {
            const size_t i = pickByLook(looks, mixRoll(n));
            assert(i < looks.size());
            ++seen[looks[i]];
        }
        assert(seen[7] > 800 && seen[3] > 800 && seen[9] > 800);
        assert(pickByLook(std::vector<int>{}, 5) == SIZE_MAX && pickByLook(std::vector<int>{4}, 12345) == 0);
        size_t hits[6]{};   // each template of a shared look comes up too
        for (uint32_t n = 0; n < 3000; ++n) { const size_t i = pickByLook(looks, mixRoll(n)); if (i < 6) ++hits[i]; }
        for (const size_t h : hits) assert(h > 0);
    }
    std::puts("Area placement rules passed: looks, reach, off, ranking, template variety");
    return 0;
}
