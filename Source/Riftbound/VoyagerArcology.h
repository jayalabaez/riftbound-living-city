#pragma once
#include "CoreMinimal.h"
#include "VoyagerData.h"

/** Asterion's inhabited architecture; independent of the decorative planet fabric.
 * Floor count and room height describe real, addressable floors, not scaled rooms. */
namespace VoyagerArcology {
constexpr double PlanScale=2.5;
constexpr int32 MaximumFloors=256, WindowRadius=4, WindowStride=4;
inline int32 Floors(uint32 Seed,int32 Building,int32 Role) {
    const uint32 H=Voyager::Hash(Seed^uint32(Building*104729)^0xA57E2109u);
    // Each borough has a signature inhabited megatower. Workshops and markets form
    // lower podium neighbourhoods; homes, offices and civic towers form the skyline.
    if(Building==0)return MaximumFloors;
    return Role==3||Role==2?24+int32(H%25):80+int32(H%145);
}
inline int32 Window(int32 Floor){return FMath::Max(0,Floor)/WindowStride;}
inline bool DetailedFloor(int32 Floor,uint64 Windows) {
    if(Floor<2)return true;
    for(int32 I=0;I<4;++I){const int32 W=int32((Windows>>(16*I))&65535);
        if(W&&FMath::Abs(Floor-(W-1)*WindowStride)<=WindowRadius+WindowStride)return true;}
    return false;
}
}
