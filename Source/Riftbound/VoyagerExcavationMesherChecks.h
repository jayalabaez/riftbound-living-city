#pragma once
// The checks for VoyagerExcavationMesher.h (D-048 A1, S2), as plain C++20 with no Unreal types
// so that both the host harness (Scripts/ExcavationMesherHarness) and the automation test
// Riftbound.Voyager.Excavation.Mesher run the same code. The report type supplies
// Check(ok, name, detail) and Pass(name, detail).
#include "VoyagerExcavationMesher.h"
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace VoyagerMesherChecks
{
using namespace VoyagerMesher;

struct FDensityField
{
    FLattice L;
    double Step = 28.0;                 // cm per lattice cell
    std::vector<double> P, D;
    std::function<double(double, double, double)> Density;
    std::array<double, 3> Origin{0, 0, 0};
    void Build()
    {
        P.assign(L.Samples() * 3, 0.0); D.assign(L.Samples(), 0.0);
        for (int32_t k = -1; k <= L.NZ + 1; ++k)
            for (int32_t j = -1; j <= L.NY + 1; ++j)
                for (int32_t i = -1; i <= L.NX + 1; ++i)
                {
                    const size_t n = L.Index(i, j, k);
                    const double x = Origin[0] + i * Step, y = Origin[1] + j * Step, z = Origin[2] + k * Step;
                    P[n * 3] = x; P[n * 3 + 1] = y; P[n * 3 + 2] = z; D[n] = Density(x, y, z);
                }
    }
};
inline double SphereUnion(const std::vector<std::array<double, 4>>& spheres, double x, double y, double z)
{
    // Solid inside any sphere: density = max over spheres of (r - dist).
    double best = -1e9;
    for (const auto& s : spheres)
    {
        const double d = std::sqrt((x - s[0]) * (x - s[0]) + (y - s[1]) * (y - s[1]) + (z - s[2]) * (z - s[2]));
        best = std::max(best, s[3] - d);
    }
    return best;
}
inline uint64_t Quantize(const double* p)
{
    // 0.001 cm cells over a 2^20 cm range per axis.
    const int64_t x = int64_t(std::llround(p[0] * 1000.0)), y = int64_t(std::llround(p[1] * 1000.0)), z = int64_t(std::llround(p[2] * 1000.0));
    uint64_t h = 1469598103934665603ull;
    for (const int64_t v : {x, y, z}) { h ^= uint64_t(v); h *= 1099511628211ull; }
    return h;
}
inline uint64_t Fnv(const void* data, size_t len)
{
    uint64_t h = 1469598103934665603ull;
    const unsigned char* p = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < len; ++i) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}
inline uint64_t MeshDigest(const FChunkMesh& m)
{
    uint64_t h = Fnv(m.Positions.data(), m.Positions.size() * sizeof(double));
    h ^= Fnv(m.Normals.data(), m.Normals.size() * sizeof(float)) * 31;
    h ^= Fnv(m.UVs.data(), m.UVs.size() * sizeof(float)) * 37;
    h ^= Fnv(m.Indices.data(), m.Indices.size() * sizeof(uint32_t)) * 41;
    return h;
}

