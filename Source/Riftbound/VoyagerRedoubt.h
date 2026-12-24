#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerRedoubt.generated.h"

class AVoyagerCharacter;

// Cinder Vault is a fixed part of Ember Bastion. Only its existence streams.
// Locations are on the respective floors, in world centimetres.
UCLASS()
class RIFTBOUND_API AVoyagerRedoubt : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerRedoubt();
    virtual void BeginPlay() override;

    static FVector SurfaceDoor();
    static FVector InsideDoor();
    static FVector Station(int32 Resident, int32 Node);
    static bool Inside(FVector World);
    static double ProtectionDistance(FVector World);
    static FString Prompt(const APawn* Visitor);
    static bool TryInteract(AVoyagerCharacter* Visitor);
};
