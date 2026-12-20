#pragma once

#include <cstdint>

namespace lc {
// The 2^31-1 valid system IDs form one cycle. The stride is coprime to
// that prime, so following mouths alone never enters a short loop.
constexpr std::int64_t WormholeSystems=2147483647;
constexpr std::int64_t WormholeStride=104729;
constexpr std::int32_t WormholeDestination(std::int32_t system) {
    return static_cast<std::int32_t>((std::int64_t(system)-1+WormholeStride)%WormholeSystems+1);
}
constexpr std::int32_t WormholeSource(std::int32_t system) {
    return static_cast<std::int32_t>((std::int64_t(system)-1+WormholeSystems-WormholeStride)%WormholeSystems+1);
}

// One authoritative movement segment in mouth-local metres. Outside-to-
// inside only. No movement history survives a respawn, system reset or warp.
struct MouthPoint { std::int64_t x, y, z; };
constexpr std::int64_t MouthSquared(MouthPoint p) { return p.x*p.x+p.y*p.y+p.z*p.z; }
constexpr bool EntersWormhole(MouthPoint from, MouthPoint to, std::int64_t radius) {
    // The largest supported step is 15 km (250 km/s for 60 ms).
    // Integer metre coordinates are bounded before any squared products.
    auto bounded=[](MouthPoint p, std::int64_t m){
        return p.x>=-m&&p.x<=m&&p.y>=-m&&p.y<=m&&p.z>=-m&&p.z<=m;
    };
    if(radius<1||radius>120000||!bounded(from,140000)||!bounded(to,140000))return false;
    const MouthPoint step{to.x-from.x,to.y-from.y,to.z-from.z};
    if(!bounded(step,16000))return false;
    const auto len=MouthSquared(step);
    if(!len||len>16000ll*16000)return false;
    const auto margin=MouthSquared(from)-radius*radius;
    if(margin<=0)return false;
    if(MouthSquared(to)<=radius*radius)return true;
    const auto t=-(from.x*step.x+from.y*step.y+from.z*step.z);
    // Closest point lies inside this segment. Bound margin before multiplying.
    return t>0&&t<len&&margin<len&&margin*len<t*t;
}
}
