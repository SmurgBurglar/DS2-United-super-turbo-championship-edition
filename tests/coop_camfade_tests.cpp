// Dead Space 2 United by Richard Hafer.
// Players in the way of the camera: src/coop_camfade.h.
#include "../src/coop_camfade.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace coop_camfade;

static bool Near(float a, float b) { return std::fabs(a - b) < 1e-4f; }

static void Distances() {
    // crossing segments meet
    assert(Near(SegmentDistance({-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}), 0.0f));
    // parallel, one metre apart
    assert(Near(SegmentDistance({0, 0, 0}, {5, 0, 0}, {0, 1, 0}, {5, 1, 0}), 1.0f));
    // skew: x axis and a vertical line at z = 2
    assert(Near(SegmentDistance({-5, 0, 0}, {5, 0, 0}, {0, -1, 2}, {0, 1, 2}), 2.0f));
    // past the ends: end point to end point
    assert(Near(SegmentDistance({0, 0, 0}, {1, 0, 0}, {4, 0, 0}, {4, 3, 0}), 3.0f));
    // points
    assert(Near(SegmentDistance({0, 0, 0}, {0, 0, 0}, {3, 4, 0}, {3, 4, 0}), 5.0f));
    std::printf("distances ok\n");
}

static void Blocking() {
    // The usual over-the-shoulder camera: 1.4 m behind Isaac, 1.6 m up, looking along +z.
    const float isaac[3] = {0, 0, 0}, cam[3] = {0.5f, 1.6f, -1.4f};
    // a partner standing between the camera and Isaac
    const float between[3] = {0.25f, 0, -0.7f};
    assert(Blocks(cam, isaac, between));
    // right next to the camera, off the line
    const float atCamera[3] = {1.2f, 0, -1.6f};
    assert(Blocks(cam, isaac, atCamera));
    // beside Isaac, out of the line
    const float beside[3] = {1.5f, 0, 0.3f};
    assert(!Blocks(cam, isaac, beside));
    // in front of Isaac, where the player looks: never faded
    const float ahead[3] = {0.0f, 0, 3.0f};
    assert(!Blocks(cam, isaac, ahead));
    // just in front of Isaac, touching him (bodies collide at about 0.6 m): the player sees him, not faded
    const float touching[3] = {0.0f, 0, 0.6f};
    assert(!Blocks(cam, isaac, touching));
    // just behind Isaac, between him and the camera: faded
    const float behind[3] = {0.1f, 0, -0.6f};
    assert(Blocks(cam, isaac, behind));
    // on another floor below the line of sight
    const float below[3] = {0.25f, -4.0f, -0.7f};
    assert(!Blocks(cam, isaac, below));
    // a wider radius takes more in
    const float near[3] = {0.95f, 0, -0.6f};
    assert(!Blocks(cam, isaac, near, 0.3f) && Blocks(cam, isaac, near, 0.9f));
    // rubbish in, nothing faded
    const float nan[3] = {std::nanf(""), 0, 0};
    assert(!Blocks(cam, isaac, nan) && !Blocks(nullptr, isaac, between) && !Blocks(cam, isaac, between, 0.0f));
    std::printf("blocking ok\n");
}

int main() {
    Distances();
    Blocking();
    std::printf("camera fade tests passed\n");
    return 0;
}
