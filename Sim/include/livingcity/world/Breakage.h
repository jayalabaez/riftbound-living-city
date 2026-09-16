#pragma once
#include "livingcity/core/Core.h"
#include <algorithm>
#include <span>

namespace lc {
// Whole-instance breakage (D-050). Everything in the world that is not a building or the
// terrain breaks as one piece: a tree falls, a boulder shatters, a lamp post drops. The host
// identifies each such instance by a deterministic 64-bit key inside a (system, planet, kind,
// slice) record, and this header owns the rules: the damage a piece needs, how a blast's damage
// falls off, sorted key records with a hard capacity, and scorch discs, which record burnt
// ground cover as blast footprints rather than one key per blade of grass.
//
// Breaking only ever removes. A record is a sorted set of keys, so equal content has equal
// bytes, and restoring a record continues exactly as an uninterrupted one. Allocation-free:
// the host owns every array and passes spans.
enum class BreakKind : u8 { Tree = 0, Boulder = 1, Shrub = 2, Fixture = 3, Landmark = 4, Count };
constexpr i32 BreakKindCount = static_cast<i32>(BreakKind::Count);
constexpr i32 BreakageSlices = 8;                 // records per (system, planet, kind)
constexpr i32 BreakageSliceCapacity = 4096;       // keys per record: 32 KB on the wire
constexpr i32 BreakageScorchCapacity = 2048;      // scorches per (system, planet): 32 KB on the wire
constexpr i32 BreakageScorchFields = 4;
constexpr i32 BreakageMinScorchRadiusCm = 100;
constexpr i32 BreakageMaxScorchRadiusCm = 3000;
constexpr i32 BreakageMaxScorchCoordCm = 100000000; // planet-relative centimetres, well past any surface
constexpr i32 BreakageMaxDamage = 1000000;

// Damage a piece must take before it breaks: a base per kind plus a term in its size, which is
// a tree's height, a boulder's or fixture's largest extent. Reviewed in destruction.json.
struct BreakLimits {
    i32 baseDamage[BreakKindCount] = {60, 90, 25, 30, 200};
    i32 damagePerMetre[BreakKindCount] = {12, 25, 0, 10, 10};
};
inline bool ValidBreakLimits(const BreakLimits& limits) {
    for (i32 kind = 0; kind < BreakKindCount; ++kind)
        if (limits.baseDamage[kind] < 1 || limits.baseDamage[kind] > BreakageMaxDamage ||
            limits.damagePerMetre[kind] < 0 || limits.damagePerMetre[kind] > BreakageMaxDamage) return false;
    return true;
}
inline i32 BreakThreshold(const BreakLimits& limits, BreakKind kind, i32 sizeCm) {
    const i32 index = static_cast<i32>(kind);
    if (index < 0 || index >= BreakKindCount || !ValidBreakLimits(limits)) return BreakageMaxDamage;
    const i64 size = std::clamp<i64>(sizeCm, 0, 100000);
    return static_cast<i32>(std::min<i64>(BreakageMaxDamage, limits.baseDamage[index] + limits.damagePerMetre[index] * size / 100));
}
// A blast's damage at a distance: the support rule's falloff, quadratic in the remaining reach.
inline i32 BlastDamageAt(i32 damage, i64 distanceCm, i64 reachCm) {
    if (damage <= 0 || reachCm <= 0 || distanceCm < 0 || distanceCm >= reachCm) return 0;
    const i64 remaining = reachCm - distanceCm;
    return static_cast<i32>(std::min<i64>(BreakageMaxDamage, i64(damage) * remaining * remaining / (reachCm * reachCm)));
}

// ---------------------------------------------------------------- key records
// A record is strictly ascending, so binary search answers membership and two machines
// holding the same keys hold the same bytes.
inline bool ValidBrokenKeys(std::span<const u64> keys) {
    if (keys.size() > static_cast<std::size_t>(BreakageSliceCapacity)) return false;
    for (std::size_t i = 1; i < keys.size(); ++i)
        if (keys[i] <= keys[i - 1]) return false;
    return true;
}
inline bool BrokenContains(std::span<const u64> keys, u64 key) {
    return std::binary_search(keys.begin(), keys.end(), key);
}
enum class BrokenInsert : u8 { Added, Present, Full };
// storage.size() is the record's capacity; count is how much of it is used.
inline BrokenInsert InsertBrokenKey(std::span<u64> storage, i32& count, u64 key) {
    const i32 capacity = static_cast<i32>(std::min<std::size_t>(storage.size(), static_cast<std::size_t>(BreakageSliceCapacity)));
    const i32 used = std::clamp(count, 0, capacity);
    u64* const end = storage.data() + used;
    u64* const at = std::lower_bound(storage.data(), end, key);
    if (at != end && *at == key) return BrokenInsert::Present;
    if (used >= capacity) return BrokenInsert::Full;
    for (u64* p = end; p != at; --p) *p = *(p - 1);
    *at = key;
    count = used + 1;
    return BrokenInsert::Added;
}
inline u64 BrokenDigest(std::span<const u64> keys) {
    Hasher hasher;
    hasher.U32(static_cast<u32>(keys.size()));
    for (const u64 key : keys) hasher.U64(key);
    return hasher.Value();
}
// The record a key belongs to, spread so that a busy area fills its slices evenly.
inline i32 BreakageSliceOf(u64 key) {
    return static_cast<i32>((key * 0x9E3779B97F4A7C15ull) >> 61);
}

// ---------------------------------------------------------------- scorches
// A blast burns and flattens ground cover inside a sphere at its centre. Planet-relative
// integer centimetres; packed as four i32 fields.
struct Scorch {
    i32 x = 0, y = 0, z = 0;
    i32 radiusCm = 0;
    friend bool operator==(const Scorch&, const Scorch&) = default;
};
inline bool ValidScorch(const Scorch& s) {
    return s.radiusCm >= BreakageMinScorchRadiusCm && s.radiusCm <= BreakageMaxScorchRadiusCm &&
        s.x >= -BreakageMaxScorchCoordCm && s.x <= BreakageMaxScorchCoordCm &&
        s.y >= -BreakageMaxScorchCoordCm && s.y <= BreakageMaxScorchCoordCm &&
        s.z >= -BreakageMaxScorchCoordCm && s.z <= BreakageMaxScorchCoordCm;
}
inline bool ValidScorchRecord(std::span<const Scorch> scorches) {
    if (scorches.size() > static_cast<std::size_t>(BreakageScorchCapacity)) return false;
    for (const Scorch& s : scorches)
        if (!ValidScorch(s)) return false;
    return true;
}
inline i64 ScorchDistanceSq(const Scorch& s, i32 x, i32 y, i32 z) {
    const i64 dx = i64(s.x) - x, dy = i64(s.y) - y, dz = i64(s.z) - z;
    return dx * dx + dy * dy + dz * dz;
}
inline bool Scorched(std::span<const Scorch> scorches, i32 x, i32 y, i32 z) {
    for (const Scorch& s : scorches)
        if (ScorchDistanceSq(s, x, y, z) <= i64(s.radiusCm) * s.radiusCm) return true;
    return false;
}
inline void PackScorch(const Scorch& s, i32* out) { out[0] = s.x; out[1] = s.y; out[2] = s.z; out[3] = s.radiusCm; }
inline Scorch UnpackScorch(const i32* in) { return Scorch{in[0], in[1], in[2], in[3]}; }
inline u64 ScorchDigest(std::span<const Scorch> scorches) {
    Hasher hasher;
    hasher.U32(static_cast<u32>(scorches.size()));
    for (const Scorch& s : scorches) { hasher.I32(s.x); hasher.I32(s.y); hasher.I32(s.z); hasher.I32(s.radiusCm); }
    return hasher.Value();
}
// The smallest sphere holding two; one centimetre of slack covers the rounded centre. The
// radius is not clamped: a merge past the limit is invalid, never a smaller sphere that
// would uncover ground.
inline Scorch EnclosingScorch(const Scorch& a, const Scorch& b) {
    const i64 distanceSq = ScorchDistanceSq(a, b.x, b.y, b.z);
    u64 root = 0;
    if (distanceSq > 0) {
        u64 x = 1; while (x * x < static_cast<u64>(distanceSq) && x < (u64(1) << 31)) x <<= 1;
        for (;;) { const u64 y = (x + static_cast<u64>(distanceSq) / x) / 2; if (y >= x) break; x = y; }
        root = x;
    }
    const i64 distance = static_cast<i64>(root);
    if (distance + b.radiusCm <= a.radiusCm) return a;
    if (distance + a.radiusCm <= b.radiusCm) return b;
    const i64 radius = (distance + a.radiusCm + b.radiusCm + 1) / 2 + 1;
    const i64 shift = radius - a.radiusCm;
    Scorch merged;
    merged.x = static_cast<i32>(a.x + (i64(b.x) - a.x) * shift / std::max<i64>(distance, 1));
    merged.y = static_cast<i32>(a.y + (i64(b.y) - a.y) * shift / std::max<i64>(distance, 1));
    merged.z = static_cast<i32>(a.z + (i64(b.z) - a.z) * shift / std::max<i64>(distance, 1));
    merged.radiusCm = static_cast<i32>(std::min<i64>(radius, i64(BreakageMaxScorchRadiusCm) + 1));
    return merged;
}
inline bool ScorchHolds(const Scorch& outer, const Scorch& inner) {
    const i64 slack = i64(outer.radiusCm) - inner.radiusCm;
    return slack >= 0 && ScorchDistanceSq(outer, inner.x, inner.y, inner.z) <= slack * slack;
}
constexpr i32 BreakageMergeCandidates = 64;
enum class ScorchAdd : u8 { Added, Merged, Covered, Full, Invalid };
// Appends a scorch. A scorch inside an existing one is Covered and changes nothing. A full
// record first replaces two scorches with their enclosing sphere, trying the 64 closest pairs
// nearest first and taking the first whose sphere is valid and holds both, so nothing burnt is
// ever unburnt; if none fits the record is Full and unchanged. mergedSlot reports the slot a
// merge wrote, or -1.
inline ScorchAdd AddScorch(std::span<Scorch> storage, i32& count, const Scorch& s, i32& mergedSlot) {
    mergedSlot = -1;
    const i32 capacity = static_cast<i32>(std::min<std::size_t>(storage.size(), static_cast<std::size_t>(BreakageScorchCapacity)));
    const i32 used = std::clamp(count, 0, capacity);
    if (!ValidScorch(s)) return ScorchAdd::Invalid;
    for (i32 i = 0; i < used; ++i)
        if (ScorchHolds(storage[static_cast<std::size_t>(i)], s)) return ScorchAdd::Covered;
    ScorchAdd result = ScorchAdd::Added;
    if (used >= capacity) {
        // The closest pairs by centre distance, kept as a small sorted list.
        struct Pair { i64 gap; i32 i, j; };
        Pair ranked[BreakageMergeCandidates];
        i32 held = 0;
        for (i32 i = 0; i < used; ++i) {
            for (i32 j = i + 1; j < used; ++j) {
                const Scorch& b = storage[static_cast<std::size_t>(j)];
                const i64 gap = ScorchDistanceSq(storage[static_cast<std::size_t>(i)], b.x, b.y, b.z);
                if (held == BreakageMergeCandidates && gap >= ranked[held - 1].gap) continue;
                i32 at = held < BreakageMergeCandidates ? held++ : held - 1;
                while (at > 0 && ranked[at - 1].gap > gap) { ranked[at] = ranked[at - 1]; --at; }
                ranked[at] = Pair{gap, i, j};
            }
        }
        i32 bestI = -1, bestJ = -1;
        Scorch best;
        for (i32 n = 0; n < held && bestI < 0; ++n) {
            const Scorch& a = storage[static_cast<std::size_t>(ranked[n].i)];
            const Scorch& b = storage[static_cast<std::size_t>(ranked[n].j)];
            const Scorch merged = EnclosingScorch(a, b);
            if (!ValidScorch(merged) || !ScorchHolds(merged, a) || !ScorchHolds(merged, b)) continue;
            bestI = ranked[n].i; bestJ = ranked[n].j; best = merged;
        }
        if (bestI < 0) return ScorchAdd::Full;
        storage[static_cast<std::size_t>(bestI)] = best;
        storage[static_cast<std::size_t>(bestJ)] = storage[static_cast<std::size_t>(used - 1)];
        storage[static_cast<std::size_t>(used - 1)] = Scorch{};
        count = used - 1;
        mergedSlot = bestI;
        result = ScorchAdd::Merged;
    }
    storage[static_cast<std::size_t>(count)] = s;
    ++count;
    return result;
}
} // namespace lc
