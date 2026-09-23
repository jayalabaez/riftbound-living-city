#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerSettlement.h"
#include "VoyagerLifts.generated.h"
class AVoyagerCharacter;
class UInstancedStaticMeshComponent;
USTRUCT()
struct FVoyagerLiftCar {
    GENERATED_BODY()
    UPROPERTY() int32 From=0;
    UPROPERTY() int32 To=0;
    UPROPERTY() int32 Selected=1;
    UPROPERTY() int64 Depart=0;
    UPROPERTY() int64 Arrive=0;
    UPROPERTY() TArray<TObjectPtr<AVoyagerCharacter>> Riders;
};
/** Two passenger lifts on an inhabited tower. At most four pairs, one near each player.
 * The existing settlement streamer owns promotion; no per-floor actors or physics bodies. */
UCLASS()
class RIFTBOUND_API AVoyagerLifts : public AActor {
    GENERATED_BODY()
public:
    AVoyagerLifts();
    virtual void Tick(float Delta) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& Out) const override;
    UPROPERTY(Replicated) int32 City=0;
    UPROPERTY(Replicated) int32 Building=0;
    UPROPERTY(Replicated) TArray<FVoyagerLiftCar> Cars;
    static bool Supports(const FVoyagerBuildingInfo& B){return B.FloorCount>=8&&B.Width>=1800;}
    static AVoyagerLifts* ForPawn(const AVoyagerCharacter* Pawn);
    bool TryInteract(AVoyagerCharacter* Pawn);
    bool Select(AVoyagerCharacter* Pawn,int32 Step);
    FString Prompt(const AVoyagerCharacter* Pawn) const;
    bool Occupied() const;
    bool HasPassenger(const AVoyagerCharacter* Pawn) const {return Rider(Pawn)!=INDEX_NONE;}
    FVector Landing(int32 Car,int32 Floor) const;
    int32 ArrivedFloor(int32 Car) const;
private:
    void Build();
    int32 Near(const AVoyagerCharacter* Pawn,int32& Floor) const;
    int32 Rider(const AVoyagerCharacter* Pawn) const;
    int32 Floors() const;
    uint64 Clock() const;
    void Release(AVoyagerCharacter* Pawn,int32 Car,int32 Floor);
    FVoyagerBuildingInfo Info;
    bool bBuilt=false;
    int32 OpenFloors[2]={-2,-2};
    int32 ExitSlots[2]={0,0};
    int32 PresentedFloors=INDEX_NONE;
    double PresentedHeight[2]={-1.e20,-1.e20};
    TArray<FTransform> ShaftParts;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Shaft;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Doors;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Cabin;
    TArray<FTransform> CarParts;
    TArray<TWeakObjectPtr<AVoyagerCharacter>> PreviousRiders;
};
