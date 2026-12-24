#pragma once

#include "CoreMinimal.h"

class AActor;
class USceneComponent;
class UMaterialInstanceDynamic;

// Local presentation only. Collision, target acquisition and flight belong
// to the host. Each articulated assembly shares the original fleet finishes.
struct FVoyagerGarrisonVisuals
{
    void Build(AActor* Owner,bool Ship);
    void Present(float Dt,bool Flying,bool Boarding,bool Charging,bool Dead,const FVector& AimWorld);
    FVector Muzzle(FVector Fallback) const;

private:
    TWeakObjectPtr<USceneComponent> Frame,Gimbal,Canopy,Gear,Pilot,Jets;
    TWeakObjectPtr<UMaterialInstanceDynamic> Lamps,Paint,Thrusters;
    float Hatch=0.f,Retraction=0.f,Pulse=0.f;
    bool IsShip=false,WasDead=false,WasCharging=false;
};
