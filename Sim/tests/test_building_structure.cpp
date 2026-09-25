#include "TestFramework.h"
#include "livingcity/destruct/BuildingStructure.h"
#include <limits>
using namespace lc;

namespace {
bool SameStructure(const BuildingStructure& a, const BuildingStructure& b) {
    if (a.integrity != b.integrity || a.brokenGlassFloors != b.brokenGlassFloors ||
        a.supportDamage != b.supportDamage || a.collapsedFromFloor != b.collapsedFromFloor ||
        a.breachCount != b.breachCount) return false;
    for (i32 i = 0; i < a.breachCount; ++i) {
        const StructureBreach& x = a.breaches[static_cast<std::size_t>(i)];
        const StructureBreach& y = b.breaches[static_cast<std::size_t>(i)];
        if (x.x != y.x || x.y != y.y || x.z != y.z || x.radius != y.radius || x.kind != y.kind) return false;
    }
    return true;
}
bool Unloaded(const BuildingStructure& state) {
    for (const u16 damage : state.supportDamage) if (damage != 0) return false;
    return true;
}
} // namespace

LC_TEST(structure_legacy_integrity_folds_once_and_no_longer_decides_collapse) {
    for (i32 floors = 3; floors <= 18; ++floors) {
        for (const i32 integrity : {120000, 65001, 65000, 30001, 30000, 1, 0}) {
            BuildingStructure state;
            LC_CHECK(RestoreStructure(state, integrity, 5u, {}));
            LC_CHECK(StandingFloors(state, floors) == floors); // integrity alone removes nothing
            FoldLegacyIntegrity(state, floors);
            LC_CHECK(StandingFloors(state, floors) == LegacyStandingFloors(integrity, floors));
            FoldLegacyIntegrity(state, floors);
            LC_CHECK(StandingFloors(state, floors) == LegacyStandingFloors(integrity, floors));
            LC_CHECK(state.brokenGlassFloors == 5u);
        }
    }
}
LC_TEST(structure_glass_does_not_change_support_or_integrity) {
    BuildingStructure state;
    LC_CHECK(ApplyStructuralImpact(state, 9, 1, 0, 3400, true));
    LC_CHECK(!ApplyStructuralImpact(state, 9, 1, 0, 3400, true));
    LC_CHECK(state.integrity == StructureFullIntegrity);
    LC_CHECK(StandingFloors(state, 9) == 9);
    LC_CHECK(Condition(state, 9) == StructureCondition::Damaged);
    for (const auto damage : state.supportDamage) LC_CHECK(damage == 0);
}
LC_TEST(structure_local_support_failure_propagates_upwards_only) {
    BuildingStructure state;
    LC_CHECK(ApplyStructuralImpact(state, 12, 4, 0, 17999, false));
    LC_CHECK(StandingFloors(state, 12) == 12);
    LC_CHECK(ApplyStructuralImpact(state, 12, 4, 0, 1, false));
    LC_CHECK(StandingFloors(state, 12) == 12); // one failed column still carries
    LC_CHECK(ApplyStructuralImpact(state, 12, 4, 1, 18000, false));
    LC_CHECK(StandingFloors(state, 12) == 12); // and so do two
    LC_CHECK(ApplyStructuralImpact(state, 12, 4, 2, 18000, false));
    LC_CHECK(state.integrity == 66000); // above the old aggregate-collapse threshold
    LC_CHECK(StandingFloors(state, 12) == 4); // the third column takes the whole storey
    LC_CHECK(state.collapsedFromFloor == 4);
    LC_CHECK(!ApplyStructuralImpact(state, 12, 4, 3, 100, false));
    LC_CHECK(ApplyStructuralImpact(state, 12, 1, 0, 100, false));
    LC_CHECK(StandingFloors(state, 12) == 4);
}
LC_TEST(structure_ground_support_loss_collapses_all_storeys) {
    BuildingStructure state;
    LC_CHECK(ApplyStructuralImpact(state, 18, 0, 0, 18000, false));
    LC_CHECK(ApplyStructuralImpact(state, 18, 0, 3, 18000, false));
    LC_CHECK(StandingFloors(state, 18) == 18); // two ground columns gone, still standing
    LC_CHECK(ApplyStructuralImpact(state, 18, 0, 1, 18000, false));
    LC_CHECK(StandingFloors(state, 18) == 0);
    LC_CHECK(Condition(state, 18) == StructureCondition::MajorCollapse);
    LC_CHECK(!ApplyStructuralImpact(state, 18, 0, 1, 1, false));
}
LC_TEST(structure_save_delta_round_trip_continues_identical_damage) {
    BuildingStructure a;
    LC_CHECK(ApplyStructuralImpact(a, 10, 2, 0, 15000, false));
    LC_CHECK(ApplyStructuralImpact(a, 10, 1, 1, 3000, true));
    BuildingStructure b;
    LC_CHECK(RestoreStructure(b, a.integrity, a.brokenGlassFloors, a.supportDamage, a.collapsedFromFloor));
    // Three of storey two's four columns have to fail before it goes, so the sequence walks
    // all three; the record and its restored copy must agree at every step, collapse included.
    for (i32 hit = 0; hit < 12; ++hit) {
        const bool resultA = ApplyStructuralImpact(a, 10, 2, hit % 3, 5000, false);
        const bool resultB = ApplyStructuralImpact(b, 10, 2, hit % 3, 5000, false);
        LC_CHECK(resultA == resultB);
        LC_CHECK(a.integrity == b.integrity && a.supportDamage == b.supportDamage);
        LC_CHECK(a.brokenGlassFloors == b.brokenGlassFloors && a.collapsedFromFloor == b.collapsedFromFloor);
    }
    // A later tuning change cannot resurrect a previously collapsed storey.
    StructureLimits strong; strong.supportStrength = 60000;
    LC_CHECK(StandingFloors(b, 10) == 2);
    LC_CHECK(ApplyStructuralImpact(b, 10, 0, 0, 1, false, strong));
    LC_CHECK(StandingFloors(b, 10) == 2);
}
LC_TEST(structure_invalid_inputs_never_mutate_state_or_overflow) {
    BuildingStructure state;
    LC_CHECK(!RestoreStructure(state, -1, 0, {}));
    LC_CHECK(!RestoreStructure(state, 120001, 0, {}));
    LC_CHECK(!RestoreStructure(state, 120000, 1u << 18, {}));
    LC_CHECK(!RestoreStructure(state, 120000, 0, std::array<u16, 1>{0}));
    LC_CHECK(!ApplyStructuralImpact(state, StructureMaxFloors+1, 0, 0, 1, false));
    LC_CHECK(!ApplyStructuralImpact(state, 9, -1, 0, 1, false));
    LC_CHECK(!ApplyStructuralImpact(state, 9, 0, 4, 1, false));
    LC_CHECK(!ApplyStructuralImpact(state, 9, 0, 0, 0, false));
    StructureLimits invalid; invalid.requiredSupports = 0;
    LC_CHECK(!ApplyStructuralImpact(state, 9, 0, 0, 1, false, invalid));
    LC_CHECK(state.integrity == StructureFullIntegrity);
    LC_CHECK(ApplyStructuralImpact(state, 9, 0, 0, std::numeric_limits<i32>::max(), false));
    LC_CHECK(state.integrity == 0 && state.supportDamage[0] == 65535);
}

