#pragma once
#include "CoreMinimal.h"
#include "Engine/NetSerialization.h"
#include "Components/ActorComponent.h"
#include "VoyagerSuitImpact.generated.h"

// Controller-local cue from an accepted hit. No continuous network updates.
UCLASS()
class UVoyagerSuitImpact : public UActorComponent
{
    GENERATED_BODY()
public:
    UVoyagerSuitImpact();
    UFUNCTION(Client,Unreliable) void Report(FVector_NetQuantizeNormal TowardSource,uint8 Strength);
    FVector Direction=FVector::ZeroVector;
    double Time=-1.;
    float Power=0.f;
};
