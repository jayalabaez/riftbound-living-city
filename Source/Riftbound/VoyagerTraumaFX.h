#pragma once

#include "CoreMinimal.h"

class AActor;
class USkeletalMeshComponent;
class UWorld;

namespace VoyagerTraumaFX
{
    // Shared with Cityfall. Level zero disables the presentation altogether.
    int32 Level();
    void Impact(AActor* Victim,USkeletalMeshComponent* Mesh,FVector Point,FVector Incoming,
                uint8 Part,uint8 SeverMask,bool Fatal,bool Blast);

    struct FStats
    {
        int32 Drops=0,Stains=0,Pieces=0,Wounds=0;
    };
    FStats Stats(const UWorld* World);
}
