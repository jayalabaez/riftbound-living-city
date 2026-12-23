#include "TestFramework.h"
#include "livingcity/world/Trauma.h"

namespace {
using namespace lc::trauma;
constexpr BleedRules rules{22,20,5,3,1,2,8,14,10};

LC_TEST(bleed_is_finite_and_respects_injury_site) {
    constexpr lc::i32 expected[]={3,3,1,1,2,2};
    for(lc::u8 part=torso;part<=right_leg;++part) {
        Bleeding w;
        LC_CHECK(injure(w,rules,24,part,false));
        lc::i32 hp=56;
        for(int i=0;i<5;++i) {
            const auto loss=pulse(w,rules,hp,hp);
            LC_CHECK_EQ(loss,expected[part]);
            hp-=loss;
        }
        LC_CHECK_EQ(hp,56-expected[part]*5);
        LC_CHECK_EQ(pulse(w,rules,hp,hp),0);
        LC_CHECK_EQ(w.rate,0);
    }
}

LC_TEST(bleed_two_chest_shots_drain_a_wounded_target_once) {
    Bleeding w;
    LC_CHECK(injure(w,rules,34,torso,false));
    LC_CHECK(injure(w,rules,34,torso,false));
    lc::i32 hp=22;
    for(const auto expected:{16,10,4,0}) {
        const auto loss=pulse(w,rules,hp,hp);
        hp-=loss;
        LC_CHECK_EQ(hp,expected);
    }
    LC_CHECK_EQ(pulse(w,rules,0,0),0);
    LC_CHECK_EQ(w.left,0);
    LC_CHECK_EQ(pulse(w,rules,90,90),0);
}

LC_TEST(bleed_three_chest_shots_drain_a_full_guard_before_treatment) {
    Bleeding w;
    lc::i32 hp=125;
    for(int shot=0;shot<3;++shot) {
        LC_CHECK(injure(w,rules,34,torso,false));
        hp-=34;
    }
    LC_CHECK_EQ(hp,23);
    for(const auto expected:{15,7,0}) {
        hp-=pulse(w,rules,hp,hp);
        LC_CHECK_EQ(hp,expected);
    }
    LC_CHECK_EQ(pulse(w,rules,0,0),0);
    LC_CHECK_EQ(w.left,0);
}

LC_TEST(bleed_refreshes_and_caps_at_one_wound) {
    Bleeding w;
    LC_CHECK(injure(w,rules,27,left_leg,false));
    LC_CHECK_EQ(pulse(w,rules,73,73),2);
    LC_CHECK_EQ(w.left,4);
    LC_CHECK(injure(w,rules,1,torso,false));
    LC_CHECK_EQ(w.left,5);
    LC_CHECK_EQ(w.rate,3);
    for(int hit=0;hit<5;++hit)LC_CHECK(injure(w,rules,24,right_arm,false));
    LC_CHECK(injure(w,rules,30,torso,false));
    LC_CHECK_EQ(pulse(w,rules,40,40),8);
}

LC_TEST(bleed_blast_falloff_and_treatment) {
    Bleeding w;
    LC_CHECK_FALSE(injure(w,rules,13,torso,true));
    LC_CHECK(injure(w,rules,42,torso,true));
    LC_CHECK_EQ(pulse(w,rules,59,58),3);
    LC_CHECK_EQ(pulse(w,rules,66,56),0);
    LC_CHECK_EQ(pulse(w,rules,66,66),0);
    LC_CHECK_EQ(w.rate,0);
}

LC_TEST(bleed_invalid_inputs_cannot_create_health_loss) {
    Bleeding w;
    LC_CHECK_FALSE(injure(w,rules,0,torso,false));
    LC_CHECK_FALSE(injure(w,rules,1,255,false));
    LC_CHECK_FALSE(injure(w,rules,-1,torso,true));
    LC_CHECK_FALSE(injure(w,rules,100001,torso,true));
    auto bad=rules;
    bad.blast_divisor=0;
    LC_CHECK_FALSE(injure(w,bad,10,torso,true));
    bad=rules;
    bad.interval_ticks=0;
    LC_CHECK_FALSE(injure(w,bad,10,torso,false));
    LC_CHECK(injure(w,rules,5,left_arm,false));
    LC_CHECK_EQ(pulse(w,bad,80,80),0);
    LC_CHECK_EQ(w.left,0);
}
} // namespace
