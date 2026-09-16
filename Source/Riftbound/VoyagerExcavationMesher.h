#pragma once
// Face-consistent marching cubes for excavation chunks (D-048 A1, S2). Plain C++20 with no
// Unreal types, so Scripts/ExcavationMesherHarness compiles and tests it in seconds.
//
// The lattice is the terrain patch's own: NX x NY lateral cells by NZ radial layers, with corner
// samples on (NX+1)(NY+1)(NZ+1) points plus a one-sample apron on every side for normals. The
// host supplies each corner's world position and density (positive = solid). Triangles face
// air, which in Unreal's winding means the front normal is cross(v2 - v0, v1 - v0).
//
// Watertightness by construction: every cube face pairs its edge crossings from the face's four
// corners alone, an ambiguous face keeps solid corners connected, and every vertex lies on a
// lattice edge at t = D0 / (D0 - D1) from the lower-index corner, so the two cubes sharing an
// edge or a face produce the same doubles and the same segments.
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <unordered_map>
#include <vector>

namespace VoyagerMesher
{
struct FLattice
{
    int32_t NX = 32, NY = 32, NZ = 32;
    int32_t Width() const { return NX + 3; }
    int32_t Depth() const { return NY + 3; }
    int32_t Height() const { return NZ + 3; }
    size_t Samples() const { return size_t(Width()) * size_t(Depth()) * size_t(Height()); }
    /** Corner (i, j, k) with i in [-1, NX+1], j in [-1, NY+1], k in [-1, NZ+1]. */
    size_t Index(int32_t i, int32_t j, int32_t k) const
    {
        return (size_t(k + 1) * size_t(Depth()) + size_t(j + 1)) * size_t(Width()) + size_t(i + 1);
    }
};

// ---------------------------------------------------------------- cube topology
// Corner c has bits (x, y, z) = (c & 1, (c >> 1) & 1, (c >> 2) & 1). Edge e = axis * 4 + sub runs
// along its axis from the corner with that bit clear; sub holds the other two bits in axis order.
inline int32_t EdgeAxis(int32_t e) { return e / 4; }
inline int32_t EdgeCorner(int32_t e, int32_t end)
{
    const int32_t axis = e / 4, sub = e % 4;
    int32_t bits[3] = {0, 0, 0};
    int32_t other = 0;
    for (int32_t a = 0; a < 3; ++a)
    {
        if (a == axis) { bits[a] = end; continue; }
        bits[a] = (sub >> other) & 1; ++other;
    }
    return bits[0] | (bits[1] << 1) | (bits[2] << 2);
}
/** The four edges lying in face (axis, side): edges of the other two axes whose corners have bit axis == side. */
inline std::array<int32_t, 4> FaceEdges(int32_t axis, int32_t side)
{
    std::array<int32_t, 4> out{};
    int32_t n = 0;
    for (int32_t e = 0; e < 12; ++e)
    {
        if (EdgeAxis(e) == axis) continue;
        const int32_t c = EdgeCorner(e, 0);
        if (((c >> axis) & 1) == side) out[size_t(n++)] = e;
    }
    return out;
}
inline bool Crossing(uint8_t config, int32_t e)
{
    return ((config >> EdgeCorner(e, 0)) & 1) != ((config >> EdgeCorner(e, 1)) & 1);
}
/** The face's segment pairing: pairs of crossing edges, from the face's four corners alone. An
 * ambiguous face (two solid corners on a diagonal) pairs the two edges around each air corner,
 * keeping the solid corners connected through the cube. Returns the pair count (0, 1 or 2). */
inline int32_t FacePairs(uint8_t config, int32_t axis, int32_t side, std::array<std::array<int32_t, 2>, 2>& pairs)
{
    const std::array<int32_t, 4> edges = FaceEdges(axis, side);
    int32_t crossing[4], n = 0;
    for (const int32_t e : edges) if (Crossing(config, e)) crossing[n++] = e;
    if (n == 2) { pairs[0] = {crossing[0], crossing[1]}; return 1; }
    if (n != 4) return 0;
    // Four crossings: pair around each air corner of the face.
    int32_t p = 0;
    for (int32_t c = 0; c < 8 && p < 2; ++c)
    {
        if (((c >> axis) & 1) != side || ((config >> c) & 1)) continue; // not on the face, or solid
        std::array<int32_t, 2> pair{-1, -1};
        int32_t k = 0;
        for (const int32_t e : edges) if (EdgeCorner(e, 0) == c || EdgeCorner(e, 1) == c) pair[size_t(k++)] = e;
        pairs[size_t(p++)] = pair;
    }
    return p;
}

// ---------------------------------------------------------------- table
struct FCase
{
    uint8_t TriangleCount = 0;
    std::array<uint8_t, 36> Edges{}; // triangles as edge triples, up to 12
};
inline std::array<double, 3> EdgeMidpoint(int32_t e)
{
    const int32_t a = EdgeCorner(e, 0), b = EdgeCorner(e, 1);
    return {((a & 1) + (b & 1)) * .5, (((a >> 1) & 1) + ((b >> 1) & 1)) * .5, (((a >> 2) & 1) + ((b >> 2) & 1)) * .5};
}
inline FCase BuildCase(uint8_t config)
{
    FCase result;
    // Each crossing edge belongs to two faces, so it gets two partners: a loop.
    int32_t partner[12][2];
    for (auto& p : partner) { p[0] = -1; p[1] = -1; }
    auto link = [&](int32_t a, int32_t b)
    {
        auto add = [&](int32_t from, int32_t to) { if (partner[from][0] < 0) partner[from][0] = to; else partner[from][1] = to; };
        add(a, b); add(b, a);
    };
    for (int32_t axis = 0; axis < 3; ++axis)
        for (int32_t side = 0; side < 2; ++side)
        {
            std::array<std::array<int32_t, 2>, 2> pairs{};
            const int32_t n = FacePairs(config, axis, side, pairs);
            for (int32_t p = 0; p < n; ++p) link(pairs[size_t(p)][0], pairs[size_t(p)][1]);
        }
    bool visited[12] = {};
    for (int32_t start = 0; start < 12; ++start)
    {
        if (!Crossing(config, start) || visited[start]) continue;
        // Walk the loop.
        int32_t loop[12], count = 0, prev = -1, at = start;
        while (count < 12)
        {
            loop[count++] = at; visited[at] = true;
            const int32_t next = partner[at][0] != prev ? partner[at][0] : partner[at][1];
            if (next < 0 || next == start) break;
            prev = at; at = next;
            if (visited[at]) break;
        }
        if (count < 3) continue;
        // Orient so the Unreal front normal, cross(v2 - v0, v1 - v0), points to air. The Newell
        // normal of the loop points the other way for that winding, so reverse when it agrees
        // with the direction from solid corners to air corners.
        std::array<double, 3> newell{0, 0, 0}, toAir{0, 0, 0};
        for (int32_t n = 0; n < count; ++n)
        {
            const std::array<double, 3> p = EdgeMidpoint(loop[n]), q = EdgeMidpoint(loop[(n + 1) % count]);
            newell[0] += (p[1] - q[1]) * (p[2] + q[2]);
            newell[1] += (p[2] - q[2]) * (p[0] + q[0]);
            newell[2] += (p[0] - q[0]) * (p[1] + q[1]);
            const int32_t a = EdgeCorner(loop[n], 0), b = EdgeCorner(loop[n], 1);
            const int32_t solid = ((config >> a) & 1) ? a : b, air = solid == a ? b : a;
            toAir[0] += double(air & 1) - double(solid & 1);
            toAir[1] += double((air >> 1) & 1) - double((solid >> 1) & 1);
            toAir[2] += double((air >> 2) & 1) - double((solid >> 2) & 1);
        }
        const double dot = newell[0] * toAir[0] + newell[1] * toAir[1] + newell[2] * toAir[2];
        if (dot > 0) for (int32_t n = 0; n < count / 2; ++n) { const int32_t t = loop[n]; loop[n] = loop[count - 1 - n]; loop[count - 1 - n] = t; }
        for (int32_t n = 1; n + 1 < count && result.TriangleCount < 12; ++n)
        {
            result.Edges[size_t(result.TriangleCount) * 3 + 0] = uint8_t(loop[0]);
            result.Edges[size_t(result.TriangleCount) * 3 + 1] = uint8_t(loop[n]);
            result.Edges[size_t(result.TriangleCount) * 3 + 2] = uint8_t(loop[n + 1]);
            ++result.TriangleCount;
        }
    }
    return result;
}
inline const std::array<FCase, 256>& Table()
{
    static const std::array<FCase, 256> table = []
    {
        std::array<FCase, 256> t{};
        for (int32_t c = 0; c < 256; ++c) t[size_t(c)] = BuildCase(uint8_t(c));
        return t;
    }();
    return table;
}

// ---------------------------------------------------------------- chunk meshing
struct FChunkMesh
{
    std::vector<double> Positions;   // 3 per vertex, world centimetres
    std::vector<float> Normals;      // 3 per vertex
    std::vector<float> UVs;          // 2 per vertex
    std::vector<uint32_t> Indices;   // triangles, front faces air
    size_t VertexCount() const { return Positions.size() / 3; }
    size_t TriangleCount() const { return Indices.size() / 3; }
};
namespace Detail
{
    inline uint64_t EdgeKey(const FLattice& L, int32_t i, int32_t j, int32_t k, int32_t axis)
    {
        return uint64_t(L.Index(i, j, k)) * 3ull + uint64_t(axis);
    }
    inline void Corner(int32_t i, int32_t j, int32_t k, int32_t c, int32_t& ci, int32_t& cj, int32_t& ck)
    {
        ci = i + (c & 1); cj = j + ((c >> 1) & 1); ck = k + ((c >> 2) & 1);
    }
    /** Density gradient at a corner from central differences, expressed in world space. */
    inline std::array<double, 3> Gradient(const FLattice& L, std::span<const double> P, std::span<const double> D, int32_t i, int32_t j, int32_t k)
    {
        std::array<double, 3> g{0, 0, 0};
        const int32_t lo[3] = {i - 1, j - 1, k - 1}, hi[3] = {i + 1, j + 1, k + 1};
        for (int32_t a = 0; a < 3; ++a)
        {
            const size_t A = L.Index(a == 0 ? lo[0] : i, a == 1 ? lo[1] : j, a == 2 ? lo[2] : k);
            const size_t B = L.Index(a == 0 ? hi[0] : i, a == 1 ? hi[1] : j, a == 2 ? hi[2] : k);
            const double dx = P[B * 3] - P[A * 3], dy = P[B * 3 + 1] - P[A * 3 + 1], dz = P[B * 3 + 2] - P[A * 3 + 2];
            const double len2 = dx * dx + dy * dy + dz * dz;
            if (len2 <= 0) continue;
            const double slope = (D[B] - D[A]) / len2;
            g[0] += slope * dx; g[1] += slope * dy; g[2] += slope * dz;
        }
        return g;
    }
}
/** Meshes the cells [I0, I1) x [J0, J1) x [K0, K1). Positions and Density hold L.Samples() entries
 * (3 doubles per position). With bAttributes false only positions and indices are produced, the
 * dedicated server's need. Exactly degenerate triangles are dropped; slivers are kept. */
inline void MeshChunk(const FLattice& L, std::span<const double> P, std::span<const double> D,
    int32_t I0, int32_t I1, int32_t J0, int32_t J1, int32_t K0, int32_t K1, FChunkMesh& Out, bool bAttributes = true)
{
    Out = FChunkMesh();
    if (P.size() < L.Samples() * 3 || D.size() < L.Samples()) return;
    const std::array<FCase, 256>& table = Table();
    std::unordered_map<uint64_t, uint32_t> welded;
    welded.reserve(size_t((I1 - I0 + 1) * (J1 - J0 + 1) * (K1 - K0 + 1)) * 2);
    auto vertexOn = [&](int32_t i, int32_t j, int32_t k, int32_t e) -> uint32_t
    {
        // The edge's lower-index corner in lattice coordinates.
        int32_t ai, aj, ak; Detail::Corner(i, j, k, EdgeCorner(e, 0), ai, aj, ak);
        const int32_t axis = EdgeAxis(e);
        const uint64_t key = Detail::EdgeKey(L, ai, aj, ak, axis);
        if (const auto found = welded.find(key); found != welded.end()) return found->second;
        const int32_t bi = ai + (axis == 0), bj = aj + (axis == 1), bk = ak + (axis == 2);
        const size_t A = L.Index(ai, aj, ak), B = L.Index(bi, bj, bk);
        const double d0 = D[A], d1 = D[B];
        double t = d0 / (d0 - d1);
        if (!(t >= 0)) t = 0; if (t > 1) t = 1;
        const uint32_t index = uint32_t(Out.VertexCount());
        for (int32_t c = 0; c < 3; ++c) Out.Positions.push_back(P[A * 3 + size_t(c)] + t * (P[B * 3 + size_t(c)] - P[A * 3 + size_t(c)]));
        if (bAttributes)
        {
            const std::array<double, 3> g0 = Detail::Gradient(L, P, D, ai, aj, ak), g1 = Detail::Gradient(L, P, D, bi, bj, bk);
            double n[3];
            for (int32_t c = 0; c < 3; ++c) n[c] = -(g0[size_t(c)] + t * (g1[size_t(c)] - g0[size_t(c)]));
            const double len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (len > 0) for (double& v : n) v /= len; else { n[0] = 0; n[1] = 0; n[2] = 1; }
            for (double v : n) Out.Normals.push_back(float(v));
            Out.UVs.push_back(float((double(ai) + (axis == 0 ? t : 0.0)) / double(L.NX)));
            Out.UVs.push_back(float((double(aj) + (axis == 1 ? t : 0.0)) / double(L.NY)));
        }
        welded.emplace(key, index);
        return index;
    };
    for (int32_t k = K0; k < K1; ++k)
        for (int32_t j = J0; j < J1; ++j)
            for (int32_t i = I0; i < I1; ++i)
            {
                uint8_t config = 0;
                for (int32_t c = 0; c < 8; ++c)
                {
                    int32_t ci, cj, ck; Detail::Corner(i, j, k, c, ci, cj, ck);
                    if (D[L.Index(ci, cj, ck)] > 0) config |= uint8_t(1 << c);
                }
                const FCase& cse = table[config];
                for (int32_t t = 0; t < cse.TriangleCount; ++t)
                {
                    const uint32_t a = vertexOn(i, j, k, cse.Edges[size_t(t) * 3]);
                    const uint32_t b = vertexOn(i, j, k, cse.Edges[size_t(t) * 3 + 1]);
                    const uint32_t c = vertexOn(i, j, k, cse.Edges[size_t(t) * 3 + 2]);
                    if (a == b || b == c || a == c) continue;
                    // Only an exactly degenerate triangle is dropped. A sliver a few microns wide
                    // is kept: dropping it would leave its three edges unpaired and open the mesh,
                    // and a hole matters more to collision than a sliver does to the cooker.
                    const double* pa = &Out.Positions[size_t(a) * 3]; const double* pb = &Out.Positions[size_t(b) * 3]; const double* pc = &Out.Positions[size_t(c) * 3];
                    const double ux = pb[0] - pa[0], uy = pb[1] - pa[1], uz = pb[2] - pa[2], vx = pc[0] - pa[0], vy = pc[1] - pa[1], vz = pc[2] - pa[2];
                    const double cx = uy * vz - uz * vy, cy = uz * vx - ux * vz, cz = ux * vy - uy * vx;
                    if (cx == 0 && cy == 0 && cz == 0) continue;
                    Out.Indices.push_back(a); Out.Indices.push_back(b); Out.Indices.push_back(c);
                }
            }
}
/** Meshes a whole lattice, splitting into up to eight octant parts when one part would exceed
 * MaxTriangles, so no single component upload is unbounded. */
inline void MeshChunkParts(const FLattice& L, std::span<const double> P, std::span<const double> D, int32_t MaxTriangles,
    std::vector<FChunkMesh>& Parts, bool bAttributes = true)
{
    Parts.clear();
    FChunkMesh whole;
    MeshChunk(L, P, D, 0, L.NX, 0, L.NY, 0, L.NZ, whole, bAttributes);
    if (whole.TriangleCount() == 0) return;
    if (MaxTriangles <= 0 || int32_t(whole.TriangleCount()) <= MaxTriangles) { Parts.push_back(std::move(whole)); return; }
    const int32_t hx = L.NX / 2, hy = L.NY / 2, hz = L.NZ / 2;
    for (int32_t o = 0; o < 8; ++o)
    {
        FChunkMesh part;
        MeshChunk(L, P, D, (o & 1) ? hx : 0, (o & 1) ? L.NX : hx, (o & 2) ? hy : 0, (o & 2) ? L.NY : hy, (o & 4) ? hz : 0, (o & 4) ? L.NZ : hz, part, bAttributes);
        if (part.TriangleCount() > 0) Parts.push_back(std::move(part));
    }
}

// ---------------------------------------------------------------- wall seals
struct FSealMesh
{
    std::vector<double> Positions;
    std::vector<uint32_t> Indices;
    size_t TriangleCount() const { return Indices.size() / 3; }
};
/** A seal over a wall of W lateral cells by H layers. Mask[k * W + i] flags the cells to close;
 * the flagged set is dilated by one cell. Corners[(k * (W + 1) + i) * 3] are the wall's corner
 * positions, SurfaceCorners[i * 3] the surface point above lateral corner i, and Above marks
 * corners lying above the surface. A cell wholly above the surface is open air: it is skipped
 * and, when flagged, seals nothing around it either. A straddling cell's high corners are
 * clipped down to the surface. Quads are double-wound so the seal blocks from both sides. */
inline void BuildWallSeal(int32_t W, int32_t H, std::span<const uint8_t> Mask, std::span<const double> Corners,
    std::span<const double> SurfaceCorners, std::span<const uint8_t> Above, FSealMesh& Out)
{
    Out = FSealMesh();
    if (W <= 0 || H <= 0 || Mask.size() < size_t(W * H) || Corners.size() < size_t((W + 1) * (H + 1)) * 3 ||
        SurfaceCorners.size() < size_t(W + 1) * 3 || Above.size() < size_t((W + 1) * (H + 1))) return;
    auto openAir = [&](int32_t i, int32_t k)
    {
        const size_t c00 = size_t(k * (W + 1) + i), c01 = size_t((k + 1) * (W + 1) + i);
        return Above[c00] && Above[c00 + 1] && Above[c01] && Above[c01 + 1];
    };
    std::vector<uint8_t> flagged(size_t(W * H), 0);
    for (int32_t k = 0; k < H; ++k)
        for (int32_t i = 0; i < W; ++i)
        {
            if (!Mask[size_t(k * W + i)] || openAir(i, k)) continue;
            for (int32_t dk = -1; dk <= 1; ++dk)
                for (int32_t di = -1; di <= 1; ++di)
                {
                    if (dk != 0 && di != 0) continue;
                    const int32_t ni = i + di, nk = k + dk;
                    if (ni < 0 || ni >= W || nk < 0 || nk >= H) continue;
                    flagged[size_t(nk * W + ni)] = 1;
                }
        }
    auto corner = [&](int32_t i, int32_t k, double* out)
    {
        const size_t c = size_t(k * (W + 1) + i);
        if (Above[c]) { std::memcpy(out, &SurfaceCorners[size_t(i) * 3], 3 * sizeof(double)); return; }
        std::memcpy(out, &Corners[c * 3], 3 * sizeof(double));
    };
    for (int32_t k = 0; k < H; ++k)
        for (int32_t i = 0; i < W; ++i)
        {
            if (!flagged[size_t(k * W + i)] || openAir(i, k)) continue;
            const uint32_t base = uint32_t(Out.Positions.size() / 3);
            double p[4][3];
            corner(i, k, p[0]); corner(i + 1, k, p[1]); corner(i + 1, k + 1, p[2]); corner(i, k + 1, p[3]);
            for (const double* v : {p[0], p[1], p[2], p[3]}) { Out.Positions.push_back(v[0]); Out.Positions.push_back(v[1]); Out.Positions.push_back(v[2]); }
            for (const uint32_t t : {base + 0, base + 1, base + 2, base + 0, base + 2, base + 3, base + 2, base + 1, base + 0, base + 3, base + 2, base + 0})
                Out.Indices.push_back(t);
        }
}
} // namespace VoyagerMesher
