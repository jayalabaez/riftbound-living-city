#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "GameFramework/Actor.h"
#include "VoyagerBreakage.h"
#include "VoyagerWorld.generated.h"

class UActorComponent;
class UMaterialInstanceDynamic;
class UStaticMesh;
class UStaticMeshComponent;
class UProceduralMeshComponent;
class USkyAtmosphereComponent;
class USkyLightComponent;
class UInstancedStaticMeshComponent;
class UBodySetup;
class UDirectionalLightComponent;
struct FVoyagerExcavationPresenter;
struct FVoyagerExcavationColumn;

/** What the voxel presenter did and costs (D-048 A1 S5), for audits and logs. */
struct FVoyagerExcavationPresenterStats
{
    int32 Covered = 0, Targeted = 0, Presented = 0, PendingBuilds = 0, Jobs = 0, Chunks = 0, Seals = 0, Failures = 0;
    int32 Builds = 0, Installs = 0, CooksFinished = 0, SealsBuilt = 0, Commits = 0, Disposed = 0, Evictions = 0, Generation = 0, Frames = 0;
    int32 LastCommitFlips = 0, WorstCommitFlips = 0, LastPreShowTriangles = 0;
    double LastFrameMs = 0, WorstFrameMs = 0, FrameMsTotal = 0, InstallMsTotal = 0, WorstInstallMs = 0, CommitMsTotal = 0, WorstCommitMs = 0;
    double WorkerMsTotal = 0, WorstWorkerMs = 0, ChunkMiB = 0;
};
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnVoyagerExcavationPresented, int32 /*Planet*/, const FBox& /*PlanetRelativeBounds*/);

USTRUCT()
struct FVoyagerTerrainChunk
{
    GENERATED_BODY()
    UPROPERTY() TArray<TObjectPtr<UActorComponent>> Components;
    UPROPERTY() TArray<TObjectPtr<class AVoyagerResource>> Resources;
    UPROPERTY() TObjectPtr<UProceduralMeshComponent> Terrain;
    FVector Origin = FVector::ZeroVector;
    bool bVisible = true;
    bool bCollision = false;
    // D-048 A1 S4: a forced patch cooks its collision asynchronously and is shown only once the
    // cooked body setup has replaced the one recorded before the upload.
    bool bCookPending = false;
    TWeakObjectPtr<UBodySetup> SetupBeforeUpload;
};

/** Worker results contain plain mesh data; no worker accesses an actor/component. */
struct FVoyagerPatchMesh
{
    uint64 Key = 0;
    FVector Origin = FVector::ZeroVector;
    TArray<FVector> Vertices;
    TArray<FVector> Normals;
    TArray<FVector2D> UVs;
    TArray<int32> Indices;
    bool bCollision = false;
};

struct FVoyagerPatchJob
{
    uint64 Key = 0;
    TFuture<FVoyagerPatchMesh> Future;
};

/** Five persistent cube-sphere planets with bounded, asynchronous quadtree LOD. */
/** A pole landmark part that breaks whole (D-050): the landing pad, its lights, the archive. */
struct FVoyagerLandmark
{
    uint64 Key=0;
    int32 Planet=0;
    TWeakObjectPtr<UPrimitiveComponent> Mesh;
    int32 Instance=INDEX_NONE;
    FVector Position=FVector::ZeroVector;
    FQuat Rotation=FQuat::Identity;
    FVector SizeCm=FVector(100);
    FLinearColor Tint=FLinearColor::White;
    bool bGlow=false, bHidden=false;
    uint8 Visual=0;
};

