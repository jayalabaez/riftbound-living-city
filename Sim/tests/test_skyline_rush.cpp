#include "TestFramework.h"
#include "livingcity/world/SkylineRush.h"
#include <limits>

namespace {
using namespace lc::rush;
constexpr Point gates[gate_count] = {
    {0}, {20000}, {40000}, {60000}, {80000}, {100000}, {120000}, {140000}
};

LC_TEST(skyline_rush_start_clock_and_finish_are_interpolated) {
    Run run;
    LC_CHECK(arm(run, {}, gates, {-5000}, 1000));
    LC_CHECK(sample(run, {-1000}, 8000) == Event::none);
    LC_CHECK_EQ(run.elapsed_ms, 7000);
    LC_CHECK(sample(run, {1000}, 8100) == Event::center);
    LC_CHECK(run.stage == Stage::racing);
    LC_CHECK_EQ(run.elapsed_ms, 50);
    LC_CHECK(sample(run, {139000}, 15000) == Event::center);
    LC_CHECK_EQ(run.next, 7);
    LC_CHECK_EQ(run.reward, 0);
    LC_CHECK(sample(run, {141000}, 15100) == Event::finish);
    LC_CHECK_EQ(run.elapsed_ms, 7000);
    LC_CHECK_EQ(run.streak, 8);
    LC_CHECK_EQ(run.score, 3600);
    LC_CHECK_EQ(run.reward, 100);
    LC_CHECK(sample(run, {139000}, 15300) == Event::none);
    LC_CHECK(sample(run, {141000}, 15400) == Event::none);
    LC_CHECK(run.stage == Stage::won);
    LC_CHECK_EQ(run.elapsed_ms, 7000);
}

LC_TEST(skyline_rush_miss_requires_a_fresh_forward_crossing_and_breaks_streak) {
    Run run;
    LC_CHECK(arm(run, {}, gates, {-2000}, 0));
    LC_CHECK(sample(run, {20000}, 1100) == Event::center);
    LC_CHECK_EQ(run.streak, 2);
    LC_CHECK(sample(run, {40000, 5001}, 3000) == Event::miss);
    LC_CHECK_EQ(run.next, 2);
    LC_CHECK_EQ(run.streak, 0);
    LC_CHECK(sample(run, {40000}, 3400) == Event::none);
    LC_CHECK(sample(run, {65000}, 5000) == Event::none);
    LC_CHECK(sample(run, {18000}, 9400) == Event::none);
    LC_CHECK_EQ(run.next, 2);
    LC_CHECK(sample(run, {40000}, 11400) == Event::center);
    LC_CHECK_EQ(run.centers, 3);
    LC_CHECK_EQ(run.streak, 1);
    LC_CHECK_EQ(run.best_streak, 2);
    LC_CHECK_EQ(run.score, 500);
    LC_CHECK(sample(run, {60000, 2000}, 13400) == Event::gate);
    LC_CHECK_EQ(run.streak, 0);
    LC_CHECK_EQ(run.score, 600);
}

LC_TEST(skyline_rush_exact_edges_and_subcentimetre_misses) {
    Run run;
    LC_CHECK(arm(run, {}, gates, {-5, -3000, -4000}, 0));
    LC_CHECK(sample(run, {0, -3000, -4000}, 20) == Event::gate);
    LC_CHECK(sample(run, {20000, 800, 1500}, 2020) == Event::center);
    LC_CHECK(arm(run, {}, gates, {-1, -3000, -4000}, 0));
    LC_CHECK(sample(run, {2, -3000, -4001}, 10) == Event::miss);
    LC_CHECK(run.stage == Stage::armed);
    LC_CHECK(sample(run, {-5, 800, 1500}, 50) == Event::none);
    LC_CHECK(sample(run, {5, 800, 1501}, 100) == Event::gate);
    LC_CHECK_EQ(run.centers, 0);
    // Opposite sides of a gate, both sample positions well outside.
    LC_CHECK(arm(run, {}, gates, {-1000000, -1000000, 1000000}, 0));
    LC_CHECK(sample(run, {1000000, 1000000, -1000000}, 60000) == Event::miss);
    LC_CHECK_EQ(run.next, 1);
    LC_CHECK_EQ(run.centers, 1);
}

LC_TEST(skyline_rush_waiting_and_racing_both_expire_without_reward) {
    Run run;
    LC_CHECK(arm(run, {}, gates, {-1}, 500));
    LC_CHECK(sample(run, {-1}, 90500) == Event::timeout);
    LC_CHECK(run.stage == Stage::expired);
    LC_CHECK(sample(run, gates[7], 93500) == Event::none);
    LC_CHECK(arm(run, {}, gates, {-1}, 0));
    LC_CHECK(sample(run, gates[0], 1000) == Event::center);
    LC_CHECK(sample(run, gates[7], 66001) == Event::timeout);
    LC_CHECK_EQ(run.elapsed_ms, 65000);
    LC_CHECK_EQ(run.reward, 0);
    LC_CHECK(arm(run, {}, gates, {-1, 3000}, 0));
    LC_CHECK(sample(run, {0, 3000}, 1000) == Event::gate);
    // The frame ends late, but the ship reached the finish at the deadline.
    LC_CHECK(sample(run, {154000, 3000}, 72500) == Event::finish);
    LC_CHECK_EQ(run.elapsed_ms, 65000);
    LC_CHECK_EQ(run.reward, 30);
}

LC_TEST(skyline_rush_same_path_same_results_at_different_sample_rates) {
    Run slow, fast;
    Rules rules;
    rules.limit_ms = 40000;
    rules.max_reward = 80;
    LC_CHECK(arm(slow, rules, gates, {-20000, -4000}, 0));
    LC_CHECK(arm(fast, rules, gates, {-20000, -4000}, 0));
    LC_CHECK(sample(slow, {140000, 4000}, 32000) == Event::finish);
    for (int i = 1; i <= 640; ++i)
        sample(fast, {-20000 + 250*i, -4000 + i*25/2}, 50*i);
    LC_CHECK(fast.stage == Stage::won);
    LC_CHECK_EQ(fast.centers, 3);
    LC_CHECK_EQ(fast.best_streak, 3);
    LC_CHECK_EQ(fast.elapsed_ms, 28000);
    LC_CHECK_EQ(fast.elapsed_ms, slow.elapsed_ms);
    LC_CHECK_EQ(fast.score, 1500);
    LC_CHECK_EQ(fast.score, slow.score);
    LC_CHECK_EQ(fast.reward, slow.reward);
    LC_CHECK_EQ(fast.reward, 42);
}

LC_TEST(skyline_rush_bad_input_fails_closed) {
    Run run;
    const auto extreme = std::numeric_limits<lc::i32>::min();
    Rules broken;
    broken.center_cm = broken.radius_cm;
    LC_CHECK_FALSE(arm(run, broken, gates, {-1}, 0));
    LC_CHECK_FALSE(arm(run, {}, gates, {0}, 0));
    Point bad[gate_count]{};
    bad[1].x = extreme;
    LC_CHECK_FALSE(arm(run, {}, bad, {-1}, 0));
    LC_CHECK_FALSE(arm(run, {}, gates, {-1}, -1));
    LC_CHECK(arm(run, {}, gates, {-1}, 10));
    LC_CHECK(sample(run, {0}, 9) == Event::invalid);
    LC_CHECK(sample(run, gates[7], 10000) == Event::none);
    LC_CHECK(arm(run, {}, gates, {-1}, 10));
    LC_CHECK(sample(run, {150000, extreme}, 20000) == Event::invalid);
    LC_CHECK(arm(run, {}, gates, {-1}, 0));
    LC_CHECK(sample(run, {150000}, std::numeric_limits<lc::i64>::max()) == Event::timeout);
    LC_CHECK_EQ(run.reward, 0);
}
} // namespace
