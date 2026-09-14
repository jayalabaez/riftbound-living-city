#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerDestruction.generated.h"
class UStaticMeshComponent;
class UVoyagerSave;
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPhysicalMaterial;
struct FVoyagerBuildingInfo;
namespace lc { struct BuildingStructure; }

USTRUCT()
struct FVoyagerBuildingDamage
{
    GENERATED_BODY()
    UPROPERTY() int32 System=1;
    UPROPERTY() int32 Planet=0;
    UPROPERTY() int32 Site=0;
    UPROPERTY() int32 Building=0;
    UPROPERTY() float Integrity=1200;
    UPROPERTY() uint32 BrokenGlassFloors=0;
    // Additive seed-delta fields. Empty supports preserve pre-support save records.
    UPROPERTY() TArray<uint16> SupportDamage;
    UPROPERTY() int32 CollapsedFromFloor=18;
    // Local openings, four packed fields each (lc::PackBreach). Empty before schema 6.
    UPROPERTY() TArray<uint16> Breaches;
    bool Matches(int32 S,int32 P,int32 C,int32 B) const{return System==S&&Planet==P&&Site==C&&Building==B;}
};

/** One kind of explosion: demolition charge, sidearm blaster bolt or ship blaster bolt. */
struct FVoyagerBlastProfile
{
    float Radius=2200.f;          // pawn damage and debris shove, cm
    float StructureDamage=750.f;  // legacy integrity points; supports feel it over half the radius
    float PawnDamage=95.f;
    float BreachRadius=240.f;     // opening at the nearest surface, cm
    static FVoyagerBlastProfile Charge(){return {};}
};

/** Server Chaos rigid body with compact double-precision presentation snapshots. */
UCLASS()
class RIFTBOUND_API AVoyagerDebris : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerDebris();
    virtual void BeginPlay() override;
    /** Impulse is momentum in kg cm/s; Velocity is added directly, for pieces that should drift
     * the same regardless of mass. SurfaceType selects the room material (255 = plain). */
    void InitializePiece(const FTransform& Transform,FLinearColor Color,FVector Impulse,int32 System,int32 Planet,bool bGlass=false,
        uint8 Surface=255,FVector Velocity=FVector::ZeroVector);
    virtual void Tick(float D) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Body;
private:
    UPROPERTY(ReplicatedUsing=OnRep_Position) FVector Position=FVector::ZeroVector;
    UPROPERTY(Replicated) FQuat Rotation=FQuat::Identity;
    UPROPERTY(ReplicatedUsing=OnRep_Appearance) FVector Scale=FVector::OneVector;
    UPROPERTY(ReplicatedUsing=OnRep_Appearance) FLinearColor Tint=FLinearColor(.3f,.31f,.3f);
    UPROPERTY(ReplicatedUsing=OnRep_Appearance) bool bGlassPiece=false;
    UPROPERTY(ReplicatedUsing=OnRep_Appearance) uint8 SurfaceType=255;
    UPROPERTY(ReplicatedUsing=OnRep_Recycled) uint16 PieceSerial=0;
    UPROPERTY() TObjectPtr<UPhysicalMaterial> ContactMaterial;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> SurfaceMaterial;
    UFUNCTION() void OnRep_Appearance();
    UFUNCTION() void OnRep_Position();
    UFUNCTION() void OnRep_Recycled();
    bool bReceivedPosition=false;
    int32 System=1,Planet=0;
    float Age=0,NextRangeCheck=0;
    double NearestPlayerCm=0;
};

/** Short-lived local dust; no gameplay collision or simulation decisions. */
UCLASS()
class RIFTBOUND_API AVoyagerBlastCloud : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerBlastCloud();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    float Radius=1200.f;
private:
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Puffs;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> DustMaterial;
    TArray<FVector> Directions;
    float Age=0.f;
};

UCLASS()
class RIFTBOUND_API AVoyagerDemolitionCharge : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerDemolitionCharge();
    virtual void BeginPlay() override;
    virtual void Tick(float D) override;
    void Arm(AController* Controller);
private:
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Body;
    TWeakObjectPtr<AController> InstigatorController;
    float Fuse=3.f;
};

