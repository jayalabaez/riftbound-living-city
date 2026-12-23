#pragma once
#include "CoreMinimal.h"
#include "livingcity/world/Salvage.h"
class AActor;
class AVoyagerCharacter;

namespace VoyagerDroppedWeapon
{
    // Position comes from the server's floor trace, never from the cosmetic toss.
    const lc::salvage::Rules& Settings();
    void Track(AActor* Owner);
    FVector Location(const AActor* Owner);
    bool TryPickup(AVoyagerCharacter* Player);
    FString Prompt(AVoyagerCharacter* Player);
    void Synchronize(AActor* Owner);
    void Stow(AActor* Owner,bool Stowed);
}
