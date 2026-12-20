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

LC_TEST(lift_landing_damage_is_local_and_replays_from_structure_save) {
    constexpr lc::i32 front=-1610, height=18*480;
    lc::StructureBreach b{-600,front+209,140,96};
    auto broken=[&](lc::i32 axis){return lc::LiftGuidesBroken(b,axis,front,height,96);};
    LC_CHECK(broken(-600)&&!broken(600));
    lc::u16 words[lc::StructureBreachFields]{};
    lc::PackBreach(b,words);
    b=lc::UnpackBreach(words);
    LC_CHECK(broken(-600)&&!broken(600));
    b.radius=95; LC_CHECK(!broken(-600));
    b.radius=96; b.kind=lc::BreachKind::Glass; LC_CHECK(!broken(-600));
    b.kind=lc::BreachKind::Structure; b.z=height; LC_CHECK(!broken(-600));
    b.z=140; b.y=front+300; LC_CHECK(!broken(-600));
    b.y=front+150; b.x=0; LC_CHECK(!broken(-600)&&!broken(600));
}

LC_TEST(lift_interlock_precedes_express_ride_in_both_directions) {
    const auto up=lc::StartLift(0,17*480,100,42,16);
    const auto down=lc::StartLift(17*480,0,100,42,16);
    LC_CHECK_EQ(up.departTick,116u);
    LC_CHECK(up.arriveTick<360u);
    for(lc::u64 t=100;t<=up.arriveTick;++t){
        if(t<=up.departTick)LC_CHECK_EQ(lc::LiftPosition(up,t),0);
        LC_CHECK_EQ(lc::LiftPosition(up,t)+lc::LiftPosition(down,t),17*480);
        LC_CHECK(lc::LiftPosition(up,t+1)>=lc::LiftPosition(up,t));
    }
}

#include "livingcity/world/Landing.h"
LC_TEST(ship_gear_accepts_planar_relief_but_refuses_ridges_and_cliffs) {
    lc::LandingObservation o;
    o.minimumUpDotMilli=939;
    lc::LandingLimits l;l.minimumUpDotMilli=908;
    for(int i=0;i<9;++i)o.supportHeightsCm[i]=280*(i/3-1)-88*(i%3-1);
    LC_CHECK(lc::EvaluateLanding(o,l)==lc::LandingDecision::Uneven);
    auto plane=lc::FitLandingPlane(o);
    LC_CHECK(plane.riseX==280&&plane.riseY==-88&&plane.clearance==0);
    LC_CHECK(lc::EvaluateLanding(o,l)==lc::LandingDecision::Safe);
    o.supportHeightsCm[4]=160;
    plane=lc::FitLandingPlane(o);
    LC_CHECK(lc::EvaluateLanding(o,l)==lc::LandingDecision::Uneven);
    o.minimumUpDotMilli=840;
    LC_CHECK(lc::EvaluateLanding(o,l)==lc::LandingDecision::Steep);
}
