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
}
