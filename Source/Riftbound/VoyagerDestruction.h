#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerRuinGround.h"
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
    UPROPERTY() int32 CollapsedFromFloor=256;
    // Local openings: five packed words after UpgradeOpenings (lc::PackBreach).
    UPROPERTY() TArray<uint16> Breaches;
    // Zero is the old four-word opening format. One adds the signed Z high word.
    UPROPERTY() uint8 BreachFormat=0;
    bool UpgradeOpenings();
    bool Matches(int32 S,int32 P,int32 C,int32 B) const{return System==S&&Planet==P&&Site==C&&Building==B;}
    /** Packed counts and raw values instead of a handle per array element: a full record is
     * at most 4.6 KB on the wire. Malformed counts and versions are refused. */
    bool NetSerialize(FArchive& Ar,UPackageMap* Map,bool& bOutSuccess);
};
template<> struct TStructOpsTypeTraits<FVoyagerBuildingDamage> : public TStructOpsTypeTraitsBase2<FVoyagerBuildingDamage>
{
    enum { WithNetSerializer = true };
};

class AVoyagerDestruction;

/** One bounded slice of the active system's building damage: ten per city, at most six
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
enum class EVoyagerDebrisVisual : uint8
{
    Body=0, Broadleaf=1, Conifer=2, DryShrub=3, Grass=4, Fern=5, Boulder=6,
    Cylinder=7, Sphere=8, Cone=9, WoodOak=10, WoodFir=11, Hazel=12
};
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
    /** A resting body has stopped simulating to save the physics budget. */
    bool IsFrozen() const;
    /** Authority: a frozen body simulates again, because what it lay on may have gone. */
    void Wake();
    /** Static geometry lies under the body, close enough to hold it: the only place it may freeze. */
    bool HasSupport() const;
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
    // Rest is judged over time, not in one frame: when the body went still, and when its support
    // is next looked at. The phase spreads those looks across bodies that froze together.
    float StillSince=-1.f,NextSupportCheck=0.f,CheckPhase=0.f;
    double NearestPlayerCm=0;
};

/** One cosmetic fragment shower, described in the building's own frame (+Z up, origin on its
 * ground datum). The server multicasts this; every machine builds the identical shower. */
USTRUCT()
struct FVoyagerRubbleShower
{
    GENERATED_BODY()
    UPROPERTY() FVector Origin=FVector::ZeroVector;       // the building's ground datum
    UPROPERTY() FQuat Rotation=FQuat::Identity;           // the building's frame
    UPROPERTY() FVector SpawnCentre=FVector::ZeroVector;  // local cm: where the fragments start
    UPROPERTY() FVector SpawnExtent=FVector(100.);        // local half extents of that volume
    UPROPERTY() FVector Outward=FVector::ZeroVector;      // local face normal they leave by; zero spills from the middle
    UPROPERTY() float HalfWidth=0.f;
    UPROPERTY() float HalfDepth=0.f;
    UPROPERTY() float FloorHeight=480.f;
    UPROPERTY() int32 StandingFloors=0;                   // storeys standing once this change is presented
    UPROPERTY() int32 System=1;
    UPROPERTY() int32 Planet=0;
    UPROPERTY() int32 Site=0;
    UPROPERTY() int32 Building=0;
    UPROPERTY() int32 Count=0;
    UPROPERTY() int32 Seed=0;
    UPROPERTY() FLinearColor Tint=FLinearColor(.55f,.55f,.53f);
};

/** A shower of small cosmetic fragments from a collapse or a heavy blast.
 *
 * Chaos bodies are the expensive tier and stay bounded: they are what a player can be hit by
 * or stand on. This is the cheap tier that makes a collapse look like masonry coming apart
 * rather than a handful of slabs falling. Hundreds of instances of one mesh, integrated
 * ballistically on the game thread in the building's own frame, one line trace where each one
 * lands, no physics bodies and no simulation authority (R7). The server multicasts a seed, so every
 * machine builds the identical shower without replicating a transform per fragment.
 *
 * A fragment comes to rest only on something (D-066): the ruin's standing storeys by rule inside
 * its walls, the apron and the ground outside, each confirmed by one line trace where it lands.
 * A trace that finds the surface lower, a hole in the top slab or a drop in the ground, lets the
 * fragment fall on to it. When the ruin falls further, fragments lying on it fall with it.
 */
UCLASS()
class RIFTBOUND_API AVoyagerRubbleBurst : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerRubbleBurst();
    virtual void Tick(float DeltaSeconds) override;
    /** The actor already stands at Shower.Origin in Shower.Rotation: the building's frame. */
    void Launch(const FVoyagerRubbleShower& Shower,float LifeSeconds);
    int32 FragmentCount() const{return Position.Num();}
    int32 MovingCount() const{return Awake;}
    /** Fragments lying still: world positions and how far each one's centre sits above what it lies on. */
    void GetRestingFragments(TArray<FVector>& WorldPositions,TArray<float>& RestHeights) const;
    /** Landing traces spent so far, for the audit's cost report. */
    int32 SupportTraces() const{return Traces;}
    /** Audit diagnostics: the state of up to Max fragments still in flight. */
    void DescribeMoving(TArray<FString>& Out,int32 Max) const;
private:
    /** Where a fragment landing at Local really lies: false when no static geometry is found under it. */
    bool TraceSupport(const FTransform& Frame,const FVector& Local,double& OutZ) const;
    /** The ruin fell further: what lay on its old top falls on to the new one. */
    void Restand(int32 StandingFloors);
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Chips;
    FVoyagerRubbleShower Shower;
    FVoyagerRuinGround Surface;
    TArray<FVector> Position,Velocity,SizeCm,SpinAxis;
    TArray<FQuat> Orientation;
    // RestHeight: how far a lying fragment's centre sits above its surface. Traced: the surface a
    // landing trace really found, higher or lower than the rule's, and TracedAt where; it stands
    // in for the rule until the fragment drifts off it.
    TArray<float> SpinRate,RestHeight,Traced;
    TArray<FVector2D> TracedAt;
    TArray<uint8> Resting;
    TArray<FTransform> Buffer;
    TWeakObjectPtr<AVoyagerDestruction> Source;
    float Age=0,Life=12.f;
    int32 Awake=0,Traces=0,SeenRevision=INDEX_NONE;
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
    static constexpr int32 ShardsPerCity=10;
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
    static bool LiftDisabled(const FVoyagerBuildingDamage* Damage,int32 X,int32 Front,int32 Height);
    static int32 SurvivingFloors(const FVoyagerBuildingDamage* Damage,int32 Floors);
    UFUNCTION(NetMulticast,Unreliable) void BlastEffect(FVector Center,float Radius);
    /** The cosmetic fragment shower. Seeded, so no fragment is ever replicated. */
    UFUNCTION(NetMulticast,Unreliable) void CollapseBurst(const FVoyagerRubbleShower& Shower);
    /** Authority: frozen rubble inside a box (Frame, HalfExtent) simulates again, because
     * whatever held it up there may just have gone. Returns the bodies woken. */
    int32 WakeDebris(const FTransform& Frame,const FVector& HalfExtent);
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
