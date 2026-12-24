#pragma once
#include "CoreMinimal.h"

// Stable Eos wilderness addresses. No mutable encounter state is held here.
namespace VoyagerEosSites
{
    struct FSite
    {
        int32 Id=0;
        FVector Point=FVector::ZeroVector;
    };

    // Replace Out with the posts in a horizontal neighbourhood, nearest first.
    // Altitude gating belongs to the streaming caller.
    void Nearby(const FVector& Observer,double RadiusCm,TArray<FSite>& Out);
    bool Resolve(int32 Id,FSite& Out);
    bool Reserved(FVector Direction,double ExtraCm);
    // Conservative clearance to a tower's foundation for excavation cuts.
    double FoundationDistance(FVector WorldPosition);
}
