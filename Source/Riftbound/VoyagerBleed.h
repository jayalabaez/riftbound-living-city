#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "livingcity/world/Trauma.h"
#include "VoyagerBleed.generated.h"

struct FDamageEvent;
class AController;

namespace VoyagerBleed
{
    bool IsPulse(const FDamageEvent& Event);
}

// Temporary, authority-only component. No per-frame tick or replicated
// wound timer. Health, fatal impacts and progression use existing pathways.
UCLASS(Transient)
class UVoyagerBleed : public UActorComponent
{
    GENERATED_BODY()
public:
    UVoyagerBleed();
    static void Record(AActor* Victim,const FDamageEvent& Event,AController* Shooter,
                       float Applied,float Remaining,uint8 Part);
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    void Pulse();
    TWeakObjectPtr<AController> Responsible;
    FTimerHandle Deadline;
    lc::trauma::Bleeding Wound;
    int32 LastHealth=0;
};
