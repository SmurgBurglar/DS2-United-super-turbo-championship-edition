// Dead Space 2 United by Richard Hafer.
// Line Gun mine life, walls and fields (0.1.3.390): src/linegun_field.h.
#include "../src/linegun_field.h"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace linegun_field;

bool Near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

void Life() {   // the user (13.12.): 5, 8, 12
    assert(Near(LifeSeconds(5.0f, 8.0f, 12.0f), 5.0f));     // no node: the game's fuse
    assert(Near(LifeSeconds(3.75f, 8.0f, 12.0f), 8.0f));    // half upgraded
    assert(Near(LifeSeconds(2.5f, 8.0f, 12.0f), 12.0f));    // fully upgraded
    assert(Near(LifeSeconds(4.375f, 8.0f, 12.0f), 6.5f));   // a quarter
    assert(Near(LifeSeconds(3.125f, 8.0f, 12.0f), 10.0f));  // three quarters
    assert(Near(LifeSeconds(6.25f, 8.0f, 12.0f), 8.0f));    // a Duration that grows counts the same
    assert(Near(LifeSeconds(0.0f, 8.0f, 12.0f), 20.0f));    // past the game's range: at most twice as far
    assert(Near(LifeSeconds(2.5f, 1.0f, 1.0f), 5.0f));      // lives under 5 s count as 5
    assert(Near(LifeSeconds(2.5f, 8.0f, 6.0f), 8.0f));      // a full life under the half counts as the half
    assert(Near(LifeSeconds(NAN, 8.0f, 12.0f), 5.0f));
    float last = 0.0f;
    for (float d = 5.0f; d >= 2.5f; d -= 0.25f) { const float l = LifeSeconds(d, 8.0f, 12.0f); assert(l >= last); last = l; }
}

Zone Z() { return Zone{1.0f, 1.5f, 1.8f}; }

void TwoMinesWall() {
    const P3 m[2] = {{0, 0, 0}, {6, 0, 0}};
    Plan p;
    MakePlan(m, 2, 20.0f, true, p);
    assert(p.groups == 1 && p.wallCount == 1 && p.triCount == 0 && p.fields == 0);
    assert(Hit(p, P3{3, 0, 0.5f}, Z()) == 0);    // walking through the middle
    assert(Hit(p, P3{3, 0, 1.5f}, Z()) == -1);   // beside it
    assert(Hit(p, P3{3, 2.0f, 0}, Z()) == 0);    // feet at 2 m: still inside the top (1.5 + 1 margin)
    assert(Hit(p, P3{3, 3.0f, 0}, Z()) == -1);   // above the lightning balls
    assert(Hit(p, P3{3, -2.5f, 0}, Z()) == 0);   // head reaches the wall's base from below (-2.5 + 1.8 >= -1)
    assert(Hit(p, P3{3, -3.0f, 0}, Z()) == -1);
    assert(Hit(p, P3{7.5f, 0, 0}, Z()) == -1);   // past the end mine
    // too far apart: nothing
    const P3 far[2] = {{0, 0, 0}, {25, 0, 0}};
    MakePlan(far, 2, 20.0f, true, p);
    assert(p.groups == 0 && p.wallCount == 0);
}

void SlopedWall() {   // one mine on a step: the wall follows the floor between them
    const P3 m[2] = {{0, 0, 0}, {4, 2, 0}};
    Plan p;
    MakePlan(m, 2, 20.0f, true, p);
    assert(Hit(p, P3{2, 1.0f, 0}, Z()) == 0);
    assert(Hit(p, P3{2, 4.0f, 0}, Z()) == -1);   // base 1 + 1.5 + 1 = 3.5 < 4
}

