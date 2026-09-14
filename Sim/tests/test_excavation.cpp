#include "TestFramework.h"
#include "livingcity/core/Rng.h"
#include "livingcity/world/Excavation.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>
using namespace lc;

namespace {
constexpr i32 R = 60000000;
constexpr i32 Planet = 1;

// Face 0's centre cell of planet 1. At radii below R it spans y and z in [0, about 14,600).
ExcavationCell EmptyCell() {
    ExcavationCell cell;
    const bool found = ExcavationCellOf(Planet, R - 10000, 5000, 5000, cell.key);
    LC_ASSERT(found);
    return cell;
}
std::span<const ExcavationPrimitive> Live(const ExcavationCell& cell) {
    return {cell.primitives.data(), static_cast<std::size_t>(cell.count)};
}
ExcavationCutResult Dig(ExcavationCell& cell, i32 x, i32 y, i32 z, i32 radius, ExcavationKind kind,
    i32 surface = R, const ExcavationLimits& limits = {}) {
    return ApplyExcavationCut(cell, Live(cell), R, limits, ExcavationCut{x, y, z, radius, surface, kind}, ExcavationUnprotected{});
}
bool Changed(const ExcavationCutResult& result) {
    return result.outcome == ExcavationOutcome::Applied || result.outcome == ExcavationOutcome::Extended;
}
// A cut inside the fixture cell, at most maxDepth below the datum.
ExcavationCut RandomCut(SplitMix64& rng, i32 maxDepth, i32 minRadius, i32 maxRadius, u64 tunnelEvery) {
    ExcavationCut cut;
    cut.x = R - static_cast<i32>(rng.Next() % static_cast<u64>(maxDepth));
    cut.y = 600 + static_cast<i32>(rng.Next() % 13000);
    cut.z = 600 + static_cast<i32>(rng.Next() % 13000);
    cut.radiusCm = minRadius + static_cast<i32>(rng.Next() % static_cast<u64>(maxRadius - minRadius + 1));
    cut.surfaceRadiusCm = R;
    cut.kind = rng.Next() % tunnelEvery == 0 ? ExcavationKind::Tunnel : ExcavationKind::Crater;
    return cut;
}
// Points strictly inside p: five stations along its segment, each with six axis offsets.
template <class Visit>
void InteriorSamples(const ExcavationPrimitive& p, const Visit& visit) {
    const i64 reach = i64(p.radiusCm) - 2;
    for (i64 station = 0; station <= 4; ++station) {
        const i64 x = p.ax + i64(p.dx) * station / 4, y = p.ay + i64(p.dy) * station / 4, z = p.az + i64(p.dz) * station / 4;
        visit(x, y, z);
        visit(x + reach, y, z); visit(x - reach, y, z);
        visit(x, y + reach, z); visit(x, y - reach, z);
        visit(x, y, z + reach); visit(x, y, z - reach);
    }
}
bool StillCarved(const ExcavationPrimitive& p, const ExcavationCell& cell) {
    bool carved = true;
    InteriorSamples(p, [&](i64 x, i64 y, i64 z) {
        carved = carved && ExcavationCarved(Live(cell), static_cast<i32>(x), static_cast<i32>(y), static_cast<i32>(z));
    });
    return carved;
}
// Every primitive of before that after no longer stores verbatim is still carved by after.
bool NeverRestores(const ExcavationCell& before, const ExcavationCell& after) {
    for (i32 slot = 0; slot < before.count; ++slot) {
        const ExcavationPrimitive& p = ExcavationSlot(before, slot);
        if (slot < after.count && ExcavationSlot(after, slot) == p) continue;
        bool kept = false;
        for (i32 other = 0; other < after.count && !kept; ++other) kept = ExcavationSlot(after, other) == p;
        if (!kept && !StillCarved(p, after)) return false;
    }
    return true;
}
} // namespace

