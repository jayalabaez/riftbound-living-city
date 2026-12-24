#pragma once

#include "CoreMinimal.h"
#include "VoyagerExplorerView.generated.h"

class AVoyagerCharacter;
class UAnimationAsset;
class USceneComponent;

// Presentation only. Reuses ACharacter's skeletal mesh and movement state.
USTRUCT()
struct FVoyagerExplorerView
{
    GENERATED_BODY()

    bool Build(AVoyagerCharacter* Owner);
    void Present(AVoyagerCharacter* Owner,float Delta,bool Show,bool Home,bool Thrust);
    bool PlaceCamera(AVoyagerCharacter* Owner,float Delta,FVector& Position,FRotator& Rotation);
    void Retract(){ArmFraction=0.f;}
    FVector Muzzle(FVector Fallback) const;
private:
    UPROPERTY(Transient) TArray<TObjectPtr<UAnimationAsset>> Clips;
    UPROPERTY(Transient) TObjectPtr<USceneComponent> Pack;
    UPROPERTY(Transient) TObjectPtr<USceneComponent> Hood;
    UPROPERTY(Transient) TObjectPtr<USceneComponent> Exhaust;
    UPROPERTY(Transient) TObjectPtr<USceneComponent> Weapon;
    double Phase=0.;
    float ArmFraction=0.f;
    bool bWasArmed=false;
};
