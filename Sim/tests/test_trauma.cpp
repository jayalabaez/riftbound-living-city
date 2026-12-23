#include "TestFramework.h"
#include "livingcity/world/Trauma.h"
#include <limits>
#include <initializer_list>

namespace {
using namespace lc::trauma;

// Reference tuning in Content/CityData/trauma.json. Frame timing and effect
// presentation do not participate in these point and blast damage decisions.
constexpr Rules tuning{420,70,80,260,44,10,52,95,125,140};

constexpr bool inert(Result r) {
    return r.damage == 0 && r.detached == 0 && r.limp == 0 && r.interrupt == 0;
}

LC_TEST(trauma_sidearm_damage_tracks_region_and_rounds_half_up) {
    constexpr lc::i32 expected[] = {34,143,24,24,27,27};
    for (lc::u8 region = torso; region <= right_leg; ++region) {
        const auto r = resolve(tuning, 150, 34, region, 0, false);
        LC_CHECK_EQ(r.damage, expected[region]);
        LC_CHECK_EQ(r.detached, 0);
        LC_CHECK_EQ(r.limp, region == left_leg || region == right_leg ? 44 : 0);
        LC_CHECK_EQ(r.interrupt, region == left_arm || region == right_arm ? 10 : 0);
    }
    LC_CHECK_EQ(resolve(tuning, 90, 5, right_arm, 0, false).damage, 4);
}

LC_TEST(trauma_raised_hp_keeps_head_hits_lethal_and_city_records_normalized) {
    for (const auto hp : {125, tuning.officer_hp}) {
        const auto precise = resolve(tuning, hp, 34, head, 0, false);
        LC_CHECK_EQ(precise.damage, hp);
        LC_CHECK_EQ(precise.detached, 2);
        LC_CHECK(resolve(tuning, hp, 34, torso, 0, false).damage * 3 < hp);
    }
    constexpr lc::i32 expected[] = {27,100,19,19,22,22};
    for (lc::u8 region = torso; region <= right_leg; ++region) {
        const auto result = resolve(tuning, 100, 34, region, 0, false, true);
        LC_CHECK_EQ(result.damage, expected[region]);
        LC_CHECK_EQ(result.detached, region == head ? 2 : 0);
    }
    const auto blast = resolve(tuning, 100, 41, torso, 0, true, true);
    LC_CHECK_EQ(blast.damage, 85);
    LC_CHECK_EQ(blast.detached, 0);
    auto bad = tuning;
    bad.head_pct = 100;
    LC_CHECK_FALSE(valid(bad));
    bad.head_pct = bad.arm_pct = 120;
    LC_CHECK_FALSE(valid(bad));
    // Verify malformed data at compile time as well as the accepted minimum.
    // Constant evaluation must return before the health scale is used.
    constexpr auto no_health = [] {
        auto r = tuning;
        r.citizen_hp = 0;
        return r;
    }();
    static_assert(!valid(no_health));
    static_assert(inert(resolve(no_health, 100, 34, torso, 0, false, true)));
    for (lc::i32 health = 1; health <= 100; ++health) {
        bad = tuning;
        bad.citizen_hp = health;
        const auto r = resolve(bad, 100, 34, torso, 0, false, true);
        if (health < 100) { LC_CHECK(inert(r)); }
        else { LC_CHECK_EQ(r.damage, 34); }
    }
    bad = tuning;
    bad.officer_hp = 501;
    LC_CHECK_FALSE(valid(bad));
}

LC_TEST(trauma_repeated_leg_hits_limp_before_a_single_terminal_loss) {
    lc::i32 hp = 125;
    for (int i = 0; i < 4; ++i) {
        const auto r = resolve(tuning, hp, 34, left_leg, 0, false);
        hp -= r.damage;
        LC_CHECK_EQ(r.limp, 44);
        LC_CHECK_EQ(r.detached, 0);
    }
    LC_CHECK_EQ(hp, 17);
    const auto final_hit = resolve(tuning, hp, 34, left_leg, 0, false);
    LC_CHECK_EQ(final_hit.damage, 17);
    LC_CHECK_EQ(final_hit.detached, 16);
    LC_CHECK_EQ(final_hit.limp, 0);
    LC_CHECK_EQ(final_hit.interrupt, 0);
}

LC_TEST(trauma_exact_lethal_threshold_removes_only_the_struck_chain) {
    for (lc::u8 region = torso; region <= right_leg; ++region) {
        const auto wound = resolve(tuning, 1000, 34, region, 0, false);
        const auto survive = resolve(tuning, wound.damage + 1, 34, region, 0, false);
        const auto lethal = resolve(tuning, wound.damage, 34, region, 0, false);
        LC_CHECK_EQ(survive.detached, 0);
        LC_CHECK_EQ(lethal.detached, region == torso ? 0 : (1 << region));
        LC_CHECK_EQ(lethal.damage, wound.damage);
        LC_CHECK_EQ(lethal.interrupt, 0);
        LC_CHECK_EQ(lethal.limp, 0);
    }
}

LC_TEST(trauma_postmortem_masks_never_repeat_a_loss_or_health_charge) {
    const auto first = resolve(tuning, 90, 34, head, 0, false);
    LC_CHECK_EQ(first.damage, 90);
    LC_CHECK_EQ(first.detached, 2);
    lc::u8 removed = first.detached;
    LC_CHECK(inert(resolve(tuning, 0, 34, head, removed, false)));
    LC_CHECK(inert(resolve(tuning, 0, 34, torso, removed, false)));
    for (lc::u8 region = left_arm; region <= right_leg; ++region) {
        const auto next = resolve(tuning, 0, 34, region, removed, false);
        LC_CHECK_EQ(next.damage, 0);
        LC_CHECK_EQ(next.detached, 1 << region);
        LC_CHECK_EQ(next.limp, 0);
        LC_CHECK_EQ(next.interrupt, 0);
        removed |= next.detached;
        LC_CHECK(inert(resolve(tuning, 0, 34, region, removed, false)));
    }
    LC_CHECK_EQ(removed, extremities);
    LC_CHECK(inert(resolve(tuning, 0, 34, torso, removed, true)));
}

LC_TEST(trauma_blast_requires_both_lethality_and_sufficient_power) {
    auto low = tuning;
    low.arm_pct = 10;
    LC_CHECK(inert(resolve(low, 0, 1, left_arm, 0, false)));
    LC_CHECK(inert(resolve(low, 90, 1, left_arm, 0, false)));
    LC_CHECK_EQ(resolve(tuning, 100, 41, torso, 0, true).detached, extremities);
    const auto below = resolve(tuning, 30, 15, torso, 0, true);
    LC_CHECK_EQ(below.damage, 30);
    LC_CHECK_EQ(below.detached, 0);
    const auto surviving = resolve(tuning, 43, 16, torso, 0, true);
    LC_CHECK_EQ(surviving.damage, 42);
    LC_CHECK_EQ(surviving.detached, 0);
    LC_CHECK_EQ(resolve(tuning, 90, 36, torso, 0, true).detached, 0);
    const auto threshold = resolve(tuning, 40, 37, torso, 0, true);
    LC_CHECK_EQ(threshold.damage, 40);
    LC_CHECK_EQ(threshold.detached, extremities);
    const auto remaining = resolve(tuning, 0, 37, torso, 18, true);
    LC_CHECK_EQ(remaining.damage, 0);
    LC_CHECK_EQ(remaining.detached, 44);
}

LC_TEST(trauma_invalid_requests_and_malformed_tuning_have_no_effect) {
    LC_CHECK(inert(resolve(tuning, -1, 34, left_leg, 0, false)));
    LC_CHECK(inert(resolve(tuning, 30, 0, left_arm, 0, false)));
    LC_CHECK(inert(resolve(tuning, 0, -1, head, 0, false)));
    LC_CHECK(inert(resolve(tuning, 0, 100001, head, 0, true)));
    LC_CHECK(inert(resolve(tuning, 20, std::numeric_limits<lc::i32>::max(), head, 0, false)));
    LC_CHECK(inert(resolve(tuning, 30, 34, 255, 0, false)));
    constexpr Rules bad[] = {
        {501,70,80,160,44,10,52,40}, {325,9,80,160,44,10,52,40},
        {325,70,151,160,44,10,52,40}, {325,70,80,49,44,10,52,40},
        {325,70,80,160,201,10,52,40}, {325,70,80,160,44,-1,52,40},
        {325,70,80,160,44,10,101,40}, {325,70,80,160,44,10,52,0}
    };
    for (const auto& r : bad) {
        LC_CHECK_FALSE(valid(r));
        LC_CHECK(inert(resolve(r, 90, 34, left_arm, 0, false)));
        LC_CHECK(inert(resolve(r, 0, 25, torso, 0, true)));
    }
    LC_CHECK_EQ(resolve(tuning, 1000000, 100000, head, 0, false).damage, 420000);
}
} // namespace