UCLASS()
class RIFTBOUND_API AVoyagerWorld : public AActor, public IVoyagerBreakableSource
{
    GENERATED_BODY()
public:
    AVoyagerWorld();
    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    void RebuildNow();
    static float HeightAt(float X, float Y, int32 Seed);
    /** The cube face and gnomonic (u, v) of a direction, as the terrain patches address it. */
    static bool ColumnOf(const FVector& Direction, int32& Face, double& U, double& V);
    int32 ActiveChunkCount() const { return Chunks.Num(); }
    // D-048 A1 S4: forced level-17 columns keep their whole patch chain resident, cooked
    // asynchronously and shown only when ready. The excavation presenter (S5) and the audit
    // supply the set; ordinary LOD never splits a forced column further.
    void SetForcedColumns(const TSet<uint64>& Columns);
    /** The presenter's own forced set (targeted or presented columns); merged with the external one. */
    void SetPresenterForcedColumns(const TSet<uint64>& Columns);
    static uint64 ColumnKeyOf(int32 Planet, const FVector& Direction, int32 Level = 17);
    static int32 ColumnLevel() { return 17; }
    bool IsColumnChainReady(uint64 ColumnKey) const;
    bool IsPatchInstalled(uint64 Key) const { return Chunks.Contains(Key); }
    bool IsPatchVisible(uint64 Key) const { const FVoyagerTerrainChunk* Chunk = Chunks.Find(Key); return Chunk && Chunk->bVisible; }
    /** Patches shown while their collision cook is still pending: always zero by construction. */
    int32 VisibleUncookedPatchCount() const;
    int32 ForcedNodeCount() const { return ForcedNodes.Num(); }
    int32 PendingCookCount() const { return CookPending.Num(); }
    int32 ForcedInstallCount() const { return ForcedInstalls; }
    double ForcedInstallMaxMilliseconds() const { return ForcedInstallMaxMs; }
    int32 DroppedForcedColumnCount() const { return DroppedForcedColumns; }
    // D-048 A1 S5: the voxel presenter. Runs every frame from the excavation subsystem.
    static AVoyagerWorld* Find(const UWorld* World);
    void TickExcavationPresenter(float DeltaSeconds);
    void MarkExcavationDirty(int32 Planet, const FBox& PlanetRelativeBounds);
    void ResetExcavationPresenter();
    bool IsColumnPresented(uint64 Column) const;
    FVoyagerExcavationPresenterStats ExcavationStats() const;
    void SetExcavationPerViewCap(int32 Cap);
    void SetExcavationCommitMaxFlips(int32 Flips);
    FOnVoyagerExcavationPresented OnExcavationPresented;
    /** Presented-snapshot queries (§3.9): the presented column's primitives, else the analytic field. */
    double ExcavationSolidDepth(int32 Planet, const FVector& WorldPoint) const;
    bool ExcavationGroundBelow(int32 Planet, const FVector& From, double UpCm, double DownCm, FVector& Out) const;
    bool ExcavationTopSurface(int32 Planet, const FVector& Direction, FVector& Out) const;
    bool IsExcavationHold(const FVector& PawnLocation) const;
    /** Audits: voxel chunks shown while their cook is pending (always zero), and presented columns. */
    int32 VisibleUncookedVoxelCount() const;
    int32 PresentedColumnCount() const;
    /** Audits: one line describing what the presenter knows about a column. */
    FString DescribeColumn(uint64 Column) const;
    /** A column any recorded primitive can touch (INV-2), on this machine's records. */
    bool IsColumnCovered(uint64 Column) const;
    /** S6: how enclosed the local eye is, 0 in the open to 1 deep underground; authored darkness. */
    double EnclosureFactor() const { return Enclosure; }
    float SkylightIntensity() const;
    /** Presentation only: weather takes this share of the day out of the sun, the skylight and the fill (0 none, 1 all it may). */
    void SetSkyDimming(float Amount) { SkyDimming = FMath::Clamp(Amount, 0.f, 1.f); }
    float GetSkyDimming() const { return SkyDimming; }
    bool IsOceanShellVisible(int32 Planet) const;
    bool IsVentVisible() const;
    int32 ActiveAtmospherePlanet() const { return AtmospherePlanet; }
    const USkyAtmosphereComponent* PhysicalAtmosphere() const { return Atmosphere; }
    bool HasPlanetaryWeather() const { return Clouds && CloudMaterial; }
    void MarkResourceHarvested(uint64 Key);
    UStaticMesh* OreShape(int32 Index);
    // IVoyagerBreakableSource: landmarks.
    virtual void CollectBreakables(int32 Planet,const FVector& Centre,double Reach,TArray<FVoyagerBreakTarget>& Out) override;
    virtual bool ResolveBreakableHit(const FHitResult& Hit,FVoyagerBreakTarget& Out) override;
    virtual void PresentBroken(int32 Planet,uint8 Kind,uint64 Key,bool bFresh) override;
    bool FindNearestLandmark(const FVector& From,double Range,FVoyagerBreakTarget& Out,bool bCollidableOnly=false) const;
    bool IsLandmarkHidden(uint64 Key) const;
    /** Landmarks of the built planet hidden because their records say they are broken. */
    int32 HiddenLandmarkCount() const;
    /** Audits: whether a landmark's own geometry still collides (a hidden instance never does). */
    bool IsLandmarkCollisionEnabled(uint64 Key) const;

private:
    void RecordLandmark(int32 Planet,const FString& Name,UPrimitiveComponent* Mesh,int32 Instance,const FVector& Position,const FQuat& Rotation,const FVector& SizeCm,FLinearColor Tint,bool bGlow,uint8 Visual);
    void HideLandmark(FVoyagerLandmark& Landmark);
    bool LandmarkTarget(const FVoyagerLandmark& Landmark,FVoyagerBreakTarget& Out) const;
    TArray<FVoyagerLandmark> Landmarks;
    void LoadOreShapes();
    UPROPERTY(Transient) TArray<TObjectPtr<UStaticMesh>> OreShapes;
    void ClearScene(bool bKeepSky=false);
    void PrepareOrbit(int32 System);
    void ReleaseStagedOrbit();
    void RetireSurface();
    void ReportTerrainCosts();
    void BuildGroundMaterials(int32 System,TArray<TObjectPtr<UMaterialInstanceDynamic>>& Materials);
    void CreatePatch(FVoyagerTerrainChunk& Chunk,FVoyagerPatchMesh&& Mesh,bool bAsyncCook,int32 System,
        int32 Revision,UMaterialInstanceDynamic* Material);
    void BuildLighting();
    void UpdateVent(int32 Planet,const FVector& Eye);
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Ash;
    UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Cinders;
    void BuildBackdrop();
    void BuildLandmarks();
    void UpdateAtmosphere(bool bArrival=false);
    void GatherViews();
    void EvaluateLOD();
    void StreamPatches();
    bool InstallPatch(FVoyagerPatchMesh&& Mesh, bool bAsyncCook = false);
    void RemovePatch(uint64 Key);
    void InjectForcedNodes();
    bool IsPatchReady(const FVoyagerTerrainChunk& Chunk) const;
    void PollCooks();
    // Voxel presenter internals (VoyagerWorldExcavation.cpp).
    FVoyagerExcavationPresenter& PresenterState();
    void PlanExcavationTargets();
    void StartExcavationJobs();
    void ConsumeExcavationJobs();
    void InstallPendingVoxels();
    void PollVoxelReadiness();
    void PlanExcavationCommit();
    void CommitPreShownGroup();
    void RetireStaleSeals();
    void DisposeVoxels();
    void EnforceExcavationMemory();
    void RequestSeal(FVoyagerExcavationColumn& Column, int32 Wall, const FVoyagerExcavationColumn* Neighbour);
    static uint64 SealKeyFor(uint64 Column, int32 Wall, uint64 DigestA, uint64 DigestB);
    class UProceduralMeshComponent* CreateVoxelComponent(const FString& Name, int32 Planet, const FVector& Origin);
    void DisposeVoxelComponent(class UProceduralMeshComponent* Mesh);
    void UpdatePatchVisibility();
    void ShowBranch(uint64 Key, bool bParentVisible);
    void StreamDetails(bool bSynchronous = false);
    void BuildDetailCell(uint64 Key);
    void RemoveDetailCell(uint64 Key);

