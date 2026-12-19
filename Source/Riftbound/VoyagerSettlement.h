#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerBreakage.h"
#include "VoyagerSettlement.generated.h"

class AVoyagerLifts;
class UActorComponent;
class UPrimitiveComponent;
struct FVoyagerBuildingDamage;
class UPointLightComponent;
class UInstancedStaticMeshComponent;

struct FVoyagerBuildingPiece
{
    TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
    int32 Instance=0,Building=0;
    /** Centre height above the building's ground datum, along its up axis. */
    float Height=0;
    /** Half the piece's own extent along that axis, so a piece straddling a collapse line
     * can be judged by what it occupies rather than by where its middle happens to sit. */
    float HalfUp=0;
    FTransform Original;
    bool bHidden=false;
    /** Walls, glass, trim and slabs can be opened by breaches. */
    bool bBreakable=false;
    /** Above the collapse ceiling, or legacy broken glass. */
    bool bCollapsed=false;
    /** Replaced by the solid remainder of its cells around one or more breaches. */
    bool bFragmented=false;
};

/** A breakable piece's box and the storeys it spans, cached because pieces never move. Large
 * static cubes split into cells; door leaves and small or rounded pieces break whole. */
struct FVoyagerBreakablePiece
{
    int32 Piece=0;
    FVector Centre=FVector::ZeroVector, Half=FVector::ZeroVector;
    FQuat Rotation=FQuat::Identity;
    double Bound=0;
    int32 LevelLo=0, LevelHi=0;
    bool bSplit=true, bGlass=false;
};

/** The instances standing in for one breached piece. Slots are reused so instance indices,
 * and the collision bodies behind them, stay stable while the opening widens. */
struct FVoyagerPieceFragments
{
    TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
    TArray<int32> Slots;
    int32 Visible=0;
    uint32 Signature=0;
    int32 CellsA=0,CellsC=0;
    TBitArray<> Removed;
};

/** One component per source component per damaged building holds that building's fragments. */
struct FVoyagerFragmentMesh
{
    int32 Building=INDEX_NONE;
    TWeakObjectPtr<UInstancedStaticMeshComponent> Source;
    TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
};

/** A piece of wall, glass or slab a new opening knocked loose, for the Chaos debris pool. */
struct FVoyagerFragmentChunk
{
    FTransform World;
    FLinearColor Tint=FLinearColor::White;
    /** Unit direction; the debris pool scales it by the material's configured impulse. */
    FVector Direction=FVector::ZeroVector;
    double Weight=0;
    bool bGlass=false;
    uint8 SurfaceType=255;
};

/** A saved breach in world space, as the presenter tests it against pieces. */
struct FVoyagerBreachView
{
    FVector Centre=FVector::ZeroVector;
    double Radius=0;
    bool bGlass=false;
    uint32 Hash=0;
};

/** Asks the presenter for the chunks one building's newest damage removed. */
struct FVoyagerChunkRequest
{
    int32 CityKey=INDEX_NONE,Building=INDEX_NONE,Budget=0;
    /** Where the damage landed and how far its opening reaches; nearby pieces update first. */
    FVector Impact=FVector::ZeroVector;
    double ImpactRadius=0;
    TArray<FVoyagerFragmentChunk> Chunks;
};

/** One instanced piece of a door leaf, stored closed and relative to its hinge. */
struct FVoyagerDoorPart
{
    TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
    int32 Instance=0;
    int32 Side=1;                           // -1 left leaf, +1 right leaf
    int32 Piece=INDEX_NONE;                 // the building piece this part was captured as
    FVector Offset=FVector::ZeroVector;     // building-local, from the leaf's hinge
    FVector Size=FVector::OneVector;        // centimetres
};

/** A presentation-only automatic entrance. Leaves have no collision and open for whoever
 * stands near on this machine, so nobody waits on a replicated door state and routes,
 * sweeps and sight tests are unaffected. */
struct FVoyagerDoor
{
    TArray<FVoyagerDoorPart> Parts;
    FVector Floor=FVector::ZeroVector, Centre=FVector::ZeroVector;
    FQuat Rotation=FQuat::Identity;
    double HingeX=210, PlaneY=0;
    int32 Building=0;
    bool bSliding=false;
    float Openness=0, Hold=0;
    bool bDrawn=false;
};

/** A street fixture that breaks whole (D-050): a lamp with its post, a street sign blade with
 * its lettering, or a plaza navigation light. Keyed by site, kind and ordinal. */
