#include "TestFramework.h"
#include "livingcity/world/UrbanTransit.h"
#include <limits>
LC_TEST(urban_transit_phase_has_stable_spacing_and_wraps_without_overflow) {
    constexpr std::uint32_t length=800000,speed=450;
    for(std::uint64_t tick:{0ull,1ull,999999999ull,std::numeric_limits<std::uint64_t>::max()})
        for(std::uint32_t id=0;id<10;++id) {
            const auto a=lc::TransitPhase(tick,id,10,length,speed);
            const auto b=lc::TransitPhase(tick,(id+1)%10,10,length,speed);
            LC_CHECK(a<length&&b<length);
            LC_CHECK((b+length-a)%length==length/10);
        }
    LC_CHECK(lc::TransitPhase(4,0,10,length,speed)==1800);
    LC_CHECK(lc::TransitPhase(800000,0,10,length,speed)==0);
    LC_CHECK(lc::TransitPhase(1,0,0,length,speed)==0);
    LC_CHECK(lc::TransitPhase(1,0,10,0,speed)==0);
}
