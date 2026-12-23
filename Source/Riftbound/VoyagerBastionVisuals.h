#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"

class AActor;
class USceneComponent;
class USkeletalMeshComponent;
class UMaterialInstanceDynamic;

// All geometry belongs to the encounter actor. Only inactive animation clips
// need explicit GC roots between pose changes.
struct FVoyagerBastionVisuals
{
    void Build(AActor* Owner,bool Tower,int32 Slot);
    void Present(float DeltaSeconds,bool Dead,bool Moving,bool Charging,const FVector& AimWorld);

private:
    TWeakObjectPtr<USceneComponent> Column,Turret,Weapon;
    TWeakObjectPtr<USkeletalMeshComponent> Body;
    TWeakObjectPtr<UMaterialInstanceDynamic> Light;
    TStrongObjectPtr<UObject> Clips[4];
    FTransform ChestSpace=FTransform::Identity;
    float Pulse=0.f;
    bool WasDead=false,WasCharging=false;
    int32 LastPose=INDEX_NONE;
};
