#pragma once

#include "CoreMinimal.h"
#include "VoyagerItems.h"

class AActor;
class USceneComponent;

// First-person presentation only. Muzzle returns the world-space emitter
// for the tracer. The authoritative shot still originates at the eye.
namespace VoyagerSidearmView
{
    void Update(AActor* Owner,USceneComponent* Camera,float Focus,float Kick,float Reload,int32 Ammo,bool Visible,EVoyagerItem Weapon);
    FVector Muzzle(AActor* Owner,USceneComponent* Camera);
}