// ------------------------------------------------------------------ addressing and geometry
LC_TEST(excavation_cell_of_known_answers) {
    constexpr u32 none = 0xFFFFFFFFu;
    const auto cell = [](i32 planet, i32 x, i32 y, i32 z) {
        u32 key = 0;
        return ExcavationCellOf(planet, x, y, z, key) ? key : none;
    };
    constexpr i32 half = R / 2;
    // Face centres, and one point in each face's frame with every sign of U and V.
    LC_CHECK_EQ(cell(0, R, 0, 0), ExcavationCellKey(0, 0, 4096, 4096));
    LC_CHECK_EQ(cell(0, -R, 0, 0), ExcavationCellKey(0, 1, 4096, 4096));
    LC_CHECK_EQ(cell(0, 0, R, 0), ExcavationCellKey(0, 2, 4096, 4096));
    LC_CHECK_EQ(cell(0, 0, -R, 0), ExcavationCellKey(0, 3, 4096, 4096));
    LC_CHECK_EQ(cell(0, 0, 0, R), ExcavationCellKey(0, 4, 4096, 4096));
    LC_CHECK_EQ(cell(0, 0, 0, -R), ExcavationCellKey(0, 5, 4096, 4096));
    LC_CHECK_EQ(cell(2, R, half, -half), ExcavationCellKey(2, 0, 6144, 2048));
    LC_CHECK_EQ(cell(2, -R, half, -half), ExcavationCellKey(2, 1, 2048, 2048));
    LC_CHECK_EQ(cell(2, half, R, -half), ExcavationCellKey(2, 2, 2048, 2048));
    LC_CHECK_EQ(cell(2, half, -R, -half), ExcavationCellKey(2, 3, 6144, 2048));
    LC_CHECK_EQ(cell(2, half, -half, R), ExcavationCellKey(2, 4, 6144, 2048));
    LC_CHECK_EQ(cell(2, half, -half, -R), ExcavationCellKey(2, 5, 6144, 6144));
    // Cube edges and corners follow DominantFace's tie order; U = 1 falls in the last cell.
    LC_CHECK_EQ(cell(0, R, R, 0), ExcavationCellKey(0, 0, 8191, 4096));
    LC_CHECK_EQ(cell(0, R, -R, 0), ExcavationCellKey(0, 0, 0, 4096));
    LC_CHECK_EQ(cell(0, -R, R, 0), ExcavationCellKey(0, 1, 0, 4096));
    LC_CHECK_EQ(cell(0, 0, R, R), ExcavationCellKey(0, 2, 4096, 8191));
    LC_CHECK_EQ(cell(0, 0, -R, -R), ExcavationCellKey(0, 3, 4096, 0));
    LC_CHECK_EQ(cell(0, R, 0, -R), ExcavationCellKey(0, 0, 4096, 0));
    LC_CHECK_EQ(cell(0, R, R, R), ExcavationCellKey(0, 0, 8191, 8191));
    LC_CHECK_EQ(cell(0, -R, -R, -R), ExcavationCellKey(0, 1, 8191, 0));
    LC_CHECK_EQ(cell(0, -R, R, -R), ExcavationCellKey(0, 1, 0, 0));
    // Cell boundaries are exact.
    LC_CHECK_EQ(cell(3, 4096, 0, 0), ExcavationCellKey(3, 0, 4096, 4096));
    LC_CHECK_EQ(cell(3, 4096, 1, 0), ExcavationCellKey(3, 0, 4097, 4096));
    LC_CHECK_EQ(cell(3, 4096, -1, 0), ExcavationCellKey(3, 0, 4095, 4096));
    LC_CHECK_EQ(cell(3, 4096, 4095, -4096), ExcavationCellKey(3, 0, 8191, 0));
    LC_CHECK_EQ(cell(3, 4096, 4096, 4097), ExcavationCellKey(3, 4, 8191, 8191));
    LC_CHECK_EQ(cell(7, 1, 0, 0), ExcavationCellKey(7, 0, 4096, 4096));
    LC_CHECK_EQ(cell(7, 0, 0, -1), ExcavationCellKey(7, 5, 4096, 4096));
    // The integer extremes neither overflow nor leave the face.
    LC_CHECK_EQ(cell(4, INT32_MIN, INT32_MAX, 0), ExcavationCellKey(4, 1, 0, 4096));
    LC_CHECK_EQ(cell(4, INT32_MAX, INT32_MIN, INT32_MIN), ExcavationCellKey(4, 3, 8191, 0));
    // No cell for the origin or for planets outside the key.
    LC_CHECK_EQ(cell(0, 0, 0, 0), none);
    LC_CHECK_EQ(cell(-1, R, 0, 0), none);
    LC_CHECK_EQ(cell(ExcavationMaxPlanets, R, 0, 0), none);
    const u32 key = ExcavationCellKey(6, 5, 8191, 123);
    LC_CHECK_EQ(ExcavationKeyPlanet(key), 6);
    LC_CHECK_EQ(ExcavationKeyFace(key), 5);
    LC_CHECK_EQ(ExcavationKeyX(key), 8191);
    LC_CHECK_EQ(ExcavationKeyY(key), 123);
    LC_CHECK(ValidExcavationKey(key));
    LC_CHECK(!ValidExcavationKey(ExcavationCellKey(6, 6, 0, 0)));
}
LC_TEST(excavation_cell_centres_round_trip_all_faces) {
    SplitMix64 rng(0xCE11u);
    constexpr std::array<i32, 8> fixed{0, 1, 2047, 4095, 4096, 6000, 8190, 8191};
    constexpr i64 scale = 7324; // d = 59,998,208 cm
    u32 checked = 0;
    for (i32 face = 0; face < 6; ++face) {
        for (i32 n = 0; n < 264; ++n) {
            const i32 cellX = n < 64 ? fixed[static_cast<std::size_t>(n / 8)] : static_cast<i32>(rng.Next() % 8192);
            const i32 cellY = n < 64 ? fixed[static_cast<std::size_t>(n % 8)] : static_cast<i32>(rng.Next() % 8192);
            const i32 planet = static_cast<i32>(rng.Next() % 8);
            const auto place = [face](i64 d, i64 a, i64 b, std::array<i32, 3>& p) {
                i64 x = 0, y = 0, z = 0;
                switch (face) {
                case 0: x = d; y = a; z = b; break;
                case 1: x = -d; y = -a; z = b; break;
                case 2: y = d; x = -a; z = b; break;
                case 3: y = -d; x = a; z = b; break;
                case 4: z = d; x = a; y = b; break;
                default: z = -d; x = a; y = -b; break;
                }
                p = {static_cast<i32>(x), static_cast<i32>(y), static_cast<i32>(z)};
            };
            const i64 d = 8192 * scale;
            std::array<i32, 3> p{};
            // The integer cell centre maps back to its own cell.
            place(d, (2 * i64(cellX) + 1 - 8192) * scale, (2 * i64(cellY) + 1 - 8192) * scale, p);
            u32 key = 0;
            LC_CHECK(ExcavationCellOf(planet, p[0], p[1], p[2], key));
            LC_CHECK_EQ(key, ExcavationCellKey(planet, face, cellX, cellY));
            // The cell's lower U edge belongs to it; one centimetre below belongs to the previous cell.
            if (cellX > 0) {
                place(d, (2 * i64(cellX) - 8192) * scale, 0, p);
                LC_CHECK(ExcavationCellOf(planet, p[0], p[1], p[2], key));
                LC_CHECK_EQ(ExcavationKeyX(key), cellX);
                place(d, (2 * i64(cellX) - 8192) * scale - 1, 0, p);
                LC_CHECK(ExcavationCellOf(planet, p[0], p[1], p[2], key));
                LC_CHECK_EQ(ExcavationKeyX(key), cellX - 1);
                LC_CHECK_EQ(ExcavationKeyFace(key), face);
            }
            ++checked;
        }
    }
    LC_CHECK_EQ(checked, 6u * 264u);
}
LC_TEST(excavation_capsule_inside_exact) {
    ExcavationPrimitive sphere;
    sphere.ax = R - 5000; sphere.ay = 5000; sphere.az = 5000; sphere.radiusCm = 300;
    LC_CHECK(ExcavationInside(sphere, R - 4700, 5000, 5000));
    LC_CHECK(!ExcavationInside(sphere, R - 4699, 5000, 5000));
    LC_CHECK(ExcavationInside(sphere, R - 4820, 5240, 5000));
    LC_CHECK(!ExcavationInside(sphere, R - 4820, 5241, 5000));
    // The largest record capsule (|d| = 16,000, r = 6,000) at 900 km, on an axis and at a cube corner.
    for (const std::array<i32, 3>& base : {std::array<i32, 3>{89980000, 0, 0}, std::array<i32, 3>{51950000, 51950000, 51950000}}) {
        ExcavationPrimitive p;
        p.ax = base[0]; p.ay = base[1]; p.az = base[2];
        p.dx = 9600; p.dy = 12800; p.radiusCm = 6000; p.kind = ExcavationKind::Tunnel;
        const auto at = [&](i32 ox, i32 oy, i32 oz) { return ExcavationInside(p, base[0] + ox, base[1] + oy, base[2] + oz); };
        LC_CHECK(at(0, 0, 0));
        LC_CHECK(at(9600, 12800, 0));
        LC_CHECK(at(-3600, -4800, 0));      // anchor cap, exactly 6,000 cm
        LC_CHECK(!at(-3601, -4800, 0));
        LC_CHECK(at(13200, 17600, 0));      // far cap, exactly 6,000 cm
        LC_CHECK(!at(13201, 17600, 0));
        LC_CHECK(at(0, 10000, 0));          // cylinder side at the midpoint, exactly 6,000 cm
        LC_CHECK(!at(0, 10001, 0));
        LC_CHECK(at(4800, 6400, 6000));
        LC_CHECK(!at(4800, 6400, 6001));
        LC_CHECK(!at(-6001, 0, 0));         // rejected by the box
        LC_CHECK(!at(15601, 0, 0));
        LC_CHECK(!ExcavationInside(p, INT32_MAX, INT32_MIN, INT32_MAX));
        // Primitives beyond the record limits carve nothing.
        ExcavationPrimitive wide = p; wide.radiusCm = 6001;
        LC_CHECK(!ExcavationInside(wide, base[0], base[1], base[2]));
        ExcavationPrimitive longer = p; longer.dz = 1;
        LC_CHECK(!ExcavationInside(longer, base[0], base[1], base[2]));
    }
    const std::array<ExcavationPrimitive, 1> one{sphere};
    LC_CHECK(ExcavationCarved(one, R - 5000, 5000, 5000));
    LC_CHECK(!ExcavationCarved({}, R - 5000, 5000, 5000));
}