void ThreeMinesField() {
    const P3 m[3] = {{0, 0, 0}, {8, 0, 0}, {0, 0, 8}};
    Plan p;
    MakePlan(m, 3, 20.0f, true, p);
    assert(p.groups == 1 && p.fields == 1 && p.wallCount == 3 && p.triCount == 1);
    assert(Hit(p, P3{2, 0, 2}, Z()) == int(kMax));   // inside, away from the edges
    assert(Hit(p, P3{6, 0, 6}, Z()) == -1);          // outside the hypotenuse (distance 2.8 m)
    assert(Hit(p, P3{4.3f, 0, 4.3f}, Z()) >= 0);     // just outside it, within the wall's metre
    assert(Hit(p, P3{2, 3.0f, 2}, Z()) == -1);       // above the field
    // fields off: walls only, the inside is clear
    MakePlan(m, 3, 20.0f, false, p);
    assert(p.fields == 0 && p.triCount == 0 && p.wallCount >= 2);
    assert(Hit(p, P3{3, 0, 3}, Z()) == -1);
}

void FourMinesField() {
    const P3 m[4] = {{0, 0, 0}, {6, 0, 0}, {6, 0, 6}, {0, 0, 6}};
    Plan p;
    MakePlan(m, 4, 20.0f, true, p);
    assert(p.fields == 1 && p.wallCount == 4 && p.triCount == 2);
    assert(Hit(p, P3{3, 0, 3}, Z()) >= 0);
    assert(Hit(p, P3{1, 0, 5}, Z()) >= 0);
    assert(Hit(p, P3{5, 0, 1}, Z()) >= 0);
    assert(Hit(p, P3{9, 0, 3}, Z()) == -1);
    // a fifth mine inside the square changes nothing of the shape
    const P3 m5[5] = {{0, 0, 0}, {6, 0, 0}, {6, 0, 6}, {0, 0, 6}, {3, 0, 3}};
    MakePlan(m5, 5, 20.0f, true, p);
    assert(p.fields == 1 && p.wallCount == 4 && p.triCount == 2);
}

void InALine() {   // three in a row make two walls, not a field
    const P3 m[3] = {{0, 0, 0}, {4, 0, 0}, {8, 0, 0}};
    Plan p;
    MakePlan(m, 3, 20.0f, true, p);
    assert(p.fields == 0 && p.triCount == 0 && p.wallCount == 2);
    assert(Hit(p, P3{2, 0, 0}, Z()) >= 0 && Hit(p, P3{6, 0, 0}, Z()) >= 0);
}

void Groups() {   // two separate pairs: two walls, nothing between the pairs
    const P3 m[4] = {{0, 0, 0}, {4, 0, 0}, {40, 0, 0}, {44, 0, 0}};
    Plan p;
    MakePlan(m, 4, 20.0f, true, p);
    assert(p.groups == 2 && p.wallCount == 2 && p.fields == 0);
    assert(Hit(p, P3{22, 0, 0}, Z()) == -1);
    assert(Hit(p, P3{42, 0, 0}, Z()) == 1);
    // chained: a-b 15 m, b-c 15 m, a-c 30 m still one group of three, a field
    const P3 c[3] = {{0, 0, 0}, {15, 0, 2}, {30, 0, 0}};
    MakePlan(c, 3, 20.0f, true, p);
    assert(p.groups == 1 && p.fields == 1);
}

void Stacked() {   // one mine above the other on a wall: a column
    const P3 m[2] = {{0, 0, 0}, {0, 3, 0}};
    Plan p;
    MakePlan(m, 2, 20.0f, true, p);
    assert(Hit(p, P3{0.5f, 2.0f, 0}, Z()) == 0);
    assert(Hit(p, P3{0.5f, 5.0f, 0}, Z()) == 0);    // 3 + 1.5 + 1 = 5.5
    assert(Hit(p, P3{2.0f, 1.0f, 0}, Z()) == -1);
}

void Twelve() {   // the most a plan holds: no overflow
    P3 m[kMax];
    for (unsigned i = 0; i < kMax; ++i) m[i] = P3{std::cos(i * 0.5236f) * 5.0f, 0, std::sin(i * 0.5236f) * 5.0f};
    Plan p;
    MakePlan(m, kMax, 20.0f, true, p);
    assert(p.fields == 1 && p.wallCount == kMax && p.triCount == kMax - 2);
    assert(Hit(p, P3{0, 0, 0}, Z()) >= 0);
}

int main() {
    Life();
    TwoMinesWall();
    SlopedWall();
    ThreeMinesField();
    FourMinesField();
    InALine();
    Groups();
    Stacked();
    Twelve();
    std::puts("linegun_field_tests: all passed");
    return 0;
}
