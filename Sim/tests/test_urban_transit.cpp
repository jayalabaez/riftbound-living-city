#include "TestFramework.h"
#include "livingcity/world/UrbanTransit.h"
#include "livingcity/world/LiftTransit.h"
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
LC_TEST(express_lift_kilometre_trip_is_monotonic_and_bounded) {
    const auto journey=lc::StartLift(0,122400,10,100);
    LC_CHECK(journey.arriveTick-journey.departTick<1400);
    lc::i32 previous=0;
    for(lc::u64 t=0;t<=journey.arriveTick+2;++t){const auto p=lc::LiftPosition(journey,t);LC_CHECK(p>=previous&&p<=122400);previous=p;}
    LC_CHECK_EQ(previous,122400);
    const auto fastest=lc::StartLift(0,122400,10,100000);
    LC_CHECK(fastest.arriveTick==journey.arriveTick);
    const auto down=lc::StartLift(122400,0,10,100);
    LC_CHECK_EQ(lc::LiftPosition(down,down.arriveTick),0);
}

LC_TEST(street_traffic_varies_speed_preserves_headway_and_wraps) {
    for (auto length : {815000u,1250000u}) for(auto seed : {0u,73u,1250009u}) {
        constexpr unsigned n=475;
        unsigned slow=10000,fast=0;
        for(unsigned tick=0;tick<n*4;++tick) for(unsigned i=0;i<16;++i) {
            const auto here=lc::StreetDistance(tick,seed,i,16,length,n);
            const auto next=lc::StreetDistance(tick+1,seed,i,16,length,n);
            const auto ahead=lc::StreetDistance(tick,seed,(i+1)%16,16,length,n);
            LC_CHECK_EQ(here,lc::StreetDistance(tick+n*4,seed,i,16,length,n));
            const auto step=(next+length-here)%length;
            if(step<slow)slow=step;
            if(step>fast)fast=step;
            LC_CHECK((ahead+length-here)%length>7500u);
        }
        LC_CHECK(slow>0 && fast>slow*2);
    }
}
