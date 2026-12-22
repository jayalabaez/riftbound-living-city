#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Async/Future.h"
#include "VoyagerBreakage.h"
#include "VoyagerVegetation.generated.h"

class UStaticMesh;
class UHierarchicalInstancedStaticMeshComponent;
class UCapsuleComponent;
class UMaterialInstanceDynamic;
class UInstancedStaticMeshComponent;

USTRUCT()
struct FVoyagerVegetationCell
{
    GENERATED_BODY()
    UPROPERTY() TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> Components;
    /** Felled trunks lying where broken trees stood, one component per tree species. */
    UPROPERTY() TArray<TObjectPtr<UHierarchicalInstancedStaticMeshComponent>> FallenTrunks;
    /** Burnt ground discs at this canopy cell's scorches. */
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> ScorchMarks;
    /** Per component, the placement id and world position of each instance, so a broken key or a
     * scorch can find what it hides without regenerating the cell. */
    TArray<TArray<uint64>> InstanceIds;
    TArray<TArray<FVector>> InstancePositions;
    TSet<uint64> Fallen;
    int32 Instances=0, Trees=0, Grass=0, Flora=0, Hidden=0;
    /** Which build of this key the cell is: an edit that rebuilt it would change it (D-067). */
    int32 Serial=0;
    bool bVisible=true;
};

/** A seed-derived placement in the planets' unchanged double-precision frame. */
struct FVoyagerNaturePlacement
{
    uint64 Id=0;
    int32 Mesh=0;
    FVector Position=FVector::ZeroVector;
    FQuat Rotation=FQuat::Identity;
    FVector Scale=FVector::OneVector;
};

/** Local decoration with bounded deterministic collision mirrors on each peer. Trees, boulders
 * and shrubs break whole (D-050): a broken placement is never drawn or given a trunk again, a
 * felled tree leaves its trunk lying on the ground, and blasts burn ground cover in scorches. */
