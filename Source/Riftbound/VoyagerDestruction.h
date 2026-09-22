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
namespace lc { struct BuildingStructure; struct BreakLimits; }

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
    /** Packed counts and raw values instead of a handle per array element: a full record is
     * about 2.2 KB on the wire instead of about 4.3 KB. Malformed counts are refused. */
    bool NetSerialize(FArchive& Ar,UPackageMap* Map,bool& bOutSuccess);
};
template<> struct TStructOpsTypeTraits<FVoyagerBuildingDamage> : public TStructOpsTypeTraitsBase2<FVoyagerBuildingDamage>
{
    enum { WithNetSerializer = true };
};

class AVoyagerDestruction;

/** One bounded slice of the active system's building damage: five per city, at most twelve
 * buildings each. However many buildings are shot, no actor update approaches Unreal's 64 KB
 * cap, and a changed building resends only its own slice. */
UCLASS(NotPlaceable)
class RIFTBOUND_API AVoyagerDamageShard : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerDamageShard();
    virtual void BeginPlay() override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    UPROPERTY(Replicated) int32 Shard=INDEX_NONE;
    UPROPERTY(ReplicatedUsing=OnRep_Records) TArray<FVoyagerBuildingDamage> Records;
private:
    UFUNCTION() void OnRep_Records();
};

/** What a debris body is made of, for mass and contact response. */
enum class EVoyagerDebrisMaterial : uint8 { Concrete=0, Glass=1, Wood=2, Metal=3 };
/** What a debris body looks like: its own scaled cube, or a mesh riding on the cube body. */
enum class EVoyagerDebrisVisual : uint8 { Body=0, Broadleaf=1, Conifer=2, DryShrub=3, Grass=4, Fern=5, Boulder=6, Cylinder=7, Sphere=8, Cone=9 };
/** Everything the debris pool needs to start one body. */
struct FVoyagerDebrisSpec
{
    FTransform World;                          // the body's box, scale in metres of the unit cube
    FLinearColor Tint=FLinearColor(.35f,.34f,.31f);
    FVector Impulse=FVector::ZeroVector;       // momentum, kg cm/s
    FVector Velocity=FVector::ZeroVector;      // added directly, cm/s
    FVector AngularDegrees=FVector(35,65,20);  // in the body frame
    int32 System=1,Planet=0;
    EVoyagerDebrisMaterial Material=EVoyagerDebrisMaterial::Concrete;
    uint8 SurfaceType=255;                     // room material, 255 plain
    EVoyagerDebrisVisual Visual=EVoyagerDebrisVisual::Body;
    FVector VisualScale=FVector::OneVector;
    float VisualOffsetCm=0;                    // visual origin along the body's Z from its centre
    bool bGlow=false;
};

class AVoyagerDestruction;
/** One kind of explosion: demolition charge, sidearm blaster bolt or ship blaster bolt. */
struct FVoyagerBlastProfile
{
    float Radius=2200.f;          // pawn damage and debris shove, cm
    float StructureDamage=750.f;  // legacy integrity points; supports feel it over half the radius
    float PawnDamage=95.f;
    float BreachRadius=240.f;     // opening at the nearest surface, cm
    float CraterRadius=440.f;     // D-048 A1 S7: the crater cut into terrain, cm; 0 disables
    /** The demolition charge profile; its crater radius is read from destruction.json (defined in the .cpp). */
    static FVoyagerBlastProfile Charge();
};

/** Server Chaos rigid body with compact double-precision presentation snapshots. */
UCLASS()
class RIFTBOUND_API AVoyagerDebris : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerDebris();
    virtual void BeginPlay() override;
    /** Starts or restarts this body from a spec. Impulse is momentum in kg cm/s; Velocity is
     * added directly, for pieces that should drift the same regardless of mass. */
    void InitializePiece(const FVoyagerDebrisSpec& Spec);
    /** Returns the body to the pool: physics and collision off, hidden, not ticking. A parked
     * body is not destroyed, so the next collapse costs no actor spawn. */
    void Park();
    bool IsPieceActive() const{return bActive;}
    virtual void Tick(float D) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Body;
    /** The mesh riding on the body when it is not a plain cube: a felled tree, a lamp globe. */
    UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Visual;
    EVoyagerDebrisVisual VisualKind() const{return EVoyagerDebrisVisual(VisualMesh);}
    EVoyagerDebrisMaterial MaterialKind() const{return EVoyagerDebrisMaterial(BodyMaterial);}
