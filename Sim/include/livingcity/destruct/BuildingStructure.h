#pragma once
#include "livingcity/core/Core.h"
#include <algorithm>
#include <array>
#include <span>

namespace lc {
// A bounded storey chain: four regional supports carry each floor and its upper
// neighbours. Positions are quantized by the host before becoming commands.
constexpr i32 StructureMaxFloors = 256;
constexpr i32 StructureSupportsPerFloor = 4;
constexpr i32 StructureSupportCount = StructureMaxFloors * StructureSupportsPerFloor;
constexpr i32 StructureFullIntegrity = 120000; // hundredths of legacy integrity
// The aggregate glass mask is a legacy, eighteen-storey save field. New impacts use
// local openings (including above floor 32), never a shift by an unbounded floor.
constexpr u32 StructureGlassMask = (1u << 18) - 1u;

// Breaches are local openings: spheres in the building's own frame, in centimetres. X runs
// across the width, Y across the depth, Z up from the ground-floor datum. The host packs
// each into five u16 fields: x, y, z-low, radius/glass flag, z-high (signed 32-bit z).
// 256 openings bound the opening array at 1,280 words (2.5 KiB). A full
// record merges its two closest openings instead of refusing the next hit, so a building
// can always be shot further, down to its foundation.
constexpr i32 StructureMaxBreaches = 256;
constexpr i32 StructureBreachFields = 5;
constexpr i32 StructureBreachFieldCount = StructureMaxBreaches * StructureBreachFields;
constexpr i32 StructureBreachMarginCm = 900;     // how far beside or below the walls a hit may land
constexpr i32 StructureBreachRoofMarginCm = 1300; // how far above the standing storeys (antennas)
constexpr i32 StructureRuinBandCm = 40;          // openings reaching below a fallen ceiling persist
constexpr i32 StructureBreachReachCm = 6000;     // stored |x| and |y| bound
constexpr i32 StructureBreachMinZCm = -1000;
constexpr i32 StructureBreachMaxZCm = 256 * 600 + StructureBreachRoofMarginCm;
constexpr i32 StructureBreachRadiusLimitCm = 2000;
constexpr u16 StructureBreachGlassFlag = 0x8000;
constexpr i32 StructureWallSampleCm = 50;

enum class BreachKind : u8 { Structure = 0, Glass = 1 };
struct StructureBreach {
    i16 x = 0, y = 0;
    i32 z = 0;
    u16 radius = 0;
    BreachKind kind = BreachKind::Structure;
};
// The footprint a breach is measured against. Walls stand on the rectangle's edges.
struct StructureShape {
    i32 floors = 1;
    i32 widthCm = 0;
    i32 depthCm = 0;
    i32 floorHeightCm = 480;
};
struct StructureLimits {
    i32 supportStrength = 18000;
    // Columns that must still stand for a storey to carry itself. At 2, three of a storey's
    // four columns have to fail before it goes; one blown corner leaves a hole, not a ruin.
    // When it does go it goes whole: SettleStructure takes the complete storey and every
    // storey above it, never a quadrant.
    i32 requiredSupports = 2;
    i32 breachMaxRadiusCm = 260;
    i32 breachGrowthCm = 14;
    // A regional support also fails once this share of its two wall halves is open. Opening
    // one whole face of a storey takes both regions on that face to about half.
    i32 wallLossPercent = 45;
};
// A charge somewhere near the building. The opening is made at the nearest surviving
// surface point; every support region of that storey takes load that falls off with the
// square of its distance from the charge itself. radiusCm is the structural reach.
struct StructureBlast {
    i32 centreX = 0, centreY = 0, centreZ = 0;
    i32 surfaceX = 0, surfaceY = 0, surfaceZ = 0;
    i32 radiusCm = 0;
    i32 breachRadiusCm = 0;
    i32 damage = 0; // peak support load, hundredths of legacy integrity
};
struct BuildingStructure {
    i32 integrity = StructureFullIntegrity;
    u32 brokenGlassFloors = 0;
    std::array<u16, StructureSupportCount> supportDamage{};
    i32 collapsedFromFloor = StructureMaxFloors;
    std::array<StructureBreach, StructureMaxBreaches> breaches{};
    i32 breachCount = 0;
};
enum class StructureCondition { Intact, Damaged, Severe, PartialCollapse, MajorCollapse };

inline u64 StructureIsqrt(u64 value) {
    if (value < 2) return value;
    u64 x = value, y = (x + 1) / 2;
    while (y < x) { x = y; y = (x + value / x) / 2; }
    return x;
}
inline i64 StructureDistanceSq(const StructureBreach& b, i32 x, i32 y, i32 z) {
    const i64 dx = i64(b.x) - x, dy = i64(b.y) - y, dz = i64(b.z) - z;
    return dx * dx + dy * dy + dz * dz;
}
inline i64 StructureBoxDistanceSq(i32 x, i32 y, i32 z, i32 x0, i32 x1, i32 y0, i32 y1, i32 z0, i32 z1) {
    const i64 dx = x < x0 ? i64(x0) - x : x > x1 ? i64(x) - x1 : 0;
    const i64 dy = y < y0 ? i64(y0) - y : y > y1 ? i64(y) - y1 : 0;
    const i64 dz = z < z0 ? i64(z0) - z : z > z1 ? i64(z) - z1 : 0;
    return dx * dx + dy * dy + dz * dz;
}

inline i32 LegacyStandingFloors(i32 integrity, i32 floors) {
    floors = std::clamp(floors, 0, StructureMaxFloors);
    if (floors == 0 || integrity <= 0) return 0;
    if (integrity <= 30000) return std::max(1, floors / 3);
    if (integrity <= 65000) return std::max(1, floors * 2 / 3);
    return floors;
}
// Integrity is a record of blast load. Before save schema 6 it also removed whole thirds of a
// building; restoring such a record folds that ceiling in once, so nothing is repaired.
inline void FoldLegacyIntegrity(BuildingStructure& state, i32 floors) {
    state.collapsedFromFloor = std::min(state.collapsedFromFloor, LegacyStandingFloors(state.integrity, floors));
}
inline i32 StandingFloors(i32 collapsedFromFloor, i32 floors) {
    return std::min(std::clamp(floors, 0, StructureMaxFloors), std::clamp(collapsedFromFloor, 0, StructureMaxFloors));
}
inline i32 StandingFloors(const BuildingStructure& state, i32 floors) {
    return StandingFloors(state.collapsedFromFloor, floors);
}
inline bool ValidBreach(const StructureBreach& b) {
    return b.radius >= 1 && b.radius <= StructureBreachRadiusLimitCm &&
        b.x >= -StructureBreachReachCm && b.x <= StructureBreachReachCm &&
        b.y >= -StructureBreachReachCm && b.y <= StructureBreachReachCm &&
        b.z >= StructureBreachMinZCm && b.z <= StructureBreachMaxZCm &&
        (b.kind == BreachKind::Structure || b.kind == BreachKind::Glass);
}
inline bool ValidStructure(const BuildingStructure& state) {
    if (state.integrity < 0 || state.integrity > StructureFullIntegrity ||
        (state.brokenGlassFloors & ~StructureGlassMask) != 0 ||
        state.collapsedFromFloor < 0 || state.collapsedFromFloor > StructureMaxFloors ||
        state.breachCount < 0 || state.breachCount > StructureMaxBreaches) return false;
    for (i32 i = 0; i < state.breachCount; ++i)
        if (!ValidBreach(state.breaches[static_cast<std::size_t>(i)])) return false;
    return true;
}
inline bool ValidShape(const StructureShape& shape) {
    return shape.floors >= 1 && shape.floors <= StructureMaxFloors &&
        shape.widthCm >= 100 && shape.widthCm <= 2 * (StructureBreachReachCm - StructureBreachMarginCm) &&
        shape.depthCm >= 100 && shape.depthCm <= 2 * (StructureBreachReachCm - StructureBreachMarginCm) &&
        shape.floorHeightCm >= 100 && shape.floorHeightCm <= 2000;
}
inline bool ValidLimits(const StructureLimits& limits) {
    return limits.supportStrength >= 1 && limits.supportStrength <= 65535 &&
        limits.requiredSupports >= 1 && limits.requiredSupports <= StructureSupportsPerFloor &&
        limits.breachMaxRadiusCm >= 1 && limits.breachMaxRadiusCm <= StructureBreachRadiusLimitCm &&
        limits.breachGrowthCm >= 0 && limits.breachGrowthCm <= StructureBreachRadiusLimitCm &&
        limits.wallLossPercent >= 1 && limits.wallLossPercent <= 100;
}
inline void PackBreach(const StructureBreach& b, u16* out) {
    out[0] = static_cast<u16>(b.x);
    out[1] = static_cast<u16>(b.y);
    out[2] = static_cast<u16>(b.z);
    out[3] = static_cast<u16>(b.radius | (b.kind == BreachKind::Glass ? StructureBreachGlassFlag : 0));
    out[4] = static_cast<u16>(static_cast<u32>(b.z) >> 16);
}
inline StructureBreach UnpackBreach(const u16* in) {
    StructureBreach b;
    b.x = static_cast<i16>(in[0]);
    b.y = static_cast<i16>(in[1]);
    b.z = static_cast<i32>(u32(in[2]) | (u32(in[4]) << 16));
    b.radius = static_cast<u16>(in[3] & ~StructureBreachGlassFlag);
    b.kind = (in[3] & StructureBreachGlassFlag) ? BreachKind::Glass : BreachKind::Structure;
    return b;
}
// Empty support data is a pre-support save; empty breach data predates local openings.
// Restoring never invents lost floors or repairs them.
inline bool RestoreStructure(BuildingStructure& out, i32 integrity, u32 glass,
    std::span<const u16> supports, i32 collapsedFromFloor = StructureMaxFloors,
    std::span<const u16> breaches = {}) {
    if (!supports.empty() && supports.size() != StructureSupportCount && supports.size() != 72) return false;
    if (breaches.size() % StructureBreachFields != 0 || breaches.size() > StructureBreachFieldCount) return false;
    BuildingStructure candidate;
    candidate.integrity = integrity;
    candidate.brokenGlassFloors = glass;
    candidate.collapsedFromFloor = collapsedFromFloor;
    if (!supports.empty()) std::copy(supports.begin(), supports.end(), candidate.supportDamage.begin());
    candidate.breachCount = static_cast<i32>(breaches.size() / StructureBreachFields);
    for (i32 i = 0; i < candidate.breachCount; ++i)
        candidate.breaches[static_cast<std::size_t>(i)] = UnpackBreach(&breaches[static_cast<std::size_t>(i * StructureBreachFields)]);
    if (!ValidStructure(candidate)) return false;
    out = candidate;
    return true;
}

// Share, in percent, of one support region's walls on one storey that structure breaches
// have opened. A region owns the half of each of its two perimeter walls on its side of
// the centre lines; the walls are sampled on their centre planes. Allocation-free.
inline i32 WallOpenPercent(const BuildingStructure& state, const StructureShape& shape, i32 level, i32 region) {
    const i32 halfW = shape.widthCm / 2, halfD = shape.depthCm / 2;
    const i32 z0 = level * shape.floorHeightCm, z1 = z0 + shape.floorHeightCm;
    const i32 sx = (region & 1) ? 1 : -1, sy = (region & 2) ? 1 : -1;
    const i32 rx0 = sx > 0 ? 0 : -halfW, rx1 = sx > 0 ? halfW : 0;
    const i32 ry0 = sy > 0 ? 0 : -halfD, ry1 = sy > 0 ? halfD : 0;
    std::array<i32, StructureMaxBreaches> reach{};
    i32 reaching = 0;
    for (i32 i = 0; i < state.breachCount; ++i) {
        const StructureBreach& b = state.breaches[static_cast<std::size_t>(i)];
        if (b.kind != BreachKind::Structure) continue;
        if (StructureBoxDistanceSq(b.x, b.y, b.z, rx0, rx1, ry0, ry1, z0, z1) <= i64(b.radius) * b.radius)
            reach[static_cast<std::size_t>(reaching++)] = i;
    }
    if (reaching == 0) return 0;
    const i32 heights = std::max(1, (z1 - z0) / StructureWallSampleCm);
    const i32 alongW = std::max(1, halfW / StructureWallSampleCm), alongD = std::max(1, halfD / StructureWallSampleCm);
    i32 total = 0, open = 0;
    auto sample = [&](i32 px, i32 py, i32 pz) {
        ++total;
        for (i32 k = 0; k < reaching; ++k) {
            const StructureBreach& b = state.breaches[static_cast<std::size_t>(reach[static_cast<std::size_t>(k)])];
            if (StructureDistanceSq(b, px, py, pz) <= i64(b.radius) * b.radius) { ++open; return; }
        }
    };
    for (i32 m = 0; m < heights; ++m) {
        const i32 pz = z0 + static_cast<i32>((2 * m + 1) * i64(z1 - z0) / (2 * heights));
        for (i32 k = 0; k < alongD; ++k)
            sample(sx * halfW, sy * static_cast<i32>((2 * k + 1) * i64(halfD) / (2 * alongD)), pz);
        for (i32 k = 0; k < alongW; ++k)
            sample(sx * static_cast<i32>((2 * k + 1) * i64(halfW) / (2 * alongW)), sy * halfD, pz);
    }
    return static_cast<i32>(i64(open) * 100 / total);
}
inline bool RegionFailed(const BuildingStructure& state, const StructureShape* shape, i32 level, i32 region, const StructureLimits& limits) {
    if (state.supportDamage[static_cast<std::size_t>(level * StructureSupportsPerFloor + region)] >= limits.supportStrength) return true;
    return shape && WallOpenPercent(state, *shape, level, region) >= limits.wallLossPercent;
}
// Collapse is monotonic: a storey left with too few supports brings down every storey above
// it. Only storeys in [firstLevel, lastLevel] can have changed since the previous settle.
// Without a shape only support damage counts, which is the pre-breach rule.
inline void SettleStructure(BuildingStructure& state, i32 floors, i32 firstLevel, i32 lastLevel,
    const StructureLimits& limits, const StructureShape* shape) {
    i32 standing = StandingFloors(state, floors);
    const i32 last = std::min(standing - 1, lastLevel);
    for (i32 level = std::max(0, firstLevel); level <= last; ++level) {
        i32 intact = 0;
        for (i32 region = 0; region < StructureSupportsPerFloor; ++region)
            if (!RegionFailed(state, shape, level, region, limits)) ++intact;
        if (intact < limits.requiredSupports) { standing = level; break; }
    }
    state.collapsedFromFloor = std::min(state.collapsedFromFloor, standing);
    if (!shape || standing >= floors) return;
    // Openings wholly inside fallen storeys describe nothing; free their slots in order. The
    // standing top slab, foundation and ground slab lie within the ruin band.
    const i64 ceiling = i64(standing) * shape->floorHeightCm + StructureRuinBandCm;
    i32 kept = 0;
    for (i32 i = 0; i < state.breachCount; ++i) {
        const StructureBreach b = state.breaches[static_cast<std::size_t>(i)];
        if (i64(b.z) - b.radius >= ceiling) continue;
        state.breaches[static_cast<std::size_t>(kept++)] = b;
    }
    for (i32 i = kept; i < state.breachCount; ++i) state.breaches[static_cast<std::size_t>(i)] = StructureBreach{};
    state.breachCount = kept;
}
// Replaces the two closest openings of one kind with the smallest sphere holding both. It
// frees a slot without restoring anything either had opened. Ties keep the lowest slots.
// Returns the merged slot, or -1 when no pair fits inside the radius limit.
inline i32 MergeClosestBreaches(BuildingStructure& state) {
    i32 bestI = -1, bestJ = -1;
    i64 bestGap = 0;
    StructureBreach bestMerged;
    for (i32 i = 0; i < state.breachCount; ++i) {
        const StructureBreach& a = state.breaches[static_cast<std::size_t>(i)];
        for (i32 j = i + 1; j < state.breachCount; ++j) {
            const StructureBreach& b = state.breaches[static_cast<std::size_t>(j)];
            if (a.kind != b.kind) continue;
            const i64 distanceSq = StructureDistanceSq(a, b.x, b.y, b.z);
            if (bestI >= 0) {
                // Only a pair closer than the best gap so far needs its exact distance.
                const i64 limit = bestGap + a.radius + b.radius;
                if (limit <= 0 || distanceSq >= limit * limit) continue;
            }
            const i64 distance = static_cast<i64>(StructureIsqrt(static_cast<u64>(distanceSq)));
            const i64 gap = distance - a.radius - b.radius;
            if (bestI >= 0 && gap >= bestGap) continue;
            StructureBreach merged = a;
            if (distance + b.radius <= a.radius) {
                merged = a;
            } else if (distance + a.radius <= b.radius) {
                merged = b;
            } else {
                // One centimetre of slack covers the integer rounding of the centre.
                const i64 radius = (distance + a.radius + b.radius + 1) / 2 + 1;
                if (radius > StructureBreachRadiusLimitCm) continue;
                const i64 shift = radius - a.radius;
                merged.x = static_cast<i16>(a.x + (i64(b.x) - a.x) * shift / distance);
                merged.y = static_cast<i16>(a.y + (i64(b.y) - a.y) * shift / distance);
                merged.z = static_cast<i32>(a.z + (i64(b.z) - a.z) * shift / distance);
                merged.radius = static_cast<u16>(radius);
            }
            bestI = i; bestJ = j; bestGap = gap; bestMerged = merged;
        }
    }
    if (bestI < 0) return -1;
    state.breaches[static_cast<std::size_t>(bestI)] = bestMerged;
    for (i32 k = bestJ; k + 1 < state.breachCount; ++k)
        state.breaches[static_cast<std::size_t>(k)] = state.breaches[static_cast<std::size_t>(k + 1)];
    state.breaches[static_cast<std::size_t>(--state.breachCount)] = StructureBreach{};
    return bestI;
}
// Opens a new breach or widens the one a hit lands inside. Returns the changed slot, or -1.
// A full record first merges its closest pair; that slot is reported through merged.
inline i32 OpenBreach(BuildingStructure& state, i32 x, i32 y, i32 z, i32 radius, BreachKind kind,
    const StructureLimits& limits, i32* merged = nullptr) {
    if (merged) *merged = -1;
    auto widen = [&](StructureBreach& b) {
        const i32 widened = std::min(limits.breachMaxRadiusCm, std::max(i32(b.radius) + limits.breachGrowthCm, radius));
        if (widened <= b.radius) return false;
        b.radius = static_cast<u16>(widened);
        return true;
    };
    // When nothing holding the hit can widen, the hit struck what is left of a rim and opens
    // a small opening of its own. Only a hit near the centre of a full-size opening, where
    // nothing is left to strike, is refused.
    bool centred = false;
    for (i32 i = 0; i < state.breachCount; ++i) {
        StructureBreach& b = state.breaches[static_cast<std::size_t>(i)];
        const i64 inner = i64(b.radius) * 3 / 4, distance = StructureDistanceSq(b, x, y, z);
        if (b.kind != kind || distance > inner * inner) continue;
        if (widen(b)) return i;
        centred = centred || distance * 16 <= i64(b.radius) * b.radius;
    }
    if (centred) return -1;
    if (state.breachCount >= StructureMaxBreaches) {
        const i32 slot = MergeClosestBreaches(state);
        if (slot < 0) return -1;
        if (merged) *merged = slot;
    }
    StructureBreach& b = state.breaches[static_cast<std::size_t>(state.breachCount)];
    b.x = static_cast<i16>(x); b.y = static_cast<i16>(y); b.z = z;
    b.radius = static_cast<u16>(radius); b.kind = kind;
    return state.breachCount++;
}
// A fully fallen building still has a foundation and ground slab to break.
inline bool BreachPointInReach(const BuildingStructure& state, const StructureShape& shape, i32 x, i32 y, i32 z) {
    const i32 standing = StandingFloors(state, shape.floors);
    return x >= -shape.widthCm / 2 - StructureBreachMarginCm && x <= shape.widthCm / 2 + StructureBreachMarginCm &&
        y >= -shape.depthCm / 2 - StructureBreachMarginCm && y <= shape.depthCm / 2 + StructureBreachMarginCm &&
        z >= -StructureBreachMarginCm && z < standing * shape.floorHeightCm + StructureBreachRoofMarginCm;
}
// An opening wholly above a fallen ceiling would be released at once and open nothing.
inline bool BreachAboveRuin(const BuildingStructure& state, const StructureShape& shape, i32 z, i32 radius) {
    const i32 standing = StandingFloors(state, shape.floors);
    return standing < shape.floors && i64(z) - radius >= i64(standing) * shape.floorHeightCm + StructureRuinBandCm;
}
inline i32 BreachLevel(i32 z, const StructureShape& shape) {
    return z < 0 ? -1 : z / shape.floorHeightCm;
}
// A projectile opens or widens one breach where it lands. Structure breaches can fail a
// storey through lost wall area; glass breaches only clear glazing. Nothing changes, and
// false is returned, when the hit is invalid or opens nothing new.
inline bool ApplyBreach(BuildingStructure& state, const StructureShape& shape, i32 x, i32 y, i32 z,
    i32 radiusCm, BreachKind kind, const StructureLimits& limits = {}) {
    if (!ValidStructure(state) || !ValidShape(shape) || !ValidLimits(limits) || radiusCm < 1 ||
        (kind != BreachKind::Structure && kind != BreachKind::Glass) || !BreachPointInReach(state, shape, x, y, z)) return false;
    radiusCm = std::min(radiusCm, limits.breachMaxRadiusCm);
    if (BreachAboveRuin(state, shape, z, radiusCm)) return false;
    BuildingStructure next = state;
    i32 merged = -1;
    const i32 slot = OpenBreach(next, x, y, z, radiusCm, kind, limits, &merged);
    if (slot < 0) return false;
    i32 first = shape.floors, last = -1;
    for (const i32 changed : {slot, merged}) {
        if (changed < 0) continue;
        const StructureBreach& b = next.breaches[static_cast<std::size_t>(changed)];
        if (b.kind != BreachKind::Structure) continue;
        first = std::min(first, BreachLevel(i32(b.z) - b.radius, shape));
        last = std::max(last, BreachLevel(i32(b.z) + b.radius, shape));
    }
    if (last >= 0) SettleStructure(next, shape.floors, first, last, limits, &shape);
    state = next;
    return true;
}
// A charge opens the nearest surface and loads the support regions of that storey.
inline bool ApplyBlast(BuildingStructure& state, const StructureShape& shape, const StructureBlast& blast,
    const StructureLimits& limits = {}) {
    if (!ValidStructure(state) || !ValidShape(shape) || !ValidLimits(limits) ||
        blast.radiusCm < 1 || blast.radiusCm > 100000 || blast.breachRadiusCm < 1 || blast.damage <= 0 ||
        !BreachPointInReach(state, shape, blast.surfaceX, blast.surfaceY, blast.surfaceZ)) return false;
    const i64 reach = blast.radiusCm;
    StructureBreach surface;
    surface.x = static_cast<i16>(blast.surfaceX); surface.y = static_cast<i16>(blast.surfaceY); surface.z = blast.surfaceZ;
    const i64 standoff = static_cast<i64>(StructureIsqrt(static_cast<u64>(StructureDistanceSq(surface, blast.centreX, blast.centreY, blast.centreZ))));
    if (standoff >= reach) return false;
    const i32 standing = StandingFloors(state, shape.floors);
    BuildingStructure next = state;
    const i32 damage = std::min(blast.damage, StructureFullIntegrity);
    next.integrity = std::max(0, next.integrity - damage);
    const i32 opening = static_cast<i32>(std::max<i64>(1, i64(std::min(blast.breachRadiusCm, limits.breachMaxRadiusCm)) * (reach - standoff) / reach));
    i32 merged = -1;
    const i32 slot = BreachAboveRuin(next, shape, blast.surfaceZ, opening) ? -1
        : OpenBreach(next, blast.surfaceX, blast.surfaceY, blast.surfaceZ, opening, BreachKind::Structure, limits, &merged);
    // A ruin has no storey left to load; its foundation still takes the opening.
    const i32 level = standing > 0 ? std::clamp(blast.surfaceZ / shape.floorHeightCm, 0, standing - 1) : -1;
    const i32 halfW = shape.widthCm / 2, halfD = shape.depthCm / 2;
    const i32 z0 = level * shape.floorHeightCm, z1 = z0 + shape.floorHeightCm;
    for (i32 region = 0; level >= 0 && region < StructureSupportsPerFloor; ++region) {
        const i32 x0 = (region & 1) ? 0 : -halfW, x1 = (region & 1) ? halfW : 0;
        const i32 y0 = (region & 2) ? 0 : -halfD, y1 = (region & 2) ? halfD : 0;
        const i64 distance = static_cast<i64>(StructureIsqrt(static_cast<u64>(
            StructureBoxDistanceSq(blast.centreX, blast.centreY, blast.centreZ, x0, x1, y0, y1, z0, z1))));
        if (distance >= reach) continue;
        // Load falls with the square of the remaining reach: a charge placed against a wall
        // fails the supports it touches, one set off across the street only scars them.
        auto& load = next.supportDamage[static_cast<std::size_t>(level * StructureSupportsPerFloor + region)];
        load = static_cast<u16>(std::min<i64>(65535, i64(load) + i64(damage) * (reach - distance) * (reach - distance) / (reach * reach)));
    }
    i32 first = level >= 0 ? level : shape.floors, last = level;
    for (const i32 changed : {slot, merged}) {
        if (changed < 0) continue;
        const StructureBreach& b = next.breaches[static_cast<std::size_t>(changed)];
        first = std::min(first, BreachLevel(i32(b.z) - b.radius, shape));
        last = std::max(last, BreachLevel(i32(b.z) + b.radius, shape));
    }
    if (slot < 0 && level < 0) return false;
    SettleStructure(next, shape.floors, first, last, limits, &shape);
    state = next;
    return true;
}
// Excavation under a building takes away what a ground-floor column stands on. The share of
// one region's foundation footprint that has been dug out loads that column in proportion, so
// a fully undermined quadrant fails it outright and three undermined quadrants bring the whole
// building down through the ordinary chain. Monotonic: re-reporting the same hole changes
// nothing, and filling a hole back in does not repair a column that already failed.
inline bool ApplyGroundLoss(BuildingStructure& state, const StructureShape& shape, i32 region,
    i32 lostPercent, const StructureLimits& limits = {}) {
    if (!ValidStructure(state) || !ValidShape(shape) || !ValidLimits(limits) ||
        region < 0 || region >= StructureSupportsPerFloor || lostPercent <= 0) return false;
    if (StandingFloors(state, shape.floors) <= 0) return false;
    auto& load = state.supportDamage[static_cast<std::size_t>(region)];
    const i64 wanted = i64(limits.supportStrength) * std::min(lostPercent, 100) / 100;
    if (wanted <= load) return false;
    load = static_cast<u16>(std::min<i64>(65535, wanted));
    // Only the ground storey has ground under it; the chain above follows from there.
    SettleStructure(state, shape.floors, 0, 0, limits, &shape);
    return true;
}
// The support-only impact rule, kept for callers that have no footprint.
inline bool ApplyStructuralImpact(BuildingStructure& state, i32 floors, i32 floor,
    i32 support, i32 damage, bool glass, const StructureLimits& limits = {}) {
    if (!ValidStructure(state) || floors < 1 || floors > StructureMaxFloors ||
        floor < 0 || floor >= StandingFloors(state, floors) ||
        support < 0 || support >= StructureSupportsPerFloor || damage <= 0 ||
        limits.supportStrength < 1 || limits.supportStrength > 65535 ||
        limits.requiredSupports < 1 || limits.requiredSupports > StructureSupportsPerFloor) return false;
    if (glass) {
        if (floor >= 18) return false; // Legacy aggregate API; use ApplyBreach at high floors.
        const u32 flag = 1u << floor;
        if (state.brokenGlassFloors & flag) return false;
        state.brokenGlassFloors |= flag;
        return true;
    }
    damage = std::min(damage, StructureFullIntegrity);
    state.integrity = std::max(0, state.integrity - damage);
    auto& regionalDamage = state.supportDamage[static_cast<std::size_t>(floor * StructureSupportsPerFloor + support)];
    regionalDamage = static_cast<u16>(std::min(65535, i32(regionalDamage) + damage));
    SettleStructure(state, floors, 0, floors - 1, limits, nullptr);
    return true;
}
inline StructureCondition Condition(const BuildingStructure& state, i32 floors) {
    const i32 standing = StandingFloors(state, floors);
    if (standing == 0 || standing * 2 < floors) return StructureCondition::MajorCollapse;
    if (standing < floors) return StructureCondition::PartialCollapse;
    if (std::any_of(state.supportDamage.begin(), state.supportDamage.end(), [](u16 d) { return d > 0; }))
        return state.integrity <= 90000 ? StructureCondition::Severe : StructureCondition::Damaged;
    return state.integrity < StructureFullIntegrity || state.brokenGlassFloors != 0 || state.breachCount > 0
        ? StructureCondition::Damaged : StructureCondition::Intact;
}
} // namespace lc
