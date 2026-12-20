#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerCosmos.generated.h"

class UStaticMeshComponent;
struct FMinimalViewInfo;
class UMaterialInstanceDynamic;

namespace VoyagerCosmos
{
    RIFTBOUND_API FVector AnomalyCenter(int32 System);
    RIFTBOUND_API double MouthRadius(int32 System);
    RIFTBOUND_API FVector SurveyPoint(int32 System);
    bool CrewView(UWorld* World,FMinimalViewInfo& Out);
    RIFTBOUND_API int32 Destination(int32 System);
    RIFTBOUND_API int32 Source(int32 System);
    RIFTBOUND_API FVector ArrivalPoint(int32 System);
    RIFTBOUND_API FVector ReturnCenter(int32 System);
    RIFTBOUND_API FVector ReturnSurveyPoint(int32 System);
    RIFTBOUND_API double ReturnRadius(int32 System);
    FVector ExitAxis(int32 System,bool bReverse);
    bool Crosses(int32 System,const FVector& Start,const FVector& End,bool bReverse=false);
    constexpr float TransitSeconds=2.8f;
    constexpr double EntryRange=3.3;
}

// The world owns two paired optical shells. Travel only follows accepted flight
// steps on the host, independently of tick rate, visibility or graphics mode.
UCLASS()
class RIFTBOUND_API AVoyagerCosmos : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerCosmos();
    virtual void Tick(float DeltaSeconds) override;
    static AVoyagerCosmos* Find(UWorld* World);
    int32 ActiveSystem() const { return BuiltSystem; }
    bool HasVisuals() const { return Shell && Lens && ReturnShell && ReturnLens; }
private:
    void Build(int32 System);
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Shell;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Lens;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> ReturnShell;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> ReturnLens;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> ExitSurface;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> ExitLens;
    float ResolveTime=0.f;
    int32 BuiltSystem=INDEX_NONE;
    float Phase=0;
};
