#pragma once
#include "livingcity/core/Core.h"
#include <algorithm>
#include <array>
#include <bit>
#include <span>

namespace lc {
// Planetary excavations (D-048 option A). A record is a set of subtractive integer capsules in
// planet-centred centimetres, sharded into level-13 cube-sphere cells of at most 256 capsules.
// The core validates, applies, chains, merges, packs and restores them, and answers integer
// point queries. It never evaluates the terrain surface: that is double-precision noise in the
// host, which quantizes the local surface radius and passes it in.
//
// Edits only ever remove rock. A chain or a merge replaces primitives with one that contains
// them, so no rule restores carved space, and a restored record continues exactly as an
// uninterrupted one. Header-only and allocation-free (I5).
constexpr i32 ExcavationMaxPrimitives = 256;
constexpr i32 ExcavationFieldsPerPrimitive = 5;
constexpr i32 ExcavationMaxFields = ExcavationMaxPrimitives * ExcavationFieldsPerPrimitive;
constexpr i32 ExcavationCellsPerAxis = 1 << 13;
constexpr i32 ExcavationMaxPlanets = 8;                // three key bits
constexpr i32 ExcavationMinRadiusCm = 25;
constexpr i32 ExcavationMaxCutRadiusCm = 2000;
constexpr i32 ExcavationMergeRadiusCm = 2000;          // preferred cover limits
constexpr i32 ExcavationMergeLengthCm = 8000;
constexpr i32 ExcavationMaxRadiusCm = 6000;            // escalated cover limits and record validity
constexpr i32 ExcavationMaxLengthCm = 16000;
constexpr i32 ExcavationChainLengthCm = 1600;          // how far one tool tunnel capsule extends
constexpr i32 ExcavationChainGrowthCm = 12;            // how much wider than the cut it may grow
constexpr i32 ExcavationMergeCandidates = 64;
constexpr i32 ExcavationCutFloorDepthCm = 290000;      // above the sky's ground at R - 3 km
constexpr i32 ExcavationRecordFloorDepthCm = 295000;   // 50 m of slack for merged covers
constexpr i32 ExcavationMaxAboveDatumCm = 226000;      // terrain amplitude plus margin
constexpr i32 ExcavationMinPlanetRadiusCm = 60000000;
constexpr i32 ExcavationMaxPlanetRadiusCm = 90000000;
constexpr i32 ExcavationPlanetRadiusStepCm = 100000;
constexpr i32 ExcavationSampleAxis = 9;                // removed solid is sampled on at most 9^3 points
constexpr i32 ExcavationMinSampleStepCm = 10;
constexpr i32 ExcavationSampleFilter = 1024;           // nearby primitives prefiltered per cut
constexpr u32 ExcavationRadiusMask = 0x1FFF;
constexpr u32 ExcavationKindShift = 13;
constexpr u32 ExcavationReservedBit = 0x8000;

enum class ExcavationKind : u8 { Crater = 0, Tunnel = 1, Merged = 2 };

// A capsule from a to a + d, or a sphere when d is zero. The anchor a lies in the owning cell.
// Packed into five i32 fields: ax, ay, az, (u16 dx << 16 | u16 dy) and
// (u16 dz << 16 | radius in 13 bits | kind << 13), with bit 15 reserved as zero.
struct ExcavationPrimitive {
    i32 ax = 0, ay = 0, az = 0;
    i16 dx = 0, dy = 0, dz = 0;
    u16 radiusCm = 0;
    ExcavationKind kind = ExcavationKind::Crater;
    friend bool operator==(const ExcavationPrimitive&, const ExcavationPrimitive&) = default;
};
// A mutation and validation workspace (about 6 KB). Hosts store cells packed. Slots at and
// above count are always default primitives, so equal content compares equal.
struct ExcavationCell {
    u32 key = 0;
    i32 count = 0;
    std::array<ExcavationPrimitive, ExcavationMaxPrimitives> primitives{};
    friend bool operator==(const ExcavationCell&, const ExcavationCell&) = default;
};
struct ExcavationLimits {
    i32 maxDepthBelowSurfaceCm = 40000;
};
struct ExcavationCut {
    i32 x = 0, y = 0, z = 0;
    i32 radiusCm = 0;
    i32 surfaceRadiusCm = 0;     // the host's quantized local ground radius
    ExcavationKind kind = ExcavationKind::Crater;
};
enum class ExcavationOutcome : u8 { Applied, Extended, NoSolid, BelowFloor, TooDeep, Invalid, WrongCell, Saturated };
// Slots changed by one edit, unused entries -1. Slots at and above countAfter are empty.
struct ExcavationWrites {
    std::array<i16, 3> slots{-1, -1, -1};
    i32 countAfter = 0;
};
struct ExcavationCutResult {
    ExcavationOutcome outcome = ExcavationOutcome::Invalid;
    i32 radiusCm = 0;            // after the floor and depth clamps
    i64 removedSolidCm3 = 0;     // new solid removed, zero unless the cell changed
    ExcavationWrites writes;
};
// The protection functor for hosts or tests with no protected volumes.
struct ExcavationUnprotected {
    bool operator()(const ExcavationPrimitive&) const { return false; }
};

// ---------------------------------------------------------------- integer helpers
inline u64 ExcavationIsqrt(u64 value) {
    if (value < 2) return value;
    // Newton's method from a power of two at or above the root never overflows and descends
    // monotonically onto the floor of the root.
    u64 x = u64(1) << ((std::bit_width(value) + 1) / 2);
    for (;;) {
        const u64 y = (x + value / x) / 2;
        if (y >= x) return x;
        x = y;
    }
}
inline u64 ExcavationCeilSqrt(u64 value) {
    const u64 root = ExcavationIsqrt(value);
    return root * root < value ? root + 1 : root;
}
// Components up to about 3e9 in magnitude; the sum fits in u64.
inline u64 ExcavationNormSq(i64 x, i64 y, i64 z) {
    return static_cast<u64>(x * x) + static_cast<u64>(y * y) + static_cast<u64>(z * z);
}
inline i64 ExcavationLengthSq(const ExcavationPrimitive& p) {
    return i64(p.dx) * p.dx + i64(p.dy) * p.dy + i64(p.dz) * p.dz;
}
inline ExcavationPrimitive& ExcavationSlot(ExcavationCell& cell, i32 slot) {
    return cell.primitives[static_cast<std::size_t>(slot)];
}
inline const ExcavationPrimitive& ExcavationSlot(const ExcavationCell& cell, i32 slot) {
    return cell.primitives[static_cast<std::size_t>(slot)];
}
inline void NoteExcavationWrite(ExcavationWrites& writes, i32 slot) {
    for (i16& entry : writes.slots) {
        if (entry == slot) return;
        if (entry < 0) { entry = static_cast<i16>(slot); return; }
    }
}

// A squared distance as the exact rational num / den.
struct ExcavationDistanceSq {
    i64 num = 0;
    i64 den = 1;
};
// Squared distance from w to the segment from the origin to e. Callers bound the operands so
// that |w|^2 |e|^2 fits in i64; every caller below states its bound.
inline ExcavationDistanceSq ExcavationSegmentDistanceSq(i64 wx, i64 wy, i64 wz, i64 ex, i64 ey, i64 ez) {
    const i64 ee = ex * ex + ey * ey + ez * ez;
    const i64 t = wx * ex + wy * ey + wz * ez;
    if (ee == 0 || t <= 0) return {wx * wx + wy * wy + wz * wz, 1};
    if (t >= ee) {
        const i64 qx = wx - ex, qy = wy - ey, qz = wz - ez;
        return {qx * qx + qy * qy + qz * qz, 1};
    }
    return {(wx * wx + wy * wy + wz * wz) * ee - t * t, ee};
}
inline bool ExcavationWithin(const ExcavationDistanceSq& d, i64 distance) {
    return distance >= 0 && d.num <= distance * distance * d.den;
}
// The smallest integer k with k^2 >= num / den.
inline i64 ExcavationCeilDistance(const ExcavationDistanceSq& d) {
    const u64 num = static_cast<u64>(d.num), den = static_cast<u64>(d.den);
    return static_cast<i64>(ExcavationCeilSqrt(num / den + (num % den != 0 ? 1u : 0u)));
}

// ---------------------------------------------------------------- addressing
// key = planet << 29 | face << 26 | x << 13 | y (3 + 3 + 13 + 13 bits).
inline u32 ExcavationCellKey(i32 planet, i32 face, i32 x, i32 y) {
    return (static_cast<u32>(planet) & 7u) << 29 | (static_cast<u32>(face) & 7u) << 26 |
        (static_cast<u32>(x) & 0x1FFFu) << 13 | (static_cast<u32>(y) & 0x1FFFu);
}
inline i32 ExcavationKeyPlanet(u32 key) { return static_cast<i32>(key >> 29); }
inline i32 ExcavationKeyFace(u32 key) { return static_cast<i32>((key >> 26) & 7u); }
inline i32 ExcavationKeyX(u32 key) { return static_cast<i32>((key >> 13) & 0x1FFFu); }
inline i32 ExcavationKeyY(u32 key) { return static_cast<i32>(key & 0x1FFFu); }
inline bool ValidExcavationKey(u32 key) { return ExcavationKeyFace(key) <= 5; }

// The cube face and face frame (d, a, b) of a point. Faces and the tie order match the host's
// DominantFace and FaceUV, so U = a / d and V = b / d.
inline i32 ExcavationFaceFrame(i64 x, i64 y, i64 z, i64& d, i64& a, i64& b) {
    const i64 absX = x < 0 ? -x : x, absY = y < 0 ? -y : y, absZ = z < 0 ? -z : z;
    if (absX >= absY && absX >= absZ) {
        if (x >= 0) { d = x; a = y; b = z; return 0; }
        d = -x; a = -y; b = z; return 1;
    }
    if (absY >= absZ) {
        if (y >= 0) { d = y; a = -x; b = z; return 2; }
        d = -y; a = x; b = z; return 3;
    }
    if (z >= 0) { d = z; a = x; b = y; return 4; }
    d = -z; a = x; b = -y; return 5;
}
// The level-13 record cell holding a point. Integer only: index = floor((U + 1) * 4096), with
// U = 1 clamped into the last cell. The origin has no cell.
inline bool ExcavationCellOf(i32 planet, i32 x, i32 y, i32 z, u32& key) {
    if (planet < 0 || planet >= ExcavationMaxPlanets || (x == 0 && y == 0 && z == 0)) return false;
    i64 d = 0, a = 0, b = 0;
    const i32 face = ExcavationFaceFrame(x, y, z, d, a, b);
    const i64 half = ExcavationCellsPerAxis / 2, last = ExcavationCellsPerAxis - 1;
    // 0 <= a + d <= 2d < 2^33, so the numerators stay below 2^46.
    const i64 cellX = std::min(last, (a + d) * half / d), cellY = std::min(last, (b + d) * half / d);
    key = ExcavationCellKey(planet, face, static_cast<i32>(cellX), static_cast<i32>(cellY));
    return true;
}

// ---------------------------------------------------------------- geometry
inline void ExcavationBounds(const ExcavationPrimitive& p, std::array<i32, 3>& lo, std::array<i32, 3>& hi) {
    const std::array<i64, 3> anchor{p.ax, p.ay, p.az}, delta{p.dx, p.dy, p.dz};
    const i64 radius = p.radiusCm, floorValue = INT32_MIN, ceilingValue = INT32_MAX;
    for (std::size_t axis = 0; axis < 3; ++axis) {
        lo[axis] = static_cast<i32>(std::clamp(anchor[axis] + std::min<i64>(0, delta[axis]) - radius, floorValue, ceilingValue));
        hi[axis] = static_cast<i32>(std::clamp(anchor[axis] + std::max<i64>(0, delta[axis]) + radius, floorValue, ceilingValue));
    }
}
// Closed capsule test. After the box reject every offset is within 22,000 cm per axis, so
// |p|^2 |d|^2 <= 1.5e9 * 2.6e8 fits in i64. Primitives beyond the record's radius or length
// limits carve nothing.
inline bool ExcavationInside(const ExcavationPrimitive& p, i32 x, i32 y, i32 z) {
    const i64 radius = p.radiusCm;
    const i64 dx = p.dx, dy = p.dy, dz = p.dz;
    const i64 px = i64(x) - p.ax, py = i64(y) - p.ay, pz = i64(z) - p.az;
    if (px < std::min<i64>(0, dx) - radius || px > std::max<i64>(0, dx) + radius ||
        py < std::min<i64>(0, dy) - radius || py > std::max<i64>(0, dy) + radius ||
        pz < std::min<i64>(0, dz) - radius || pz > std::max<i64>(0, dz) + radius) return false;
    const i64 lengthSq = dx * dx + dy * dy + dz * dz;
    if (radius > ExcavationMaxRadiusCm || lengthSq > i64(ExcavationMaxLengthCm) * ExcavationMaxLengthCm) return false;
    return ExcavationWithin(ExcavationSegmentDistanceSq(px, py, pz, dx, dy, dz), radius);
}
inline bool ExcavationCarved(std::span<const ExcavationPrimitive> primitives, i32 x, i32 y, i32 z) {
    for (const ExcavationPrimitive& p : primitives)
        if (ExcavationInside(p, x, y, z)) return true;
    return false;
}
// The lowest planet radius a primitive reaches: the nearer endpoint's norm, rounded down,
// less the radius. Chord sag over the longest capsule is under 1 cm at every planet radius.
inline i64 ExcavationLowestRadiusCm(const ExcavationPrimitive& p) {
    const u64 anchor = ExcavationNormSq(p.ax, p.ay, p.az);
    const u64 end = ExcavationNormSq(i64(p.ax) + p.dx, i64(p.ay) + p.dy, i64(p.az) + p.dz);
    return static_cast<i64>(ExcavationIsqrt(std::min(anchor, end))) - p.radiusCm;
}

// ---------------------------------------------------------------- validation
inline bool ValidExcavationPlanetRadius(i32 planetRadiusCm) {
    return planetRadiusCm >= ExcavationMinPlanetRadiusCm && planetRadiusCm <= ExcavationMaxPlanetRadiusCm &&
        planetRadiusCm % ExcavationPlanetRadiusStepCm == 0;
}
inline bool ValidExcavationLimits(const ExcavationLimits& limits) {
    return limits.maxDepthBelowSurfaceCm >= 1000 && limits.maxDepthBelowSurfaceCm <= ExcavationCutFloorDepthCm;
}
// The extra centimetre below the record floor covers chord sag and the rounded-down norm.
inline bool ValidExcavationPrimitive(i32 planetRadiusCm, const ExcavationPrimitive& p) {
    if (!ValidExcavationPlanetRadius(planetRadiusCm) || p.radiusCm < ExcavationMinRadiusCm ||
        p.radiusCm > ExcavationMaxRadiusCm || static_cast<u8>(p.kind) > static_cast<u8>(ExcavationKind::Merged) ||
        ExcavationLengthSq(p) > i64(ExcavationMaxLengthCm) * ExcavationMaxLengthCm) return false;
    const i64 lowest = ExcavationLowestRadiusCm(p);
    return lowest - 1 >= i64(planetRadiusCm) - ExcavationRecordFloorDepthCm &&
        lowest <= i64(planetRadiusCm) + ExcavationMaxAboveDatumCm;
}
inline bool ValidExcavationCell(i32 planetRadiusCm, const ExcavationCell& cell) {
    if (!ValidExcavationKey(cell.key) || cell.count < 0 || cell.count > ExcavationMaxPrimitives) return false;
    const i32 planet = ExcavationKeyPlanet(cell.key);
    for (i32 slot = 0; slot < cell.count; ++slot) {
        const ExcavationPrimitive& p = ExcavationSlot(cell, slot);
        u32 key = 0;
        if (!ValidExcavationPrimitive(planetRadiusCm, p) || !ExcavationCellOf(planet, p.ax, p.ay, p.az, key) || key != cell.key)
            return false;
    }
    return true;
}

// ---------------------------------------------------------------- packing
inline void PackExcavationPrimitive(const ExcavationPrimitive& p, i32* out) {
    out[0] = p.ax;
    out[1] = p.ay;
    out[2] = p.az;
    out[3] = static_cast<i32>(u32(static_cast<u16>(p.dx)) << 16 | u32(static_cast<u16>(p.dy)));
    out[4] = static_cast<i32>(u32(static_cast<u16>(p.dz)) << 16 | (u32(p.radiusCm) & ExcavationRadiusMask) |
        (u32(static_cast<u8>(p.kind)) & 3u) << ExcavationKindShift);
}
inline ExcavationPrimitive UnpackExcavationPrimitive(const i32* in) {
    ExcavationPrimitive p;
    p.ax = in[0];
    p.ay = in[1];
    p.az = in[2];
    const u32 packedDelta = static_cast<u32>(in[3]), packedRadius = static_cast<u32>(in[4]);
    p.dx = static_cast<i16>(static_cast<u16>(packedDelta >> 16));
    p.dy = static_cast<i16>(static_cast<u16>(packedDelta));
    p.dz = static_cast<i16>(static_cast<u16>(packedRadius >> 16));
    p.radiusCm = static_cast<u16>(packedRadius & ExcavationRadiusMask);
    p.kind = static_cast<ExcavationKind>((packedRadius >> ExcavationKindShift) & 3u);
    return p;
}
// Returns the number of fields written (count * 5), or -1 when the cell count is invalid or
// the output is too small. Nothing is written on failure.
inline i32 PackExcavationCell(const ExcavationCell& cell, std::span<i32> out) {
    if (cell.count < 0 || cell.count > ExcavationMaxPrimitives) return -1;
    const i32 fields = cell.count * ExcavationFieldsPerPrimitive;
    if (out.size() < static_cast<std::size_t>(fields)) return -1;
    for (i32 slot = 0; slot < cell.count; ++slot)
        PackExcavationPrimitive(ExcavationSlot(cell, slot), &out[static_cast<std::size_t>(slot * ExcavationFieldsPerPrimitive)]);
    return fields;
}
// All or nothing: out is untouched unless every primitive is valid and anchored in the cell.
inline bool RestoreExcavationCell(ExcavationCell& out, i32 planetRadiusCm, u32 key, std::span<const i32> fields) {
    if (fields.size() % ExcavationFieldsPerPrimitive != 0 || fields.size() > static_cast<std::size_t>(ExcavationMaxFields)) return false;
    ExcavationCell candidate;
    candidate.key = key;
    candidate.count = static_cast<i32>(fields.size() / ExcavationFieldsPerPrimitive);
    for (i32 slot = 0; slot < candidate.count; ++slot) {
        const std::size_t offset = static_cast<std::size_t>(slot * ExcavationFieldsPerPrimitive);
        if ((static_cast<u32>(fields[offset + 4]) & ExcavationReservedBit) != 0) return false;
        ExcavationSlot(candidate, slot) = UnpackExcavationPrimitive(&fields[offset]);
    }
    if (!ValidExcavationCell(planetRadiusCm, candidate)) return false;
    out = candidate;
    return true;
}
// FNV-1a over key, count and the packed fields in slot order.
inline u64 ExcavationCellDigest(const ExcavationCell& cell) {
    Hasher hasher;
    hasher.U32(cell.key);
    hasher.I32(cell.count);
    std::array<i32, ExcavationFieldsPerPrimitive> fields{};
    const i32 count = std::clamp(cell.count, 0, ExcavationMaxPrimitives);
    for (i32 slot = 0; slot < count; ++slot) {
        PackExcavationPrimitive(ExcavationSlot(cell, slot), fields.data());
        for (const i32 field : fields) hasher.I32(field);
    }
    return hasher.Value();
}

// ---------------------------------------------------------------- removed solid
// New solid a sphere would remove: lattice points of step max(10, ceil(2r / 9)) inside the
// sphere and below the surface radius that no nearby primitive already carves, times the
// step cubed. Rock slivers thinner than the step can survive a cut that removes nothing else.
inline i64 ExcavationRemovedSolidCm3(std::span<const ExcavationPrimitive> nearby, i32 x, i32 y, i32 z,
    i64 radiusCm, i64 surfaceRadiusCm) {
    if (radiusCm < 1 || radiusCm > ExcavationMaxCutRadiusCm || surfaceRadiusCm <= 0 ||
        surfaceRadiusCm > i64(ExcavationMaxPlanetRadiusCm) + ExcavationMaxAboveDatumCm) return 0;
    // Every point of the sphere is at least floor(|c|) - r from the centre of the planet, so a
    // sphere wholly at or above the surface radius removes nothing. Past this test every
    // sampled coordinate is below 1e8 in magnitude.
    if (static_cast<i64>(ExcavationIsqrt(ExcavationNormSq(x, y, z))) - radiusCm >= surfaceRadiusCm) return 0;
    const i64 step = std::max<i64>(ExcavationMinSampleStepCm, (2 * radiusCm + ExcavationSampleAxis - 1) / ExcavationSampleAxis);
    const i64 samples = (2 * radiusCm + step - 1) / step;
    std::array<u16, ExcavationSampleFilter> touching{};
    i32 touchingCount = 0;
    bool unfiltered = nearby.size() > 65535;
    for (std::size_t n = 0; n < nearby.size() && !unfiltered; ++n) {
        std::array<i32, 3> lo{}, hi{};
        ExcavationBounds(nearby[n], lo, hi);
        if (hi[0] < i64(x) - radiusCm || lo[0] > i64(x) + radiusCm || hi[1] < i64(y) - radiusCm ||
            lo[1] > i64(y) + radiusCm || hi[2] < i64(z) - radiusCm || lo[2] > i64(z) + radiusCm) continue;
        if (touchingCount == ExcavationSampleFilter) unfiltered = true;
        else touching[static_cast<std::size_t>(touchingCount++)] = static_cast<u16>(n);
    }
    const u64 surfaceSq = static_cast<u64>(surfaceRadiusCm) * static_cast<u64>(surfaceRadiusCm);
    const i64 radiusSq = radiusCm * radiusCm;
    i64 solid = 0;
    for (i64 i = 0; i < samples; ++i) {
        const i64 ox = step / 2 - radiusCm + i * step;
        for (i64 j = 0; j < samples; ++j) {
            const i64 oy = step / 2 - radiusCm + j * step;
            for (i64 k = 0; k < samples; ++k) {
                const i64 oz = step / 2 - radiusCm + k * step;
                if (ox * ox + oy * oy + oz * oz > radiusSq) continue;
                const i64 qx = x + ox, qy = y + oy, qz = z + oz;
                if (ExcavationNormSq(qx, qy, qz) >= surfaceSq) continue;
                const i32 px = static_cast<i32>(qx), py = static_cast<i32>(qy), pz = static_cast<i32>(qz);
                bool carved = false;
                if (unfiltered) carved = ExcavationCarved(nearby, px, py, pz);
                else for (i32 t = 0; t < touchingCount && !carved; ++t)
                    carved = ExcavationInside(nearby[touching[static_cast<std::size_t>(t)]], px, py, pz);
                if (!carved) ++solid;
            }
        }
    }
    return solid * step * step * step;
}

// ---------------------------------------------------------------- chaining
// A tool tunnel grows its newest capsule instead of adding a sphere per cut. The candidate is
// read from stored fields only, so a restored record chains exactly as an uninterrupted one.
// The proposal (a_T, c) with radius r_T + dev holds the old capsule, because every point of
// the old segment lies within dev of the new one, and holds the new sphere, because r_T >= r.
inline bool ExcavationChainProposal(const ExcavationPrimitive& tail, const ExcavationCut& cut, i64 radiusCm,
    ExcavationPrimitive& proposal) {
    if (tail.kind != ExcavationKind::Tunnel || tail.radiusCm < radiusCm || tail.radiusCm > radiusCm + ExcavationChainGrowthCm) return false;
    const i64 ex = i64(cut.x) - tail.ax, ey = i64(cut.y) - tail.ay, ez = i64(cut.z) - tail.az;
    const i64 bx = ex - tail.dx, by = ey - tail.dy, bz = ez - tail.dz;
    const i64 tailRadius = tail.radiusCm;
    if (ex < -ExcavationChainLengthCm || ex > ExcavationChainLengthCm || ey < -ExcavationChainLengthCm ||
        ey > ExcavationChainLengthCm || ez < -ExcavationChainLengthCm || ez > ExcavationChainLengthCm ||
        bx < -tailRadius || bx > tailRadius || by < -tailRadius || by > tailRadius || bz < -tailRadius || bz > tailRadius) return false;
    if (ex * ex + ey * ey + ez * ez > i64(ExcavationChainLengthCm) * ExcavationChainLengthCm ||
        bx * bx + by * by + bz * bz > tailRadius * tailRadius) return false;
    // |d_T| <= 16,000 and |c - a_T| <= 1,600, so the rational stays below 7e14.
    const i64 grown = tailRadius + ExcavationCeilDistance(ExcavationSegmentDistanceSq(tail.dx, tail.dy, tail.dz, ex, ey, ez));
    if (grown > radiusCm + ExcavationChainGrowthCm) return false;
    proposal = tail;
    proposal.dx = static_cast<i16>(ex);
    proposal.dy = static_cast<i16>(ey);
    proposal.dz = static_cast<i16>(ez);
    proposal.radiusCm = static_cast<u16>(grown);
    return true;
}

// ---------------------------------------------------------------- merging
// Pairs rank by how much their union box adds to the larger box, so containment (nothing
// added) comes first and compact neighbours next. Ranking by box gap instead put every
// overlapping pair first; in a busy cell those are large covers touching small craters, whose
// covers exceed every limit, so a cell saturated while small mergeable pairs went untried, and
// the covers it did accept grew towards the 60 m limit, carving rock nobody had dug.
struct ExcavationMergeCandidate {
    i64 addedVolume = 0;
    i64 unionVolume = 0;
    i32 first = 0;
    i32 second = 0;
};
inline bool ExcavationCandidateBefore(const ExcavationMergeCandidate& x, const ExcavationMergeCandidate& y) {
    if (x.addedVolume != y.addedVolume) return x.addedVolume < y.addedVolume;
    if (x.unionVolume != y.unionVolume) return x.unionVolume < y.unionVolume;
    if (x.first != y.first) return x.first < y.first;
    return x.second < y.second;
}
// Box extents are clamped so a product of three stays below 2^60.
constexpr i64 ExcavationExtentLimitCm = i64(1) << 20;
inline i64 ExcavationVolumeProxy(const ExcavationPrimitive& p) {
    const i64 radius = p.radiusCm, length = static_cast<i64>(ExcavationIsqrt(static_cast<u64>(ExcavationLengthSq(p))));
    return 4 * radius * radius * radius + 3 * radius * radius * length;
}
// Whether outer holds inner: both of inner's endpoints within outer.r - inner.r of outer's
// segment. After the box test the offsets are within 22,000 cm per axis.
inline bool ExcavationContains(const ExcavationPrimitive& outer, const ExcavationPrimitive& inner) {
    if (inner.radiusCm > outer.radiusCm) return false;
    std::array<i32, 3> outerLo{}, outerHi{}, innerLo{}, innerHi{};
    ExcavationBounds(outer, outerLo, outerHi);
    ExcavationBounds(inner, innerLo, innerHi);
    for (std::size_t axis = 0; axis < 3; ++axis)
        if (innerLo[axis] < outerLo[axis] || innerHi[axis] > outerHi[axis]) return false;
    const i64 slack = i64(outer.radiusCm) - inner.radiusCm;
    for (i32 end = 0; end < 2; ++end) {
        const i64 wx = i64(inner.ax) + (end ? inner.dx : 0) - outer.ax;
        const i64 wy = i64(inner.ay) + (end ? inner.dy : 0) - outer.ay;
        const i64 wz = i64(inner.az) + (end ? inner.dz : 0) - outer.az;
        if (!ExcavationWithin(ExcavationSegmentDistanceSq(wx, wy, wz, outer.dx, outer.dy, outer.dz), slack)) return false;
    }
    return true;
}
// The capsule on the farthest pair of the four endpoints, with ties to the lowest pair. Its
// radius is the largest endpoint distance to that segment plus the endpoint's own radius, plus
// one: by convexity every point of either capsule lies inside. All endpoint distances are at
// most the farthest, which is at most 16,000 cm here, so the rationals stay below 7e16.
inline bool ExcavationFarthestPairCapsule(const ExcavationPrimitive& p, const ExcavationPrimitive& q, i64 lengthLimit,
    i64 radiusLimit, std::array<i64, 3>& from, std::array<i64, 3>& to, i64& radius) {
    const std::array<std::array<i64, 3>, 4> ends{{
        {p.ax, p.ay, p.az}, {i64(p.ax) + p.dx, i64(p.ay) + p.dy, i64(p.az) + p.dz},
        {q.ax, q.ay, q.az}, {i64(q.ax) + q.dx, i64(q.ay) + q.dy, i64(q.az) + q.dz}}};
    const std::array<i64, 4> radii{p.radiusCm, p.radiusCm, q.radiusCm, q.radiusCm};
    i64 farthest = -1;
    std::size_t u = 0, v = 0;
    for (std::size_t m = 0; m < 4; ++m) {
        for (std::size_t n = m + 1; n < 4; ++n) {
            const i64 ox = ends[n][0] - ends[m][0], oy = ends[n][1] - ends[m][1], oz = ends[n][2] - ends[m][2];
            if (ox < -lengthLimit || ox > lengthLimit || oy < -lengthLimit || oy > lengthLimit || oz < -lengthLimit || oz > lengthLimit)
                return false;
            const i64 distanceSq = ox * ox + oy * oy + oz * oz;
            if (distanceSq > farthest) { farthest = distanceSq; u = m; v = n; }
        }
    }
    if (farthest > lengthLimit * lengthLimit) return false;
    const i64 ex = ends[v][0] - ends[u][0], ey = ends[v][1] - ends[u][1], ez = ends[v][2] - ends[u][2];
    radius = 0;
    for (std::size_t k = 0; k < 4; ++k) {
        const ExcavationDistanceSq d = ExcavationSegmentDistanceSq(ends[k][0] - ends[u][0], ends[k][1] - ends[u][1], ends[k][2] - ends[u][2], ex, ey, ez);
        radius = std::max(radius, ExcavationCeilDistance(d) + radii[k]);
    }
    radius += 1;
    if (radius > radiusLimit) return false;
    from = ends[u];
    to = ends[v];
    return true;
}
// The integer sphere enclosing both primitives' bounding spheres. Rounding the midpoints costs
// under 1 cm, which the bounding radii absorb; rounding the shifted centre costs under 2 cm,
// which the enclosing radius absorbs.
inline bool ExcavationEnclosingSphere(const ExcavationPrimitive& p, const ExcavationPrimitive& q, i64 radiusLimit,
    ExcavationPrimitive& cover) {
    auto bounding = [](const ExcavationPrimitive& s, std::array<i64, 3>& centre) {
        centre = {i64(s.ax) + s.dx / 2, i64(s.ay) + s.dy / 2, i64(s.az) + s.dz / 2};
        const u64 lengthSq = static_cast<u64>(ExcavationLengthSq(s));
        return static_cast<i64>(ExcavationCeilSqrt(lengthSq / 4 + (lengthSq % 4 != 0 ? 1u : 0u))) + s.radiusCm + 1;
    };
    std::array<i64, 3> first{}, second{}, centre{};
    const i64 firstRadius = bounding(p, first), secondRadius = bounding(q, second);
    const i64 ox = second[0] - first[0], oy = second[1] - first[1], oz = second[2] - first[2];
    const i64 distance = static_cast<i64>(ExcavationCeilSqrt(ExcavationNormSq(ox, oy, oz)));
    i64 radius = 0;
    if (distance + secondRadius <= firstRadius) {
        centre = first; radius = firstRadius;
    } else if (distance + firstRadius <= secondRadius) {
        centre = second; radius = secondRadius;
    } else {
        const i64 enclosing = (distance + firstRadius + secondRadius + 1) / 2;
        const i64 shift = std::clamp(enclosing - firstRadius, i64(0), distance);
        centre = {first[0] + ox * shift / distance, first[1] + oy * shift / distance, first[2] + oz * shift / distance};
        radius = enclosing + 2;
    }
    if (radius > radiusLimit) return false;
    cover = ExcavationPrimitive{};
    cover.ax = static_cast<i32>(centre[0]);
    cover.ay = static_cast<i32>(centre[1]);
    cover.az = static_cast<i32>(centre[2]);
    cover.radiusCm = static_cast<u16>(radius);
    cover.kind = ExcavationKind::Merged;
    return true;
}
// Frees one slot of a cell by replacing a pair with one primitive that holds both. The 64 pairs
// whose union box adds least (ties: smaller union, then lowest slots) are candidates. Each offers
// containment, which keeps the outer primitive unchanged (including its kind, so a tunnel still
// chains), the farthest-pair capsule in either orientation and the enclosing sphere. A cover must
// be a valid record, anchored in this cell and not protected. Of all acceptable covers within the
// preferred limits, the one adding the least volume proxy (4r^3 + 3r^2 L, proportional to capsule
// volume) over the larger of its pair wins; ties keep the earlier candidate and cover. Only when
// none fits are the escalated limits tried. Choosing the least-growing cover, rather than the
// first acceptable one, keeps covers small enough to merge again. The cover takes the first slot
// and the last primitive moves into the second: two slot writes. Returns false, with the cell
// unchanged, when no candidate is acceptable.
template <class Protect>
bool MergeCheapestExcavationPair(ExcavationCell& cell, i32 planetRadiusCm, const Protect& isProtected, ExcavationWrites& writes) {
    if (!ValidExcavationPlanetRadius(planetRadiusCm) || !ValidExcavationKey(cell.key) ||
        cell.count < 2 || cell.count > ExcavationMaxPrimitives) return false;
    const i32 count = cell.count;
    std::array<i32, ExcavationMaxPrimitives> lowX{}, lowY{}, lowZ{}, highX{}, highY{}, highZ{};
    std::array<i64, ExcavationMaxPrimitives> boxVolume{};
    for (i32 slot = 0; slot < count; ++slot) {
        const std::size_t index = static_cast<std::size_t>(slot);
        std::array<i32, 3> lo{}, hi{};
        ExcavationBounds(ExcavationSlot(cell, slot), lo, hi);
        lowX[index] = lo[0]; lowY[index] = lo[1]; lowZ[index] = lo[2];
        highX[index] = hi[0]; highY[index] = hi[1]; highZ[index] = hi[2];
        boxVolume[index] = std::min(ExcavationExtentLimitCm, i64(hi[0]) - lo[0]) *
            std::min(ExcavationExtentLimitCm, i64(hi[1]) - lo[1]) * std::min(ExcavationExtentLimitCm, i64(hi[2]) - lo[2]);
    }
    std::array<ExcavationMergeCandidate, ExcavationMergeCandidates> ranked{};
    i32 held = 0;
    for (i32 i = 0; i < count; ++i) {
        const std::size_t first = static_cast<std::size_t>(i);
        for (i32 j = i + 1; j < count; ++j) {
            const std::size_t second = static_cast<std::size_t>(j);
            const i64 extentX = std::min(ExcavationExtentLimitCm, i64(std::max(highX[first], highX[second])) - std::min(lowX[first], lowX[second]));
            const i64 extentY = std::min(ExcavationExtentLimitCm, i64(std::max(highY[first], highY[second])) - std::min(lowY[first], lowY[second]));
            const i64 extentZ = std::min(ExcavationExtentLimitCm, i64(std::max(highZ[first], highZ[second])) - std::min(lowZ[first], lowZ[second]));
            ExcavationMergeCandidate candidate;
            candidate.unionVolume = extentX * extentY * extentZ;
            candidate.addedVolume = candidate.unionVolume - std::max(boxVolume[first], boxVolume[second]);
            candidate.first = i;
            candidate.second = j;
            if (held == ExcavationMergeCandidates && !ExcavationCandidateBefore(candidate, ranked[0])) continue;
            if (held < ExcavationMergeCandidates) {
                ranked[static_cast<std::size_t>(held++)] = candidate;
                std::push_heap(ranked.begin(), ranked.begin() + held, ExcavationCandidateBefore);
            } else {
                std::pop_heap(ranked.begin(), ranked.begin() + held, ExcavationCandidateBefore);
                ranked[static_cast<std::size_t>(held - 1)] = candidate;
                std::push_heap(ranked.begin(), ranked.begin() + held, ExcavationCandidateBefore);
            }
        }
    }
    std::sort(ranked.begin(), ranked.begin() + held, ExcavationCandidateBefore);
    const i32 planet = ExcavationKeyPlanet(cell.key);
    auto acceptable = [&](const ExcavationPrimitive& cover) {
        u32 key = 0;
        return ValidExcavationPrimitive(planetRadiusCm, cover) && ExcavationCellOf(planet, cover.ax, cover.ay, cover.az, key) &&
            key == cell.key && !isProtected(cover);
    };
    for (i32 pass = 0; pass < 2; ++pass) {
        const i64 radiusLimit = pass == 0 ? ExcavationMergeRadiusCm : ExcavationMaxRadiusCm;
        const i64 lengthLimit = pass == 0 ? ExcavationMergeLengthCm : ExcavationMaxLengthCm;
        ExcavationPrimitive best;
        i64 bestAdded = INT64_MAX;
        i32 bestFirst = -1, bestSecond = -1;
        for (i32 n = 0; n < held && bestAdded > 0; ++n) {
            const ExcavationMergeCandidate& pair = ranked[static_cast<std::size_t>(n)];
            const ExcavationPrimitive& p = ExcavationSlot(cell, pair.first);
            const ExcavationPrimitive& q = ExcavationSlot(cell, pair.second);
            // A cover holds both, so it is never smaller than the larger; containment adds nothing.
            const i64 larger = std::max(ExcavationVolumeProxy(p), ExcavationVolumeProxy(q));
            auto consider = [&](const ExcavationPrimitive& cover) {
                if (!acceptable(cover)) return;
                const i64 added = ExcavationVolumeProxy(cover) - larger;
                if (added >= bestAdded) return;
                best = cover; bestAdded = added; bestFirst = pair.first; bestSecond = pair.second;
            };
            if (pass == 0 && ExcavationContains(p, q)) consider(p);
            if (pass == 0 && bestAdded > 0 && ExcavationContains(q, p)) consider(q);
            if (bestAdded == 0) break;
            std::array<i64, 3> from{}, to{};
            i64 capsuleRadius = 0;
            if (ExcavationFarthestPairCapsule(p, q, lengthLimit, radiusLimit, from, to, capsuleRadius)) {
                for (i32 orientation = 0; orientation < 2; ++orientation) {
                    const std::array<i64, 3>& anchor = orientation == 0 ? from : to;
                    const std::array<i64, 3>& end = orientation == 0 ? to : from;
                    ExcavationPrimitive capsule;
                    capsule.ax = static_cast<i32>(anchor[0]);
                    capsule.ay = static_cast<i32>(anchor[1]);
                    capsule.az = static_cast<i32>(anchor[2]);
                    capsule.dx = static_cast<i16>(end[0] - anchor[0]);
                    capsule.dy = static_cast<i16>(end[1] - anchor[1]);
                    capsule.dz = static_cast<i16>(end[2] - anchor[2]);
                    capsule.radiusCm = static_cast<u16>(capsuleRadius);
                    capsule.kind = ExcavationKind::Merged;
                    const i64 before = bestAdded;
                    consider(capsule);
                    if (bestAdded < before) break; // the reverse orientation is the same shape
                }
            }
            ExcavationPrimitive sphere;
            if (ExcavationEnclosingSphere(p, q, radiusLimit, sphere)) consider(sphere);
        }
        if (bestFirst < 0) continue;
        const i32 last = count - 1;
        ExcavationSlot(cell, bestFirst) = best;
        if (bestSecond != last) ExcavationSlot(cell, bestSecond) = ExcavationSlot(cell, last);
        ExcavationSlot(cell, last) = ExcavationPrimitive{};
        cell.count = last;
        NoteExcavationWrite(writes, bestFirst);
        NoteExcavationWrite(writes, bestSecond);
        writes.countAfter = last;
        return true;
    }
    return false;
}

// ---------------------------------------------------------------- cutting
// Applies one authoritative cut. nearby must include the cell's own primitives and every
// primitive of other cells whose box meets the cut; it is read before the cell changes, so it
// may alias the cell. The host shrinks the radius away from protected volumes before calling;
// isProtected filters chains and merges. In order:
//   1. validate, or return Invalid / WrongCell;
//   2. clamp the radius above the cut floor, then above the depth limit below the local surface,
//      or return BelowFloor / TooDeep;
//   3. count new solid, or return NoSolid (air, existing voids and repeated cuts change nothing);
//   4. a tunnel cut extends the first stored tunnel capsule that can chain it: Extended;
//   5. otherwise the sphere is appended, a full cell first merging its cheapest pair: Applied,
//      or Saturated with the cell unchanged when no pair can merge.
template <class Protect>
ExcavationCutResult ApplyExcavationCut(ExcavationCell& cell, std::span<const ExcavationPrimitive> nearby,
    i32 planetRadiusCm, const ExcavationLimits& limits, const ExcavationCut& cut, const Protect& isProtected) {
    ExcavationCutResult result;
    result.writes.countAfter = cell.count;
    const i64 surface = cut.surfaceRadiusCm;
    if (!ValidExcavationPlanetRadius(planetRadiusCm) || !ValidExcavationLimits(limits) || !ValidExcavationKey(cell.key) ||
        cell.count < 0 || cell.count > ExcavationMaxPrimitives ||
        cut.radiusCm < ExcavationMinRadiusCm || cut.radiusCm > ExcavationMaxCutRadiusCm ||
        surface < i64(planetRadiusCm) - ExcavationMaxAboveDatumCm || surface > i64(planetRadiusCm) + ExcavationMaxAboveDatumCm ||
        (cut.kind != ExcavationKind::Crater && cut.kind != ExcavationKind::Tunnel) ||
        (cut.x == 0 && cut.y == 0 && cut.z == 0)) return result;
    u32 key = 0;
    if (!ExcavationCellOf(ExcavationKeyPlanet(cell.key), cut.x, cut.y, cut.z, key) || key != cell.key) {
        result.outcome = ExcavationOutcome::WrongCell;
        return result;
    }
    // floor(|c|) - r' = limit + 1 keeps every point of the clamped sphere above the limit.
    const i64 centreRadius = static_cast<i64>(ExcavationIsqrt(ExcavationNormSq(cut.x, cut.y, cut.z)));
    i64 radius = cut.radiusCm;
    const i64 floorRadius = i64(planetRadiusCm) - ExcavationCutFloorDepthCm;
    if (centreRadius - radius < floorRadius) {
        radius = centreRadius - floorRadius - 1;
        if (radius < ExcavationMinRadiusCm) { result.outcome = ExcavationOutcome::BelowFloor; return result; }
    }
    const i64 depthRadius = surface - limits.maxDepthBelowSurfaceCm;
    if (centreRadius - radius < depthRadius) {
        radius = centreRadius - depthRadius - 1;
        if (radius < ExcavationMinRadiusCm) { result.outcome = ExcavationOutcome::TooDeep; return result; }
    }
    result.radiusCm = static_cast<i32>(radius);
    const i64 removed = ExcavationRemovedSolidCm3(nearby, cut.x, cut.y, cut.z, radius, surface);
    if (removed == 0) {
        result.outcome = ExcavationOutcome::NoSolid;
        return result;
    }
    if (cut.kind == ExcavationKind::Tunnel) {
        for (i32 slot = 0; slot < cell.count; ++slot) {
            ExcavationPrimitive proposal;
            if (!ExcavationChainProposal(ExcavationSlot(cell, slot), cut, radius, proposal) ||
                !ValidExcavationPrimitive(planetRadiusCm, proposal) || isProtected(proposal)) continue;
            ExcavationSlot(cell, slot) = proposal;
            NoteExcavationWrite(result.writes, slot);
            result.outcome = ExcavationOutcome::Extended;
            result.removedSolidCm3 = removed;
            return result;
        }
    }
    ExcavationPrimitive added;
    added.ax = cut.x;
    added.ay = cut.y;
    added.az = cut.z;
    added.radiusCm = static_cast<u16>(radius);
    added.kind = cut.kind;
    if (!ValidExcavationPrimitive(planetRadiusCm, added)) return result;
    if (cell.count == ExcavationMaxPrimitives && !MergeCheapestExcavationPair(cell, planetRadiusCm, isProtected, result.writes)) {
        result.outcome = ExcavationOutcome::Saturated;
        result.writes = ExcavationWrites{};
        result.writes.countAfter = cell.count;
        return result;
    }
    ExcavationSlot(cell, cell.count) = added;
    NoteExcavationWrite(result.writes, cell.count);
    ++cell.count;
    result.writes.countAfter = cell.count;
    result.outcome = ExcavationOutcome::Applied;
    result.removedSolidCm3 = removed;
    return result;
}
} // namespace lc