    UPROPERTY() TMap<uint64, FVoyagerTerrainChunk> Chunks;
    UPROPERTY() TMap<uint64, FVoyagerTerrainChunk> DetailCells;
    UPROPERTY() TArray<TObjectPtr<UActorComponent>> SceneComponents;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> GroundMaterials;
    UPROPERTY() TObjectPtr<USkyAtmosphereComponent> Atmosphere;
    UPROPERTY() TObjectPtr<class UVolumetricCloudComponent> Clouds;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> CloudMaterial;
    UPROPERTY() TObjectPtr<USkyLightComponent> Skylight;
    UPROPERTY() TObjectPtr<class AVoyagerVegetation> Vegetation;
    UPROPERTY() TObjectPtr<class AVoyagerCosmos> Cosmos;
    UPROPERTY() TObjectPtr<class AVoyagerHollow> Hollow;
    UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> AtmosphereShells;
    UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> CloudShells;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> DeepSky;
    UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> DeepSkyMaterial;
    UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> SeaPool;
    UPROPERTY() TArray<TObjectPtr<UActorComponent>> LandmarkComponents;
    UPROPERTY() TMap<uint64, FVoyagerTerrainChunk> StagedRoots;
    UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> StagedMaterials;
    TArray<FVoyagerPatchMesh> ReadyFaces;
    TArray<uint64> DepartingPatches;
    TArray<uint64> DepartingDetails;
    double LastRetireMs=0.;
    double MaxStageMs=0.;
    float ArrivalGrace=0.f;
    // Only the six lowest-detail faces of each body, scoped to the pending link.
    TFuture<TArray<FVoyagerPatchMesh>> ArrivalFaces;
    int32 ArrivalSystem=INDEX_NONE;
    TArray<TUniquePtr<FVoyagerPatchJob>> PendingMeshes;
    TSet<uint64> DesiredNodes;
    TArray<uint64> DesiredOrder;
    TSet<uint64> ForcedColumns;            // the union of the external and presenter sets
    TSet<uint64> ExternalForcedColumns, PresenterForcedColumns;
    TSet<uint64> ForcedNodes;
    TSet<uint64> CookPending;
    UPROPERTY() TArray<TObjectPtr<UActorComponent>> VoxelComponents;
    TSharedPtr<FVoyagerExcavationPresenter> Presenter;
    UPROPERTY() TObjectPtr<UDirectionalLightComponent> Ambient;
    UPROPERTY() TObjectPtr<UDirectionalLightComponent> SunLight;
    float SkyDimming = 0.f, SunDimmingApplied = -1.f;
    UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> OceanShells;
    double Enclosure = 0;
    double UndergroundSunOcclusion = 0, NextUndergroundSunProbe = 0;
    bool bUndergroundSunBlocked = false;
    // S8: patch toggles per visibility pass; the rest of the tree waits for the next frame.
    int32 VisibilityToggles = 0; bool bVisibilityDeferred = false;
    int32 ForcedInstalls = 0, DroppedForcedColumns = 0;
    double ForcedInstallMaxMs = 0, LastForcedLog = -1e9;
    TSet<uint64> HarvestedResources;
    TArray<uint64> HarvestedOrder;
    TArray<FVector> Views;
    int32 BuiltSystem = INDEX_NONE;
    int32 BuiltRevision = INDEX_NONE;
    int32 AtmospherePlanet = INDEX_NONE;
    float LODCountdown = 0.f;
    float DetailCountdown = 0.f;
};

