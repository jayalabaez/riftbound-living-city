#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerUrbanTraffic.generated.h"
class UInstancedStaticMeshComponent;
UCLASS()
class RIFTBOUND_API AVoyagerUrbanTraffic : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerUrbanTraffic();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    int32 VehicleCount() const;
private:
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Cars;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Ships;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Canopies;
    UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> Fleet;
    int32 CarBudget=40,ShipBudget=12,CurrentSite=INDEX_NONE;
    int32 CurrentSystem=INDEX_NONE,CurrentPlanet=INDEX_NONE;
    int32 InnerTicks=475,OuterTicks=635;
    double NextSelection=0;
    void ResetVehicles();
};
