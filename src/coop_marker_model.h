// Dead Space 2 United by Richard Hafer.
#pragma once
// The power-up beacon's Marker (runtime_coop_overlay.inc DrawBeacon): the 3D model of
// generated_marker_mesh.h turned into screen triangles for the overlay, which has no depth
// buffer. Pure logic, no game memory, no Direct3D.
// The Marker stands on the drop's spot, a person tall, turning slowly. Its faces that look
// away from the camera are left out and the rest are sorted far to near (the painter's
// order), each corner shaded: dark stone lit from above, its rim glowing in the power-up's
// colour (the edges that turn away from the camera), so the strands' twist reads in colour.
// Model: "Dead Space Marker", https://www.thingiverse.com/thing:3497406, CC BY 4.0.
#include <algorithm>
#include <cmath>
#include <cstdint>

#include "coop_marks.h"
#include "generated_marker_mesh.h"

namespace coop_marker_model {

struct ScreenTri { float x[3], y[3]; uint32_t color[3]; float depth; };

constexpr int kMaxTriangles = marker_mesh::kTriangleCount;
constexpr float kTurnMs = 9000.0f;   // one turn

inline uint32_t Pack(float r, float g, float b, float a) {
    const auto c = [](float v) { return static_cast<uint32_t>(std::lround((v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v) * 255.0f)); };
    return c(a) << 24 | c(r) << 16 | c(g) << 8 | c(b);
}

// The working buffers of one Build: projected corners and their colours.
struct Scratch {
    float sx[marker_mesh::kVertexCount], sy[marker_mesh::kVertexCount], vz[marker_mesh::kVertexCount];
    uint32_t color[marker_mesh::kVertexCount];
    float view[marker_mesh::kVertexCount][3];
    struct Item { float depth; int tri; } items[kMaxTriangles];
};

// pos: the drop's spot (the Marker's foot), world, Y up. height: metres. angle: its turn
// (radians). color: 0xAARRGGBB, the power-up's. alpha: the whole Marker's opacity. W, H: the
// screen. Returns the triangles written to out (at most cap), far first; 0 when any corner is
// behind or too near the camera (the caller then draws its arrow or nothing).
inline int Build(const coop_marks::Camera& cam, const float pos[3], float height, float angle, uint32_t color, float alpha, float W, float H, Scratch& s,
                 ScreenTri* out, int cap) {
    using namespace marker_mesh;
    if (!(height > 0.0f) || !(W > 0.0f) || !(H > 0.0f) || !out || cap <= 0) return 0;
    const float ca = std::cos(angle), sa = std::sin(angle), k = height / kScale, hw = W * 0.5f, hh = H * 0.5f;
    const float br = static_cast<float>((color >> 16) & 255) / 255.0f, bg = static_cast<float>((color >> 8) & 255) / 255.0f,
                bb = static_cast<float>(color & 255) / 255.0f;
    // the light: from above, a little from the side
    const float L[3] = {-0.35f, 0.85f, -0.40f}, Ln = 1.0f / std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
    for (int i = 0; i < kVertexCount; ++i) {
        const float px = kPositions[i][0] * k, py = kPositions[i][1] * k, pz = kPositions[i][2] * k;
        const float world[3] = {pos[0] + px * ca + pz * sa, pos[1] + py, pos[2] - px * sa + pz * ca};
        float x = 0, y = 0, z = 0;
        coop_marks::ToView(cam, world, x, y, z);
        if (!(z > 0.3f) || !std::isfinite(x) || !std::isfinite(y)) return 0;
        s.view[i][0] = x; s.view[i][1] = y; s.view[i][2] = z;
        s.vz[i] = z;
        s.sx[i] = hw * (1.0f - x / z / cam.tanX);
        s.sy[i] = hh * (1.0f - y / z / cam.tanY);
        // the normal turned like the Marker, into the camera's axes
        const float nx0 = kVertexNormals[i][0] / 127.0f, ny = kVertexNormals[i][1] / 127.0f, nz0 = kVertexNormals[i][2] / 127.0f;
        const float n[3] = {nx0 * ca + nz0 * sa, ny, -nx0 * sa + nz0 * ca};
        float vx = 0, vy = 0, vzz = 0;
        for (int r = 0; r < 3; ++r) {
            const float a = cam.axis[r][0] * n[0] + cam.axis[r][1] * n[1] + cam.axis[r][2] * n[2];
            (r == 0 ? vx : r == 1 ? vy : vzz) = a;
        }
        const float dist = std::sqrt(x * x + y * y + z * z);
        const float facing = std::fabs((vx * x + vy * y + vzz * z) / (dist > 1e-6f ? dist : 1e-6f));
        const float rim = std::pow(1.0f - std::min(1.0f, facing), 2.5f);
        const float lam = std::max(0.0f, (n[0] * L[0] + n[1] * L[1] + n[2] * L[2]) * Ln);
        const float stone = 0.06f + 0.22f * lam, glow = 0.14f + 0.30f * lam + 1.20f * rim;
        s.color[i] = Pack(stone * 0.92f + br * glow, stone * 0.90f + bg * glow, stone * 0.88f + bb * glow, alpha);
    }
    // the faces toward the camera, far first
    int n = 0;
    for (int t = 0; t < kTriangleCount; ++t) {
        const uint16_t* f = kTriangles[t];
        const float fx0 = kFaceNormals[t][0] / 127.0f, fy = kFaceNormals[t][1] / 127.0f, fz0 = kFaceNormals[t][2] / 127.0f;
        const float fn[3] = {fx0 * ca + fz0 * sa, fy, -fx0 * sa + fz0 * ca};
        float d[3];
        for (int r = 0; r < 3; ++r) d[r] = cam.axis[r][0] * fn[0] + cam.axis[r][1] * fn[1] + cam.axis[r][2] * fn[2];
        const float cx = s.view[f[0]][0] + s.view[f[1]][0] + s.view[f[2]][0], cy = s.view[f[0]][1] + s.view[f[1]][1] + s.view[f[2]][1],
                    cz = s.view[f[0]][2] + s.view[f[1]][2] + s.view[f[2]][2];
        if (d[0] * cx + d[1] * cy + d[2] * cz >= 0.0f) continue;   // looks away from the camera
        s.items[n].depth = cz;
        s.items[n].tri = t;
        ++n;
    }
    std::sort(s.items, s.items + n, [](const Scratch::Item& a, const Scratch::Item& b) { return a.depth > b.depth; });
    const int m = n < cap ? n : cap;
    for (int i = 0; i < m; ++i) {
        const uint16_t* f = kTriangles[s.items[i].tri];
        ScreenTri& o = out[i];
        for (int c = 0; c < 3; ++c) { o.x[c] = s.sx[f[c]]; o.y[c] = s.sy[f[c]]; o.color[c] = s.color[f[c]]; }
        o.depth = s.items[i].depth;
    }
    return m;
}

// The Marker's turn at this moment: one turn in kTurnMs, every drop at its own phase.
inline float Angle(uint32_t nowMs, const float pos[3]) {
    const float phase = std::fmod(std::fabs(pos[0] * 1.7f + pos[2] * 2.3f), 6.2831853f);
    return static_cast<float>(nowMs % static_cast<uint32_t>(kTurnMs)) / kTurnMs * 6.2831853f + phase;
}

}  // namespace coop_marker_model
