#pragma once
#include "CoreMinimal.h"
#include "VoyagerItems.h"
#include "livingcity/world/Arsenal.h"
#include "VoyagerArsenal.generated.h"

// Only the three reflected fields travel over the wire. The server owns
// ammunition, last observation and a single bounded out-and-back route.
USTRUCT()
struct FVoyagerTactics
{
    GENERATED_BODY()
    UPROPERTY() bool bReady=false;
    UPROPERTY() bool bStrafing=false;
    UPROPERTY() float ReloadEnd=0.f;
    lc::arsenal::Magazine Mag;
    lc::arsenal::Move Move=lc::arsenal::Move::idle;
    FVector Goal=FVector::ZeroVector,Origin=FVector::ZeroVector,Threat=FVector::ZeroVector;
    int32 Moves=0,Covers=0,StartTick=0;
    void Stop();
    bool Moving() const {return Move!=lc::arsenal::Move::idle;}
    // Called only on a confirmed server shot, never from visual ticks.
    void Reposition(AActor* Owner,APawn* Target,int32 Slot,int32 Tick);
    bool Travel(AActor* Owner,int32 Tick,float Delta,double Speed);
};

namespace VoyagerArsenal
{
    const lc::arsenal::Profile& Profile(EVoyagerItem Item);
    FVector Ray(FVector Aim,FVector Up,int32 Index,const lc::arsenal::Profile& P);
    EVoyagerItem Weapon(const AActor* Owner);
    bool Ready(const AActor* Owner);
    bool Moving(const AActor* Owner);
    float Reload(const AActor* Owner);
    int32 Tick(const AActor* Owner);
    // Render a single tracer to the central impact, even for a scatter shot.
    bool Fire(AActor* Owner,APawn* Target,FVector Start,FVector Point,FVector& Impact,float Scale=1.f);
}
