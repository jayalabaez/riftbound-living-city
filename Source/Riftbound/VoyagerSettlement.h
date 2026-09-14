#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VoyagerSettlement.generated.h"

class UActorComponent;
class UPrimitiveComponent;
class UPointLightComponent;
class UInstancedStaticMeshComponent;

struct FVoyagerBuildingPiece
{
    TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
    int32 Instance=0,Building=0;
    float Height=0;
    FTransform Original;
    bool bHidden=false;
};

/** One instanced piece of a door leaf, stored closed and relative to its hinge. */
struct FVoyagerDoorPart
{
    TWeakObjectPtr<UInstancedStaticMeshComponent> Mesh;
    int32 Instance=0;
    int32 Side=1;                           // -1 left leaf, +1 right leaf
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
    TArray<FVector> StreetLightPositions;
    TArray<FVoyagerBuildingPiece> Pieces;
    TArray<FVoyagerDoor> Doors;
    TArray<int32> ActiveDoors;
    int32 DamageRevision=0;
    bool bCollisionActive = false;
    int32 Buildings = 0;
};

/** Deterministic settlements share the planets' actual spherical world coordinates. */
UCLASS()
class RIFTBOUND_API AVoyagerSettlement : public AActor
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
    int32 ActiveCityCount() const { return Cities.Num(); }
    int32 ActiveBuildingCount() const;
    int32 ActiveDetailCount() const;
    bool ResolveBuildingHit(const FHitResult& Hit,int32& System,int32& Planet,int32& Site,int32& Building) const;
    int32 VisiblePieceCount(int32 Planet,int32 Site,int32 Building) const;
    /** 0 closed to 1 fully open; negative when the settlement or its door is not built here. */
    float DoorOpenness(int32 Planet,int32 Site,int32 Building) const;
    static constexpr int32 SitesPerPlanet = 3;

private:
    void Refresh();
    void BuildCity(int32 Key);
    void BuildDetails(int32 Key);
    void RemoveDetails(FVoyagerSettlementRecord& City);
    void UpdateInteriorLights();
    void ApplyDestruction();
    void SelectActiveDoors();
    void AnimateDoors(float DeltaSeconds);
    float SlowUpdateIn = 0;
    void RemoveCity(int32 Key);
    void ClearAll();
    UPROPERTY() TMap<int32, FVoyagerSettlementRecord> Cities;
    int32 BuiltSystem = INDEX_NONE;
};
