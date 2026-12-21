#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerSettlement.h"
#include "VoyagerLifts.generated.h"
class AVoyagerCharacter;
class UInstancedStaticMeshComponent;
namespace VoyagerHollow
{
    // Called by the orbital landmark on the authority, including dedicated servers.
    void StreamLifts(UWorld* World);
    void ReleaseLifts(UWorld* World);
}
USTRUCT()
struct FVoyagerLiftCar {
    GENERATED_BODY()
    UPROPERTY() bool bDisabled=false;
    UPROPERTY() int32 From=0;
    UPROPERTY() int32 To=0;
    UPROPERTY() int32 Selected=1;
    UPROPERTY() int64 Depart=0;
    UPROPERTY() int64 Arrive=0;
    UPROPERTY() TArray<TObjectPtr<AVoyagerCharacter>> Riders;
};
/** Two passenger lifts on an inhabited tower. At most four pairs, one near each player.
 * Settlement and orbital streamers promote nearby pairs. No per-floor actors. */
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
    // Front corridor, measured inward from the facade. Keep the passage
    // between the sill at 212 and the apartment backs at 392 clear.
    static constexpr double Axis=600.;
    static constexpr double HalfWell=110.;
    static constexpr double Sill=212.;
    static constexpr double Centre=110.;
    static constexpr double Exit=261.;
    static double CarX(int32 Car){return Car?Axis:-Axis;}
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
    void BuildHollowLandings(UStaticMesh* Cube,UMaterialInterface* Frame,UMaterialInterface* Brass,UMaterialInterface* Glow);
    FString LevelLabel(int32 Floor) const;
    int32 Near(const AVoyagerCharacter* Pawn,int32& Floor) const;
    int32 Rider(const AVoyagerCharacter* Pawn) const;
    int32 Floors() const;
    uint64 Clock() const;
    bool Release(AVoyagerCharacter* Pawn,int32 Car,int32 Floor);
    FVoyagerBuildingInfo Info;
    bool bBuilt=false;
    int32 OpenFloors[2]={-2,-2};
    int32 ExitSlots[2]={0,0};
    void UpdateDamage();
    void SetLandingOpen(int32 Car,int32 Floor);
    int32 SeenDamage=INDEX_NONE;
    int32 Indicated[2]={-1,-1};
    double Aperture[2]={0,0};
    double PresentedHeight[2]={-1.e20,-1.e20};
    TWeakObjectPtr<AVoyagerSettlement> Shell;
    TWeakObjectPtr<UInstancedStaticMeshComponent> HollowLeaves;
    USceneComponent* Cabs[2]={};
    class UTextRenderComponent* Signs[2]={};
    class UStaticMeshComponent* Panels[2][2]={};
    TArray<TWeakObjectPtr<AVoyagerCharacter>, TInlineAllocator<8>> PreviousRiders;
};