/** Structural damage persists; bounded Chaos debris provides physical collapse. */
UCLASS()
class RIFTBOUND_API AVoyagerDestruction : public AActor
{
    GENERATED_BODY()
public:
    /** Saves older than this let aggregate integrity remove whole thirds of a building. */
    static constexpr int32 LocalOpeningSaveVersion=6;
    AVoyagerDestruction();
    virtual void Tick(float D) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    static AVoyagerDestruction* Find(const UWorld* World);
    const FVoyagerBuildingDamage* FindDamage(int32 System,int32 Planet,int32 Site,int32 Building) const;
    /** A projectile or glass hit: opens or widens a local breach where it lands. */
    bool DamageBuilding(int32 System,int32 Planet,int32 Site,int32 Building,float Amount,FVector Impact,AController* DamageInstigator,bool bGlass=false);
    bool DamageHit(const FHitResult& Hit,float Amount,AController* DamageInstigator);
    /** A blast: opens the nearest surviving surface and loads that storey's supports. A ruin's
     * foundation still takes the opening. BreachRadius below 1 uses the charge's. */
    bool BlastBuilding(int32 System,int32 Planet,int32 Site,int32 Building,float Amount,FVector Centre,float Radius,AController* DamageInstigator,float BreachRadius=-1.f);
    void Explode(FVector Center,AController* DamageInstigator,const FVoyagerBlastProfile& Profile=FVoyagerBlastProfile::Charge());
    /** Distance from a point to the nearest player's pawn, for physics level of detail. */
    static double NearestPlayerDistance(const UWorld* World,const FVector& At);
    void EmitDebris(FVector Center,FVector Up,int32 System,int32 Planet,int32 Count,bool bGlass=false);
    void EmitFragment(const FTransform& World,FLinearColor Color,FVector Impulse,FVector Velocity,int32 System,int32 Planet,bool bGlass,uint8 SurfaceType);
    /** Fallen storeys come down as wall panels and slab sections. Returns bodies emitted. */
    int32 EmitCollapse(const FVoyagerBuildingInfo& Info,int32 System,int32 Planet,int32 Site,int32 Building,int32 FromFloor,int32 ToFloor);
    void SaveTo(UVoyagerSave* Save) const;
    void RestoreFrom(const UVoyagerSave* Save);
    int32 Revision() const{return DamageRevision;}
    int32 DebrisCount() const;
    int32 LastFragmentChunks() const{return LastChunks;}
    int32 LastCollapseBodies() const{return LastCollapse;}
    /** Game-thread cost of the last change: presenting openings, then emitting its bodies. */
    double LastPresentMilliseconds() const{return LastPresentMs;}
    double LastEmitMilliseconds() const{return LastEmitMs;}
    static int32 SurvivingFloors(const FVoyagerBuildingDamage* Damage,int32 Floors);
    UFUNCTION(NetMulticast,Unreliable) void BlastEffect(FVector Center,float Radius);
    UFUNCTION(NetMulticast,Unreliable) void ImpactEffect(FVector Center,bool bGlass);
private:
    bool CommitDamage(int32 System,int32 Planet,int32 Site,int32 Building,const FVoyagerBuildingInfo& Info,const lc::BuildingStructure& Structure,
        int32 FloorsBefore,FVector Impact,float OpeningRadius,AController* DamageInstigator,int32 ChunkBudget,bool bGlass,bool bBlast);
    AVoyagerDebris* AcquireDebris(FVector At);
    UFUNCTION() void OnRep_DamageRevision();
    UPROPERTY(Replicated) TArray<FVoyagerBuildingDamage> Current;
    UPROPERTY(ReplicatedUsing=OnRep_DamageRevision) int32 DamageRevision=1;
    UPROPERTY() TArray<FVoyagerBuildingDamage> Archived;
    UPROPERTY() TArray<TObjectPtr<AVoyagerDebris>> Debris;
    UPROPERTY() TArray<TObjectPtr<AVoyagerBlastCloud>> DustClouds;
    int32 ActiveSystem=INDEX_NONE;
    int32 NextRecycledPiece=0;
    int32 LastChunks=0,LastCollapse=0;
    double LastPresentMs=0,LastEmitMs=0;
};