/** Runs every check against Report R; returns the number of failed checks. */
template <class Report>
int RunMesherChecks(Report& R)
{
    int failures = 0;
    auto Check = [&](bool ok, const char* name, const std::string& detail = std::string()) { if (!ok) ++failures; R.Check(ok, name, detail); };
    auto Pass = [&](const char* name, const std::string& detail = std::string()) { R.Pass(name, detail); };
    // ---- table: every face pairing depends on its four corners only, and both cubes sharing a face agree.
    {
        int inconsistent = 0;
        for (int32_t config = 0; config < 256; ++config)
            for (int32_t axis = 0; axis < 3; ++axis)
            {
                // Our face (axis, 1) is the neighbour's face (axis, 0): copy our high-side corners
                // onto its low side and randomise its other corners.
                for (int32_t other = 0; other < 16; ++other)
                {
                    uint8_t neighbour = 0;
                    int32_t bit = 0;
                    for (int32_t corner = 0; corner < 8; ++corner)
                    {
                        if (((corner >> axis) & 1) == 0)
                        {
                            const int32_t ours = corner | (1 << axis);
                            if ((config >> ours) & 1) neighbour |= uint8_t(1 << corner);
                        }
                        else if ((other >> bit++) & 1) neighbour |= uint8_t(1 << corner);
                    }
                    std::array<std::array<int32_t, 2>, 2> a{}, b{};
                    const int32_t na = FacePairs(uint8_t(config), axis, 1, a), nb = FacePairs(neighbour, axis, 0, b);
                    // Edges on the shared face have different ids in the two cubes; map ours to theirs by corner bits.
                    auto mirror = [&](int32_t e)
                    {
                        const int32_t ea = EdgeAxis(e);
                        const int32_t c0 = EdgeCorner(e, 0) & ~(1 << axis);
                        for (int32_t f = 0; f < 12; ++f) if (EdgeAxis(f) == ea && EdgeCorner(f, 0) == c0) return f;
                        return -1;
                    };
                    std::set<std::pair<int32_t, int32_t>> sa, sb;
                    for (int32_t p = 0; p < na; ++p) sa.insert({std::min(mirror(a[size_t(p)][0]), mirror(a[size_t(p)][1])), std::max(mirror(a[size_t(p)][0]), mirror(a[size_t(p)][1]))});
                    for (int32_t p = 0; p < nb; ++p) sb.insert({std::min(b[size_t(p)][0], b[size_t(p)][1]), std::max(b[size_t(p)][0], b[size_t(p)][1])});
                    if (sa != sb) ++inconsistent;
                }
            }
        Check(inconsistent == 0, "MC_TABLE_FACE_CONSISTENT", std::to_string(inconsistent) + " inconsistent face pairings");
        if (inconsistent == 0) Pass("MC_TABLE_FACE_CONSISTENT", "256 cases x 3 axes x 16 neighbours");
    }
    // ---- table: every case's triangles close into loops over its crossing edges, and each crossing edge is used.
    {
        int bad = 0, triangles = 0, maxTriangles = 0;
        for (int32_t config = 0; config < 256; ++config)
        {
            const FCase& entry = Table()[size_t(config)];
            triangles += entry.TriangleCount; maxTriangles = std::max<int>(maxTriangles, entry.TriangleCount);
            std::map<std::pair<int, int>, int> directed;
            std::set<int> used;
            for (int32_t t = 0; t < entry.TriangleCount; ++t)
                for (int32_t v = 0; v < 3; ++v)
                {
                    const int a = entry.Edges[size_t(t) * 3 + size_t(v)], b = entry.Edges[size_t(t) * 3 + size_t((v + 1) % 3)];
                    ++directed[{a, b}]; used.insert(a);
                }
            // Boundary edges: directed edges without their reverse. Each vertex must have equal in and out degree.
            std::map<int, int> in, out;
            for (const auto& [e, n] : directed)
            {
                const int reverse = directed.count({e.second, e.first}) ? directed.at({e.second, e.first}) : 0;
                if (n > reverse) { out[e.first] += n - reverse; in[e.second] += n - reverse; }
            }
            bool closed = true;
            for (const auto& [v, n] : out) if (in[v] != n) closed = false;
            for (const auto& [v, n] : in) if (out[v] != n) closed = false;
            int crossing = 0;
            for (int32_t e = 0; e < 12; ++e) if (Crossing(uint8_t(config), e)) { ++crossing; if (!used.count(e)) closed = false; }
            if (crossing > 0 && entry.TriangleCount == 0) closed = false;
            if (!closed) ++bad;
        }
        Check(bad == 0, "MC_LOOPS_CLOSED", std::to_string(bad) + " open cases");
        if (bad == 0) Pass("MC_LOOPS_CLOSED", std::to_string(triangles) + " triangles over 256 cases, at most " + std::to_string(maxTriangles) + " per cell");
    }
    // ---- a closed field of spheres across 2x2x2 chunks is edge-manifold once welded by position.
    {
        std::vector<std::array<double, 4>> spheres;
        uint64_t seed = 0x9E3779B97F4A7C15ull;
        auto rnd = [&]() { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return double(seed % 100000) / 100000.0; };
        // Every sphere lies strictly inside the 2x2x2 block (0 to 1,792 cm per axis): a sphere
        // clipped by the block's outer wall would leave open edges there that are not the mesher's.
        for (int n = 0; n < 24; ++n) spheres.push_back({300 + rnd() * 1150, 300 + rnd() * 1150, 300 + rnd() * 1150, 60 + rnd() * 220});
        std::map<std::pair<uint64_t, uint64_t>, int> edges;
        int triangles = 0, vertices = 0;
        for (int cz = 0; cz < 2; ++cz) for (int cy = 0; cy < 2; ++cy) for (int cx = 0; cx < 2; ++cx)
        {
            FDensityField f; f.L = FLattice{32, 32, 32}; f.Step = 28.0; f.Origin = {cx * 32 * 28.0, cy * 32 * 28.0, cz * 32 * 28.0};
            f.Density = [&](double x, double y, double z) { return SphereUnion(spheres, x, y, z); };
            f.Build();
            FChunkMesh m; MeshChunk(f.L, f.P, f.D, 0, 32, 0, 32, 0, 32, m);
            triangles += int(m.TriangleCount()); vertices += int(m.VertexCount());
            for (size_t t = 0; t < m.TriangleCount(); ++t)
            {
                uint64_t q[3];
                for (int v = 0; v < 3; ++v) q[v] = Quantize(&m.Positions[size_t(m.Indices[t * 3 + size_t(v)]) * 3]);
                // Two vertices closer than the quantum collapse to one key; such a triangle has no
                // edges of its own at this resolution, and its outer edges pair with each other.
                if (q[0] == q[1] || q[1] == q[2] || q[0] == q[2]) continue;
                for (int v = 0; v < 3; ++v) ++edges[{q[v], q[(v + 1) % 3]}];
            }
        }
        int open = 0, doubled = 0;
        for (const auto& [e, n] : edges)
        {
            const auto reverse = edges.find({e.second, e.first});
            if (n != 1 || reverse == edges.end() || reverse->second != 1) { if (n > 1) ++doubled; else ++open; }
        }
        Check(open == 0 && doubled == 0, "CLOSED_FIELD_EDGE_MANIFOLD", "open=" + std::to_string(open) + " doubled=" + std::to_string(doubled));
        if (open == 0 && doubled == 0) Pass("CLOSED_FIELD_EDGE_MANIFOLD", std::to_string(triangles) + " triangles, " + std::to_string(vertices) + " vertices over 8 chunks");
    }
    // ---- a heightfield's wall vertices lie on the lattice polyline, and its triangles face air.
    {
        FDensityField f; f.L = FLattice{32, 32, 32}; f.Step = 28.0;
        auto surface = [](double x, double y) { return 400.0 + 120.0 * std::sin(x / 210.0) + 90.0 * std::cos(y / 170.0); };
        f.Density = [&](double x, double y, double z) { return surface(x, y) - z; };
        f.Build();
        FChunkMesh m; MeshChunk(f.L, f.P, f.D, 0, 32, 0, 32, 0, 32, m);
        double worst = 0; int wallVertices = 0;
        for (size_t v = 0; v < m.VertexCount(); ++v)
        {
            const double x = m.Positions[v * 3], y = m.Positions[v * 3 + 1], z = m.Positions[v * 3 + 2];
            const bool onWall = std::fabs(x) < 1e-9 || std::fabs(x - 32 * 28.0) < 1e-9 || std::fabs(y) < 1e-9 || std::fabs(y - 32 * 28.0) < 1e-9;
            if (!onWall) continue;
            ++wallVertices;
            // A wall vertex sits on a radial lattice edge (its x and y are lattice corners) or on a
            // lateral edge along the wall; on a radial edge the crossing is exact.
            const bool lateralCorner = std::fabs(std::remainder(x, 28.0)) < 1e-9 && std::fabs(std::remainder(y, 28.0)) < 1e-9;
            if (lateralCorner) worst = std::max(worst, std::fabs(z - surface(x, y)));
        }
        Check(worst <= 0.01, "ANALYTIC_WALL_EQUALS_LATTICE_POLYLINE", "worst=" + std::to_string(worst) + " cm");
        if (worst <= 0.01) Pass("ANALYTIC_WALL_EQUALS_LATTICE_POLYLINE", std::to_string(wallVertices) + " wall vertices, worst " + std::to_string(worst) + " cm");
        int wrong = 0, degenerate = 0;
        for (size_t t = 0; t < m.TriangleCount(); ++t)
        {
            const uint32_t a = m.Indices[t * 3], b = m.Indices[t * 3 + 1], c = m.Indices[t * 3 + 2];
            if (a == b || b == c || a == c) { ++degenerate; continue; }
            const double* pa = &m.Positions[size_t(a) * 3]; const double* pb = &m.Positions[size_t(b) * 3]; const double* pc = &m.Positions[size_t(c) * 3];
            // Unreal front normal.
            const double ux = pc[0] - pa[0], uy = pc[1] - pa[1], uz = pc[2] - pa[2], vx = pb[0] - pa[0], vy = pb[1] - pa[1], vz = pb[2] - pa[2];
            const double nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
            if (nx * nx + ny * ny + nz * nz < 1e-8) { ++degenerate; continue; }
            // Air is where density decreases: -grad D = (-dS/dx, -dS/dy, +1) up.
            const double cx = (pa[0] + pb[0] + pc[0]) / 3, cy = (pa[1] + pb[1] + pc[1]) / 3;
            const double gx = (surface(cx + .5, cy) - surface(cx - .5, cy)), gy = (surface(cx, cy + .5) - surface(cx, cy - .5));
            const double ax = -gx, ay = -gy, az = 1.0;
            if (nx * ax + ny * ay + nz * az <= 0) ++wrong;
        }
        Check(wrong == 0, "WINDING_FACES_AIR", std::to_string(wrong) + " triangles face rock");
        if (wrong == 0) Pass("WINDING_FACES_AIR", std::to_string(m.TriangleCount()) + " heightfield triangles");
        Check(degenerate == 0, "NO_DEGENERATE_TRIANGLES", std::to_string(degenerate));
        if (degenerate == 0) Pass("NO_DEGENERATE_TRIANGLES");
        // Normals point up on the heightfield, within the lattice's sampling.
        int down = 0;
        for (size_t v = 0; v < m.VertexCount(); ++v) if (m.Normals[v * 3 + 2] <= 0.3f) ++down;
        Check(down == 0, "NORMALS_FACE_AIR", std::to_string(down) + " normals not upward");
        if (down == 0) Pass("NORMALS_FACE_AIR");
    }
    // ---- two chunks side by side share their boundary bitwise.
    {
        auto density = [](double x, double y, double z) { return 380.0 + 100.0 * std::sin(x / 150.0) * std::cos(y / 120.0) - z + 40.0 * std::sin(z / 90.0); };
        FDensityField a, b; a.L = b.L = FLattice{32, 32, 32}; a.Step = b.Step = 28.0; a.Origin = {0, 0, 0}; b.Origin = {32 * 28.0, 0, 0};
        a.Density = density; b.Density = density; a.Build(); b.Build();
        FChunkMesh ma, mb; MeshChunk(a.L, a.P, a.D, 0, 32, 0, 32, 0, 32, ma); MeshChunk(b.L, b.P, b.D, 0, 32, 0, 32, 0, 32, mb);
        std::set<uint64_t> wallA, wallB;
        for (size_t v = 0; v < ma.VertexCount(); ++v) if (ma.Positions[v * 3] == 32 * 28.0) wallA.insert(Quantize(&ma.Positions[v * 3]));
        for (size_t v = 0; v < mb.VertexCount(); ++v) if (mb.Positions[v * 3] == 32 * 28.0) wallB.insert(Quantize(&mb.Positions[v * 3]));
        Check(!wallA.empty() && wallA == wallB, "ADJACENT_CHUNKS_SHARE_BOUNDARY", "a=" + std::to_string(wallA.size()) + " b=" + std::to_string(wallB.size()));
        if (!wallA.empty() && wallA == wallB) Pass("ADJACENT_CHUNKS_SHARE_BOUNDARY", std::to_string(wallA.size()) + " shared wall vertices");
        // Bitwise determinism: the same input meshed again, and the pair in the other order.
        FChunkMesh ma2, mb2; MeshChunk(b.L, b.P, b.D, 0, 32, 0, 32, 0, 32, mb2); MeshChunk(a.L, a.P, a.D, 0, 32, 0, 32, 0, 32, ma2);
        const bool same = MeshDigest(ma) == MeshDigest(ma2) && MeshDigest(mb) == MeshDigest(mb2) && ma.Positions == ma2.Positions && ma.Indices == ma2.Indices;
        Check(same, "BITWISE_DETERMINISTIC");
        if (same) Pass("BITWISE_DETERMINISTIC");
    }
    // ---- wall seals cover the mask and its dilation, skip open air, and clip to the surface.
    {
        const int W = 32, H = 8;
        std::vector<uint8_t> mask(W * H, 0), above((W + 1) * (H + 1), 0);
        std::vector<double> corners((W + 1) * (H + 1) * 3), surface((W + 1) * 3);
        for (int k = 0; k <= H; ++k) for (int i = 0; i <= W; ++i)
        {
            const size_t c = size_t(k * (W + 1) + i);
            corners[c * 3] = i * 28.0; corners[c * 3 + 1] = 0; corners[c * 3 + 2] = k * 28.0;
            above[c] = k * 28.0 > 120.0 + i * 2.0 ? 1 : 0;
        }
        for (int i = 0; i <= W; ++i) { surface[size_t(i) * 3] = i * 28.0; surface[size_t(i) * 3 + 1] = 0; surface[size_t(i) * 3 + 2] = 120.0 + i * 2.0; }
        mask[2 * W + 10] = 1; mask[3 * W + 11] = 1; mask[7 * W + 30] = 1; // the last is fully above the surface
        FSealMesh seal; BuildWallSeal(W, H, mask, corners, surface, above, seal);
        // Expected sealed cells: the dilation of the two low cells (the high one is open air).
        std::set<std::pair<int, int>> expected;
        for (const auto [i, k] : {std::pair{10, 2}, std::pair{11, 3}})
            for (const auto [di, dk] : {std::pair{0, 0}, std::pair{1, 0}, std::pair{-1, 0}, std::pair{0, 1}, std::pair{0, -1}})
                expected.insert({i + di, k + dk});
        const size_t quads = seal.TriangleCount() / 4;
        bool clipped = true;
        for (size_t v = 0; v < seal.Positions.size() / 3; ++v)
        {
            const double x = seal.Positions[v * 3], z = seal.Positions[v * 3 + 2];
            if (z > 120.0 + x / 28.0 * 2.0 + 1e-6) clipped = false;
        }
        Check(quads == expected.size(), "SEAL_COVERS_MASK", "quads=" + std::to_string(quads) + " expected=" + std::to_string(expected.size()));
        Check(clipped, "SEAL_CLIPS_TO_SURFACE");
        if (quads == expected.size() && clipped) Pass("SEAL_COVERS_MASK", std::to_string(quads) + " double-wound quads, clipped to the surface");
    }
    // ---- triangle counts and timing for the shapes A1 produces, and octant parts.
    {
        struct FShape { const char* Name; std::function<double(double, double, double)> Density; };
        const double S = 28.0, L = 32 * S;
        const std::vector<FShape> shapes = {
            {"flat", [&](double, double, double z) { return L * .5 - z; }},
            {"crater", [&](double x, double y, double z) { const double ground = L * .5 - z; const double r = std::sqrt((x - L / 2) * (x - L / 2) + (y - L / 2) * (y - L / 2) + (z - L * .5) * (z - L * .5)); return std::min(ground, r - 300.0); }},
            {"tunnel", [&](double, double y, double z) { const double ground = L * .8 - z; const double r = std::sqrt((y - L / 2) * (y - L / 2) + (z - L * .3) * (z - L * .3)); return std::min(ground, r - 110.0); }},
            {"shaft", [&](double x, double y, double z) { const double ground = L * .95 - z; const double r = std::sqrt((x - L / 2) * (x - L / 2) + (y - L / 2) * (y - L / 2)); return std::min(ground, r - 110.0); }},
        };
        for (const FShape& shape : shapes)
        {
            FDensityField f; f.L = FLattice{32, 32, 32}; f.Step = S; f.Density = shape.Density; f.Build();
            const auto started = std::chrono::steady_clock::now();
            FChunkMesh m; MeshChunk(f.L, f.P, f.D, 0, 32, 0, 32, 0, 32, m);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
            std::vector<FChunkMesh> parts; MeshChunkParts(f.L, f.P, f.D, 2000, parts);
            size_t partTriangles = 0; for (const auto& p : parts) partTriangles += p.TriangleCount();
            Check(m.TriangleCount() > 0, "TRIANGLE_COUNT", shape.Name);
            Check(partTriangles >= m.TriangleCount() * 9 / 10 && partTriangles <= m.TriangleCount() * 11 / 10 + 8, "OCTANT_PARTS_KEEP_TRIANGLES", std::string(shape.Name) + " whole=" + std::to_string(m.TriangleCount()) + " parts=" + std::to_string(partTriangles));
            Pass("TRIANGLE_COUNTS_FLAT_CRATER_TUNNEL_SHAFT", std::string(shape.Name) + ": " + std::to_string(m.TriangleCount()) + " triangles, " + std::to_string(m.VertexCount()) + " vertices, " + std::to_string(ms) + " ms, " + std::to_string(parts.size()) + " parts at 2,000");
        }
    }
    return failures;
}
} // namespace VoyagerMesherChecks
