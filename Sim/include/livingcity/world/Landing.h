#pragma once
#include "livingcity/core/Core.h"
#include <array>
#include <algorithm>

namespace lc {
// Quantized geometry observations supplied by the host. No engine or physics state
// crosses this boundary; the suitability decision is deterministic and allocation-free.
struct LandingLimits {
    i32 maxAltitudeCm = 1000;
    i32 maxSpeedCmPerSecond = 500;
    i32 maxReliefCm = 90;
    i32 minimumUpDotMilli = 978;
};
struct LandingObservation {
    i32 altitudeCm = 0;
    i32 speedCmPerSecond = 0;
    std::array<i32, 9> supportHeightsCm{};
    i32 minimumUpDotMilli = 1000;
    bool finite = true;
    bool footprintClear = true;
    // False when the host finds excavated ground under the support samples (D-048 A1).
    bool groundIntact = true;
};
// Opposite edges give the pitch/roll of the best-fit plane of a 3x3 grid.
// Retain the residuals for the usual uneven-ground guard. Integer centimetres.
struct LandingPlane { i32 riseX=0,riseY=0,clearance=0; };
inline LandingPlane FitLandingPlane(LandingObservation& o) {
    i64 x=0,y=0;
    for (int i=0;i<9;++i) {
        const auto h=static_cast<i64>(o.supportHeightsCm[i]);
        x+=h*(i/3-1); y+=h*(i%3-1);
    }
    LandingPlane p{static_cast<i32>(x/6),static_cast<i32>(y/6),0};
    for(int i=0;i<9;++i) {
        auto& h=o.supportHeightsCm[i];
        const i64 r=static_cast<i64>(h)-i64(p.riseX)*(i/3-1)-i64(p.riseY)*(i%3-1);
        if(r>100000 || r< -100000)o.finite=false;
        h=static_cast<i32>(std::clamp<i64>(r,-100000,100000));
        p.clearance=std::max(p.clearance,h);
    }
    return p;
}
enum class LandingDecision : u8 { Safe, Invalid, TooHigh, TooFast, Steep, Uneven, Obstructed, Excavated };
inline LandingDecision EvaluateLanding(const LandingObservation& o, const LandingLimits& limits = {}) {
    if (!o.finite || o.altitudeCm < 0 || o.speedCmPerSecond < 0 ||
        o.minimumUpDotMilli < -1000 || o.minimumUpDotMilli > 1000 ||
        limits.maxAltitudeCm <= 0 || limits.maxSpeedCmPerSecond <= 0 ||
        limits.maxReliefCm < 0 || limits.minimumUpDotMilli < 0 || limits.minimumUpDotMilli > 1000)
        return LandingDecision::Invalid;
    if (o.altitudeCm > limits.maxAltitudeCm) return LandingDecision::TooHigh;
    if (o.speedCmPerSecond > limits.maxSpeedCmPerSecond) return LandingDecision::TooFast;
    if (o.minimumUpDotMilli < limits.minimumUpDotMilli) return LandingDecision::Steep;
    i32 low = o.supportHeightsCm[0], high = low;
    for (const i32 h : o.supportHeightsCm) { if (h < low) low = h; if (h > high) high = h; }
    if (static_cast<i64>(high) - low > limits.maxReliefCm) return LandingDecision::Uneven;
    if (!o.groundIntact) return LandingDecision::Excavated;
    if (!o.footprintClear) return LandingDecision::Obstructed;
    return LandingDecision::Safe;
}
}
