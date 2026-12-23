#pragma once
#include "CoreMinimal.h"

class USkeletalMeshComponent;
class UWorld;

namespace VoyagerRagdoll
{
    // Presentation only. No rigid body transforms are reported to the simulation.
    bool Fall(USkeletalMeshComponent* Mesh,FVector Contact,FVector Incoming,uint8 Part,bool Blast,float Age);
    void Shockwave(UWorld* World,FVector Origin,float Radius);
    int32 Active(const UWorld* World);
}
