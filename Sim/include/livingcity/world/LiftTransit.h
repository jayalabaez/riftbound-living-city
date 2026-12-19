#pragma once
#include "livingcity/destruct/BuildingStructure.h"
namespace lc {
// Integer, fixed-20-Hz journey. Smooth acceleration and braking; Chaos has no authority.
struct LiftJourney { i32 fromCm=0,toCm=0;u64 departTick=0,arriveTick=0; };
inline LiftJourney StartLift(i32 from,i32 to,u64 now,i32 cmPerTick=20,u32 holdTicks=40){
    const i64 distance=from>to?i64(from)-to:i64(to)-from;
    // Bounded express service keeps kilometre towers usable. The caller supplies
    // the rated average speed; the integer trajectory and authority are unchanged.
    const i32 speed=cmPerTick<1?1:cmPerTick>100?100:cmPerTick;
    const u64 travel=distance?static_cast<u64>(distance/speed+40):0;
    return {from,to,now+holdTicks,now+holdTicks+travel};
}
// Structural openings are saved in local centimetres. Only a breach reaching
// the shaft's running envelope can sever the guides. Ignore lost storeys.
inline bool LiftGuidesBroken(const StructureBreach& b,i32 axisX,i32 front,i32 height,i32 threshold){
    if(b.kind==BreachKind::Glass||b.radius<threshold||b.z<0||b.z>=height)return false;
    const i64 dx=b.x-std::clamp<i32>(b.x,axisX-110,axisX+110);
    const i64 dy=b.y-std::clamp<i32>(b.y,front+25,front+195);
    return dx*dx+dy*dy<=i64(b.radius)*b.radius;
}
inline i32 LiftPosition(const LiftJourney& j,u64 now){
    if(now<=j.departTick)return j.fromCm;
    if(now>=j.arriveTick||j.arriveTick<=j.departTick)return j.toCm;
    const i64 n=static_cast<i64>(now-j.departTick),d=static_cast<i64>(j.arriveTick-j.departTick);
    const i64 t=n*1000000/d;const i64 smooth=t*t*(3000000-2*t)/1000000000000;
    return j.fromCm+static_cast<i32>((i64(j.toCm)-j.fromCm)*smooth/1000000);
}
}
