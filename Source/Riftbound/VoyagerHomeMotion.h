#pragma once
#include "CoreMinimal.h"
#include "VoyagerHomeMotion.generated.h"

class USkeletalMeshComponent;
class UStaticMeshComponent;
class UAnimationAsset;
struct FVoyagerBuildingInfo;

// Anchor coordinates are doubles in the planet frame. Only action changes replicate.
USTRUCT()
struct FVoyagerHomeMotion
{
    GENERATED_BODY()
    UPROPERTY() FVector Anchor = FVector::ZeroVector;
    UPROPERTY() FRotator Facing = FRotator::ZeroRotator;
    UPROPERTY() float Start = 0;
    UPROPERTY() float End = 0;
    UPROPERTY() uint8 Kind = 0;
    UPROPERTY() int8 Aisle = 1;
    bool Active() const { return Kind != 0; }
    bool Resting() const;
    float Sample(float Now) const;
    void Leave(float Now);
    bool Begin(const FVoyagerBuildingInfo& B, int32 Apartment, uint8 Fixture, uint8 Place, float Now, float Hold);
    FTransform View(float Now) const;
};

// One reusable prop per active character. No tick, independent actor or replicated bones.
USTRUCT()
struct FVoyagerHomeVisual
{
    GENERATED_BODY()
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Prop;
    UPROPERTY() TObjectPtr<UAnimationAsset> Sequence;
    uint8 LastKind = 0;
    bool Apply(USkeletalMeshComponent* Body, const TCHAR* Variant, const FVoyagerHomeMotion& Motion, float Now);
    void Clear();
};