UCLASS()
class RIFTBOUND_API AVoyagerVegetation : public AActor, public IVoyagerBreakableSource
{
    GENERATED_BODY()
public:
    AVoyagerVegetation();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    void RefreshNow();
    int32 ActiveCellCount() const { return Cells.Num(); }
    int32 ActiveInstanceCount() const;
    int32 ActiveTreeCount() const;
    int32 ActiveDistantTreeCount() const;
    int32 ActiveGrassCount() const;
    /** The biome-specific subset of ground cover still standing in visible cells. */
    int32 ActiveFloraCount() const;
    int32 ActiveCollisionCount() const { return TrunkBodies.Num(); }
    int32 HiddenInstanceCount() const;
    int32 FallenTrunkCount() const;
    int32 ScorchMarkCount() const;
    // IVoyagerBreakableSource
    virtual void CollectBreakables(int32 Planet,const FVector& Centre,double Reach,TArray<FVoyagerBreakTarget>& Out) override;
    virtual bool ResolveBreakableHit(const FHitResult& Hit,FVoyagerBreakTarget& Out) override;
    virtual void PresentBroken(int32 Planet,uint8 Kind,uint64 Key,bool bFresh) override;
    virtual void PresentScorch(int32 Planet,const FVector& Centre,double Radius,bool bFresh) override;
    /** Audits: the nearest unbroken placement of a kind (lc::BreakKind) within Range, as a target. */
    bool FindNearestBreakable(uint8 Kind,const FVector& From,double Range,FVoyagerBreakTarget& Out);
    /** Audits: whether a placement's instance is hidden in a built cell. */
    bool IsInstanceHidden(uint64 Key) const;
    bool HasTrunk(uint64 Key) const { return TrunkBodies.Contains(Key); }
    /** Audits: lay every due felled trunk now instead of after the debris lifetime. */
    void LayFallenTrunksNow();
    /** Ground-cover instances within Radius of Centre in built cells (hidden or not). */
    int32 CountGroundCoverWithin(const FVector& Centre,double Radius,bool bHiddenOnly) const;
    /** Audits (D-067): drawn instances of every species in built cells whose positions lie within
     * Radius of Centre (bInside) or beyond it. */
    int32 CountStandingInstances(const FVector& Centre,double Radius,bool bInside) const;
    /** Audits (D-067): every built cell's key and build serial, so a check can prove that an edit
     * rebuilt nothing. */
    void GetCellSerials(TMap<uint64,int32>& Out) const;
    /** D-048 A1 S6, D-067: records changed inside these planet-relative bounds. What stood on
     * ground the change carved away is hidden where it stands, with its trunk body, its felled
     * trunk and any scorch disc the cut meets; everything else stays as it is and no cell is
     * rebuilt. Invalid bounds (a restore or a system's arrival) drop every cell for the amortised
     * queue to rebuild. Called on every peer. */
    void InvalidateRegion(int32 System,int32 Planet,const FBox& PlanetRelativeBounds);
    /** Cells an edit reached and brought up to date. */
    int32 InvalidatedCellCount() const{return Invalidated;}
    /** Instances hidden because the ground under them was carved away. */
    int32 CarvedHiddenCount() const{return CarvedHidden;}
    /** Cells torn down by record changes: whole-record resets only (D-067). */
    int32 RecordRebuildCount() const{return RecordRebuilds;}
    int32 LiveCellCount() const{return Cells.Num();}
    int32 Invalidated=0;
    bool bBoundExcavation=false;

private:
    bool MakeTarget(const FVoyagerNaturePlacement& Placement,int32 Planet,FVoyagerBreakTarget& Out) const;
    bool IsBrokenPlacement(int32 Planet,const FVoyagerNaturePlacement& Placement) const;
    void HideInstance(uint64 Key);
    void LayFallenTrunk(uint64 Key);
    void AddScorchMark(uint64 CanopyKey,const FVector& Centre,double Radius);
    UPROPERTY() TMap<uint64,double> FallenDue;
    UPROPERTY() TSet<uint64> Laid;
    UPROPERTY() TArray<TObjectPtr<UStaticMesh>> NatureMeshes;
    UPROPERTY() TMap<int32,TObjectPtr<UMaterialInstanceDynamic>> MaterialVariants;
    UPROPERTY() TArray<TObjectPtr<UStaticMesh>> FarMeshes;
    UPROPERTY() TMap<uint64,FVoyagerVegetationCell> DistantCells;
    TMap<uint64,TFuture<TArray<FVoyagerNaturePlacement>>> DistantJobs;
    TArray<uint64> DesiredDistant;
    TSet<uint64> WantedDistant;
    TArray<FVector> LastFlightViews;
    void EvaluateDistant(const TArray<FVector>& Views);
    void StreamDistant();
    void InstallDistant(uint64 Key,const TArray<FVoyagerNaturePlacement>& Samples);
    void ClearDistant();
    void RemoveDistant(uint64 K);
    UPROPERTY() TMap<uint64,FVoyagerVegetationCell> Cells;
    UPROPERTY() TMap<uint64,TObjectPtr<UCapsuleComponent>> TrunkBodies;
    TMap<uint64,TArray<FVoyagerNaturePlacement>> CoarseCache;
    TMap<uint64,FVoyagerNaturePlacement> WantedTrunks;
    TArray<uint64> DesiredCells, DesiredTrunks;
    TSet<uint64> WantedCellKeys;
    TSet<uint64> CollisionCellKeys;
    TArray<FVector> LastRenderViews, LastCollisionViews;
    int32 BuiltSystem=INDEX_NONE;
    int32 CellSerial=0, CarvedHidden=0, RecordRebuilds=0;
    bool bLoadedMeshes=false;
    float ViewCountdown=0.f;
    void LoadNatureMeshes();
    void Evaluate(bool bForce);
    void EvaluateDecoration(const TArray<FVector>& Views);
    void EvaluateCollision(const TArray<FVector>& Views);
    void BuildCell(uint64 Key);
    void BuildTrunk(uint64 Id);
    void RemoveCell(uint64 Key);
    void RemoveTrunk(uint64 Id);
    void ClearAll();
    void PruneCache();
    const TArray<FVoyagerNaturePlacement>& CoarsePlacements(uint64 Key);
    TArray<FVoyagerNaturePlacement> GeneratePlacements(uint64 Key) const;
};
