#include "TestFramework.h"
#include "livingcity/world/Trauma.h"
#include <limits>

namespace {
using namespace lc::trauma;

// Reference tuning in Content/CityData/trauma.json. Frame timing and effect
// presentation do not participate in these point and blast damage decisions.
constexpr Rules tuning{325,70,80,260,44,10,52,95};

constexpr bool inert(Result r) {
    return r.damage == 0 && r.detached == 0 && r.limp == 0 && r.interrupt == 0;
}

LC_TEST(trauma_sidearm_damage_tracks_region_and_rounds_half_up) {
    constexpr lc::i32 expected[] = {34,111,24,24,27,27};
    for (lc::u8 region = torso; region <= right_leg; ++region) {
        const auto r = resolve(tuning, 120, 34, region, 0, false);
        LC_CHECK_EQ(r.damage, expected[region]);
        LC_CHECK_EQ(r.detached, 0);
        LC_CHECK_EQ(r.limp, region == left_leg || region == right_leg ? 44 : 0);
        LC_CHECK_EQ(r.interrupt, region == left_arm || region == right_arm ? 10 : 0);
    }
    LC_CHECK_EQ(resolve(tuning, 90, 5, right_arm, 0, false).damage, 4);
}

LC_TEST(trauma_repeated_leg_hits_limp_before_a_single_terminal_loss) {
    lc::i32 hp = 90;
    for (int i = 0; i < 3; ++i) {
        const auto r = resolve(tuning, hp, 34, left_leg, 0, false);
        hp -= r.damage;
        LC_CHECK_EQ(r.limp, 44);
        LC_CHECK_EQ(r.detached, 0);
    }
    LC_CHECK_EQ(hp, 9);
    const auto final_hit = resolve(tuning, hp, 34, left_leg, 0, false);
    LC_CHECK_EQ(final_hit.damage, 9);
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
    LC_CHECK_EQ(resolve(tuning, 1000000, 100000, head, 0, false).damage, 325000);
}
} // namespace