// ------------------------------------------------------------------ cut rules
LC_TEST(excavation_cut_in_air_is_no_change) {
    ExcavationCell cell = EmptyCell();
    const ExcavationCell before = cell;
    const ExcavationCutResult high = Dig(cell, R + 3000, 5000, 5000, 500, ExcavationKind::Crater);
    LC_CHECK(high.outcome == ExcavationOutcome::NoSolid);
    LC_CHECK_EQ(high.removedSolidCm3, 0);
    LC_CHECK_EQ(static_cast<i32>(high.writes.slots[0]), -1);
    LC_CHECK(cell == before);
    // Over a valley floor 300 m below the datum, 200 m below the datum is still air.
    const ExcavationCutResult valley = Dig(cell, R - 20000, 5000, 5000, 500, ExcavationKind::Crater, R - 30000);
    LC_CHECK(valley.outcome == ExcavationOutcome::NoSolid);
    LC_CHECK(cell == before);
    // A burst whose reach passes one metre below the ground takes that metre.
    const ExcavationCutResult grazing = Dig(cell, R + 400, 5000, 5000, 500, ExcavationKind::Crater);
    LC_CHECK(grazing.outcome == ExcavationOutcome::Applied);
    LC_CHECK(grazing.removedSolidCm3 > 0);
    LC_CHECK_EQ(cell.count, 1);
}
LC_TEST(excavation_repeated_cut_is_no_solid) {
    ExcavationCell cell = EmptyCell();
    LC_CHECK(Dig(cell, R - 3000, 6000, 6000, 300, ExcavationKind::Crater).outcome == ExcavationOutcome::Applied);
    const ExcavationCell once = cell;
    const u64 digest = ExcavationCellDigest(cell);
    LC_CHECK(Dig(cell, R - 3000, 6000, 6000, 300, ExcavationKind::Crater).outcome == ExcavationOutcome::NoSolid);
    LC_CHECK(Dig(cell, R - 3100, 6050, 5950, 120, ExcavationKind::Crater).outcome == ExcavationOutcome::NoSolid);
    // A tool cut into an existing void neither appends nor chains.
    LC_CHECK(Dig(cell, R - 3000, 6000, 6000, 110, ExcavationKind::Tunnel).outcome == ExcavationOutcome::NoSolid);
    LC_CHECK(cell == once);
    LC_CHECK_EQ(ExcavationCellDigest(cell), digest);
}
LC_TEST(excavation_floor_and_depth_limit_clamp_then_refuse) {
    ExcavationCell cell = EmptyCell();
    // The default limit is 400 m below the local surface: a 2 m cut 399 m down shrinks to 99 cm.
    const ExcavationCutResult deep = Dig(cell, R - 39900, 0, 0, 200, ExcavationKind::Crater);
    LC_CHECK(deep.outcome == ExcavationOutcome::Applied);
    LC_CHECK_EQ(deep.radiusCm, 99);
    LC_CHECK_EQ(ExcavationLowestRadiusCm(cell.primitives[0]), i64(R) - 40000 + 1);
    const ExcavationCell kept = cell;
    const ExcavationCutResult tooDeep = Dig(cell, R - 39980, 0, 0, 200, ExcavationKind::Crater);
    LC_CHECK(tooDeep.outcome == ExcavationOutcome::TooDeep);
    LC_CHECK(cell == kept);
    // In a valley 2 km down with the deepest limit, the cut floor at R - 2.9 km binds instead.
    ExcavationLimits deepest;
    deepest.maxDepthBelowSurfaceCm = ExcavationCutFloorDepthCm;
    const ExcavationCutResult floor = Dig(cell, R - 289900, 0, 0, 200, ExcavationKind::Crater, R - 200000, deepest);
    LC_CHECK(floor.outcome == ExcavationOutcome::Applied);
    LC_CHECK_EQ(floor.radiusCm, 99);
    LC_CHECK_EQ(ExcavationLowestRadiusCm(cell.primitives[1]), i64(R) - ExcavationCutFloorDepthCm + 1);
    const ExcavationCell floored = cell;
    LC_CHECK(Dig(cell, R - 289990, 0, 0, 200, ExcavationKind::Crater, R - 200000, deepest).outcome == ExcavationOutcome::BelowFloor);
    LC_CHECK(Dig(cell, R - 300000, 0, 0, 2000, ExcavationKind::Crater, R - 200000, deepest).outcome == ExcavationOutcome::BelowFloor);
    // Invalid commands and commands for another cell change nothing.
    const auto outcome = [&](i32 planetRadius, const ExcavationLimits& limits, const ExcavationCut& cut) {
        return ApplyExcavationCut(cell, Live(cell), planetRadius, limits, cut, ExcavationUnprotected{}).outcome;
    };
    const ExcavationCut good{R - 3000, 5000, 5000, 100, R, ExcavationKind::Crater};
    ExcavationCut bad = good; bad.radiusCm = ExcavationMinRadiusCm - 1;
    LC_CHECK(outcome(R, {}, bad) == ExcavationOutcome::Invalid);
    bad = good; bad.radiusCm = ExcavationMaxCutRadiusCm + 1;
    LC_CHECK(outcome(R, {}, bad) == ExcavationOutcome::Invalid);
    bad = good; bad.surfaceRadiusCm = R + ExcavationMaxAboveDatumCm + 1;
    LC_CHECK(outcome(R, {}, bad) == ExcavationOutcome::Invalid);
    bad = good; bad.kind = ExcavationKind::Merged;
    LC_CHECK(outcome(R, {}, bad) == ExcavationOutcome::Invalid);
    bad = good; bad.x = 0; bad.y = 0; bad.z = 0;
    LC_CHECK(outcome(R, {}, bad) == ExcavationOutcome::Invalid);
    ExcavationLimits shallow; shallow.maxDepthBelowSurfaceCm = 999;
    LC_CHECK(outcome(R, shallow, good) == ExcavationOutcome::Invalid);
    LC_CHECK(outcome(R + 1, {}, good) == ExcavationOutcome::Invalid);
    bad = good; bad.y = -10;
    LC_CHECK(outcome(R, {}, bad) == ExcavationOutcome::WrongCell);
    LC_CHECK(cell == floored);
}

