#pragma once
#include "livingcity/world/Trauma.h"

namespace lc::injury {
enum Phase : u8 { clear, fall, flee, crawl, pressure, rest, rise };
struct Rules {
    i32 fall_ticks, crawl_ticks, flee_ticks, aid_ticks, rest_ticks, rise_ticks;
    i32 crawl_cm_s, flee_cm_s, severe_extra_ticks;
};
constexpr bool valid(Rules r) {
    return r.fall_ticks>=6&&r.fall_ticks<=40&&r.crawl_ticks>=10&&r.crawl_ticks<=100&&
        r.flee_ticks>=10&&r.flee_ticks<=100&&r.aid_ticks>=10&&r.aid_ticks<=120&&
        r.rest_ticks>=1&&r.rest_ticks<=200&&r.rise_ticks>=8&&r.rise_ticks<=40&&
        r.crawl_cm_s>=20&&r.crawl_cm_s<=95&&r.flee_cm_s>=100&&r.flee_cm_s<=460&&
        r.severe_extra_ticks>=0&&r.severe_extra_ticks<=120;
}
constexpr bool arm(u8 part){return part==trauma::left_arm||part==trauma::right_arm;}
constexpr bool leg(u8 part){return part==trauma::left_leg||part==trauma::right_leg;}
constexpr Phase struck(u8 part,bool down,Phase before) {
    if(down&&before!=rise)return before==fall?fall:crawl;
    return leg(part)||down?fall:flee;
}
struct Result { Phase phase; bool stop_bleeding=false; };
// Duration in 20 Hz ticks. Re-hits restart evasion and interrupt pressure.
// Multiple open wounds need more uninterrupted time than one injury.
constexpr Result step(Rules r, Phase phase,i32 ticks,bool down,bool serious,bool arrived) {
    if(!valid(r)||ticks<0)return {clear};
    switch(phase) {
    case fall: return {ticks>=r.fall_ticks?crawl:fall};
    case flee: return {arrived||ticks>=r.flee_ticks?pressure:flee};
    case crawl:return {arrived||ticks>=r.crawl_ticks?pressure:crawl};
    case pressure:
        if(ticks>=r.aid_ticks+(serious?r.severe_extra_ticks:0))return {down?rest:clear,true};
        return {pressure};
    case rest:return {ticks>=r.rest_ticks?rise:rest};
    case rise:return {ticks>=r.rise_ticks?clear:rise};
    default:return {clear};
    }
}
}
