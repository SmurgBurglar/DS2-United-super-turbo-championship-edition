// Dead Space 2 United by Richard Hafer.
// The power-up beacon's Marker: src/coop_marker_model.h (and the mesh it draws).
#include "../src/coop_marker_model.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <memory>

using namespace coop_marker_model;

// A camera at (0, 1.2, -5) looking along +z (rows: x left, y up, z ahead), 90 degrees wide.
static coop_marks::Camera Ahead(float back = 5.0f) {
    coop_marks::Camera c{};
    c.axis[0][0] = -1.0f; c.axis[1][1] = 1.0f; c.axis[2][2] = 1.0f;
    c.pos[0] = 0.0f; c.pos[1] = 1.2f; c.pos[2] = -back;
    c.tanX = 1.0f; c.tanY = 0.5625f;
    return c;
}

static void Mesh() {
    using namespace marker_mesh;
    assert(kVertexCount > 500 && kTriangleCount > 1000 && kTriangleCount <= 8000);
    int minY = 1 << 20, maxY = -(1 << 20), maxXZ = 0;
    for (int i = 0; i < kVertexCount; ++i) {
        minY = std::min<int>(minY, kPositions[i][1]); maxY = std::max<int>(maxY, kPositions[i][1]);
        maxXZ = std::max(maxXZ, std::max(std::abs(int(kPositions[i][0])), std::abs(int(kPositions[i][2]))));
        const float n = std::sqrt(float(kVertexNormals[i][0] * kVertexNormals[i][0] + kVertexNormals[i][1] * kVertexNormals[i][1] +
                                        kVertexNormals[i][2] * kVertexNormals[i][2]));
        assert(n > 100.0f && n < 140.0f);
    }
    // standing on the floor, a full height tall, slender (as tall as about three times its width)
    assert(minY >= 0 && minY < 400 && maxY > 31500 && maxY <= 32000);
    assert(maxXZ > 4000 && maxXZ < 12000);
    // every index is a vertex; the outward normals point away from the centre line on the whole
    int outward = 0;
    for (int t = 0; t < kTriangleCount; ++t) {
        for (int c = 0; c < 3; ++c) assert(kTriangles[t][c] < kVertexCount);
        const uint16_t* f = kTriangles[t];
        const float cx = float(kPositions[f[0]][0] + kPositions[f[1]][0] + kPositions[f[2]][0]);
        const float cz = float(kPositions[f[0]][2] + kPositions[f[1]][2] + kPositions[f[2]][2]);
        if (cx * kFaceNormals[t][0] + cz * kFaceNormals[t][2] > 0.0f) ++outward;
    }
    assert(outward > kTriangleCount * 3 / 4);
    std::printf("mesh ok (%d vertices, %d triangles, %d%% facing out)\n", kVertexCount, kTriangleCount, outward * 100 / kTriangleCount);
}

static void Drawing() {
    auto s = std::make_unique<Scratch>();
    auto out = std::make_unique<ScreenTri[]>(kMaxTriangles);
    const coop_marks::Camera cam = Ahead();
    const float foot[3] = {0.0f, 0.0f, 0.0f};
    const int n = Build(cam, foot, 1.9f, 0.4f, 0xFF46F06Au, 0.8f, 1920.0f, 1080.0f, *s, out.get(), kMaxTriangles);
    // about half the faces look away
    assert(n > marker_mesh::kTriangleCount / 4 && n < marker_mesh::kTriangleCount * 3 / 4);
    float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
    bool tinted = false;
    for (int i = 0; i < n; ++i) {
        if (i) assert(out[i].depth <= out[i - 1].depth);   // far first
        for (int c = 0; c < 3; ++c) {
            minX = std::min(minX, out[i].x[c]); maxX = std::max(maxX, out[i].x[c]);
            minY = std::min(minY, out[i].y[c]); maxY = std::max(maxY, out[i].y[c]);
            assert((out[i].color[c] >> 24) == 204);          // the Marker's opacity
            const uint32_t r = (out[i].color[c] >> 16) & 255, g = (out[i].color[c] >> 8) & 255;
            if (g > r + 40) tinted = true;                   // the green rim
        }
    }
    assert(tinted);
    // centred on the screen, 1.9 m tall at 5 m: 1.9 / 5 / 0.5625 of half the screen's height
    const float expect = 1.9f / 5.0f / 0.5625f * 540.0f;
    assert(std::fabs((maxY - minY) - expect) < expect * 0.08f);
    assert(std::fabs((minX + maxX) * 0.5f - 960.0f) < 40.0f && maxX - minX < expect * 0.6f);
    // the foot on the floor: below the middle of the screen (the camera stands 1.2 m up)
    assert(maxY > 540.0f && minY < 540.0f);
    // turned half a turn it still draws, from the other side
    assert(Build(cam, foot, 1.9f, 0.4f + 3.14159f, 0xFF46F06Au, 1.0f, 1920.0f, 1080.0f, *s, out.get(), kMaxTriangles) > 0);
    // behind the camera, or standing in it: nothing
    const float behind[3] = {0.0f, 0.0f, -10.0f}, inside[3] = {0.0f, 0.0f, -5.0f};
    assert(Build(cam, behind, 1.9f, 0.0f, 0xFF46F06Au, 1.0f, 1920.0f, 1080.0f, *s, out.get(), kMaxTriangles) == 0);
    assert(Build(cam, inside, 1.9f, 0.0f, 0xFF46F06Au, 1.0f, 1920.0f, 1080.0f, *s, out.get(), kMaxTriangles) == 0);
    // a small cap keeps the nearest faces' order and stops there
    assert(Build(cam, foot, 1.9f, 0.4f, 0xFF46F06Au, 1.0f, 1920.0f, 1080.0f, *s, out.get(), 10) == 10);
    // rubbish in, nothing out
    assert(Build(cam, foot, 0.0f, 0.0f, 0xFF46F06Au, 1.0f, 1920.0f, 1080.0f, *s, out.get(), kMaxTriangles) == 0);
    assert(Build(cam, foot, 1.9f, 0.0f, 0xFF46F06Au, 1.0f, 0.0f, 1080.0f, *s, out.get(), kMaxTriangles) == 0);
    // the turn: within a circle, different for different drops
    const float a[3] = {1, 0, 2}, b[3] = {4, 0, -3};
    assert(Angle(0, a) != Angle(0, b) && Angle(1000, a) >= 0.0f && Angle(1000, a) < 12.6f);
    std::printf("drawing ok (%d of %d faces toward the camera, %.0f px tall)\n", n, marker_mesh::kTriangleCount, maxY - minY);
}

int main() {
    Mesh();
    Drawing();
    std::printf("marker model tests passed\n");
    return 0;
}