// ------------------------------------------------------------------ chaining
LC_TEST(excavation_colinear_tool_line_chains) {
    ExcavationCell cell = EmptyCell();
    for (i32 k = 0; k < 31; ++k) {
        const ExcavationCutResult result = Dig(cell, R - 5000, 1000 + 55 * k, 1000, 110, ExcavationKind::Tunnel);
        const ExcavationOutcome expected = k == 0 || k == 30 ? ExcavationOutcome::Applied : ExcavationOutcome::Extended;
        LC_CHECK(result.outcome == expected);
        LC_CHECK(result.removedSolidCm3 > 0);
    }
    // The 31st centre is 1,650 cm from the anchor, beyond the 1,600 cm chain length.
    LC_CHECK_EQ(cell.count, 2);
    const ExcavationPrimitive& tunnel = cell.primitives[0];
    LC_CHECK(tunnel.ax == R - 5000 && tunnel.ay == 1000 && tunnel.az == 1000);
    LC_CHECK(tunnel.dx == 0 && tunnel.dy == 1595 && tunnel.dz == 0);
    LC_CHECK_EQ(static_cast<i32>(tunnel.radiusCm), 110);
    LC_CHECK(tunnel.kind == ExcavationKind::Tunnel);
    LC_CHECK(cell.primitives[1].ay == 2650 && cell.primitives[1].dy == 0);
    for (i32 k = 0; k < 31; ++k) LC_CHECK(ExcavationCarved(Live(cell), R - 5000, 1000 + 55 * k, 1000));
}
// Chaining grows a capsule by its tail's deviation, rounded up, within a 12 cm budget, so +-5 cm
// jitter ends a capsule every three or four cuts. Across 4,000 seeds these 36 cuts made 7-13
// primitives (mode 10): at least 2.7 times fewer than one sphere per cut. The plan's estimate of
// eight or fewer did not hold.
LC_TEST(excavation_jittered_tool_line_stays_small) {
    ExcavationCell cell = EmptyCell();
    SplitMix64 rng(0x0D16u);
    std::vector<std::array<i32, 3>> centres;
    const auto jitter = [&rng] { return static_cast<i32>(rng.Next() % 11) - 5; };
    for (i32 k = 0; k < 36; ++k) {
        const i32 x = R - 5000 + jitter();
        const i32 y = 1000 + 55 * k + jitter();
        const i32 z = 1000 + jitter();
        const ExcavationCutResult result = Dig(cell, x, y, z, 110, ExcavationKind::Tunnel);
        LC_CHECK(Changed(result) || result.outcome == ExcavationOutcome::NoSolid);
        centres.push_back({x, y, z});
    }
    LC_CHECK(cell.count <= 13);
    for (i32 slot = 0; slot < cell.count; ++slot) LC_CHECK(ExcavationSlot(cell, slot).radiusCm <= 110 + ExcavationChainGrowthCm);
    for (const std::array<i32, 3>& c : centres) LC_CHECK(ExcavationCarved(Live(cell), c[0], c[1], c[2]));
}
LC_TEST(excavation_chain_never_restores) {
    ExcavationCell cell = EmptyCell();
    SplitMix64 rng(0x3A1Cu);
    i64 x = R - 3000, y = 7000, z = 7000;
    u32 extended = 0, applied = 0;
    for (i32 step = 0; step < 400; ++step) {
        x = std::clamp<i64>(x + static_cast<i64>(rng.Next() % 121) - 60, R - 30000, R - 1000);
        y = std::clamp<i64>(y + static_cast<i64>(rng.Next() % 121) - 60, 1000, 13000);
        z = std::clamp<i64>(z + static_cast<i64>(rng.Next() % 121) - 60, 1000, 13000);
        const i32 radius = rng.Next() % 4 == 0 ? 25 + static_cast<i32>(rng.Next() % 200) : 110;
        const ExcavationKind kind = rng.Next() % 5 == 0 ? ExcavationKind::Crater : ExcavationKind::Tunnel;
        const ExcavationCell before = cell;
        const ExcavationCutResult result = Dig(cell, static_cast<i32>(x), static_cast<i32>(y), static_cast<i32>(z), radius, kind);
        extended += result.outcome == ExcavationOutcome::Extended ? 1u : 0u;
        applied += result.outcome == ExcavationOutcome::Applied ? 1u : 0u;
        LC_CHECK(NeverRestores(before, cell));
        if (Changed(result)) LC_CHECK(ExcavationCarved(Live(cell), static_cast<i32>(x), static_cast<i32>(y), static_cast<i32>(z)));
    }
    LC_CHECK(extended > 50);
    LC_CHECK(applied > 0);
    LC_CHECK(ValidExcavationCell(R, cell));
}

