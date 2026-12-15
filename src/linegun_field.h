// Dead Space 2 United by Richard Hafer.
// 0.1.3.390: the Line Gun mines' life and their damage walls and fields (runtime_coop_linegun.inc).
// The user (12.12.): "work on the linegun laser setting so that the duration nodes make the mines
// last longer have a damage field between them from there base to the top of there visual effect
// lightning ball ... so 2 mines create a damage wall and 3 create a field".
// Pure logic, no game reads: tests/linegun_field_tests.cpp. The game's y is up.
#pragma once
#include <cmath>
#include <cstdint>

namespace linegun_field {
struct P3 { float x, y, z; };
constexpr unsigned kMax = 12;         // mines, walls and triangles a plan holds
constexpr float kGameFuse = 5.0f;     // the gun's Duration before any node (s)
constexpr float kGameFuseFull = 2.5f; // fully upgraded

// How long a mine lasts for the gun's Duration (the game shortens it per node: 5 s -> 2.5 s).
// The user (13.12.): "make it 5 8 12" - 5 s with no node, halfLife half upgraded, fullLife fully
// upgraded, in a straight line between those. A Duration that moves the other way (above 5 s)
// counts the same, as 0.1.3.377's reach does; one past the game's own range (another mod) carries
// on at the second half's rate, at most twice as far as fully upgraded.
inline float LifeSeconds(float duration, float halfLife, float fullLife) {
    if (!std::isfinite(halfLife) || halfLife < kGameFuse) halfLife = kGameFuse;
    if (!std::isfinite(fullLife) || fullLife < halfLife) fullLife = halfLife;
    if (!std::isfinite(duration)) return kGameFuse;
    float f = std::fabs(kGameFuse - duration) / (kGameFuse - kGameFuseFull);   // 0 no node, 1 fully upgraded
    if (f > 2.0f) f = 2.0f;
    if (f <= 0.5f) return kGameFuse + f * 2.0f * (halfLife - kGameFuse);
    return halfLife + (f - 0.5f) * 2.0f * (fullLife - halfLife);
}

struct Wall { P3 a, b; };     // from mine a to mine b, from their base up by the height
struct Tri { P3 a, b, c; };   // part of a field: the floor between three mines, up by the height
struct Plan {
    Wall walls[kMax];
    unsigned wallCount = 0;
    Tri tris[kMax];
    unsigned triCount = 0;
    unsigned groups = 0, fields = 0;   // groups of two or more mines; groups that made a field
};

inline float Cross2(const P3& o, const P3& a, const P3& b) { return (a.x - o.x) * (b.z - o.z) - (a.z - o.z) * (b.x - o.x); }

// Convex hull of the points idx[0..n) on the floor (x, z), counter-clockwise; returns its size.
inline unsigned Hull(const P3* m, const unsigned* idx, unsigned n, unsigned* out) {
    unsigned s[kMax];
    for (unsigned i = 0; i < n; ++i) s[i] = idx[i];
    for (unsigned i = 1; i < n; ++i)   // sort by x, then z
        for (unsigned j = i; j > 0 && (m[s[j]].x < m[s[j - 1]].x || (m[s[j]].x == m[s[j - 1]].x && m[s[j]].z < m[s[j - 1]].z)); --j) {
            const unsigned t = s[j]; s[j] = s[j - 1]; s[j - 1] = t;
        }
    unsigned h[2 * kMax + 1];
    unsigned k = 0;
    for (unsigned i = 0; i < n; ++i) {
        while (k >= 2 && Cross2(m[h[k - 2]], m[h[k - 1]], m[s[i]]) <= 0.0f) --k;
        h[k++] = s[i];
    }
    for (unsigned i = n - 1, lo = k + 1; i-- > 0;) {
        while (k >= lo && Cross2(m[h[k - 2]], m[h[k - 1]], m[s[i]]) <= 0.0f) --k;
        h[k++] = s[i];
    }
    if (k > 1) --k;   // the last point is the first
    for (unsigned i = 0; i < k && i < kMax; ++i) out[i] = h[i];
    return k < kMax ? k : kMax;
}

inline float Dist2(const P3& a, const P3& b) {
    const float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return dx * dx + dy * dy + dz * dz;
}

inline void AddWall(Plan& p, const P3& a, const P3& b) {
    if (p.wallCount >= kMax) return;
    for (unsigned w = 0; w < p.wallCount; ++w) {
        const Wall& o = p.walls[w];
        if ((Dist2(o.a, a) < 1e-6f && Dist2(o.b, b) < 1e-6f) || (Dist2(o.a, b) < 1e-6f && Dist2(o.b, a) < 1e-6f)) return;
    }
    p.walls[p.wallCount++] = Wall{a, b};
}

// Mines within linkRange of each other form a group (chained: a-b and b-c make one group of three).
// Two in a group make a wall between them. Three or more make a field over the floor between them
// (the convex hull, walls on its edges) when fields is on and they do not stand in a line;
// otherwise each mine links to its nearest neighbour in the group, the 0.1.3.329 lines, each a wall.
inline void MakePlan(const P3* m, unsigned n, float linkRange, bool fields, Plan& out) {
    out = Plan{};
    if (n > kMax) n = kMax;
    const float link2 = linkRange * linkRange;
    int group[kMax];
    for (unsigned i = 0; i < n; ++i) group[i] = -1;
    int groupCount = 0;
    for (unsigned i = 0; i < n; ++i) {
        if (group[i] >= 0) continue;
        group[i] = groupCount;
        unsigned stack[kMax], top = 0;
        stack[top++] = i;
        while (top) {
            const unsigned c = stack[--top];
            for (unsigned j = 0; j < n; ++j)
                if (group[j] < 0 && Dist2(m[c], m[j]) <= link2) { group[j] = groupCount; stack[top++] = j; }
        }
        ++groupCount;
    }
    for (int g = 0; g < groupCount; ++g) {
        unsigned idx[kMax], k = 0;
        for (unsigned i = 0; i < n; ++i) if (group[i] == g) idx[k++] = i;
        if (k < 2) continue;
        ++out.groups;
        if (k == 2) { AddWall(out, m[idx[0]], m[idx[1]]); continue; }
        if (fields) {
            unsigned hull[kMax];
            const unsigned h = Hull(m, idx, k, hull);
            float area2 = 0.0f;
            for (unsigned i = 1; i + 1 < h; ++i) area2 += Cross2(m[hull[0]], m[hull[i]], m[hull[i + 1]]);
            if (h >= 3 && area2 >= 0.5f) {   // at least 0.25 m^2 of floor: a field
                ++out.fields;
                for (unsigned i = 0; i < h; ++i) AddWall(out, m[hull[i]], m[hull[(i + 1) % h]]);
                for (unsigned i = 1; i + 1 < h && out.triCount < kMax; ++i)
                    out.tris[out.triCount++] = Tri{m[hull[0]], m[hull[i]], m[hull[i + 1]]};
                continue;
            }
        }
        for (unsigned a = 0; a < k; ++a) {   // in a line (or fields off): nearest neighbours
            int best = -1;
            float bestD = 0.0f;
            for (unsigned b = 0; b < k; ++b) {
                if (b == a) continue;
                const float d = Dist2(m[idx[a]], m[idx[b]]);
                if (best < 0 || d < bestD) { best = int(b); bestD = d; }
            }
            if (best >= 0) AddWall(out, m[idx[a]], m[idx[unsigned(best)]]);
        }
    }
}

struct Zone {
    float radius = 1.0f;   // how far either side of a wall (and past a field's edge) it reaches, m
    float height = 1.5f;   // from a mine's base to the top of its lightning ball, m
    float body = 1.8f;     // how tall an enemy counts from its feet (its position), m
};

// Whether the body standing at p (its feet) overlaps [lo, hi].
inline bool Overlaps(float feet, float body, float lo, float hi) { return feet <= hi && feet + body >= lo; }

// Which part of the plan the enemy with its feet at p is in: a wall (0..wallCount-1), a field
// triangle (kMax + i), or -1 for none.
inline int Hit(const Plan& plan, const P3& p, const Zone& z) {
    const float r2 = z.radius * z.radius;
    for (unsigned w = 0; w < plan.wallCount; ++w) {
        const Wall& wl = plan.walls[w];
        const float dx = wl.b.x - wl.a.x, dz = wl.b.z - wl.a.z;
        const float len2 = dx * dx + dz * dz;
        float lo, hi, cx, cz;
        if (len2 < 0.01f) {   // one mine over the other: a column
            cx = wl.a.x - p.x; cz = wl.a.z - p.z;
            lo = (wl.a.y < wl.b.y ? wl.a.y : wl.b.y) - z.radius;
            hi = (wl.a.y > wl.b.y ? wl.a.y : wl.b.y) + z.height + z.radius;
        } else {
            float t = ((p.x - wl.a.x) * dx + (p.z - wl.a.z) * dz) / len2;
            t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
            cx = wl.a.x + dx * t - p.x; cz = wl.a.z + dz * t - p.z;
            const float baseY = wl.a.y + (wl.b.y - wl.a.y) * t;
            lo = baseY - z.radius;
            hi = baseY + z.height + z.radius;
        }
        if (cx * cx + cz * cz <= r2 && Overlaps(p.y, z.body, lo, hi)) return int(w);
    }
    for (unsigned i = 0; i < plan.triCount; ++i) {
        const Tri& t = plan.tris[i];
        const float d = Cross2(t.a, t.b, t.c);
        if (std::fabs(d) < 1e-6f) continue;
        const float u = Cross2(p, t.b, t.c) / d, v = Cross2(t.a, p, t.c) / d, w = Cross2(t.a, t.b, p) / d;
        if (u < -1e-4f || v < -1e-4f || w < -1e-4f) continue;
        const float baseY = t.a.y * u + t.b.y * v + t.c.y * w;
        if (Overlaps(p.y, z.body, baseY - z.radius, baseY + z.height + z.radius)) return int(kMax + i);
    }
    return -1;
}
}  // namespace linegun_field
