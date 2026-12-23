#include "TestFramework.h"
#include "livingcity/world/Injury.h"

namespace {
using namespace lc::injury;
constexpr Rules config{13,28,36,33,56,16,56,290,54};

LC_TEST(injury_regions_drive_independent_weapon_and_leg_state) {
    LC_CHECK(valid(config));
    for(lc::u8 region=0;region<=5;++region) {
        LC_CHECK_EQ(arm(region),region==2||region==3);
        LC_CHECK_EQ(leg(region),region==4||region==5);
        LC_CHECK_EQ(struck(region,false,clear),leg(region)?fall:flee);
        LC_CHECK_EQ(struck(region,true,fall),fall);
        LC_CHECK_EQ(struck(region,true,pressure),crawl);
    }
}

LC_TEST(injury_grounded_recovery_orders_phases_and_stops_damage_once) {
    LC_CHECK_EQ(step(config,fall,12,true,false,false).phase,fall);
    LC_CHECK_EQ(step(config,fall,13,true,false,false).phase,crawl);
    LC_CHECK_EQ(step(config,crawl,27,true,false,false).phase,crawl);
    LC_CHECK_EQ(step(config,crawl,28,true,false,false).phase,pressure);
    LC_CHECK_FALSE(step(config,pressure,32,true,false,false).stop_bleeding);
    const auto aid=step(config,pressure,33,true,false,false);
    LC_CHECK_EQ(aid.phase,rest);
    LC_CHECK(aid.stop_bleeding);
    LC_CHECK_FALSE(step(config,rest,55,true,false,false).stop_bleeding);
    LC_CHECK_EQ(step(config,rest,56,true,false,false).phase,rise);
    LC_CHECK_EQ(step(config,rise,16,true,false,false).phase,clear);
}

LC_TEST(injury_cover_shortens_evasion_and_repeat_hits_interrupt_treatment) {
    LC_CHECK_EQ(step(config,flee,12,false,false,false).phase,flee);
    LC_CHECK_EQ(step(config,flee,12,false,false,true).phase,pressure);
    LC_CHECK_EQ(step(config,crawl,9,true,false,true).phase,pressure);
    LC_CHECK_EQ(struck(lc::trauma::left_leg,false,pressure),fall);
    LC_CHECK_EQ(struck(lc::trauma::left_arm,false,pressure),flee);
    LC_CHECK_FALSE(step(config,pressure,33,false,true,false).stop_bleeding);
    const auto treated=step(config,pressure,87,false,true,false);
    LC_CHECK(treated.stop_bleeding);
    LC_CHECK_EQ(treated.phase,clear);
}

LC_TEST(injury_malformed_settings_do_not_grant_a_cure) {
    auto bad=config;
    bad.aid_ticks=0;
    LC_CHECK_FALSE(valid(bad));
    LC_CHECK_FALSE(step(bad,pressure,60,false,false,true).stop_bleeding);
    LC_CHECK_FALSE(step(config,pressure,-1,false,false,true).stop_bleeding);
    LC_CHECK_FALSE(step(config,clear,10,false,false,true).stop_bleeding);
}
}
