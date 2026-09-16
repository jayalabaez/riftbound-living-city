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
    void InstallPatch(FVoyagerPatchMesh&& Mesh);
    void RemovePatch(uint64 Key);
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
