#pragma once
#include "CoreMinimal.h"

class UWorld;
struct FCollisionQueryParams;
struct FHitResult;

namespace VoyagerBodyTrace
{
    bool Trace(UWorld* World,FHitResult& Out,const FVector& Start,const FVector& End,const FCollisionQueryParams& Query);
    uint8 Part(const FHitResult& Hit);
}
