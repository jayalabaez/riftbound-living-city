#pragma once
#include "livingcity/core/Core.h"

namespace lc::trauma {
enum Region : u8 { torso, head, left_arm, right_arm, left_leg, right_leg };
constexpr u8 extremities=0x3e;
struct Rules {
    i32 head_pct, arm_pct, leg_pct, blast_pct;
    i32 limp_ticks, interrupt_ticks, limp_pct, blast_sever_min;
};
constexpr bool valid(Rules r) {
    return r.head_pct>=100 && r.head_pct<=500 && r.arm_pct>=10 && r.arm_pct<=150 &&
        r.leg_pct>=10 && r.leg_pct<=150 && r.blast_pct>=50 && r.blast_pct<=500 &&
        r.limp_ticks>=0 && r.limp_ticks<=200 && r.interrupt_ticks>=0 && r.interrupt_ticks<=40 &&
        r.limp_pct>=10 && r.limp_pct<=100 && r.blast_sever_min>=1 && r.blast_sever_min<=1000;
}
struct Result {
    i32 damage=0;
    u8 detached=0;
    i32 limp=0, interrupt=0;
};
constexpr Result resolve(const Rules& r,i32 hp,i32 power,u8 region,u8 removed,bool blast) {
    if(!valid(r)||power<=0||power>100000||region>right_leg||hp<0)return {};
    const bool leg=region==left_leg||region==right_leg;
    const bool arm=region==left_arm||region==right_arm;
    const i32 pct=blast?r.blast_pct:region==head?r.head_pct:leg?r.leg_pct:arm?r.arm_pct:100;
    const i32 raw=(power*pct+50)/100;
    if(!raw)return {};
    const i32 applied=raw<hp?raw:hp;
    if(raw<hp)return {applied,0,leg?r.limp_ticks:0,arm?r.interrupt_ticks:0};
    // A finishing round removes only the impacted chain. A lethal detonation
    // breaks up the body once. Later rounds cannot apply any more health loss.
    const u8 bits=blast?(raw>=r.blast_sever_min?extremities:0):
        region==torso?0:static_cast<u8>(1u<<region);
    return {applied,static_cast<u8>(bits&~removed),0,0};
}
}
