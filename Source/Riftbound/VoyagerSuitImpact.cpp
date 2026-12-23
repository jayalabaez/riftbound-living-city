#include "VoyagerSuitImpact.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

UVoyagerSuitImpact::UVoyagerSuitImpact()
{
    PrimaryComponentTick.bCanEverTick=false;
    SetIsReplicatedByDefault(true);
}

void UVoyagerSuitImpact::Report_Implementation(FVector_NetQuantizeNormal TowardSource,uint8 Strength)
{
    Direction=TowardSource;
    Time=GetWorld()->GetTimeSeconds();
    Power=FMath::Clamp(Strength/22.f,.32f,1.f);
    if(auto* Sound=LoadObject<USoundBase>(nullptr,TEXT("/Game/Audio/S_Hit.S_Hit")))
        UGameplayStatics::PlaySound2D(this,Sound,.21f+Power*.15f,.83f-Power*.32f);
}