private:
    UPROPERTY(ReplicatedUsing=OnRep_Position) FVector Position=FVector::ZeroVector;
    UPROPERTY(Replicated) FQuat Rotation=FQuat::Identity;
    UPROPERTY(ReplicatedUsing=OnRep_Appearance) FVector Scale=FVector::OneVector;
    UPROPERTY(ReplicatedUsing=OnRep_Appearance) FLinearColor Tint=FLinearColor(.3f,.31f,.3f);
    UPROPERTY(ReplicatedUsing=OnRep_Appearance) uint8 BodyMaterial=0;
    UPROPERTY(ReplicatedUsing=OnRep_Appearance) uint8 SurfaceType=255;
    UPROPERTY(ReplicatedUsing=OnRep_Appearance) uint8 VisualMesh=0;
    UPROPERTY(ReplicatedUsing=OnRep_Appearance) FVector VisualScale=FVector::OneVector;
    UPROPERTY(ReplicatedUsing=OnRep_Appearance) float VisualOffsetCm=0;
    UPROPERTY(ReplicatedUsing=OnRep_Appearance) bool bGlowPiece=false;
    UPROPERTY(ReplicatedUsing=OnRep_Recycled) uint16 PieceSerial=0;
    UPROPERTY(ReplicatedUsing=OnRep_Active) bool bActive=false;
    UPROPERTY() TObjectPtr<UPhysicalMaterial> ContactMaterial;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> SurfaceMaterial;
    UFUNCTION() void OnRep_Appearance();
    UFUNCTION() void OnRep_Position();
    UFUNCTION() void OnRep_Recycled();
    UFUNCTION() void OnRep_Active();
    bool bReceivedPosition=false;
    int32 System=1,Planet=0;
    float Age=0,NextRangeCheck=0,SolidSince=-1.f;
    double NearestPlayerCm=0;
};

/** A shower of small cosmetic fragments from a collapse or a heavy blast.
 *
 * Chaos bodies are the expensive tier and stay bounded: they are what a player can be hit by
 * or stand on. This is the cheap tier that makes a collapse look like masonry coming apart
 * rather than a handful of slabs falling. Hundreds of instances of one mesh, integrated
 * ballistically on the game thread in the actor's own tangent frame, no collision queries,
 * no physics bodies and no simulation authority (R7). The server multicasts a seed, so every
 * machine builds the identical shower without replicating a transform per fragment.
 */
UCLASS()
class RIFTBOUND_API AVoyagerRubbleBurst : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerRubbleBurst();
    virtual void Tick(float DeltaSeconds) override;
    /** The actor's own frame has +Z along the surface up and its origin on the ruin's top
     * slab. ExtentCm is the half width, half depth and height of the volume that came apart.
     * FootprintCm is the building's half width and half depth in X and Y, and in Z how far
     * below the origin the ground is, so a chip thrown clear of the ruin lands on the ground
     * instead of resting in the air at slab height. */
    void Launch(const FVector& ExtentCm,const FVector& FootprintCm,int32 Count,int32 Seed,
        const FLinearColor& Tint,float LifeSeconds);
    int32 FragmentCount() const{return Position.Num();}
    int32 MovingCount() const{return Awake;}