struct FVoyagerFixture
{
    uint8 Kind=0;                              // 0 lamp, 1 street sign, 2 navigation light
    int32 Ordinal=0;
    TArray<TPair<TWeakObjectPtr<UInstancedStaticMeshComponent>,int32>> Parts;
    TArray<TWeakObjectPtr<USceneComponent>> Labels;
    FVector Position=FVector::ZeroVector;      // body centre
    FQuat Rotation=FQuat::Identity;
    FVector SizeCm=FVector(100);
    FLinearColor Tint=FLinearColor::White;
    int32 LightIndex=INDEX_NONE;               // street light this lamp feeds
    bool bGlow=false, bHidden=false;
    uint8 Visual=0;
};
/** The rubble a collapsed building leaves: a deterministic heap of concrete boxes with
 * collision, presented after the falling sections have had time to land. */
struct FVoyagerRubblePile
{
    int32 FallenFloors=0, Wanted=0;
    double Due=0;
    TArray<int32> Instances;
};

/** Positions are in the same double-precision planetary frame as the terrain. */
struct FVoyagerBuildingInfo
{
    int32 Index = INDEX_NONE, Role = 0;
    FString Name;
    FVector Floor = FVector::ZeroVector, Up = FVector::UpVector;
    FVector Forward = FVector::ForwardVector, Right = FVector::RightVector;
    FVector DoorOutside = FVector::ZeroVector, DoorThreshold = FVector::ZeroVector;
    FVector DoorInside = FVector::ZeroVector, InteriorPoint = FVector::ZeroVector;
    FQuat Rotation = FQuat::Identity;
    double Width = 0, Depth = 0;
    int32 FloorCount = 1;
    /** `VoyagerCityPlan::EFacade`: decides window rhythm and door type. */
    int32 Facade = 0;
    double FloorHeight = 480, Height = 480;
};

USTRUCT()
struct FVoyagerSettlementRecord
{
    GENERATED_BODY()
    UPROPERTY() TArray<TObjectPtr<UActorComponent>> Core;
    UPROPERTY() TArray<TObjectPtr<UActorComponent>> Details;
    UPROPERTY() TArray<TObjectPtr<UPrimitiveComponent>> Colliders;
    UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> InteriorLights;
    UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> StreetLights;
    TArray<FVoyagerBuildingInfo> BuildingInfo;
    // Non-owning handles into Details. Each bit is one furnished floor.
    struct FHomeMeshes
    {
        TWeakObjectPtr<UInstancedStaticMeshComponent> Wood, Metal, Fabric, Ceramic, Partitions, LightPanels;
        TWeakObjectPtr<UInstancedStaticMeshComponent> Clay, Linen, Ink, Brass, Porcelain, Leaves, Screen;
    } HomeMeshes;
    TArray<uint32> FurnishedFloors;
    struct FUse { int32 Piece,Apartment; uint8 Kind,Place; };
    TMap<TWeakObjectPtr<UPrimitiveComponent>,TMap<int32,FUse>> HomeUses;
    TArray<FVector> StreetLightPositions;
    TArray<FVoyagerBuildingPiece> Pieces;
    // Index of the first of two consecutive leaves, stored with permanent shell pieces.
    TMap<FIntVector,int32> LiftDoors;
    TArray<FVoyagerDoor> Doors;
    TArray<int32> ActiveDoors;
    int32 DamageRevision=0;
    /** Breakable pieces per building, listed and measured on its first damage; all lists reset
     * when the piece list changes length. */
    TArray<TArray<FVoyagerBreakablePiece>> BreakablePieces;
    TBitArray<> BreakableBuilt;
    int32 BreakableFor=INDEX_NONE;
    /** Every piece index per building, so presentation visits only changed buildings. */
    TArray<TArray<int32>> BuildingPieces;
    int32 BuildingPiecesFor=INDEX_NONE;
    /** Per building: opening hashes last presented, to find which openings are fresh. */
    TArray<TArray<uint32>> PresentedOpenings;
    /** Fragment rebuilds deferred past the immediate budget: (building, breakable list index). */
    TArray<FIntPoint> PendingRebuilds;
    TSet<int64> PendingKeys;
    int32 PendingCursor=0;
    /** Per building: the damage key last presented, so unchanged buildings are skipped. */
    TArray<uint32> PresentedDamage;
    TMap<int32,FVoyagerPieceFragments> Fragments;
    TArray<FVoyagerFragmentMesh> FragmentMeshes;
    /** Street fixtures of the built details, and which lamps are broken. */
    TArray<FVoyagerFixture> Fixtures;
    TBitArray<> BrokenLamps;
    /** Rubble per building and the standing floors last presented, to time new piles. */
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> RubbleMesh;
    TMap<int32,FVoyagerRubblePile> Rubble;
    TArray<int32> PresentedStanding;
    bool bCollisionActive = false;
    int32 Buildings = 0;
};

