#include "TestFramework.h"
#include "livingcity/world/Bastion.h"
#include <initializer_list>
#include <limits>

namespace {
using namespace lc::bastion;
constexpr Rules tower{200, 30, 48000, 15, 42, 40, 0, 0};
constexpr Rules guard{90, 7, 3000, 6, 11, 12, 360, 35};

LC_TEST(bastion_warning_and_cooldown_have_exact_tick_boundaries) {
    auto s = spawn(tower);
    const auto cycle = tower.charge_ticks + tower.cooldown_ticks;
    for (int tick = 0; tick < cycle * 4; ++tick) {
        const auto d = step(s, tower, true, 0, tower.range_cm);
        LC_CHECK(d.begin == (tick % cycle == 0));
        LC_CHECK(d.fire == (tick % cycle == tower.charge_ticks));
        LC_CHECK(d.move == Move::hold);
    }
}

LC_TEST(bastion_cannot_transfer_a_primed_shot_to_a_different_pilot) {
    auto s = spawn(tower);
    for (int i = 0; i < tower.charge_ticks; ++i)
        LC_CHECK_FALSE(step(s, tower, true, 20, 22000).fire);
    const auto switched = step(s, tower, true, 21, 22000);
    LC_CHECK(switched.begin && !switched.fire);
    for (int i = 1; i < tower.charge_ticks; ++i)
        LC_CHECK_FALSE(step(s, tower, true, 21, 22000).fire);
    LC_CHECK(step(s, tower, true, 21, 22000).fire);
}

LC_TEST(bastion_breaking_sight_or_leaving_range_aborts_a_shot) {
    for (const bool use_tower : {false, true}) {
        const auto& r = use_tower ? tower : guard;
        for (const bool hide : {false, true}) {
            auto s = spawn(r);
            for (int i = 0; i < r.charge_ticks; ++i)
                LC_CHECK_FALSE(step(s, r, use_tower, 6, r.range_cm).fire);
            const auto d = step(s, r, use_tower, hide ? -1 : 6, hide ? r.range_cm : r.range_cm + 1);
            LC_CHECK(!d.fire && !d.begin);
            LC_CHECK_EQ(s.charge_left, 0);
            LC_CHECK(step(s, r, use_tower, 6, r.range_cm).begin);
        }
    }
}

LC_TEST(bastion_guard_closes_to_range_and_searches_only_for_a_fixed_time) {
    auto s = spawn(guard);
    LC_CHECK(step(s, guard, false, -1, 0).move == Move::patrol);
    LC_CHECK(step(s, guard, false, 2, 5000).move == Move::chase);
    const auto ready = step(s, guard, false, 2, 2800);
    LC_CHECK(ready.begin && ready.move == Move::hold);
    for (int i = 0; i < guard.memory_ticks; ++i) {
        const auto d = step(s, guard, false, -1, 200);
        LC_CHECK(d.move == Move::search && !d.begin && !d.fire);
        LC_CHECK_EQ(s.target, -1);
    }
    LC_CHECK(step(s, guard, false, -1, 200).move == Move::patrol);
}

LC_TEST(bastion_kill_cancels_the_weapon_and_pays_exactly_once) {
    auto s = spawn(guard);
    LC_CHECK(step(s, guard, false, 0, 1200).begin);
    LC_CHECK_EQ(hit(s, guard, -1).applied, 0);
    LC_CHECK_EQ(hit(s, guard, 0).applied, 0);
    const auto first = hit(s, guard, 24);
    LC_CHECK(first.applied == 24 && !first.killed && first.reward == 0);
    const auto lethal = hit(s, guard, std::numeric_limits<lc::i32>::max());
    LC_CHECK(lethal.killed && lethal.applied == guard.hp - 24 && lethal.reward == guard.reward);
    LC_CHECK_EQ(s.charge_left, 0);
    const auto duplicate = hit(s, guard, 1);
    LC_CHECK(!duplicate.killed && duplicate.applied == 0 && duplicate.reward == 0);
    for (int i = 0; i < 100; ++i) {
        const auto d = step(s, guard, false, 0, 1200);
        LC_CHECK(!d.fire && !d.begin && d.move == Move::hold);
    }
}

LC_TEST(bastion_bad_tuning_cannot_fire_kill_or_award_cargo) {
    auto s = spawn(tower);
    LC_CHECK_FALSE(step(s, tower, true, 1, -1).begin);
    LC_CHECK(step(s, tower, true, 1, 5000).begin);
    Rules invalid = tower;
    invalid.charge_ticks = 0;
    LC_CHECK_FALSE(valid(invalid));
    LC_CHECK_EQ(spawn(invalid).hp, 0);
    LC_CHECK_FALSE(step(s, invalid, true, 1, 5000).fire);
    LC_CHECK_EQ(s.charge_left, 0);
    LC_CHECK_EQ(hit(s, invalid, tower.hp).reward, 0);
    LC_CHECK_EQ(s.hp, tower.hp);
    invalid = tower;
    invalid.reward = -1;
    LC_CHECK_FALSE(valid(invalid));
}
LC_TEST(bastion_dispatch_requires_contact_a_living_pilot_and_an_uninterrupted_climb) {
    Crew crew;
    auto update = [&](bool seen, bool at_pad, bool mobile = true, bool alive = true) {
        return dispatch(crew, true, alive, mobile, seen, at_pad, 3, 3);
    };
    LC_CHECK(update(false, true) == Dispatch::waiting);
    LC_CHECK(update(true, false) == Dispatch::running);
    LC_CHECK(update(false, true) == Dispatch::boarding);
    LC_CHECK(update(false, true, false) == Dispatch::waiting);
    LC_CHECK(update(false, true) == Dispatch::waiting);
    LC_CHECK(update(true, true) == Dispatch::boarding);
    LC_CHECK(update(true, true) == Dispatch::boarding);
    LC_CHECK(update(true, true) == Dispatch::flying);
    LC_CHECK(update(false, false, false, false) == Dispatch::flying);
    LC_CHECK(dispatch(crew, false, false, false, false, false, 3, 3) == Dispatch::grounded);
    crew = {};
    LC_CHECK(update(true, true) == Dispatch::boarding);
    LC_CHECK(update(true, true, true, false) == Dispatch::grounded);
    LC_CHECK(update(true, true) == Dispatch::grounded);
}

LC_TEST(bastion_hangar_losses_distinguish_a_parked_craft_from_a_crewed_craft) {
    const auto a = loss(bunk_a, fighter, false);
    LC_CHECK_EQ(a, bunk_a | fighter);
    const auto b = loss(hunter, fighter, true);
    LC_CHECK_EQ(b, hunter | pilot | fighter);
    LC_CHECK_EQ(loss(b, fighter, true), b);
    LC_CHECK_EQ(loss(b, battery, false), hunter | pilot | fighter | battery);
}
} // namespace