private:
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Chips;
    TArray<FVector> Position,Velocity,SizeCm,SpinAxis;
    TArray<FQuat> Orientation;
    TArray<float> SpinRate,RestHeight;
    TArray<uint8> Resting;
    TArray<FTransform> Buffer;
    float Age=0,Life=12.f;
    int32 Awake=0;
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
    /** D-048 A1 S6: newly presented excavation wakes resting debris inside its bounds. */
    void OnExcavationPresented(int32 Planet,const FBox& PlanetRelativeBounds);
    bool bBoundPresented=false;
    /** Saves older than this let aggregate integrity remove whole thirds of a building. */
    static constexpr int32 LocalOpeningSaveVersion=6;
    AVoyagerDestruction();
    virtual void BeginPlay() override;
    virtual void Tick(float D) override;
    static AVoyagerDestruction* Find(const UWorld* World);
    static constexpr int32 ShardsPerCity=5;
    static int32 ShardCount();
    /** The replicated slice holding a building's record; INDEX_NONE out of range. */
    static int32 ShardIndex(int32 Planet,int32 Site,int32 Building);
    /** Clients: a slice arrived or changed. */
    void RegisterShard(AVoyagerDamageShard* Shard);
    void NotifyReplicatedDamage();
    const FVoyagerBuildingDamage* FindDamage(int32 System,int32 Planet,int32 Site,int32 Building) const;
    /** A projectile or glass hit: opens or widens a local breach where it lands. */
    bool DamageBuilding(int32 System,int32 Planet,int32 Site,int32 Building,float Amount,FVector Impact,AController* DamageInstigator,bool bGlass=false);
    bool DamageHit(const FHitResult& Hit,float Amount,AController* DamageInstigator);
    /** A blast: opens the nearest surviving surface and loads that storey's supports. A ruin's
     * foundation still takes the opening. BreachRadius below 1 uses the charge's. */
    bool BlastBuilding(int32 System,int32 Planet,int32 Site,int32 Building,float Amount,FVector Centre,float Radius,AController* DamageInstigator,float BreachRadius=-1.f);
    /** ImpactNormal: the surface hit, or zero for the radial up; the crater centre sinks along it. */
    void Explode(FVector Center,AController* DamageInstigator,const FVoyagerBlastProfile& Profile=FVoyagerBlastProfile::Charge(),const FVector& ImpactNormal=FVector::ZeroVector);
    static float ChargeCraterRadius();
    /** Distance from a point to the nearest player's pawn, for physics level of detail. */
    static double NearestPlayerDistance(const UWorld* World,const FVector& At);
    void EmitDebris(FVector Center,FVector Up,int32 System,int32 Planet,int32 Count,bool bGlass=false);
    /** Fragments the cheap tier throws for the last change; 0 when none were shown. */
    int32 LastFragmentShower() const{return LastShower;}
    void EmitFragment(const FTransform& World,FLinearColor Color,FVector Impulse,FVector Velocity,int32 System,int32 Planet,bool bGlass,uint8 SurfaceType);
    /** Starts one body from a spec, recycling the pool's oldest at its cap. Small bodies far from
     * every player are not spawned. Returns false when nothing spawned. */
    bool EmitBody(const FVoyagerDebrisSpec& Spec);
    /** Reviewed tuning shared with breakage and rubble presentation (destruction.json). */
    static int32 MaxDebrisBodies();
    static float DebrisLifetimeSeconds();
    static float RubbleDelaySeconds();
    static int32 RubbleMaxBoxes();
    static float ScorchReachFraction();
    static float StructuralReachFraction();
    static const lc::BreakLimits& BreakLimits();
    /** Fallen storeys come down as wall panels and slab sections. Returns bodies emitted. */
    int32 EmitCollapse(const FVoyagerBuildingInfo& Info,int32 System,int32 Planet,int32 Site,int32 Building,int32 FromFloor,int32 ToFloor);
    /** Excavation under one building's footprint: loads its ground columns in proportion to
     * the share of each quadrant that has been dug out, and lets the ordinary chain decide.
     * Returns true when the record changed. */
    bool SettleUndermining(int32 System,int32 Planet,int32 Site,int32 Building);
    void SaveTo(UVoyagerSave* Save) const;
    void RestoreFrom(const UVoyagerSave* Save);
    /** Changes whenever presented damage may have changed: commits on the authority, arriving slices elsewhere. */
    int32 Revision() const{return HasAuthority()?DamageRevision:ClientRevision;}
    /** Bodies the pool holds, parked ones included: the bound the audits check. */
    int32 DebrisCount() const;
    /** Bodies actually representing rubble right now. */
    int32 ActiveDebrisCount() const;
    int32 LastFragmentChunks() const{return LastChunks;}
    int32 LastCollapseBodies() const{return LastCollapse;}
    /** Game-thread cost of the last change: presenting openings, then emitting its bodies. */
    double LastPresentMilliseconds() const{return LastPresentMs;}
    double LastEmitMilliseconds() const{return LastEmitMs;}
    static int32 SurvivingFloors(const FVoyagerBuildingDamage* Damage,int32 Floors);
    UFUNCTION(NetMulticast,Unreliable) void BlastEffect(FVector Center,float Radius);
    /** The cosmetic fragment shower. Seeded, so no fragment is ever replicated. */
    UFUNCTION(NetMulticast,Unreliable) void CollapseBurst(FVector Centre,FVector Up,FVector ExtentCm,FVector FootprintCm,int32 Count,int32 Seed,FLinearColor Tint);
    UFUNCTION(NetMulticast,Unreliable) void ImpactEffect(FVector Center,bool bGlass);
private:
    bool CommitDamage(int32 System,int32 Planet,int32 Site,int32 Building,const FVoyagerBuildingInfo& Info,const lc::BuildingStructure& Structure,
        int32 FloorsBefore,FVector Impact,float OpeningRadius,AController* DamageInstigator,int32 ChunkBudget,bool bGlass,bool bBlast);
    AVoyagerDebris* AcquireDebris(FVector At);
    /** Fills the pool a few bodies at a time so a collapse never pays actor spawn cost and
     * world start never pays it all at once. */
    void WarmDebrisPool(int32 Budget);
    /** Authority: copy the active system's records for one slice, or all, into their shard actors. */
    void PublishShard(int32 Index);
    void PublishAllShards();
    // The authority's records for the active system; clients read the replicated shards.
    UPROPERTY() TArray<FVoyagerBuildingDamage> Current;
    int32 DamageRevision=1,ClientRevision=1;
    UPROPERTY() TArray<TObjectPtr<AVoyagerDamageShard>> Shards;
    TArray<TWeakObjectPtr<AVoyagerDamageShard>> ClientShards;
    UPROPERTY() TArray<FVoyagerBuildingDamage> Archived;
    UPROPERTY() TArray<TObjectPtr<AVoyagerDebris>> Debris;
    UPROPERTY() TArray<TObjectPtr<AVoyagerBlastCloud>> DustClouds;
    UPROPERTY() TArray<TObjectPtr<AVoyagerRubbleBurst>> Showers;
    int32 ActiveSystem=INDEX_NONE;
    int32 NextRecycledPiece=0;
    int32 LastChunks=0,LastCollapse=0,LastShower=0;
    bool bPoolWarm=false;
    double LastPresentMs=0,LastEmitMs=0;
};