// ------------------------------------------------------------------ merging
LC_TEST(excavation_full_cell_merge_never_restores) {
    ExcavationCell cell = EmptyCell();
    SplitMix64 rng(0xF0110u);
    std::vector<ExcavationPrimitive> cuts;
    u32 merges = 0, refused = 0;
    for (i32 n = 0; n < ExcavationMaxPrimitives + 1000; ++n) {
        const ExcavationCut cut = RandomCut(rng, 38000, 25, 440, 4);
        const ExcavationCell before = cell;
        const ExcavationCutResult result = ApplyExcavationCut(cell, Live(cell), R, ExcavationLimits{}, cut, ExcavationUnprotected{});
        refused += result.outcome == ExcavationOutcome::Saturated || result.outcome == ExcavationOutcome::Invalid ||
            result.outcome == ExcavationOutcome::WrongCell ? 1u : 0u;
        merges += result.outcome == ExcavationOutcome::Applied && before.count == ExcavationMaxPrimitives ? 1u : 0u;
        LC_CHECK(NeverRestores(before, cell));
        if (!Changed(result)) continue;
        ExcavationPrimitive sphere;
        sphere.ax = cut.x; sphere.ay = cut.y; sphere.az = cut.z;
        sphere.radiusCm = static_cast<u16>(result.radiusCm);
        cuts.push_back(sphere);
    }
    LC_CHECK_EQ(refused, 0u);
    LC_CHECK(merges > 100);
    LC_CHECK(ValidExcavationCell(R, cell));
    // Everything any accepted cut ever carved is still carved.
    u32 lost = 0;
    for (const ExcavationPrimitive& sphere : cuts) lost += StillCarved(sphere, cell) ? 0u : 1u;
    LC_CHECK_EQ(lost, 0u);
}
LC_TEST(excavation_full_cell_never_refuses_without_protection) {
    // Wide cuts across the whole depth range grow covers towards the escalated limits.
    ExcavationCell cell = EmptyCell();
    SplitMix64 rng(0xB16u);
    u32 saturated = 0, merges = 0;
    i32 widest = 0;
    for (i32 n = 0; n < ExcavationMaxPrimitives + 1000; ++n) {
        const ExcavationCut cut = RandomCut(rng, 39000, 200, 2000, 3);
        const i32 countBefore = cell.count;
        const ExcavationCutResult result = ApplyExcavationCut(cell, Live(cell), R, ExcavationLimits{}, cut, ExcavationUnprotected{});
        saturated += result.outcome == ExcavationOutcome::Saturated ? 1u : 0u;
        merges += result.outcome == ExcavationOutcome::Applied && countBefore == ExcavationMaxPrimitives ? 1u : 0u;
    }
    for (i32 slot = 0; slot < cell.count; ++slot) widest = std::max(widest, static_cast<i32>(ExcavationSlot(cell, slot).radiusCm));
    LC_CHECK_EQ(saturated, 0u);
    LC_CHECK(merges > 0);
    LC_CHECK(widest > ExcavationMaxCutRadiusCm);
    LC_CHECK(ValidExcavationCell(R, cell));
}
// The merge rule's quality, not only its safety. Ranking pairs by box gap and taking the first
// acceptable cover grew covers to the 60 m limit and then refused cuts. Six hundred surface
// craters (sidearm, ship and charge sizes, weighted 6:3:1) in one cell force about 350 merges;
// the sampled rock the cell carves stays within 1.5 times what the craters themselves removed
// (1.39 measured with 60,000 samples).
LC_TEST(excavation_busy_cell_merges_stay_compact) {
    ExcavationCell cell = EmptyCell();
    SplitMix64 rng(0xC4A7E4u);
    std::vector<ExcavationPrimitive> craters;
    u32 saturated = 0;
    for (i32 n = 0; n < 600; ++n) {
        const u64 roll = rng.Next() % 10;
        const i32 radius = roll < 6 ? 140 : roll < 9 ? 300 : 440;
        ExcavationCut cut{R - (radius * 35 / 100 + 10), 300 + static_cast<i32>(rng.Next() % 13600),
            300 + static_cast<i32>(rng.Next() % 13600), radius, R, ExcavationKind::Crater};
        const ExcavationCutResult result = ApplyExcavationCut(cell, Live(cell), R, ExcavationLimits{}, cut, ExcavationUnprotected{});
        saturated += result.outcome == ExcavationOutcome::Saturated ? 1u : 0u;
        if (!Changed(result)) continue;
        ExcavationPrimitive sphere;
        sphere.ax = cut.x; sphere.ay = cut.y; sphere.az = cut.z; sphere.radiusCm = static_cast<u16>(result.radiusCm);
        craters.push_back(sphere);
    }
    LC_CHECK_EQ(saturated, 0u);
    LC_CHECK(craters.size() > 500u);
    i32 byCell = 0, byCraters = 0, widest = 0;
    SplitMix64 samples(99);
    for (i32 n = 0; n < 40000; ++n) {
        const i32 x = R - static_cast<i32>(samples.Next() % 701);
        const i32 y = static_cast<i32>(samples.Next() % 14200), z = static_cast<i32>(samples.Next() % 14200);
        if (ExcavationNormSq(x, y, z) >= static_cast<u64>(R) * static_cast<u64>(R)) continue;
        byCell += ExcavationCarved(Live(cell), x, y, z) ? 1 : 0;
        byCraters += ExcavationCarved(craters, x, y, z) ? 1 : 0;
    }
    for (i32 slot = 0; slot < cell.count; ++slot) widest = std::max(widest, static_cast<i32>(ExcavationSlot(cell, slot).radiusCm));
    LC_CHECK(byCraters > 0);
    LC_CHECK(i64(byCell) * 100 <= i64(byCraters) * 150);
    LC_CHECK(widest <= ExcavationMergeRadiusCm);
}
LC_TEST(excavation_merge_respects_protection_floor_and_cell) {
    {
        // Every cover of any pair would reach the protected half-space y >= 7,000.
        ExcavationCell cell = EmptyCell();
        for (i32 n = 0; n < ExcavationMaxPrimitives; ++n)
            LC_CHECK(Dig(cell, R - 2000 - 300 * (n / 16), 6960, 1000 + 700 * (n % 16), 50, ExcavationKind::Crater).outcome == ExcavationOutcome::Applied);
        const auto reachesProtected = [](const ExcavationPrimitive& p) {
            const i64 halfLength = static_cast<i64>(ExcavationIsqrt(static_cast<u64>(ExcavationLengthSq(p)))) / 2 + 1;
            return i64(p.ay) + p.dy / 2 + halfLength + p.radiusCm >= 7000;
        };
        const ExcavationCell full = cell;
        const ExcavationCut cut{R - 3000, 3000, 3000, 120, R, ExcavationKind::Crater};
        const ExcavationCutResult refused = ApplyExcavationCut(cell, Live(cell), R, ExcavationLimits{}, cut, reachesProtected);
        LC_CHECK(refused.outcome == ExcavationOutcome::Saturated);
        LC_CHECK_EQ(refused.removedSolidCm3, 0);
        LC_CHECK_EQ(static_cast<i32>(refused.writes.slots[0]), -1);
        LC_CHECK_EQ(refused.writes.countAfter, ExcavationMaxPrimitives);
        LC_CHECK(cell == full);
        LC_CHECK_EQ(ExcavationCellDigest(cell), ExcavationCellDigest(full));
        LC_CHECK(ApplyExcavationCut(cell, Live(cell), R, ExcavationLimits{}, cut, ExcavationUnprotected{}).outcome == ExcavationOutcome::Applied);
    }
    {
        // Spheres resting exactly on the record floor: every cover would reach below it.
        const auto floorCell = [](i32 lift) {
            ExcavationCell cell = EmptyCell();
            std::array<i32, ExcavationMaxFields> fields{};
            for (i32 n = 0; n < ExcavationMaxPrimitives; ++n) {
                ExcavationPrimitive p;
                p.ax = R - ExcavationRecordFloorDepthCm + 101 + lift;
                p.ay = 200 + 250 * (n / 16);
                p.az = 200 + 250 * (n % 16);
                p.radiusCm = 100;
                p.kind = ExcavationKind::Merged;
                PackExcavationPrimitive(p, &fields[static_cast<std::size_t>(n * ExcavationFieldsPerPrimitive)]);
            }
            const bool restored = RestoreExcavationCell(cell, R, cell.key, fields);
            LC_ASSERT(restored);
            return cell;
        };
        ExcavationCell resting = floorCell(0);
        LC_CHECK_EQ(ExcavationLowestRadiusCm(resting.primitives[255]) - 1, i64(R) - ExcavationRecordFloorDepthCm);
        const ExcavationCell before = resting;
        ExcavationWrites writes;
        LC_CHECK(!MergeCheapestExcavationPair(resting, R, ExcavationUnprotected{}, writes));
        LC_CHECK(resting == before);
        LC_CHECK_EQ(static_cast<i32>(writes.slots[0]), -1);
        ExcavationCell raised = floorCell(100);
        LC_CHECK(MergeCheapestExcavationPair(raised, R, ExcavationUnprotected{}, writes));
        LC_CHECK(ValidExcavationCell(R, raised));
    }
    {
        // Two long tunnels anchored just inside the cell edge y = 0. The only cover that fits
        // joins their far ends; pointing outwards, both ends lie in the neighbouring cell.
        const auto pairCell = [](i32 sign) {
            ExcavationCell cell = EmptyCell();
            ExcavationPrimitive p;
            p.ax = R - 5000; p.ay = 100; p.az = 7000;
            p.dy = static_cast<i16>(3000 * sign); p.dz = -7000;
            p.radiusCm = 100; p.kind = ExcavationKind::Tunnel;
            ExcavationPrimitive q = p;
            q.az = 7100; q.dz = 7000;
            cell.primitives[0] = p; cell.primitives[1] = q; cell.count = 2;
            return cell;
        };
        ExcavationCell outward = pairCell(-1), inward = pairCell(1);
        LC_CHECK(ValidExcavationCell(R, outward));
        LC_CHECK(ValidExcavationCell(R, inward));
        const ExcavationCell outwardBefore = outward, inwardBefore = inward;
        ExcavationWrites writes;
        LC_CHECK(!MergeCheapestExcavationPair(outward, R, ExcavationUnprotected{}, writes));
        LC_CHECK(outward == outwardBefore);
        LC_CHECK(MergeCheapestExcavationPair(inward, R, ExcavationUnprotected{}, writes));
        LC_CHECK_EQ(inward.count, 1);
        LC_CHECK(ValidExcavationCell(R, inward));
        LC_CHECK(ExcavationContains(inward.primitives[0], inwardBefore.primitives[0]));
        LC_CHECK(ExcavationContains(inward.primitives[0], inwardBefore.primitives[1]));
        LC_CHECK(inward.primitives[0].ay == 3100 && inward.primitives[0].az == 0 && inward.primitives[0].dz == 14100);
    }
}
LC_TEST(excavation_merge_writes_at_most_two_slots) {
    ExcavationCell cell = EmptyCell();
    SplitMix64 rng(0x2510u);
    u32 merges = 0;
    for (i32 round = 0; round < 120; ++round) {
        for (i32 attempt = 0; attempt < 4000 && cell.count < ExcavationMaxPrimitives; ++attempt)
            ApplyExcavationCut(cell, Live(cell), R, ExcavationLimits{}, RandomCut(rng, 30000, 25, 300, 3), ExcavationUnprotected{});
        LC_CHECK_EQ(cell.count, ExcavationMaxPrimitives);
        const ExcavationCell before = cell;
        ExcavationWrites writes;
        if (!MergeCheapestExcavationPair(cell, R, ExcavationUnprotected{}, writes)) { LC_CHECK(false); break; }
        ++merges;
        i32 noted = 0;
        for (const i16 slot : writes.slots) noted += slot >= 0 ? 1 : 0;
        LC_CHECK(noted >= 1 && noted <= 2);
        LC_CHECK_EQ(writes.countAfter, before.count - 1);
        LC_CHECK_EQ(cell.count, writes.countAfter);
        for (i32 slot = 0; slot < ExcavationMaxPrimitives; ++slot) {
            const bool written = std::find(writes.slots.begin(), writes.slots.end(), static_cast<i16>(slot)) != writes.slots.end();
            if (slot >= cell.count) LC_CHECK(ExcavationSlot(cell, slot) == ExcavationPrimitive{});
            else if (!written) LC_CHECK(ExcavationSlot(cell, slot) == ExcavationSlot(before, slot));
        }
        LC_CHECK(NeverRestores(before, cell));
    }
    LC_CHECK_EQ(merges, 120u);
}
LC_TEST(excavation_merge_tie_breaks_lowest_pair) {
    {
        // Three equal gaps between four equal spheres: the lowest pair merges.
        ExcavationCell cell = EmptyCell();
        for (i32 k = 0; k < 4; ++k)
            LC_CHECK(Dig(cell, R - 5000, 4000, 2000 + 300 * k, 100, ExcavationKind::Crater).outcome == ExcavationOutcome::Applied);
        const ExcavationCell before = cell;
        ExcavationWrites writes;
        LC_CHECK(MergeCheapestExcavationPair(cell, R, ExcavationUnprotected{}, writes));
        LC_CHECK_EQ(cell.count, 3);
        LC_CHECK(writes.slots[0] == 0 && writes.slots[1] == 1 && writes.slots[2] == -1);
        LC_CHECK(ExcavationContains(cell.primitives[0], before.primitives[0]));
        LC_CHECK(ExcavationContains(cell.primitives[0], before.primitives[1]));
        LC_CHECK(cell.primitives[0].kind == ExcavationKind::Merged);
        LC_CHECK_EQ(static_cast<i32>(cell.primitives[0].radiusCm), 101);
        LC_CHECK(cell.primitives[1] == before.primitives[3]);
        LC_CHECK(cell.primitives[2] == before.primitives[2]);
        LC_CHECK(cell.primitives[3] == ExcavationPrimitive{});
    }
    {
        // With equal gaps, the pair whose union adds less merges first.
        ExcavationCell cell = EmptyCell();
        LC_CHECK(Dig(cell, R - 5000, 4000, 2000, 100, ExcavationKind::Crater).outcome == ExcavationOutcome::Applied);
        LC_CHECK(Dig(cell, R - 5000, 4000, 2300, 100, ExcavationKind::Crater).outcome == ExcavationOutcome::Applied);
        LC_CHECK(Dig(cell, R - 5000, 4000, 3000, 60, ExcavationKind::Crater).outcome == ExcavationOutcome::Applied);
        LC_CHECK(Dig(cell, R - 5000, 4000, 3220, 60, ExcavationKind::Crater).outcome == ExcavationOutcome::Applied);
        const ExcavationCell before = cell;
        ExcavationWrites writes;
        LC_CHECK(MergeCheapestExcavationPair(cell, R, ExcavationUnprotected{}, writes));
        LC_CHECK(writes.slots[0] == 2 && writes.slots[1] == 3);
        LC_CHECK(cell.primitives[0] == before.primitives[0] && cell.primitives[1] == before.primitives[1]);
        LC_CHECK(ExcavationContains(cell.primitives[2], before.primitives[2]));
        LC_CHECK(ExcavationContains(cell.primitives[2], before.primitives[3]));
    }
}

