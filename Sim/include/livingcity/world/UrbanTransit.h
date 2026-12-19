#pragma once
#include <cstdint>
namespace lc {
/** Scheduled ambient transit phase in millimetres at 20 Hz. Kept separate from the
 * floating-point curve used only to draw vehicles. No presentation result enters state. */
inline std::uint32_t TransitPhase(std::uint64_t tick,std::uint32_t id,std::uint32_t count,
    std::uint32_t lengthMm,std::uint32_t speedMmPerTick) {
    if(count==0||lengthMm==0)return 0;
    const std::uint64_t travel=(tick%lengthMm)*(speedMmPerTick%lengthMm);
    const std::uint64_t offset=std::uint64_t(lengthMm)*(id%count)/count;
    return static_cast<std::uint32_t>((travel+offset)%lengthMm);
}

// Distance along one direction of a closed lane. Each driver has a fixed
// timetable offset. All vehicles follow the same monotone clock so a faster
// stretch cannot make one overtake another. Each quarter ends at a crossing.
inline std::uint32_t StreetDistance(std::uint64_t tick,std::uint32_t laneSeed,
    std::uint32_t id,std::uint32_t count,std::uint32_t lengthMm,std::uint32_t blockTicks) {
    if (!count || !lengthMm || blockTicks<40 || blockTicks>1000) return 0;
    const std::uint32_t lap=blockTicks*4;
    const std::uint32_t hash=(id+laneSeed)*2654435769u;
    // Stagger by at most 30 percent of one headway.
    const std::uint32_t offset=static_cast<std::uint32_t>(
        (std::uint64_t(id%count)*1000+200+((hash>>12)%601))*lap/(1000ull*count));
    const auto t=static_cast<std::uint32_t>((tick%lap+laneSeed%lap+offset)%lap);
    const auto block=t/blockTicks;
    const std::uint64_t x=t%blockTicks;
    // A cubic ease blended with a rolling minimum speed of 42 percent.
    const std::uint64_t n=blockTicks;
    const auto eased=42*x*n*n+58*x*x*(3*n-2*x);
    const auto quarter=100*n*n*n;
    return static_cast<std::uint32_t>((std::uint64_t(lengthMm)*block+
        std::uint64_t(lengthMm)*eased/quarter)/4);
}
}