/** Deterministic settlements share the planets' actual spherical world coordinates. */
UCLASS()
class RIFTBOUND_API AVoyagerSettlement : public AActor, public IVoyagerBreakableSource
{
    GENERATED_BODY()
public:
    AVoyagerSettlement();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    static FVector SiteDirection(int32 System, int32 Planet, int32 Site = 0);
    static FString SiteName(int32 System, int32 Planet, int32 Site = 0);
    static bool IsWithinSite(int32 System, int32 Planet, FVector UnitDirection, double PaddingCm = 0.0);
    /** D-048 A1: a conservative lower bound, minus 1 cm, on the distance from a planet-relative
     * point to any of the planet's settlement slabs: the site square plus PaddingCm, from the
     * footprint's lowest sampled ground minus 450 cm minus SlabDepthCm upward. */
    static double SiteProtectionDistanceCm(int32 System, int32 Planet, const FVector& PlanetRelativeCm, double PaddingCm, double SlabDepthCm);
    /** The lowest terrain radius sampled on a 9x9 grid over a site's footprint, cached per site. */
    static double SiteFootprintMinGroundCm(int32 System, int32 Planet, int32 Site);
    static bool GetBuildingInfo(int32 System, int32 Planet, int32 Site, int32 Index, FVoyagerBuildingInfo& Out);
    /** FloorIndex==FloorCount is the accessible roof; locations are walkable surface points. */
    static bool GetFloorLanding(int32 System, int32 Planet, int32 Site, int32 Index, int32 FloorIndex, FVector& Out);
    /** Ordered walk targets from one level through both flights to the next level. */
    static bool GetStairRoute(int32 System, int32 Planet, int32 Site, int32 Index, int32 LowerFloor, TArray<FVector>& Out);
    static int32 BuildingCount() { return 60; }
    static FVector StreetPoint(int32 System, int32 Planet, int32 Site, int32 GridX, int32 GridY, double Clearance = 0);
    /** Street graph. Citizen navigation and security routing go through these instead of
     * assuming a nine-by-nine lattice, so a future street network only has to change the
     * generator and these four functions. */
    static constexpr int32 StreetSpan = 9;
    static constexpr int32 StreetNodes = StreetSpan * StreetSpan;
    static int32 StreetNodeCount() { return StreetNodes; }
    static bool StreetNodeAxes(int32 Node, int32& AxisX, int32& AxisY);
    static int32 StreetNodeAt(int32 AxisX, int32 AxisY);
    static bool GetStreetNode(int32 System, int32 Planet, int32 Site, int32 Node, FVector& Out, double Clearance = 0);
    static int32 GetStreetLinks(int32 Node, TArray<int32, TInlineAllocator<4>>& Out);
    /** The two street nodes at the ends of the block edge a building's door faces. */
    static bool BuildingFrontageNodes(int32 Building, int32& NodeA, int32& NodeB);
    /** Pedestrian graph. Every street node has four corner pads; residents walk the raised
     * sidewalks between pads and cross a street only from pad to pad at a corner. Corner
     * bit 0 is the +X side of the street node, bit 1 the +Y side. Vehicles and officers
     * keep the street graph above. */
    static constexpr int32 SidewalkNodes = StreetNodes * 4;
    static int32 SidewalkNodeAt(int32 StreetNode, int32 Corner);
    static bool GetSidewalkNode(int32 System, int32 Planet, int32 Site, int32 Node, FVector& Out);
    static int32 GetSidewalkLinks(int32 Node, TArray<int32, TInlineAllocator<4>>& Out);
    /** The corner pads at the ends of the sidewalk a building's door faces. */
    static bool BuildingSidewalkNodes(int32 Building, int32& NodeA, int32& NodeB);
    /** The point on that sidewalk's centre line opposite the door. */
    static bool GetBuildingSidewalkPoint(int32 System, int32 Planet, int32 Site, int32 Building, FVector& Out);
    /** Height a walker's feet sit above the terrain at a position: the carriageway, a raised
     * sidewalk or bare ground. */
    static double WalkingClearance(int32 System, int32 Planet, int32 Site, const FVector& Position);
    static int32 FindBuildingAt(int32 System, int32 Planet, int32 Site, FVector Position);
    uint8 ResolveHomeUse(const FHitResult& Hit,const FVector& Feet,int32& Site,int32& Building,int32& Apartment,uint8& Place) const;
    int32 ActiveCityCount() const { return Cities.Num(); }
    int32 ActiveBuildingCount() const;
    int32 ActiveDetailCount() const;
    bool ResolveBuildingHit(const FHitResult& Hit,int32& System,int32& Planet,int32& Site,int32& Building) const;
    int32 VisiblePieceCount(int32 Planet,int32 Site,int32 Building) const;
    /** Visible fragment instances standing in for breached pieces of one building. */
    int32 FragmentCount(int32 Planet,int32 Site,int32 Building) const;
    /** Presents replicated damage now instead of on the next quarter-second update. With a
     * request, the authority also collects chunks the newest damage knocked loose. */
    void ApplyDestruction(FVoyagerChunkRequest* Request=nullptr);
    /** What the last presentation did, for performance audits. */
    struct FPresentStats { double PieceLoopMs=0, BreachMs=0, RebuildMs=0, ClearMs=0, MeasureMs=0, CreateMs=0; int32 PiecesTested=0, PiecesRebuilt=0, Cells=0, Buildings=0, FragmentsCleared=0, Created=0; };
    const FPresentStats& LastPresentStats() const { return PresentStats; }
    int32 PendingRebuildCount() const { int32 Count=0; for (const auto& Pair : Cities) Count += Pair.Value.PendingRebuilds.Num() - Pair.Value.PendingCursor; return Count; }
    /** Wall finish and slab colours of a planned building, for collapse presentation. */
    static bool GetBuildingSurfaces(int32 System, int32 Planet, int32 Site, int32 Index, FLinearColor& Wall, FLinearColor& Slab);
    /** 0 closed to 1 fully open; negative when the settlement or its door is not built here. */
    bool SetLiftLanding(int32 Key,int32 Building,int32 Car,int32 Floor,bool Open);
    float DoorOpenness(int32 Planet,int32 Site,int32 Building) const;
    static constexpr int32 SitesPerPlanet = 3;
    // IVoyagerBreakableSource: street fixtures.
    virtual void CollectBreakables(int32 Planet,const FVector& Centre,double Reach,TArray<FVoyagerBreakTarget>& Out) override;
    virtual bool ResolveBreakableHit(const FHitResult& Hit,FVoyagerBreakTarget& Out) override;
    virtual void PresentBroken(int32 Planet,uint8 Kind,uint64 Key,bool bFresh) override;
    static uint64 FixtureKey(int32 Site,uint8 Kind,int32 Ordinal){return (uint64(uint32(Site))<<48)|(uint64(Kind)<<40)|uint64(uint32(Ordinal));}
    /** Audits: the nearest unbroken fixture of a kind within Range of From. */
    bool FindNearestFixture(uint8 Kind,const FVector& From,double Range,FVoyagerBreakTarget& Out) const;
    bool IsFixtureHidden(int32 Planet,uint64 Key) const;
    /** Rubble boxes standing in for one building's fallen storeys. */
    int32 RubbleInstanceCount(int32 Planet,int32 Site,int32 Building) const;
    /** The world transforms of those boxes; false when the city or heap is not presented. */
    bool GetRubbleBoxes(int32 Planet,int32 Site,int32 Building,TArray<FTransform>& Out) const;
    /** Audits: present every pending rubble pile now instead of after the settling delay. */
    void PresentRubbleNow();

private:
    void Refresh();
    void RefreshLifts(const TArray<FVector>& Views);
    UPROPERTY() TArray<TObjectPtr<AVoyagerLifts>> Lifts;
    void BuildCity(int32 Key);
    void BuildDetails(int32 Key);
    void FurnishNearbyHomes(FVoyagerSettlementRecord& City, int32 Key, FVector Location);
    void RemoveDetails(FVoyagerSettlementRecord& City);
    void UpdateInteriorLights();
    void ProcessPendingRebuilds(double BudgetMs);
    void PresentBreaches(FVoyagerSettlementRecord& City, int32 CityKey, int32 Building, const FVoyagerBuildingDamage* Record,
        FVoyagerChunkRequest* Request);
    void RebuildFragments(FVoyagerSettlementRecord& City, const FVoyagerBreakablePiece& Box, TConstArrayView<FVoyagerBreachView> Breaches,
        uint32 Signature, FVoyagerChunkRequest* Request);
    UInstancedStaticMeshComponent* FragmentMesh(FVoyagerSettlementRecord& City, int32 Building, UInstancedStaticMeshComponent* Source);
    void SelectActiveDoors();
    void AnimateDoors(float DeltaSeconds);
    void PresentRubble(double Now);
    void HideFixture(FVoyagerSettlementRecord& City,FVoyagerFixture& Fixture);
    bool FixtureTarget(int32 Planet,int32 Site,const FVoyagerFixture& Fixture,FVoyagerBreakTarget& Out) const;
    float SlowUpdateIn = 0;
    FPresentStats PresentStats;
    void RemoveCity(int32 Key);
    void ClearAll();
    UPROPERTY() TMap<int32, FVoyagerSettlementRecord> Cities;
    int32 BuiltSystem = INDEX_NONE;
};
