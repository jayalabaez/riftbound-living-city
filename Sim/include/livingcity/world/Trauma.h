#pragma once
#include "livingcity/core/Core.h"

namespace lc::trauma {
enum Region : u8 { torso, head, left_arm, right_arm, left_leg, right_leg };
constexpr u8 extremities=0x3e;
struct Rules {
    i32 head_pct, arm_pct, leg_pct, blast_pct;
    i32 limp_ticks, interrupt_ticks, limp_pct, blast_sever_min;
    i32 citizen_hp=100, officer_hp=110;
};
constexpr bool valid(Rules r) {
    return r.head_pct>100 && r.head_pct>r.arm_pct && r.head_pct>r.leg_pct &&
        r.head_pct<=500 && r.arm_pct>=10 && r.arm_pct<=150 &&
        r.citizen_hp>=100 && r.citizen_hp<=500 && r.officer_hp>=100 && r.officer_hp<=500 &&
        r.leg_pct>=10 && r.leg_pct<=150 && r.blast_pct>=50 && r.blast_pct<=500 &&
        r.limp_ticks>=0 && r.limp_ticks<=200 && r.interrupt_ticks>=0 && r.interrupt_ticks<=40 &&
        r.limp_pct>=10 && r.limp_pct<=100 && r.blast_sever_min>=1 && r.blast_sever_min<=1000;
}
struct Result {
    i32 damage=0;
    u8 detached=0;
    i32 limp=0, interrupt=0;
};
constexpr Result resolve(const Rules& r,i32 hp,i32 power,u8 region,u8 removed,bool blast,bool citizen=false) {
    if(!valid(r)||power<=0||power>100000||region>right_leg||hp<0)return {};
    const bool leg=region==left_leg||region==right_leg;
    const bool arm=region==left_arm||region==right_arm;
    const i32 pct=blast?r.blast_pct:region==head?r.head_pct:leg?r.leg_pct:arm?r.arm_pct:100;
    // City records store health as 0..100. Convert incoming combat damage
    // once, before the lethal threshold. Blood loss uses the native scale.
    const i32 scale=citizen?r.citizen_hp:100;
    const i32 raw=(power*pct+scale/2)/scale;
    if(!raw)return {};
    const i32 applied=raw<hp?raw:hp;
    if(raw<hp)return {applied,0,leg?r.limp_ticks:0,arm?r.interrupt_ticks:0};
    // A finishing round removes only the impacted chain. A lethal detonation
    // breaks up the body once. Later rounds cannot apply any more health loss.
    const u8 bits=blast?(raw>=r.blast_sever_min?extremities:0):
        region==torso?0:static_cast<u8>(1u<<region);
    return {applied,static_cast<u8>(bits&~removed),0,0};
}

// One bounded wound per injured human. The host schedules only the next
// deadline (in 20 Hz simulation ticks). Later hits never postpone that pulse.
struct BleedRules {
    i32 first_ticks, interval_ticks, pulses;
    i32 torso_hp, arm_hp, leg_hp, max_hp, blast_divisor, treatment_hp;
};
struct Bleeding {
    i32 rate=0, left=0;
};
constexpr bool valid_bleed(const BleedRules& r) {
    return r.first_ticks>=1 && r.first_ticks<=200 &&
        r.interval_ticks>=5 && r.interval_ticks<=200 &&
        r.pulses>=1 && r.pulses<=20 && r.max_hp>=1 && r.max_hp<=50 &&
        r.torso_hp>=1 && r.torso_hp<=r.max_hp &&
        r.arm_hp>=1 && r.arm_hp<=r.max_hp && r.leg_hp>=1 && r.leg_hp<=r.max_hp &&
        r.blast_divisor>=1 && r.blast_divisor<=100 && r.treatment_hp>=1 && r.treatment_hp<=100;
}
constexpr bool injure(Bleeding& wound,const BleedRules& r,i32 damage,u8 region,bool blast) {
    if(!valid_bleed(r)||damage<=0||damage>100000||region>right_leg)return false;
    const i32 rate=blast?damage/r.blast_divisor:
        region>=left_leg?r.leg_hp:region>=left_arm?r.arm_hp:r.torso_hp;
    if(rate<=0)return false;
    const i32 next=wound.rate+(rate<damage?rate:damage);
    wound.rate=next<r.max_hp?next:r.max_hp;
    wound.left=r.pulses;
    return true;
}
constexpr i32 pulse(Bleeding& wound,const BleedRules& r,i32 hp,i32 previous_hp) {
    if(!valid_bleed(r)||hp<=0||hp-previous_hp>=r.treatment_hp||
        wound.rate<=0||wound.rate>r.max_hp||wound.left<=0||wound.left>r.pulses) {
        wound={};
        return 0;
    }
    const i32 applied=hp<wound.rate?hp:wound.rate;
    if(--wound.left==0||applied==hp)wound={};
    return applied;
}
}
