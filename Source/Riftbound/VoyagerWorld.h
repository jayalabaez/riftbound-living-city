#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "GameFramework/Actor.h"
#include "VoyagerBreakage.h"
#include "VoyagerWorld.generated.h"

class UActorComponent;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class UProceduralMeshComponent;
class USkyAtmosphereComponent;
class USkyLightComponent;
class UInstancedStaticMeshComponent;
class UBodySetup;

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
    int32 ActiveAtmospherePlanet() const { return AtmospherePlanet; }
    const USkyAtmosphereComponent* PhysicalAtmosphere() const { return Atmosphere; }
    bool HasPlanetaryWeather() const { return Clouds && CloudMaterial; }
    void MarkResourceHarvested(uint64 Key);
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
    void ClearScene();
    void BuildLighting();
    void BuildBackdrop();
    void BuildLandmarks();
    void UpdateAtmosphere();
    void GatherViews();
    void EvaluateLOD();
    void StreamPatches();
    bool InstallPatch(FVoyagerPatchMesh&& Mesh, bool bAsyncCook = false);
    void RemovePatch(uint64 Key);
    void InjectForcedNodes();
    bool IsPatchReady(const FVoyagerTerrainChunk& Chunk) const;
    void PollCooks();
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
    UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> AtmosphereShells;
    UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> CloudShells;
    UPROPERTY() TArray<TObjectPtr<UInstancedStaticMeshComponent>> StarFields;
    TArray<TUniquePtr<FVoyagerPatchJob>> PendingMeshes;
    TSet<uint64> DesiredNodes;
    TArray<uint64> DesiredOrder;
    TSet<uint64> ForcedColumns;
    TSet<uint64> ForcedNodes;
    TSet<uint64> CookPending;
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
    virtual void BeginPlay() override;
    virtual float TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent,
        AController* EventInstigator, AActor* DamageCauser) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    FString ResourceName() const;
    /** The ground under the crystal was dug away: it is gone for good and credits nothing (D-048 A1). */
    void Undermine();
    UPROPERTY(Replicated) int32 Value = 10;
    UPROPERTY(ReplicatedUsing=OnRep_State) int32 Kind = 0;
    UPROPERTY(ReplicatedUsing=OnRep_State) bool bHarvested = false;
    UPROPERTY(Replicated) float Health = 30.f;
    uint64 ResourceKey = 0;
private:
    UFUNCTION() void OnRep_State();
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Crystal;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Shards;
};