LC_TEST(structure_kilometre_tower_high_openings_and_upper_supports_round_trip) {
    const StructureShape shape{256,8000,8400,480};BuildingStructure state;
    LC_CHECK(ApplyBreach(state,shape,4000,0,110100,120,BreachKind::Glass));
    LC_CHECK_EQ(state.breaches[0].z,110100);
    std::array<u16,StructureBreachFields> packed{};PackBreach(state.breaches[0],packed.data());
    BuildingStructure restored;LC_CHECK(RestoreStructure(restored,state.integrity,0,{},256,packed));
    LC_CHECK(SameStructure(state,restored));
    for(i32 region=0;region<3;++region)LC_CHECK(ApplyStructuralImpact(restored,256,220,region,18000,false));
    LC_CHECK_EQ(StandingFloors(restored,256),220);LC_CHECK_EQ(restored.supportDamage[0],u16(0));
    LC_CHECK(!ApplyStructuralImpact(restored,256,200,0,1,true)); // no undefined legacy-mask shift
    std::array<u16,72> legacy{};legacy[44]=20000;
    LC_CHECK(RestoreStructure(restored,100000,4,legacy,12));
    LC_CHECK_EQ(restored.collapsedFromFloor,12);LC_CHECK_EQ(restored.supportDamage[880],u16(0));
}

