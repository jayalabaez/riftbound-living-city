#pragma once
#include "livingcity/core/Core.h"
namespace lc {
// Timetable in fixed 20 Hz ticks: 10 s dwell, 28 s run in each direction.
struct MetroPhase { i32 positionCm; i32 station; };
inline MetroPhase CapitalMetroPhase(u64 tick) {
    const u32 t=static_cast<u32>(tick%1520);const bool reverse=t>=760;const u32 leg=t%760;
    if(leg<200)return {reverse?26000:-26000,reverse?1:0};
    const i64 travel=leg-200;
    // Four-second acceleration/deceleration; constant speed in between. Integer integration.
    const i64 area=travel<80?travel*travel:travel>480?76800-(560-travel)*(560-travel):160*travel-6400;
    const i32 p=static_cast<i32>(52000*area/76800);
    return {reverse?26000-p:-26000+p,-1};
}
}