// ------------------------------------------------------------------ restore and determinism
LC_TEST(excavation_restore_all_or_nothing) {
    ExcavationCell source = EmptyCell();
    SplitMix64 rng(0x7E57u);
    for (i32 attempt = 0; attempt < 4000 && source.count < ExcavationMaxPrimitives; ++attempt)
        ApplyExcavationCut(source, Live(source), R, ExcavationLimits{}, RandomCut(rng, 30000, 25, 300, 3), ExcavationUnprotected{});
    LC_CHECK_EQ(source.count, ExcavationMaxPrimitives);
    std::array<i32, ExcavationMaxFields> fields{};
    LC_CHECK_EQ(PackExcavationCell(source, fields), ExcavationMaxFields);
    std::array<i32, 4> small{};
    LC_CHECK_EQ(PackExcavationCell(source, small), -1);
    ExcavationCell restored;
    LC_CHECK(RestoreExcavationCell(restored, R, source.key, fields));
    LC_CHECK(restored == source);
    LC_CHECK_EQ(ExcavationCellDigest(restored), ExcavationCellDigest(source));
    const ExcavationCell sentinel = EmptyCell();
    const auto refuses = [&](std::span<const i32> data, u32 key, i32 planetRadius = R) {
        ExcavationCell out = sentinel;
        const bool accepted = RestoreExcavationCell(out, planetRadius, key, data);
        return !accepted && out == sentinel;
    };
    LC_CHECK(refuses(std::span<const i32>(fields.data(), 4), source.key));
    std::array<i32, ExcavationMaxFields + 5> tooMany{};
    std::copy(fields.begin(), fields.end(), tooMany.begin());
    std::copy(fields.begin(), fields.begin() + 5, tooMany.end() - 5);
    LC_CHECK(refuses(tooMany, source.key));
    LC_CHECK(refuses(fields, ExcavationCellKey(Planet, 0, 4097, 4096)));
    LC_CHECK(refuses(fields, ExcavationCellKey(Planet, 1, 4096, 4096)));
    LC_CHECK(refuses(fields, ExcavationCellKey(Planet, 6, 4096, 4096)));
    LC_CHECK(refuses(fields, source.key, R + 1));
    // One bad primitive out of 256 rejects the whole cell.
    const auto corrupt = [&](i32 field, u32 value, bool replace) {
        std::array<i32, ExcavationMaxFields> copy = fields;
        auto& target = copy[static_cast<std::size_t>(137 * ExcavationFieldsPerPrimitive + field)];
        target = replace ? static_cast<i32>(value) : static_cast<i32>(static_cast<u32>(target) | value);
        return refuses(copy, source.key);
    };
    const u32 packedRadius = static_cast<u32>(fields[137 * ExcavationFieldsPerPrimitive + 4]);
    LC_CHECK(corrupt(4, 3u << ExcavationKindShift, false));                               // kind 3
    LC_CHECK(corrupt(4, ExcavationReservedBit, false));                                    // reserved bit
    LC_CHECK(corrupt(4, packedRadius & ~ExcavationRadiusMask, true));                      // radius 0
    LC_CHECK(corrupt(4, (packedRadius & ~ExcavationRadiusMask) | 6001u, true));            // radius 6,001
    LC_CHECK(corrupt(3, 16000u << 16 | 16000u, true));                                     // length 22,627
    LC_CHECK(corrupt(1, static_cast<u32>(-1000), true));                                   // anchor in the next cell
    LC_CHECK(corrupt(0, static_cast<u32>(R - 300000), true));                              // below the record floor
    // An empty record is valid.
    ExcavationCell empty = source;
    LC_CHECK(RestoreExcavationCell(empty, R, source.key, {}));
    LC_CHECK(empty == EmptyCell());
}
LC_TEST(excavation_pack_restore_continue_identically) {
    constexpr i32 total = 10000, split = 5000;
    SplitMix64 rng(0x5AFEu);
    std::vector<ExcavationCut> cuts;
    cuts.reserve(total);
    for (i32 n = 0; n < total; ++n) cuts.push_back(RandomCut(rng, 38000, 25, 440, 3));
    ExcavationCell uninterrupted = EmptyCell(), atSplit;
    std::vector<u64> digests(static_cast<std::size_t>(total));
    std::array<u32, 8> outcomes{};
    for (i32 n = 0; n < total; ++n) {
        if (n == split) atSplit = uninterrupted;
        const ExcavationCutResult result = ApplyExcavationCut(uninterrupted, Live(uninterrupted), R, ExcavationLimits{},
            cuts[static_cast<std::size_t>(n)], ExcavationUnprotected{});
        ++outcomes[static_cast<std::size_t>(result.outcome)];
        digests[static_cast<std::size_t>(n)] = ExcavationCellDigest(uninterrupted);
    }
    // A long busy history, merging on almost every accepted cut, never refuses one.
    LC_CHECK_EQ(outcomes[static_cast<std::size_t>(ExcavationOutcome::Saturated)], 0u);
    LC_CHECK(outcomes[static_cast<std::size_t>(ExcavationOutcome::Applied)] > 1000u);
    LC_CHECK(ValidExcavationCell(R, uninterrupted));
    std::array<i32, ExcavationMaxFields> fields{};
    const i32 written = PackExcavationCell(atSplit, fields);
    LC_CHECK_EQ(written, atSplit.count * ExcavationFieldsPerPrimitive);
    ExcavationCell resumed;
    LC_CHECK(RestoreExcavationCell(resumed, R, atSplit.key, std::span<const i32>(fields.data(), static_cast<std::size_t>(std::max(0, written)))));
    LC_CHECK(resumed == atSplit);
    u32 mismatches = 0;
    for (i32 n = split; n < total; ++n) {
        ApplyExcavationCut(resumed, Live(resumed), R, ExcavationLimits{}, cuts[static_cast<std::size_t>(n)], ExcavationUnprotected{});
        mismatches += ExcavationCellDigest(resumed) == digests[static_cast<std::size_t>(n)] ? 0u : 1u;
    }
    LC_CHECK_EQ(mismatches, 0u);
    LC_CHECK(resumed == uninterrupted);
}
LC_TEST(excavation_removed_volume_counts_only_new_solid) {
    ExcavationCell cell = EmptyCell();
    const i32 x = R - 8000, y = 6000, z = 6000;
    // A 200 cm cut samples a 9^3 lattice of step 45 cm starting 178 cm from the centre.
    constexpr i64 step = 45;
    const auto lattice = [](const auto& counts) {
        i64 total = 0;
        for (i64 i = 0; i < 9; ++i)
            for (i64 j = 0; j < 9; ++j)
                for (i64 k = 0; k < 9; ++k) {
                    const i64 ox = 22 - 200 + step * i, oy = 22 - 200 + step * j, oz = 22 - 200 + step * k;
                    if (ox * ox + oy * oy + oz * oz <= 200 * 200 && counts(ox, oy, oz)) ++total;
                }
        return total;
    };
    const i64 buried = lattice([](i64, i64, i64) { return true; });
    const ExcavationCutResult first = Dig(cell, x, y, z, 200, ExcavationKind::Crater);
    LC_CHECK_EQ(first.removedSolidCm3, buried * step * step * step);
    const ExcavationPrimitive firstSphere = cell.primitives[0];
    // An overlapping cut counts only lattice points outside the first.
    const i64 fresh = lattice([&](i64 ox, i64 oy, i64 oz) {
        return !ExcavationInside(firstSphere, static_cast<i32>(x + ox), static_cast<i32>(y + oy), static_cast<i32>(z + 200 + oz));
    });
    LC_CHECK(fresh > 0 && fresh < buried);
    LC_CHECK_EQ(Dig(cell, x, y, z + 200, 200, ExcavationKind::Crater).removedSolidCm3, fresh * step * step * step);
    // A cut centred on the ground counts only the lattice points below the surface radius.
    const i32 sx = R, sy = 9000, sz = 9000;
    const u64 surfaceSq = static_cast<u64>(R) * static_cast<u64>(R);
    const i64 below = lattice([&](i64 ox, i64 oy, i64 oz) { return ExcavationNormSq(sx + ox, sy + oy, sz + oz) < surfaceSq; });
    LC_CHECK(below > 0 && below < buried);
    LC_CHECK_EQ(Dig(cell, sx, sy, sz, 200, ExcavationKind::Crater).removedSolidCm3, below * step * step * step);
    LC_CHECK_EQ(cell.count, 3);
}
LC_TEST(excavation_integer_bounds_at_extremes) {
    constexpr i32 big = ExcavationMaxPlanetRadiusCm;
    ExcavationPrimitive p;
    p.dy = 16000; p.radiusCm = 6000; p.kind = ExcavationKind::Merged;
    // Floor: the anchor is the nearer endpoint, so lowest = |a| - r.
    p.ax = big - ExcavationRecordFloorDepthCm + 1 + 6000;
    LC_CHECK(ValidExcavationPrimitive(big, p));
    p.ax -= 1;
    LC_CHECK(!ValidExcavationPrimitive(big, p));
    // Ceiling.
    p.ax = big + ExcavationMaxAboveDatumCm + 6000;
    LC_CHECK(ValidExcavationPrimitive(big, p));
    p.ax += 1;
    LC_CHECK(!ValidExcavationPrimitive(big, p));
    p.ax = big;
    ExcavationPrimitive bad = p; bad.dx = 1;
    LC_CHECK(!ValidExcavationPrimitive(big, bad));
    bad = p; bad.radiusCm = ExcavationMaxRadiusCm + 1;
    LC_CHECK(!ValidExcavationPrimitive(big, bad));
    bad = p; bad.radiusCm = ExcavationMinRadiusCm - 1;
    LC_CHECK(!ValidExcavationPrimitive(big, bad));
    LC_CHECK(!ValidExcavationPrimitive(big - 1, p));
    LC_CHECK(!ValidExcavationPrimitive(ExcavationMinPlanetRadiusCm - ExcavationPlanetRadiusStepCm, p));
    // A maximal capsule pointing into the planet near a cube corner, and one it contains.
    ExcavationCell corner;
    const bool found = ExcavationCellOf(7, 51961000, 51955000, 51955000, corner.key);
    LC_CHECK(found);
    ExcavationPrimitive outer;
    outer.ax = 51961000; outer.ay = 51955000; outer.az = 51955000;
    outer.dx = -9237; outer.dy = -9237; outer.dz = -9238;
    outer.radiusCm = 6000; outer.kind = ExcavationKind::Tunnel;
    ExcavationPrimitive inner = outer;
    inner.ax += 5; inner.ay -= 5; inner.az += 5; inner.radiusCm = 5990; inner.kind = ExcavationKind::Crater;
    corner.primitives[0] = inner; corner.primitives[1] = outer; corner.count = 2;
    LC_CHECK(ValidExcavationCell(big, corner));
    std::array<i32, 10> fields{};
    LC_CHECK_EQ(PackExcavationCell(corner, fields), 10);
    ExcavationCell copy;
    LC_CHECK(RestoreExcavationCell(copy, big, corner.key, fields));
    LC_CHECK(copy == corner);
    ExcavationWrites writes;
    LC_CHECK(MergeCheapestExcavationPair(corner, big, ExcavationUnprotected{}, writes));
    LC_CHECK_EQ(corner.count, 1);
    LC_CHECK(corner.primitives[0] == outer);   // containment keeps the outer tunnel, kind and all
    // The largest cut near the top of the terrain range, and one clamped at the cut floor.
    ExcavationCell top;
    LC_CHECK(ExcavationCellOf(7, big + 200000, 0, 0, top.key));
    ExcavationLimits deepest;
    deepest.maxDepthBelowSurfaceCm = ExcavationCutFloorDepthCm;
    const ExcavationCutResult high = ApplyExcavationCut(top, Live(top), big, deepest,
        ExcavationCut{big + 200000, 0, 0, ExcavationMaxCutRadiusCm, big + ExcavationMaxAboveDatumCm, ExcavationKind::Crater}, ExcavationUnprotected{});
    LC_CHECK(high.outcome == ExcavationOutcome::Applied);
    LC_CHECK_EQ(high.radiusCm, ExcavationMaxCutRadiusCm);
    LC_CHECK(ExcavationCellOf(7, big - 289000, 0, 0, top.key));
    top.count = 0; top.primitives = {};
    const ExcavationCutResult low = ApplyExcavationCut(top, Live(top), big, deepest,
        ExcavationCut{big - 289000, 0, 0, ExcavationMaxCutRadiusCm, big - ExcavationMaxAboveDatumCm, ExcavationKind::Crater}, ExcavationUnprotected{});
    LC_CHECK(low.outcome == ExcavationOutcome::Applied);
    LC_CHECK_EQ(low.radiusCm, 999);
    LC_CHECK(ValidExcavationCell(big, top));
}
LC_TEST(excavation_operations_allocation_free) {
    if (!AllocTrackingEnabled()) return;
    ExcavationCell cell = EmptyCell(), restored;
    SplitMix64 rng(0xA110Cu);
    std::array<ExcavationCut, 600> cuts{};
    for (ExcavationCut& cut : cuts) cut = RandomCut(rng, 38000, 25, 440, 3);
    std::array<i32, ExcavationMaxFields> fields{};
    u32 changed = 0, carved = 0;
    i32 packed = 0;
    bool merged = false, restoredOk = false, clean = false;
    u64 digest = 0;
    {
        const NoAllocScope guard("excavation cut, merge, pack, restore and carve");
        // Deliberately no LC_CHECK inside this region - the failure macros build a std::string.
        for (const ExcavationCut& cut : cuts) {
            const ExcavationCutResult result = ApplyExcavationCut(cell, Live(cell), R, ExcavationLimits{}, cut, ExcavationUnprotected{});
            changed += Changed(result) ? 1u : 0u;
            carved += ExcavationCarved(Live(cell), cut.x, cut.y, cut.z) ? 1u : 0u;
        }
        ExcavationWrites writes;
        merged = MergeCheapestExcavationPair(cell, R, ExcavationUnprotected{}, writes);
        packed = PackExcavationCell(cell, fields);
        restoredOk = packed >= 0 && RestoreExcavationCell(restored, R, cell.key, std::span<const i32>(fields.data(), static_cast<std::size_t>(packed)));
        digest = ExcavationCellDigest(restored);
        clean = guard.Clean();
    }
    LC_CHECK(clean);
    LC_CHECK(changed > static_cast<u32>(ExcavationMaxPrimitives));
    LC_CHECK(carved >= changed);
    LC_CHECK(merged);
    LC_CHECK(restoredOk);
    LC_CHECK_EQ(digest, ExcavationCellDigest(cell));
}
LC_TEST(excavation_seeded_sequence_digest_anchor) {
    // Frozen: a changed digest means a changed rule, and existing saves would no longer continue
    // identically. Change it only together with a save migration and a DECISIONS.md entry.
    ExcavationCell cell = EmptyCell();
    SplitMix64 rng(0xD16E57u);
    std::array<u32, 8> outcomes{};
    i32 wx = R - 4000, wy = 3000, wz = 3000;
    for (i32 n = 0; n < 500; ++n) {
        ExcavationCut cut;
        if (n % 3 == 0) {
            // A tool tunnel wandering through the cell.
            wx = std::clamp(wx + static_cast<i32>(rng.Next() % 61) - 40, R - 30000, R - 800);
            wy = std::clamp(wy + static_cast<i32>(rng.Next() % 121) - 20, 800, 13800);
            wz = std::clamp(wz + static_cast<i32>(rng.Next() % 61) - 30, 800, 13800);
            cut = ExcavationCut{wx, wy, wz, 110, R, ExcavationKind::Tunnel};
        } else {
            cut = RandomCut(rng, 38000, 25, 440, 1000000);
        }
        ++outcomes[static_cast<std::size_t>(ApplyExcavationCut(cell, Live(cell), R, ExcavationLimits{}, cut, ExcavationUnprotected{}).outcome)];
    }
    LC_CHECK_EQ(outcomes[static_cast<std::size_t>(ExcavationOutcome::Saturated)], 0u);
    LC_CHECK(outcomes[static_cast<std::size_t>(ExcavationOutcome::Extended)] > 0u);
    LC_CHECK_EQ(cell.count, ExcavationMaxPrimitives);
    LC_CHECK_EQ(ExcavationCellDigest(cell), 0x86D940EE99D3ED66ull);
}