LC_TEST(structure_projectile_breach_is_local_and_widens_to_its_limit) {
    const StructureShape shape{6, 2000, 1600, 480};
    const StructureLimits limits;
    BuildingStructure state;
    LC_CHECK(ApplyBreach(state, shape, 1020, 0, 700, 46, BreachKind::Structure, limits));
    LC_CHECK_EQ(state.breachCount, 1);
    LC_CHECK_EQ(StandingFloors(state, shape.floors), 6);
    LC_CHECK_EQ(state.integrity, StructureFullIntegrity);
    LC_CHECK(Unloaded(state));
    LC_CHECK(Condition(state, shape.floors) == StructureCondition::Damaged);
    // Every further hit inside the opening widens it by the growth step until the limit.
    i32 widened = 0;
    while (ApplyBreach(state, shape, 1020, 10, 705, 46, BreachKind::Structure, limits)) ++widened;
    LC_CHECK_EQ(widened, 16);
    LC_CHECK_EQ(state.breachCount, 1);
    LC_CHECK_EQ(static_cast<i32>(state.breaches[0].radius), limits.breachMaxRadiusCm);
    // A 5.2 m opening leaves a 20 m by 16 m storey standing on its other walls.
    LC_CHECK_EQ(StandingFloors(state, shape.floors), 6);
    LC_CHECK(WallOpenPercent(state, shape, 1, 1) < limits.wallLossPercent);
    // A separate hit elsewhere is its own opening.
    LC_CHECK(ApplyBreach(state, shape, -1020, -300, 200, 46, BreachKind::Structure, limits));
    LC_CHECK_EQ(state.breachCount, 2);
    // A hit on the remaining rim of the full-size opening still breaks something there.
    LC_CHECK(ApplyBreach(state, shape, 1020, 180, 820, 46, BreachKind::Structure, limits));
    LC_CHECK_EQ(state.breachCount, 3);
    LC_CHECK(ApplyBreach(state, shape, 1020, 180, 820, 46, BreachKind::Structure, limits));
    LC_CHECK_EQ(state.breachCount, 3);
    LC_CHECK_EQ(static_cast<i32>(state.breaches[2].radius), 60);
}
LC_TEST(structure_glass_breach_never_loads_supports) {
    const StructureShape shape{4, 1800, 1800, 480};
    BuildingStructure state;
    LC_CHECK(ApplyBreach(state, shape, 904, 300, 215, 120, BreachKind::Glass));
    // Firing into the broken pane again widens the break instead of doing nothing.
    LC_CHECK(ApplyBreach(state, shape, 904, 320, 225, 120, BreachKind::Glass));
    LC_CHECK_EQ(state.breachCount, 1);
    LC_CHECK_EQ(static_cast<i32>(state.breaches[0].radius), 134);
    LC_CHECK(state.breaches[0].kind == BreachKind::Glass);
    LC_CHECK(Unloaded(state));
    LC_CHECK_EQ(state.integrity, StructureFullIntegrity);
    LC_CHECK_EQ(WallOpenPercent(state, shape, 0, 3), 0);
    LC_CHECK_EQ(StandingFloors(state, shape.floors), 4);
}
LC_TEST(structure_wall_loss_in_three_regions_collapses_that_storey_and_above) {
    const StructureShape shape{6, 1200, 1200, 480};
    const StructureLimits limits;
    BuildingStructure state;
    // Open the +X wall's +Y half on storey 2. One failed column leaves three standing.
    for (const i32 z : {1080, 1320})
        for (const i32 y : {150, 450})
            LC_CHECK(ApplyBreach(state, shape, 610, y, z, 260, BreachKind::Structure, limits));
    LC_CHECK(WallOpenPercent(state, shape, 2, 3) >= limits.wallLossPercent);
    LC_CHECK(WallOpenPercent(state, shape, 2, 1) < limits.wallLossPercent);
    LC_CHECK_EQ(StandingFloors(state, shape.floors), 6);
    // The other half of that wall fails a second column. A blown-out corner is a hole in the
    // building, not a reason for the tower to come down: the storey still stands.
    for (const i32 z : {1080, 1320})
        for (const i32 y : {-150, -450})
            ApplyBreach(state, shape, 610, y, z, 260, BreachKind::Structure, limits);
    LC_CHECK(WallOpenPercent(state, shape, 2, 1) >= limits.wallLossPercent);
    LC_CHECK_EQ(StandingFloors(state, shape.floors), 6);
    // The -Y wall fails a third column and the complete storey goes, with every storey above
    // it. Collapse is never a quadrant: standing falls to the whole level below.
    for (const i32 z : {1080, 1320})
        for (const i32 x : {-150, -450})
            ApplyBreach(state, shape, x, -610, z, 260, BreachKind::Structure, limits);
    LC_CHECK_EQ(StandingFloors(state, shape.floors), 2);
    LC_CHECK_EQ(state.collapsedFromFloor, 2);
    LC_CHECK(Unloaded(state));
    LC_CHECK_EQ(state.integrity, StructureFullIntegrity);
    // Openings wholly inside fallen storeys are released; those reaching storey 1 remain.
    LC_CHECK_EQ(state.breachCount, 6);
    for (i32 i = 0; i < state.breachCount; ++i) LC_CHECK_EQ(static_cast<i32>(state.breaches[static_cast<std::size_t>(i)].z), 1080);
    LC_CHECK(!ApplyBreach(state, shape, 610, 0, 1500, 46, BreachKind::Structure, limits));
    LC_CHECK(ApplyBreach(state, shape, -610, 0, 300, 46, BreachKind::Structure, limits));
    LC_CHECK_EQ(StandingFloors(state, shape.floors), 2);
}
LC_TEST(structure_blast_loads_storey_regions_by_distance) {
    const StructureShape shape{5, 1600, 1600, 480};
    {
        // A small charge outside one corner fails only the nearest region.
        BuildingStructure state;
        StructureBlast blast{-1100, -1100, 100, -800, -800, 100, 900, 240, 75000};
        LC_CHECK(ApplyBlast(state, shape, blast));
        LC_CHECK_EQ(StandingFloors(state, shape.floors), 5);
        LC_CHECK_EQ(state.integrity, 45000);
        LC_CHECK(state.supportDamage[0] >= 18000);
        LC_CHECK_EQ(static_cast<i32>(state.supportDamage[1]), 0);
        LC_CHECK_EQ(static_cast<i32>(state.supportDamage[2]), 0);
        LC_CHECK_EQ(static_cast<i32>(state.supportDamage[3]), 0);
        LC_CHECK_EQ(state.breachCount, 1);
        LC_CHECK_EQ(static_cast<i32>(state.breaches[0].radius), 240 * (900 - 424) / 900);
    }
    {
        // A large charge against the middle of a wall brings that storey and above down.
        BuildingStructure state;
        StructureBlast blast{0, -900, 1100, 0, -800, 1100, 2200, 240, 75000};
        LC_CHECK(ApplyBlast(state, shape, blast));
        LC_CHECK_EQ(StandingFloors(state, shape.floors), 2);
        LC_CHECK_EQ(static_cast<i32>(state.supportDamage[8]), 65535);
        LC_CHECK_EQ(static_cast<i32>(state.supportDamage[10]), static_cast<i32>(75000LL * 1300 * 1300 / (2200LL * 2200)));
    }
    {
        // The same charge set off well away from the wall loads the supports but fails none.
        BuildingStructure state;
        StructureBlast blast{0, -1500, 1100, 0, -800, 1100, 1100, 240, 75000};
        LC_CHECK(ApplyBlast(state, shape, blast));
        LC_CHECK_EQ(StandingFloors(state, shape.floors), 5);
        LC_CHECK(state.supportDamage[8] > 0 && state.supportDamage[8] < 18000);
        LC_CHECK_EQ(static_cast<i32>(state.breaches[0].radius), 240 * (1100 - 700) / 1100);
    }
    {
        // Beyond its reach a charge changes nothing.
        BuildingStructure state;
        const BuildingStructure before = state;
        StructureBlast blast{0, -4000, 100, 0, -800, 100, 2200, 240, 75000};
        LC_CHECK(!ApplyBlast(state, shape, blast));
        LC_CHECK(SameStructure(state, before));
    }
}
LC_TEST(structure_breach_save_fields_round_trip_and_continue_identically) {
    const StructureShape shape{8, 2400, 1800, 480};
    BuildingStructure a;
    LC_CHECK(ApplyBreach(a, shape, 1220, 100, 1300, 46, BreachKind::Structure));
    LC_CHECK(ApplyBreach(a, shape, 1210, -400, 700, 120, BreachKind::Glass));
    LC_CHECK(ApplyBlast(a, shape, StructureBlast{-1400, 0, 200, -1200, 0, 200, 1500, 240, 30000}));
    std::array<u16, StructureBreachFieldCount> fields{};
    for (i32 i = 0; i < a.breachCount; ++i)
        PackBreach(a.breaches[static_cast<std::size_t>(i)], &fields[static_cast<std::size_t>(i * StructureBreachFields)]);
    BuildingStructure b;
    LC_CHECK(RestoreStructure(b, a.integrity, a.brokenGlassFloors, a.supportDamage, a.collapsedFromFloor,
        std::span<const u16>(fields.data(), static_cast<std::size_t>(a.breachCount * StructureBreachFields))));
    LC_CHECK(SameStructure(a, b));
    for (i32 hit = 0; hit < 40; ++hit) {
        const i32 y = -800 + (hit % 9) * 200, z = 100 + (hit % 7) * 330;
        const bool resultA = hit % 5 == 4
            ? ApplyBlast(a, shape, StructureBlast{0, y, z, 0, y, z, 900, 200, 12000})
            : ApplyBreach(a, shape, 1220, y, z, 60, hit % 3 ? BreachKind::Structure : BreachKind::Glass);
        const bool resultB = hit % 5 == 4
            ? ApplyBlast(b, shape, StructureBlast{0, y, z, 0, y, z, 900, 200, 12000})
            : ApplyBreach(b, shape, 1220, y, z, 60, hit % 3 ? BreachKind::Structure : BreachKind::Glass);
        LC_CHECK(resultA == resultB);
        LC_CHECK(SameStructure(a, b));
    }
}
LC_TEST(structure_invalid_breaches_are_rejected_without_mutation) {
    const StructureShape shape{4, 1600, 1600, 480};
    BuildingStructure state;
    const auto packed = [](i32 x, i32 y, i32 z, i32 radius) {
        StructureBreach b;
        b.x = static_cast<i16>(x); b.y = static_cast<i16>(y); b.z = z; b.radius = static_cast<u16>(radius);
        std::array<u16, StructureBreachFields> out{};
        PackBreach(b, out.data());
        return out;
    };
    LC_CHECK(!RestoreStructure(state, 120000, 0, {}, 18, std::array<u16, 3>{1, 2, 3}));
    LC_CHECK(!RestoreStructure(state, 120000, 0, {}, 18, packed(0, 0, 0, 0)));
    LC_CHECK(!RestoreStructure(state, 120000, 0, {}, 18, packed(0, 0, 0, StructureBreachRadiusLimitCm + 1)));
    LC_CHECK(!RestoreStructure(state, 120000, 0, {}, 18, packed(StructureBreachReachCm + 1, 0, 0, 40)));
    LC_CHECK(!RestoreStructure(state, 120000, 0, {}, 18, packed(0, 0, StructureBreachMaxZCm + 1, 40)));
    std::array<u16, StructureBreachFieldCount + 4> tooMany{};
    for (std::size_t i = 3; i < tooMany.size(); i += 4) tooMany[i] = 40;
    LC_CHECK(!RestoreStructure(state, 120000, 0, {}, 18, tooMany));
    LC_CHECK(RestoreStructure(state, 120000, 0, {}, 18, packed(-12, 34, -56, 40)));
    LC_CHECK_EQ(state.breachCount, 1);
    LC_CHECK_EQ(static_cast<i32>(state.breaches[0].z), -56);
    const BuildingStructure before = state;
    LC_CHECK(!ApplyBreach(state, StructureShape{0, 1600, 1600, 480}, 0, 0, 0, 40, BreachKind::Structure));
    LC_CHECK(!ApplyBreach(state, StructureShape{4, 50, 1600, 480}, 0, 0, 0, 40, BreachKind::Structure));
    LC_CHECK(!ApplyBreach(state, shape, 0, 0, 100, 0, BreachKind::Structure));
    LC_CHECK(!ApplyBreach(state, shape, 800 + StructureBreachMarginCm + 1, 0, 100, 40, BreachKind::Structure));
    LC_CHECK(!ApplyBreach(state, shape, 0, 0, 4 * 480 + StructureBreachRoofMarginCm, 40, BreachKind::Structure));
    LC_CHECK(!ApplyBreach(state, shape, 0, 0, -StructureBreachMarginCm - 1, 40, BreachKind::Structure));
    LC_CHECK(!ApplyBreach(state, shape, 0, 0, 100, 40, static_cast<BreachKind>(2)));
    StructureLimits invalid; invalid.wallLossPercent = 0;
    LC_CHECK(!ApplyBreach(state, shape, 0, 0, 100, 40, BreachKind::Structure, invalid));
    LC_CHECK(!ApplyBlast(state, shape, StructureBlast{0, 0, 100, 0, 0, 100, 900, 200, 0}));
    LC_CHECK(!ApplyBlast(state, shape, StructureBlast{0, 0, 100, 0, 0, 100, 0, 200, 1000}));
    LC_CHECK(SameStructure(state, before));
}
LC_TEST(structure_full_record_merges_closest_openings_and_never_restores_any) {
    const StructureShape shape{18, 10000, 10000, 480};
    BuildingStructure state;
    for (i32 i = 0; i < StructureMaxBreaches; ++i)
        LC_CHECK(ApplyBreach(state, shape, -4800 + (i % 16) * 600, -4800 + (i / 16) * 600, 100, 30, BreachKind::Structure));
    LC_CHECK_EQ(state.breachCount, StructureMaxBreaches);
    const BuildingStructure full = state;
    // A full record still takes a hit anywhere: the closest pair merges to make room.
    LC_CHECK(ApplyBreach(state, shape, 4700, 4700, 5000, 30, BreachKind::Structure));
    LC_CHECK_EQ(state.breachCount, StructureMaxBreaches);
    const StructureBreach& last = state.breaches[static_cast<std::size_t>(StructureMaxBreaches - 1)];
    LC_CHECK(last.x == 4700 && last.y == 4700 && last.z == 5000);
    // Geometry inside an opening is already gone, so only a hit outside every opening lands
    // on something. Each of those must be accepted, however full the record is.
    u32 outside = 0;
    for (i32 hit = 0; hit < 96; ++hit) {
        const i32 x = -4500 + (hit % 16) * 600, y = -4500 + (hit / 16) * 600, z = 900;
        const BreachKind kind = hit % 4 == 3 ? BreachKind::Glass : BreachKind::Structure;
        bool inside = false;
        for (i32 j = 0; j < state.breachCount && !inside; ++j) {
            const StructureBreach& b = state.breaches[static_cast<std::size_t>(j)];
            inside = b.kind == kind && StructureDistanceSq(b, x, y, z) <= (i64(b.radius) * 3 / 4) * (i64(b.radius) * 3 / 4);
        }
        const bool accepted = ApplyBreach(state, shape, x, y, z, 30, kind);
        if (!inside) { ++outside; LC_CHECK(accepted); }
    }
    LC_CHECK_EQ(state.breachCount, StructureMaxBreaches);
    LC_CHECK(outside > 0);
    LC_CHECK(ValidStructure(state));
    // Every opening made before the record filled is still inside an opening of its kind.
    for (i32 i = 0; i < full.breachCount; ++i) {
        const StructureBreach& old = full.breaches[static_cast<std::size_t>(i)];
        bool covered = false;
        for (i32 j = 0; j < state.breachCount && !covered; ++j) {
            const StructureBreach& now = state.breaches[static_cast<std::size_t>(j)];
            const i64 distance = static_cast<i64>(StructureIsqrt(static_cast<u64>(StructureDistanceSq(now, old.x, old.y, old.z))));
            covered = now.kind == old.kind && distance + old.radius <= now.radius;
        }
        LC_CHECK(covered);
    }
}
LC_TEST(structure_ruins_keep_their_foundation_destructible) {
    const StructureShape shape{5, 1600, 1600, 480};
    BuildingStructure state;
    LC_CHECK(ApplyStructuralImpact(state, 5, 0, 0, 18000, false));
    LC_CHECK(ApplyStructuralImpact(state, 5, 0, 1, 18000, false));
    LC_CHECK(ApplyStructuralImpact(state, 5, 0, 2, 18000, false));
    LC_CHECK_EQ(StandingFloors(state, shape.floors), 0);
    LC_CHECK(ApplyBreach(state, shape, 0, -800, -20, 46, BreachKind::Structure));
    LC_CHECK_EQ(state.breachCount, 1);
    // Nothing stands above the ruin band, so a hit there would open nothing.
    LC_CHECK(!ApplyBreach(state, shape, 0, -800, 600, 46, BreachKind::Structure));
    LC_CHECK(ApplyBlast(state, shape, StructureBlast{400, -900, 0, 400, -800, 0, 900, 240, 20000}));
    LC_CHECK_EQ(state.breachCount, 2);
    LC_CHECK_EQ(state.integrity, StructureFullIntegrity - 54000 - 20000);
    LC_CHECK_EQ(static_cast<i32>(state.supportDamage[3]), 0); // a ruin's last column takes no more load
    LC_CHECK_EQ(StandingFloors(state, shape.floors), 0);
}
LC_TEST(structure_undermined_ground_columns_fail_in_proportion) {
    const StructureShape shape{9, 2000, 2000, 480};
    const StructureLimits limits;
    BuildingStructure state;
    // Half a quadrant dug out loads that column halfway; it still carries.
    LC_CHECK(ApplyGroundLoss(state, shape, 0, 50, limits));
    LC_CHECK_EQ(static_cast<i32>(state.supportDamage[0]), limits.supportStrength / 2);
    LC_CHECK_EQ(StandingFloors(state, shape.floors), 9);
    // Monotonic: re-reporting the same hole, or a smaller one, changes nothing at all.
    LC_CHECK(!ApplyGroundLoss(state, shape, 0, 50, limits));
    LC_CHECK(!ApplyGroundLoss(state, shape, 0, 20, limits));
    LC_CHECK_EQ(static_cast<i32>(state.supportDamage[0]), limits.supportStrength / 2);
    // Two quadrants fully undermined: the building is on two columns and still up.
    LC_CHECK(ApplyGroundLoss(state, shape, 0, 100, limits));
    LC_CHECK(ApplyGroundLoss(state, shape, 1, 100, limits));
    LC_CHECK_EQ(StandingFloors(state, shape.floors), 9);
    // The third takes the ground storey, and with it every storey above.
    LC_CHECK(ApplyGroundLoss(state, shape, 2, 100, limits));
    LC_CHECK_EQ(StandingFloors(state, shape.floors), 0);
    LC_CHECK(Condition(state, shape.floors) == StructureCondition::MajorCollapse);
    // A ruin has no ground storey left to undermine, and filling the hole repairs nothing.
    LC_CHECK(!ApplyGroundLoss(state, shape, 3, 100, limits));
    LC_CHECK_EQ(StandingFloors(state, shape.floors), 0);
    // Undermining never touches integrity: it is a support rule, not a blast.
    LC_CHECK_EQ(state.integrity, StructureFullIntegrity);
    // Rejected inputs leave the record untouched.
    BuildingStructure fresh;
    const BuildingStructure before = fresh;
    LC_CHECK(!ApplyGroundLoss(fresh, shape, -1, 100, limits));
    LC_CHECK(!ApplyGroundLoss(fresh, shape, StructureSupportsPerFloor, 100, limits));
    LC_CHECK(!ApplyGroundLoss(fresh, shape, 0, 0, limits));
    LC_CHECK(!ApplyGroundLoss(fresh, shape, 0, -5, limits));
    LC_CHECK(SameStructure(fresh, before));
}
LC_TEST(structure_undermining_allocates_nothing) {
    if (!AllocTrackingEnabled()) return;
    const StructureShape shape{6, 1800, 1600, 480};
    BuildingStructure state;
    u32 changes = 0;
    bool clean = false;
    {
        const NoAllocScope guard("structure ground loss");
        for (i32 percent = 1; percent <= 100; ++percent)
            for (i32 region = 0; region < StructureSupportsPerFloor; ++region)
                changes += ApplyGroundLoss(state, shape, region, percent) ? 1u : 0u;
        clean = guard.Clean();
    }
    LC_CHECK(clean);
    LC_CHECK(changes > 0);
}
LC_TEST(structure_breach_and_blast_allocate_nothing) {
    if (!AllocTrackingEnabled()) return;
    const StructureShape shape{12, 3000, 2600, 480};
    BuildingStructure state;
    u32 changes = 0;
    bool clean = false;
    {
        const NoAllocScope guard("structure breaches and blasts");
        // Deliberately no LC_CHECK inside this region - the failure macros build a std::string.
        for (i32 hit = 0; hit < 400; ++hit) {
            const i32 y = -1300 + (hit * 37) % 2600, z = (hit * 53) % (12 * 480);
            if (hit % 50 == 49) changes += ApplyBlast(state, shape, StructureBlast{0, y, z, 0, y, z, 1200, 240, 20000}) ? 1u : 0u;
            else changes += ApplyBreach(state, shape, 1520, y, z, 46, BreachKind::Structure) ? 1u : 0u;
        }
        clean = guard.Clean();
    }
    LC_CHECK(clean);
    LC_CHECK(changes > 0);
}
