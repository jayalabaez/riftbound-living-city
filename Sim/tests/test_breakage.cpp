#include "TestFramework.h"
#include "livingcity/core/Rng.h"
#include "livingcity/world/Breakage.h"
#include <array>
#include <vector>
using namespace lc;

LC_TEST(breakage_threshold_grows_with_size_and_rejects_bad_limits) {
    const BreakLimits limits;
    LC_CHECK_EQ(BreakThreshold(limits, BreakKind::Tree, 0), 60);
    LC_CHECK_EQ(BreakThreshold(limits, BreakKind::Tree, 470), 60 + 12 * 470 / 100);   // a 4.7 m broadleaf
    LC_CHECK_EQ(BreakThreshold(limits, BreakKind::Tree, 1100), 60 + 12 * 11);         // the tallest conifer
    LC_CHECK_EQ(BreakThreshold(limits, BreakKind::Boulder, 260), 90 + 25 * 260 / 100);
    LC_CHECK_EQ(BreakThreshold(limits, BreakKind::Shrub, 900), 25);
    LC_CHECK_EQ(BreakThreshold(limits, BreakKind::Fixture, 200), 50);
    LC_CHECK_EQ(BreakThreshold(limits, BreakKind::Landmark, 1200), 320);
    LC_CHECK_EQ(BreakThreshold(limits, BreakKind::Tree, -50), 60);
    LC_CHECK_EQ(BreakThreshold(limits, BreakKind::Tree, 1000000000), std::min(BreakageMaxDamage, 60 + 12 * 1000));
    LC_CHECK_EQ(BreakThreshold(limits, static_cast<BreakKind>(9), 100), BreakageMaxDamage);
    BreakLimits bad = limits; bad.baseDamage[0] = 0;
    LC_CHECK(!ValidBreakLimits(bad));
    LC_CHECK_EQ(BreakThreshold(bad, BreakKind::Tree, 100), BreakageMaxDamage);
    bad = limits; bad.damagePerMetre[3] = -1;
    LC_CHECK(!ValidBreakLimits(bad));
    LC_CHECK(ValidBreakLimits(limits));
}
LC_TEST(breakage_blast_damage_falls_off_like_supports) {
    LC_CHECK_EQ(BlastDamageAt(750, 0, 1100), 750);
    LC_CHECK_EQ(BlastDamageAt(750, 550, 1100), 750 / 4);
    LC_CHECK_EQ(BlastDamageAt(750, 1099, 1100), 0);
    LC_CHECK_EQ(BlastDamageAt(750, 1100, 1100), 0);
    LC_CHECK_EQ(BlastDamageAt(750, 5000, 1100), 0);
    LC_CHECK_EQ(BlastDamageAt(750, -1, 1100), 0);
    LC_CHECK_EQ(BlastDamageAt(0, 0, 1100), 0);
    LC_CHECK_EQ(BlastDamageAt(750, 0, 0), 0);
    LC_CHECK_EQ(BlastDamageAt(BreakageMaxDamage, 0, 100000), BreakageMaxDamage);
    // A sidearm bolt at a trunk fells a broadleaf but not one three metres away.
    const BreakLimits limits;
    LC_CHECK(BlastDamageAt(280, 40, 350) >= BreakThreshold(limits, BreakKind::Tree, 470));
    LC_CHECK(BlastDamageAt(280, 300, 350) < BreakThreshold(limits, BreakKind::Tree, 470));
}
LC_TEST(breakage_keys_insert_sorted_unique_and_refuse_when_full) {
    std::array<u64, 16> storage{};
    i32 count = 0;
    LC_CHECK(InsertBrokenKey(storage, count, 50) == BrokenInsert::Added);
    LC_CHECK(InsertBrokenKey(storage, count, 10) == BrokenInsert::Added);
    LC_CHECK(InsertBrokenKey(storage, count, 90) == BrokenInsert::Added);
    LC_CHECK(InsertBrokenKey(storage, count, 50) == BrokenInsert::Present);
    LC_CHECK_EQ(count, 3);
    LC_CHECK(storage[0] == 10 && storage[1] == 50 && storage[2] == 90);
    const std::span<const u64> keys(storage.data(), static_cast<std::size_t>(count));
    LC_CHECK(ValidBrokenKeys(keys));
    LC_CHECK(BrokenContains(keys, 10) && BrokenContains(keys, 50) && BrokenContains(keys, 90));
    LC_CHECK(!BrokenContains(keys, 11) && !BrokenContains(keys, 0) && !BrokenContains(keys, ~0ull));
    for (u64 k = 100; count < 16; ++k) LC_CHECK(InsertBrokenKey(storage, count, k) == BrokenInsert::Added);
    LC_CHECK(InsertBrokenKey(storage, count, 5) == BrokenInsert::Full);
    LC_CHECK(InsertBrokenKey(storage, count, 10) == BrokenInsert::Present);
    LC_CHECK_EQ(count, 16);
    LC_CHECK(ValidBrokenKeys(std::span<const u64>(storage.data(), 16)));
    std::array<u64, 3> unsorted{3, 2, 9}, duplicate{3, 3, 9};
    LC_CHECK(!ValidBrokenKeys(unsorted));
    LC_CHECK(!ValidBrokenKeys(duplicate));
    LC_CHECK(ValidBrokenKeys({}));
    std::vector<u64> tooMany(static_cast<std::size_t>(BreakageSliceCapacity) + 1);
    for (std::size_t i = 0; i < tooMany.size(); ++i) tooMany[i] = i;
    LC_CHECK(!ValidBrokenKeys(tooMany));
    // A record's bytes are its content: the same keys in any insertion order digest alike.
    std::array<u64, 8> a{}, b{};
    i32 countA = 0, countB = 0;
    for (const u64 k : {7ull, 3ull, 9ull, 1ull}) InsertBrokenKey(a, countA, k);
    for (const u64 k : {1ull, 9ull, 7ull, 3ull}) InsertBrokenKey(b, countB, k);
    LC_CHECK_EQ(BrokenDigest(std::span<const u64>(a.data(), 4)), BrokenDigest(std::span<const u64>(b.data(), 4)));
    LC_CHECK_NE(BrokenDigest(std::span<const u64>(a.data(), 4)), BrokenDigest(std::span<const u64>(a.data(), 3)));
    // Slices spread consecutive keys.
    std::array<i32, BreakageSlices> hits{};
    for (u64 k = 0; k < 8000; ++k) ++hits[static_cast<std::size_t>(BreakageSliceOf(k))];
    for (const i32 h : hits) LC_CHECK(h > 700 && h < 1300);
}
LC_TEST(breakage_keys_capacity_is_the_storage_span) {
    std::vector<u64> storage(static_cast<std::size_t>(BreakageSliceCapacity) + 100);
    i32 count = 0;
    SplitMix64 rng(0x5E7u);
    u32 added = 0, present = 0, full = 0;
    for (i32 n = 0; n < BreakageSliceCapacity + 500; ++n) {
        // Distinct keys until the cap, then random ones that are present or refused.
        const u64 key = n < BreakageSliceCapacity ? u64(n) * 3 : rng.Next() % (u64(BreakageSliceCapacity) * 6);
        switch (InsertBrokenKey(storage, count, key)) {
        case BrokenInsert::Added: ++added; break;
        case BrokenInsert::Present: ++present; break;
        case BrokenInsert::Full: ++full; break;
        }
    }
    LC_CHECK_EQ(count, BreakageSliceCapacity);          // the hard cap binds before the span does
    LC_CHECK_EQ(added, static_cast<u32>(BreakageSliceCapacity));
    LC_CHECK(present > 0 && full > 0);
    LC_CHECK(ValidBrokenKeys(std::span<const u64>(storage.data(), static_cast<std::size_t>(count))));
}
LC_TEST(breakage_scorch_validation_and_membership) {
    LC_CHECK(ValidScorch(Scorch{0, 0, 60000000, 100}));
    LC_CHECK(ValidScorch(Scorch{-BreakageMaxScorchCoordCm, BreakageMaxScorchCoordCm, 0, BreakageMaxScorchRadiusCm}));
    LC_CHECK(!ValidScorch(Scorch{0, 0, 0, 99}));
    LC_CHECK(!ValidScorch(Scorch{0, 0, 0, BreakageMaxScorchRadiusCm + 1}));
    LC_CHECK(!ValidScorch(Scorch{BreakageMaxScorchCoordCm + 1, 0, 0, 500}));
    const std::array<Scorch, 2> discs{Scorch{1000, 2000, 3000, 350}, Scorch{-5000, 0, 0, 1100}};
    LC_CHECK(Scorched(discs, 1000, 2000, 3000));
    LC_CHECK(Scorched(discs, 1000 + 350, 2000, 3000));
    LC_CHECK(!Scorched(discs, 1000 + 351, 2000, 3000));
    LC_CHECK(Scorched(discs, -5000 + 700, 700, 400));
    LC_CHECK(!Scorched(discs, -5000, 1101, 0));
    LC_CHECK(!Scorched({}, 0, 0, 0));
    LC_CHECK(ValidScorchRecord(discs));
    const std::array<Scorch, 1> bad{Scorch{0, 0, 0, 10}};
    LC_CHECK(!ValidScorchRecord(bad));
    std::array<i32, 4> fields{};
    PackScorch(discs[0], fields.data());
    LC_CHECK(UnpackScorch(fields.data()) == discs[0]);
}
LC_TEST(breakage_scorches_append_cover_and_merge_when_full_without_unburning) {
    std::array<Scorch, 6> storage{};
    i32 count = 0, merged = -1;
    LC_CHECK(AddScorch(storage, count, Scorch{0, 0, 0, 500}, merged) == ScorchAdd::Added);
    LC_CHECK(AddScorch(storage, count, Scorch{100, 0, 0, 300}, merged) == ScorchAdd::Covered);   // inside the first
    LC_CHECK(AddScorch(storage, count, Scorch{0, 0, 0, 50}, merged) == ScorchAdd::Invalid);
    LC_CHECK_EQ(count, 1);
    for (i32 n = 1; n < 6; ++n) LC_CHECK(AddScorch(storage, count, Scorch{n * 4000, 0, 0, 400}, merged) == ScorchAdd::Added);
    LC_CHECK_EQ(count, 6);
    const std::array<Scorch, 6> before = storage;
    // Full: the closest pair (the last two, 4 m apart) merges and the new scorch lands in the freed slot.
    LC_CHECK(AddScorch(storage, count, Scorch{0, 9000, 0, 400}, merged) == ScorchAdd::Merged);
    LC_CHECK_EQ(count, 6);
    LC_CHECK(merged >= 0);
    const std::span<const Scorch> now(storage.data(), static_cast<std::size_t>(count));
    LC_CHECK(ValidScorchRecord(now));
    // Nothing previously burnt is unburnt: every old disc is still covered, sampled on a lattice.
    for (const Scorch& old : before)
        for (i32 dx = -1; dx <= 1; ++dx) for (i32 dy = -1; dy <= 1; ++dy) for (i32 dz = -1; dz <= 1; ++dz) {
            const i32 x = old.x + dx * old.radiusCm * 57 / 100, y = old.y + dy * old.radiusCm * 57 / 100, z = old.z + dz * old.radiusCm * 57 / 100;
            LC_CHECK(Scorched(now, x, y, z));
        }
    LC_CHECK(Scorched(now, 0, 9000, 0));
    // A record whose every pair would merge past the radius limit refuses, unchanged.
    std::array<Scorch, 2> far{Scorch{0, 0, 0, 3000}, Scorch{0, 0, 90000, 3000}};
    i32 farCount = 2;
    const std::array<Scorch, 2> farBefore = far;
    LC_CHECK(AddScorch(far, farCount, Scorch{50000, 0, 0, 500}, merged) == ScorchAdd::Full);
    LC_CHECK(far == farBefore && farCount == 2 && merged == -1);
}
LC_TEST(breakage_scorch_record_at_capacity_never_refuses_a_clustered_field) {
    // Two thousand blasts over a 200 m square: the record fills and keeps merging.
    std::vector<Scorch> storage(static_cast<std::size_t>(BreakageScorchCapacity));
    i32 count = 0, merged = -1;
    SplitMix64 rng(0xB1A57u);
    u32 added = 0, merges = 0, covered = 0, full = 0;
    for (i32 n = 0; n < BreakageScorchCapacity + 1000; ++n) {
        const Scorch s{static_cast<i32>(rng.Next() % 20000), static_cast<i32>(rng.Next() % 20000), 60000000,
            350 + static_cast<i32>(rng.Next() % 800)};
        switch (AddScorch(storage, count, s, merged)) {
        case ScorchAdd::Added: ++added; break;
        case ScorchAdd::Merged: ++merges; break;
        case ScorchAdd::Covered: ++covered; break;
        case ScorchAdd::Full: ++full; break;
        case ScorchAdd::Invalid: ++full; break;
        }
    }
    LC_CHECK_EQ(full, 0u);
    LC_CHECK(merges > 0);
    LC_CHECK(added + merges + covered == static_cast<u32>(BreakageScorchCapacity + 1000));
    LC_CHECK_EQ(count, BreakageScorchCapacity);
    LC_CHECK(ValidScorchRecord(std::span<const Scorch>(storage.data(), static_cast<std::size_t>(count))));
}
LC_TEST(breakage_operations_allocate_nothing) {
    if (!AllocTrackingEnabled()) return;
    std::array<u64, 512> keys{};
    std::array<Scorch, 64> scorches{};
    i32 keyCount = 0, scorchCount = 0, merged = -1;
    SplitMix64 rng(0xA110Cu);
    u32 touched = 0;
    bool clean = false;
    {
        const NoAllocScope guard("breakage keys and scorches");
        // Deliberately no LC_CHECK inside this region - the failure macros build a std::string.
        for (i32 n = 0; n < 800; ++n) {
            touched += InsertBrokenKey(keys, keyCount, rng.Next() % 700) == BrokenInsert::Added ? 1u : 0u;
            touched += BrokenContains(std::span<const u64>(keys.data(), static_cast<std::size_t>(keyCount)), rng.Next() % 700) ? 1u : 0u;
            const Scorch s{static_cast<i32>(rng.Next() % 5000), static_cast<i32>(rng.Next() % 5000), 0, 200 + static_cast<i32>(rng.Next() % 500)};
            touched += AddScorch(scorches, scorchCount, s, merged) != ScorchAdd::Invalid ? 1u : 0u;
            touched += Scorched(std::span<const Scorch>(scorches.data(), static_cast<std::size_t>(scorchCount)), s.x, s.y, s.z) ? 1u : 0u;
            touched += BlastDamageAt(750, static_cast<i64>(rng.Next() % 1200), 1100) > 0 ? 1u : 0u;
        }
        (void)BrokenDigest(std::span<const u64>(keys.data(), static_cast<std::size_t>(keyCount)));
        (void)ScorchDigest(std::span<const Scorch>(scorches.data(), static_cast<std::size_t>(scorchCount)));
        clean = guard.Clean();
    }
    LC_CHECK(clean);
    LC_CHECK(touched > 0);
}
