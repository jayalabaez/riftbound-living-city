#include "TestFramework.h"
#include "livingcity/world/Wormhole.h"
#include <limits>

LC_TEST(wormhole_links_are_positive_distant_and_reproducible) {
    constexpr auto last=std::numeric_limits<std::int32_t>::max();
    LC_CHECK_EQ(lc::WormholeDestination(700001),804730);
    LC_CHECK_EQ(lc::WormholeDestination(last),104729);
    for(int seed:{1,42,700001,last-1,last}) {
        auto a=lc::WormholeDestination(seed);
        LC_CHECK(a>0 && std::int64_t(a)-seed!=1 && a!=seed);
        LC_CHECK(lc::WormholeDestination(a)!=seed);
    }
}

LC_TEST(wormhole_both_ends_lead_back_across_seed_wrap) {
    for(int seed:{1,42,104729,104730,700001,804730,2147483646,2147483647}) {
        const auto source=lc::WormholeSource(seed);
        LC_CHECK(source>0 && source!=seed);
        LC_CHECK_EQ(lc::WormholeDestination(source),seed);
        LC_CHECK_EQ(lc::WormholeSource(lc::WormholeDestination(seed)),seed);
    }
    LC_CHECK_EQ(lc::WormholeSource(804730),700001);
}

LC_TEST(wormhole_requires_fresh_inward_segment_even_at_grazing_incidence) {
    using lc::EntersWormhole;
    LC_CHECK(EntersWormhole({90001,0,0},{90000,0,0},90000));
    LC_CHECK(EntersWormhole({89999,-1000,0},{89999,1000,0},90000));
    LC_CHECK_FALSE(EntersWormhole({90000,-1000,0},{90000,1000,0},90000));
    LC_CHECK_FALSE(EntersWormhole({90001,-1000,0},{90001,1000,0},90000));
    LC_CHECK_FALSE(EntersWormhole({89999,0,0},{90001,0,0},90000));
    LC_CHECK_FALSE(EntersWormhole({90000,0,0},{89000,0,0},90000));
    LC_CHECK_FALSE(EntersWormhole({99000,0,0},{99000,0,0},90000));
    LC_CHECK_FALSE(EntersWormhole({120000,0,0},{0,0,0},90000));
    LC_CHECK_FALSE(EntersWormhole({0,0,0},{std::numeric_limits<std::int64_t>::min(),0,0},0));
}
