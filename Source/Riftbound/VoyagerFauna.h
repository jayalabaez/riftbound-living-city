#pragma once

#include "CoreMinimal.h"

namespace VoyagerFauna
{
    constexpr int32 SpeciesCount = 10;
    struct FSpecies
    {
        FString Name = TEXT("Wild grazer");
        float Alert = 1000, Walk = 130, Run = 750, Graze = .5f, Health = 100;
        int32 Meat = 3, Hide = 1, Bone = 1;
    };
    const FSpecies& Species(int32 Id);
    int32 NativeSpecies(int32 System, int32 Planet, const FVector& Direction, uint32 Seed);

    // Measurements are in the animal's local centimetre frame. X points
    // down the muzzle. Shoulder and head anchors are relative to the ground.
    struct FAnatomy
    {
        float Hip, Length, Width, Depth, NeckRise, Reach, Face, Tail;
        int32 Pairs;
        float Duration;
        uint32 Back, Belly, Trim;
    };
    const FAnatomy& Anatomy(int32 Id);
    inline float Stride(int32 Id){return 1.35f*Anatomy(Id).Hip;}
}
