#pragma once
#include "CoreMinimal.h"

struct FVoyagerManeuver;
namespace VoyagerAerobatics
{
    enum : uint8 { Left=1, Right=2, Loop=3 };
    struct FTuning
    {
        float RollTime=1.1f,LoopTime=2.4f,Recovery=1.5f;
        float EntryHeight=3500.f,RollOffset=5000.f,MinSpeed=15000.f;
        float CombatSpeed=18000.f,CombatLateral=9000.f,BrakeTime=.16f;
        float Duration(uint8 Kind)const{return Kind==Loop?LoopTime:RollTime;}
    };
    const FTuning& Settings();
    double Bank(uint8 Kind,double Phase);
    // Return a world displacement, never an absolute position. All segments
    // still have to pass the ordinary flight terrain and building sweeps.
    FVector Advance(FVoyagerManeuver& State,float Seconds,float Speed,FQuat& Orientation);
}