/** Server-authoritative mineral deposit. Its destruction and reward replicate. */
UCLASS()
class RIFTBOUND_API AVoyagerResource : public AActor
{
    GENERATED_BODY()
public:
    AVoyagerResource();
    virtual bool IsNetRelevantFor(const AActor* RealViewer,const AActor* ViewTarget,const FVector& SrcLocation) const override;
    virtual void BeginPlay() override;
    virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent,
        AController* EventInstigator, AActor* DamageCauser) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    FString ResourceName() const;
    virtual void Tick(float DeltaSeconds) override;
    void RefreshExposure();
    FVector OreAimPoint() const;
    UPROPERTY(ReplicatedUsing=OnRep_State) uint16 RockSeed=0;
    bool CanCollect() const { return !bHarvested && (!bBuried || bExposed); }
    UPROPERTY(ReplicatedUsing=OnRep_State) bool bBuried=false;
    UPROPERTY(ReplicatedUsing=OnRep_State) bool bExposed=false;
    /** An edit carved near the crystal (D-048 A1, D-067). A surface crystal whose footing was dug
     * away drops onto the ground left under it and stays collectable; one with nothing under it
     * within the depth limit is gone and credits nothing. A buried one re-checks its exposure. */
    void Undermine();
    /** Stable excavation anchor above the footing, independent of the stone's visible height. */
    static constexpr double StandHeightCm=120.0;
    /** D-067: where a surface crystal centred at Location rests. In place while the ground just
     * under its footing holds; else on the first solid ground the records leave below it, found
     * along the local vertical, so every peer and every rebuild of its cell agree. False when
     * nothing holds it within the excavation depth limit. */
    static bool RestingLocation(const UWorld* World,int32 System,int32 Planet,FVector Location,FVector& Out);
    /** Where the authority settled the crystal; zero while it stands where it was generated. */
    UPROPERTY(ReplicatedUsing=OnRep_Rest) FVector RestLocation=FVector::ZeroVector;
    UPROPERTY(Replicated) int32 Value = 10;
    UPROPERTY(ReplicatedUsing=OnRep_State) int32 Kind = 0;
    UPROPERTY(ReplicatedUsing=OnRep_State) bool bHarvested = false;
    UPROPERTY(Replicated) float Health = 30.f;
    uint64 ResourceKey = 0;
private:
    UFUNCTION() void OnRep_State();
    UFUNCTION() void OnRep_Rest();
    int32 DisplayKind=INDEX_NONE;
    void UpdateVisibility();
    int32 DisplaySeed=INDEX_NONE;
    FVector SurveyPoint=FVector::ZeroVector;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Stone;
};
