#include "VoyagerWorld.h"
#include "VoyagerHollow.h"
#include "VoyagerHollowSite.h"
#include "VoyagerRedoubt.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "VoyagerEcumenopolis.h"
#include "VoyagerUrbanTraffic.h"
#include "VoyagerMetro.h"
#include "VoyagerWildlife.h"
#include "VoyagerCitizen.h"
#include "VoyagerVegetation.h"
#include "VoyagerCosmos.h"
#include "VoyagerDestruction.h"
#include "RiftVisual.h"
#include "livingcity/world/Breakage.h"
#include "ProceduralMeshComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "VoyagerExcavationField.h"
#include "VoyagerExcavation.h"
#include "livingcity/world/Excavation.h"
#include "Async/Async.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

namespace
{
    constexpr int32 PatchResolution = 32;
    constexpr int32 MaxPatchLevel = 18;
    constexpr int32 TargetPatchNodes = 350;
    constexpr int32 MaxResidentPatches = 2100;   // 30 + 4 x 350 ordinary nodes + 600 forced
    constexpr int32 VisibilityToggleBudget = 40;  // S8: 523 toggles in one pass cost a 51.7 ms frame (a physics state each)
    constexpr int32 MaxForcedPatchNodes = 1200;  // D-048 A1 S4; raised in S7 (568 nodes for the audit's crater field dropped 4 columns at 600)
    constexpr int32 MaxInFlightCooks = 2;        // S0: two finishing cooks stay under 0.4 ms
    constexpr double InstallBudgetMs = 0.8;      // S0: one 8k or two 4k installs a frame
    constexpr int32 MaxMeshJobs = 4;
    constexpr int32 DetailLevel = 14;
    constexpr int32 MaxDetailCells = 100;
    constexpr int32 MaxResources = 80;
    constexpr uint64 CoordinateMask = (1ull << 18) - 1;

    /** Measured patch install and visibility costs (D-048 A1, S0), reported once a second. */
    struct FTerrainCostWindow
    {
        int32 Installs = 0, MaxTriangles = 0, Toggles = 0, VisibilityPasses = 0;
        double InstallMs = 0, MaxInstallMs = 0, VisibilityMs = 0, MaxVisibilityMs = 0, Started = 0;
    };
    FTerrainCostWindow TerrainCosts;

    uint64 PatchKey(int32 Planet, int32 Face, int32 Level, int32 X, int32 Y)
    {
        return uint64(Y) | (uint64(X) << 18) | (uint64(Level) << 36) |
            (uint64(Face) << 41) | (uint64(Planet) << 44);
    }
    int32 PatchPlanet(uint64 K) { return int32((K >> 44) & 7); }
    int32 PatchFace(uint64 K) { return int32((K >> 41) & 7); }
    int32 PatchLevel(uint64 K) { return int32((K >> 36) & 31); }
    int32 PatchX(uint64 K) { return int32((K >> 18) & CoordinateMask); }
    int32 PatchY(uint64 K) { return int32(K & CoordinateMask); }
    uint64 Child(uint64 K, int32 I)
    {
        return PatchKey(PatchPlanet(K), PatchFace(K), PatchLevel(K) + 1,
            PatchX(K) * 2 + (I & 1), PatchY(K) * 2 + (I >> 1));
    }
    uint64 Parent(uint64 K)
    {
        return PatchKey(PatchPlanet(K), PatchFace(K), PatchLevel(K) - 1, PatchX(K) / 2, PatchY(K) / 2);
    }
    // One cube-sphere addressing for patches and voxels (VoyagerExcavationField.h).
    FVector CubeDirection(int32 Face, double U, double V) { return VoyagerExcavation::CubeDirection(Face, U, V); }
    bool FaceUV(FVector Direction, int32 Face, double& U, double& V) { return VoyagerExcavation::FaceUV(Direction, Face, U, V); }
    int32 DominantFaceLocal(FVector Direction)
    {
        const FVector A = Direction.GetAbs();
        if (A.X >= A.Y && A.X >= A.Z) return Direction.X >= 0 ? 0 : 1;
        if (A.Y >= A.Z) return Direction.Y >= 0 ? 2 : 3;
        return Direction.Z >= 0 ? 4 : 5;
    }
    FVector PatchDirection(uint64 K)
    {
        const double N = double(1 << PatchLevel(K));
        return CubeDirection(PatchFace(K), -1.0 + (PatchX(K) + .5) * 2.0 / N,
            -1.0 + (PatchY(K) + .5) * 2.0 / N);
    }
    double PatchWidth(int32 System, uint64 K)
    {
        return Voyager::PlanetRadius(System, PatchPlanet(K)) * 2.0 / double(1 << PatchLevel(K));
    }
    double PatchDistance(int32 System, uint64 K, const TArray<FVector>& Views)
    {
        const int32 P = PatchPlanet(K), F = PatchFace(K);
        const double N = double(1 << PatchLevel(K));
        const double U0 = -1.0 + PatchX(K) * 2.0 / N, U1 = U0 + 2.0 / N;
        const double V0 = -1.0 + PatchY(K) * 2.0 / N, V1 = V0 + 2.0 / N;
        double Best = TNumericLimits<double>::Max();
        for (FVector View : Views)
        {
            double U = 0, V = 0;
            const FVector Up = Voyager::SurfaceNormal(System, P, View);
            if (!FaceUV(Up, F, U, V))
            {
                Best = FMath::Min(Best, FVector::Dist(View, Voyager::SurfacePoint(System, P, PatchDirection(K))));
                continue;
            }
            const FVector Closest = CubeDirection(F, FMath::Clamp(U, U0, U1), FMath::Clamp(V, V0, V1));
            Best = FMath::Min(Best, FVector::Dist(View, Voyager::SurfacePoint(System, P, Closest)));
        }
        return Best;
    }

    template<typename T> T* Component(AActor* Owner, const FString& Name,
        TArray<TObjectPtr<UActorComponent>>& Storage)
    {
        T* Value = NewObject<T>(Owner, FName(Name));
        Value->SetNetAddressable();
        Owner->AddInstanceComponent(Value);
        Value->SetupAttachment(Owner->GetRootComponent());
        Storage.Add(Value);
        return Value;
    }
    void Dispose(AActor* Owner, TArray<TObjectPtr<UActorComponent>>& Components)
    {
        for (UActorComponent* Value : Components)
        {
            if (!IsValid(Value)) continue;
            Owner->RemoveInstanceComponent(Value);
            Value->DestroyComponent();
            Value->SetFlags(RF_Transient);
            const FName Name = MakeUniqueObjectName(GetTransientPackage(), Value->GetClass(), TEXT("RetiredVoyagerComponent"));
            Value->Rename(*Name.ToString(), GetTransientPackage(),
                REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty | REN_SkipComponentRegWork);
        }
        Components.Empty();
    }
    UStaticMeshComponent* Part(AActor* Owner, TArray<TObjectPtr<UActorComponent>>& Storage,
        const FString& Name, const TCHAR* Shape, FVector Location, FVector Scale,
        FLinearColor Tint, bool bGlow = false, FRotator Rotation = FRotator::ZeroRotator,
        bool bCollision = false)
    {
        auto* Mesh = Component<UStaticMeshComponent>(Owner, Name, Storage);
        Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,
            *FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"), Shape, Shape)));
        Mesh->SetRelativeLocation(Location);
        Mesh->SetRelativeScale3D(Scale);
        Mesh->SetRelativeRotation(Rotation);
        Mesh->SetMaterial(0, RiftVisual::Material(Owner, Tint, bGlow));
        Mesh->SetCollisionProfileName(bCollision ? TEXT("BlockAll") : TEXT("NoCollision"));
        Mesh->SetCollisionObjectType(ECC_WorldStatic);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetCastShadow(!bGlow);
        Mesh->SetMobility(EComponentMobility::Static);
        Mesh->RegisterComponent();
        return Mesh;
    }
    UInstancedStaticMeshComponent* Instances(AActor* Owner,
        TArray<TObjectPtr<UActorComponent>>& Storage, const FString& Name, const TCHAR* Shape,
        FLinearColor Tint, FVector Origin, bool bGlow = false, bool bMovable = false)
    {
        auto* Mesh = Component<UInstancedStaticMeshComponent>(Owner, Name, Storage);
        Mesh->SetRelativeLocation(Origin);
        Mesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,
            *FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"), Shape, Shape)));
        Mesh->SetMaterial(0, RiftVisual::Material(Owner, Tint, bGlow));
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetCastShadow(!bGlow);
        Mesh->SetMobility(bMovable ? EComponentMobility::Movable : EComponentMobility::Static);
        Mesh->RegisterComponent();
        return Mesh;
    }
    void Instance(UInstancedStaticMeshComponent* Mesh, FVector Location, FVector Scale,
        FRotator Rotation = FRotator::ZeroRotator)
    {
        Mesh->AddInstance(FTransform(Rotation, Location, Scale));
    }

    FVoyagerPatchMesh GeneratePatch(int32 System, uint64 K)
    {
        FVoyagerPatchMesh Result;
        Result.Key = K;
        const int32 P = PatchPlanet(K), F = PatchFace(K), L = PatchLevel(K);
        // Coast intersections were visibly triangular when an entire orbital
        // patch sampled the radial field only 32 times. Keep ground collision
        // unchanged while sampling distant silhouettes/coastlines more densely.
        const int32 N = L<=5?96:PatchResolution, Stride = N + 1;
        const double Cells = double(1 << L), Span = 2.0 / Cells;
        const double U0 = -1.0 + PatchX(K) * Span, V0 = -1.0 + PatchY(K) * Span;
        Result.Origin = Voyager::SurfacePoint(System, P, PatchDirection(K));
        Result.bCollision = L >= 12;
        Result.Vertices.Reserve(Stride * Stride + 4 * Stride);
        Result.UVs.Reserve(Stride * Stride + 4 * Stride);
        for (int32 Y = 0; Y <= N; ++Y)
            for (int32 X = 0; X <= N; ++X)
            {
                const FVector Up = CubeDirection(F, U0 + Span * X / N, V0 + Span * Y / N);
                Result.Vertices.Add(Voyager::SurfacePoint(System, P, Up) - Result.Origin);
                Result.UVs.Add(FVector2D(double(X) / N, double(Y) / N));
            }
        Result.Normals.SetNum(Stride * Stride);
        const FVector Center = Voyager::PlanetCenter(System, P);
        for (int32 Y = 0; Y <= N; ++Y)
            for (int32 X = 0; X <= N; ++X)
            {
                const int32 I = Y * Stride + X;
                const FVector DX = Result.Vertices[Y * Stride + FMath::Min(X + 1, N)] - Result.Vertices[Y * Stride + FMath::Max(X - 1, 0)];
                const FVector DY = Result.Vertices[FMath::Min(Y + 1, N) * Stride + X] - Result.Vertices[FMath::Max(Y - 1, 0) * Stride + X];
                FVector Normal = FVector::CrossProduct(DX, DY).GetSafeNormal();
                if (FVector::DotProduct(Normal, Result.Origin + Result.Vertices[I] - Center) < 0) Normal *= -1;
                Result.Normals[I] = Normal;
            }
        for (int32 Y = 0; Y < N; ++Y)
            for (int32 X = 0; X < N; ++X)
            {
                const int32 A = Y * Stride + X, B = A + 1, C = A + Stride, D = C + 1;
                Result.Indices.Append({A, C, B, B, C, D});
            }
        // Radial skirts overlap the neighbouring level, preventing daylight through LOD seams.
        const double SkirtDepth = FMath::Clamp(PatchWidth(System, K) * .035, 100.0, 650000.0);
        for (int32 Edge = 0; Edge < 4; ++Edge)
        {
            int32 PreviousTop = INDEX_NONE, PreviousBottom = INDEX_NONE;
            for (int32 I = 0; I <= N; ++I)
            {
                const int32 Top = Edge == 0 ? I : Edge == 1 ? I * Stride + N : Edge == 2 ? N * Stride + (N - I) : (N - I) * Stride;
                const FVector Up = (Result.Origin + Result.Vertices[Top] - Center).GetSafeNormal();
                const int32 Bottom = Result.Vertices.Add(Result.Vertices[Top] - Up * SkirtDepth);
                Result.Normals.Add(FVector(Result.Normals[Top]));
                Result.UVs.Add(FVector2D(Result.UVs[Top]));
                if (I > 0)
                {
                    Result.Indices.Append({PreviousTop, Top, PreviousBottom, Top, Bottom, PreviousBottom,
                        PreviousTop, PreviousBottom, Top, Top, PreviousBottom, Bottom});
                }
                PreviousTop = Top; PreviousBottom = Bottom;
            }
        }
        return Result;
    }
}

AVoyagerWorld::AVoyagerWorld()
{
    bReplicates = true;
    bAlwaysRelevant = true;
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickInterval = .04f;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("VoyagerWorldRoot")));
    GetRootComponent()->SetMobility(EComponentMobility::Static);
}
namespace
{
    constexpr const TCHAR* OrePaths[] = {
        TEXT("/Game/Nature/Ore/SM_OreSkerry.SM_OreSkerry"),
        TEXT("/Game/Nature/Ore/SM_OreFlint.SM_OreFlint"),
        TEXT("/Game/Nature/Ore/SM_OreBasalt.SM_OreBasalt"),
        TEXT("/Game/Nature/Ore/SM_OreRidge.SM_OreRidge")
    };
}

void AVoyagerWorld::LoadOreShapes()
{
    // Load once per world. Constructor references would root the assets
    // during offline material edits and allocate a mesh array per deposit.
    if(OreShapes.IsEmpty())
    {
        for(const TCHAR* Path:OrePaths)
            OreShapes.Add(LoadObject<UStaticMesh>(nullptr,Path));
    }
}

UStaticMesh* AVoyagerWorld::OreShape(int32 Index)
{
    LoadOreShapes();
    if(OreShapes.IsValidIndex(Index) && OreShapes[Index]) return OreShapes[Index];
    for(UStaticMesh* Candidate:OreShapes)
        if(Candidate) return Candidate;
    return nullptr;
}

void AVoyagerWorld::BeginPlay()
{
    Super::BeginPlay();
    LoadOreShapes();
    RebuildNow();
    Vegetation=GetWorld()->SpawnActor<AVoyagerVegetation>(FVector::ZeroVector,FRotator::ZeroRotator);
    Cosmos=GetWorld()->SpawnActor<AVoyagerCosmos>(FVector::ZeroVector,FRotator::ZeroRotator);
    GetWorld()->SpawnActor<AVoyagerEcumenopolis>();
    GetWorld()->SpawnActor<AVoyagerUrbanTraffic>();
    if(HasAuthority())
    {
        FActorSpawnParameters Params;Params.Owner=this;
        GetWorld()->SpawnActor<AVoyagerMetro>();
        GetWorld()->SpawnActor<AVoyagerSettlement>(FVector::ZeroVector,FRotator::ZeroRotator,Params);
        GetWorld()->SpawnActor<AVoyagerWildlifeManager>(FVector::ZeroVector,FRotator::ZeroRotator,Params);
        GetWorld()->SpawnActor<AVoyagerCitizenManager>(FVector::ZeroVector,FRotator::ZeroRotator,Params);
    }
}
void AVoyagerWorld::EndPlay(const EEndPlayReason::Type Reason)
{
    if(IsValid(Vegetation))Vegetation->Destroy();
    Vegetation=nullptr;
    if(IsValid(Hollow))Hollow->Destroy();
    if(IsValid(Cosmos))Cosmos->Destroy();
    Cosmos=nullptr;
    ReleaseStagedOrbit();
    ClearScene();
    Super::EndPlay(Reason);
}
void AVoyagerWorld::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const AVoyagerState* State = GetWorld()->GetGameState<AVoyagerState>();
    if (!State) return;
    if (BuiltSystem != State->SystemSeed || BuiltRevision != State->Revision) RebuildNow();
    double HollowRange=1.e16;
    if(State->SystemSeed==Voyager::HomeSystem)
        for(auto It=GetWorld()->GetPlayerControllerIterator();It;++It)
            if(const auto* PC=It->Get();PC&&PC->GetPawn()&&(HasAuthority()||PC->IsLocalController()))
                HollowRange=FMath::Min(HollowRange,FVector::Dist(PC->GetPawn()->GetActorLocation(),VoyagerHollow::Origin));
    if(HollowRange<11000000.)
    {
        if(!IsValid(Hollow))Hollow=GetWorld()->SpawnActor<AVoyagerHollow>(VoyagerHollow::Origin,FRotator::ZeroRotator);
        if(Hollow)Hollow->Stream(HollowRange);
    }
    else if(HollowRange>13500000.&&IsValid(Hollow)){Hollow->Destroy();Hollow=nullptr;}
    // During a committed crossing, stop requesting surface cells from old
    // pawn positions. The collision-free roots continue to draw the old sky.
    if(State->bTransitioning&&State->bWormholeTransit)
    {
        PrepareOrbit(State->bReturnTransit?VoyagerCosmos::Source(State->SystemSeed):VoyagerCosmos::Destination(State->SystemSeed));
        UpdateAtmosphere();
        return;
    }
    if(ArrivalGrace>0.f)
    {
        ArrivalGrace-=DeltaSeconds;
        if(ArrivalGrace<=0.f)LODCountdown=0.f;
    }
    else GatherViews();
    UpdateAtmosphere();
    LODCountdown -= DeltaSeconds;
    if (LODCountdown <= 0.f) { EvaluateLOD(); LODCountdown = .24f; }
    StreamPatches();
    DetailCountdown -= DeltaSeconds;
    if (DetailCountdown <= 0.f) { StreamDetails(); DetailCountdown = .16f; }
    ReportTerrainCosts();
}

void AVoyagerWorld::PrepareOrbit(int32 System)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(Voyager.PrepareOrbit);
    const double Start=FPlatformTime::Seconds();
    if(ArrivalSystem!=System)
    {
        ReleaseStagedOrbit();
        ArrivalSystem=System;
        MaxStageMs=LastRetireMs=0.;
        PendingMeshes.Reset();
        Chunks.GetKeys(DepartingPatches);
        DetailCells.GetKeys(DepartingDetails);
        BuildGroundMaterials(System,StagedMaterials);
        ArrivalFaces=Async(EAsyncExecution::ThreadPool,[System=ArrivalSystem]()
        {
            TArray<FVoyagerPatchMesh> Faces;
            Faces.Reserve(Voyager::PlanetCount*6);
            for(int32 P=0;P<Voyager::PlanetCount;++P)
                for(int32 F=0;F<6;++F)Faces.Add(GeneratePatch(System,PatchKey(P,F,0,0,0)));
            return Faces;
        });
    }
    if(ArrivalFaces.IsValid()&&ArrivalFaces.IsReady())ReadyFaces=ArrivalFaces.Consume();
    // The scene proxy needs to be live for the render thread to upload it.
    // Exclude it per view instead of rebuilding every proxy on the jump frame.
    for(int32 Batch=0;Batch<2&&!ReadyFaces.IsEmpty();++Batch)
    {
        auto Face=ReadyFaces.Pop(EAllowShrinking::No);
        const uint64 Key=Face.Key;
        auto& Chunk=StagedRoots.Add(Key);
        CreatePatch(Chunk,MoveTemp(Face),false,System,BuiltRevision+1,StagedMaterials[PatchPlanet(Key)]);
        Chunk.bVisible=true;
        Chunk.Terrain->bVisibleInRealTimeSkyCaptures=false;
        Chunk.Terrain->SetVisibility(true);
        for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
            if(auto* PC=It->Get();PC&&PC->IsLocalController())PC->HiddenPrimitiveComponents.Add(Chunk.Terrain.Get());
    }
    RetireSurface();
    MaxStageMs=FMath::Max(MaxStageMs,1000.*(FPlatformTime::Seconds()-Start));
}

void AVoyagerWorld::RetireSurface()
{
    const double Start=FPlatformTime::Seconds();
    // Keep the distant silhouettes. Bounded removal of a co-op partner's
    // collision and resources avoids one very large physics scene edit.
    for(int32 N=0;N<24 && FPlatformTime::Seconds()-Start<.0015;++N)
    {
        if(!DepartingDetails.IsEmpty())RemoveDetailCell(DepartingDetails.Pop(EAllowShrinking::No));
        else if(!DepartingPatches.IsEmpty())
        {
            const uint64 Key=DepartingPatches.Pop(EAllowShrinking::No);
            if(PatchLevel(Key)>0)RemovePatch(Key);
            else if(auto* Chunk=Chunks.Find(Key);Chunk&&!Chunk->bVisible)
            {
                Chunk->Terrain->SetVisibility(true);
                Chunk->bVisible=true;
            }
        }
        else break;
    }
    LastRetireMs=FMath::Max(LastRetireMs,1000.*(FPlatformTime::Seconds()-Start));
}

void AVoyagerWorld::ReleaseStagedOrbit()
{
    for(auto& Pair:StagedRoots)Dispose(this,Pair.Value.Components);
    StagedRoots.Reset();StagedMaterials.Reset();ReadyFaces.Reset();
    DepartingPatches.Reset();DepartingDetails.Reset();
    ArrivalFaces=TFuture<TArray<FVoyagerPatchMesh>>();
    ArrivalSystem=INDEX_NONE;
}

void AVoyagerWorld::ReportTerrainCosts()
{
    const double Now = FPlatformTime::Seconds();
    if (Now - TerrainCosts.Started >= 1.0)
    {
        if (TerrainCosts.Installs > 0 || TerrainCosts.Toggles > 0)
            UE_LOG(LogTemp, Display, TEXT("VOYAGER TERRAIN COST installs=%d install_ms_total=%.3f install_ms_max=%.3f max_tris=%d visibility_passes=%d visibility_ms_total=%.3f visibility_ms_max=%.3f toggles=%d resident=%d"),
                TerrainCosts.Installs, TerrainCosts.InstallMs, TerrainCosts.MaxInstallMs, TerrainCosts.MaxTriangles, TerrainCosts.VisibilityPasses,
                TerrainCosts.VisibilityMs, TerrainCosts.MaxVisibilityMs, TerrainCosts.Toggles, Chunks.Num());
        TerrainCosts = FTerrainCostWindow();
        TerrainCosts.Started = Now;
    }
}
void AVoyagerWorld::GatherViews()
{
    Views.Reset();
    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
    {
        const APlayerController* PC = It->Get();
        if (!PC || (!HasAuthority() && !PC->IsLocalController())) continue;
        if (const APawn* Pawn = PC->GetPawn()) Views.Add(Pawn->GetActorLocation());
    }
    if (Views.IsEmpty())
    {
        const AVoyagerState* State = GetWorld()->GetGameState<AVoyagerState>();
        const int32 P = State ? FMath::Clamp(State->PlanetIndex, 0, 4) : 0;
        Views.Add(Voyager::SurfacePoint(FMath::Max(1, BuiltSystem), P, FVector::UpVector, 180.0));
    }
}
void AVoyagerWorld::BuildGroundMaterials(int32 System,TArray<TObjectPtr<UMaterialInstanceDynamic>>& Materials)
{
    UMaterialInterface* Surface = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Nature/Materials/M_NatureTerrain.M_NatureTerrain"));
    if(!Surface)Surface=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_VoyagerTerrain.M_VoyagerTerrain"));
    for (int32 P = 0; P < Voyager::PlanetCount; ++P)
    {
        const FLinearColor Tint = Voyager::BiomeColor(Voyager::Biome(System, P));
        UMaterialInstanceDynamic* Material = Surface ? UMaterialInstanceDynamic::Create(Surface, this) : RiftVisual::Material(this, Tint * .72f);
        const FVector Center = Voyager::PlanetCenter(System, P);
        const uint32 Seed = uint32(Voyager::PlanetSeed(System, P));
        Material->SetVectorParameterValue(TEXT("Tint"), Tint * .67f);
        Material->SetVectorParameterValue(TEXT("LandTint"), Tint * 1.28f);
        Material->SetVectorParameterValue(TEXT("PlanetCenter"), FLinearColor(float(Center.X), float(Center.Y), float(Center.Z), 1.f));
        Material->SetScalarParameterValue(TEXT("PlanetRadius"), float(Voyager::PlanetRadius(System, P)));
        Material->SetScalarParameterValue(TEXT("Family"),float(Voyager::Biome(System,P)));
        Material->SetScalarParameterValue(TEXT("HasSea"),Voyager::HasOcean(System,P)?1.f:0.f);
        Material->SetVectorParameterValue(TEXT("VentDirection"),FLinearColor(Voyager::SummitDirection(System,P)));
        static const float SnowCoverage[]={0.f,0.f,.72f,0.f,.025f};
        Material->SetScalarParameterValue(TEXT("SnowCoverage"),SnowCoverage[Voyager::Biome(System,P)]);
        static const FLinearColor FarLand[]={FLinearColor(.045f,.095f,.025f),FLinearColor(.24f,.15f,.07f),
            FLinearColor(.38f,.45f,.5f),FLinearColor(.07f,.045f,.035f),FLinearColor(.10f,.13f,.09f)};
        Material->SetVectorParameterValue(TEXT("FarLandTint"),FarLand[Voyager::Biome(System,P)]);
        Material->SetVectorParameterValue(TEXT("SeedOffset"), FLinearColor(float(Seed % 997) * .117f, float(Voyager::Hash(Seed) % 991) * .131f, float(Voyager::Hash(Seed + 37) % 983) * .109f));
        if(Voyager::IsCityPlanet(System,P))
        {
            Material->SetScalarParameterValue(TEXT("SnowCoverage"),.16f);
            Material->SetVectorParameterValue(TEXT("FarLandTint"),FLinearColor(.09f,.16f,.13f));
            Material->SetVectorParameterValue(TEXT("SnowTint"),FLinearColor(.47f,.56f,.60f));
        }
        Materials.Add(Material);
    }
}
void AVoyagerWorld::RebuildNow()
{
    const AVoyagerState* State = GetWorld()->GetGameState<AVoyagerState>();
    if (!State || (BuiltSystem == State->SystemSeed && BuiltRevision == State->Revision)) return;
    const double Started=FPlatformTime::Seconds();
    const bool OrbitalArrival=BuiltSystem!=INDEX_NONE&&BuiltSystem!=State->SystemSeed&&State->Mode==1;
    const bool ReverseArrival=OrbitalArrival&&VoyagerCosmos::Source(BuiltSystem)==State->SystemSeed;
    const bool ReuseSky=BuiltSystem!=INDEX_NONE;
    ClearScene(ReuseSky);
    const double Cleared=FPlatformTime::Seconds();
    BuiltSystem = State->SystemSeed;
    BuiltRevision = State->Revision;
    if(OrbitalArrival)
    {
        // Clients may still have their old surface pawn for one replication
        // frame. Do not build collision for its position in another system.
        Views.Reset();
        Views.Add(ReverseArrival?VoyagerCosmos::SurveyPoint(BuiltSystem):
            Voyager::SurfacePoint(BuiltSystem,State->PlanetIndex,FVector::UpVector,Voyager::AtmosphereHeight*1.5));
    }
    else GatherViews();
    ArrivalGrace=OrbitalArrival?.16f:0.f;
    const bool Prepared=OrbitalArrival&&ArrivalSystem==BuiltSystem&&StagedMaterials.Num()==Voyager::PlanetCount;
    const int32 Staged=Prepared?StagedRoots.Num():0;
    if(Prepared)
    {
        GroundMaterials=MoveTemp(StagedMaterials);
        Chunks=MoveTemp(StagedRoots);
        for(auto& Pair:Chunks)
        {
            auto* Mesh=Pair.Value.Terrain.Get();
            for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
                if(auto* PC=It->Get();PC&&PC->IsLocalController())PC->HiddenPrimitiveComponents.RemoveSingleSwap(Mesh);
        }
        // A slow client can have CPU faces left when the server changes seed.
        if(ArrivalFaces.IsValid()&&ArrivalFaces.IsReady())ReadyFaces=ArrivalFaces.Consume();
        for(auto& Face:ReadyFaces)InstallPatch(MoveTemp(Face));
    }
    else BuildGroundMaterials(BuiltSystem,GroundMaterials);
    ReleaseStagedOrbit();
    const double Activated=FPlatformTime::Seconds();
    if(!ReuseSky)BuildLighting();
    BuildBackdrop();
    const double SkyReady=FPlatformTime::Seconds();
    EvaluateLOD();
    // Startup still needs all nearby collision. A space arrival only needs
    // complete planetary silhouettes, then normal bounded LOD streaming.
    for(uint64 K:DesiredOrder)
    {
        if(OrbitalArrival&&PatchLevel(K)!=0)break;
        if(!Chunks.Contains(K))InstallPatch(GeneratePatch(BuiltSystem,K));
    }
    UpdatePatchVisibility();
    BuildLandmarks();
    StreamDetails(!OrbitalArrival);
    UpdateAtmosphere(OrbitalArrival);
    if(OrbitalArrival)
        UE_LOG(LogTemp,Display,TEXT("VOYAGER ORBIT BUILD system=%d roots=%d staged=%d elapsed_ms=%.2f clear_ms=%.2f activate_ms=%.2f sky_ms=%.2f stage_peak_ms=%.2f retire_peak_ms=%.2f"),
            BuiltSystem,Chunks.Num(),Staged,(FPlatformTime::Seconds()-Started)*1000.,(Cleared-Started)*1000.,
            (Activated-Cleared)*1000.,(SkyReady-Activated)*1000.,MaxStageMs,LastRetireMs);
    LODCountdown = .24f;
    DetailCountdown = .16f;
}
void AVoyagerWorld::ClearScene(bool bKeepSky)
{
    CookPending.Reset();
    ResetExcavationPresenter();
    PendingMeshes.Empty(); // Jobs own only value data; abandoning a result is safe.
    TArray<uint64> Keys;
    Chunks.GetKeys(Keys);
    for (uint64 K : Keys) RemovePatch(K);
    DetailCells.GetKeys(Keys);
    for (uint64 K : Keys) RemoveDetailCell(K);
    Dispose(this,LandmarkComponents);
    Landmarks.Reset();
    GroundMaterials.Reset();
    if(!bKeepSky)
    {
        Dispose(this,SceneComponents);
        Ash=nullptr;Cinders=nullptr;
        Atmosphere=nullptr;Skylight=nullptr;Clouds=nullptr;CloudMaterial=nullptr;
        DeepSky=nullptr;DeepSkyMaterial=nullptr;Ambient=nullptr;SunLight=nullptr;
        AtmosphereShells.Reset();CloudShells.Reset();SeaPool.Reset();OceanShells.Reset();
    }
    Enclosure=0;
    UndergroundSunOcclusion = NextUndergroundSunProbe = 0; bUndergroundSunBlocked = false;
    DesiredNodes.Empty(); DesiredOrder.Empty();
    HarvestedResources.Empty(); HarvestedOrder.Empty();
    AtmospherePlanet = INDEX_NONE;
}
float AVoyagerWorld::HeightAt(float X, float Y, int32 Seed)
{
    // Compatibility for old prototype callers. New movement uses Voyager::SurfaceAltitude.
    const FVector2D P(X / 7200.f + float(uint32(Seed) % 17003u) * .113f,
        Y / 7200.f + float(Voyager::Hash(uint32(Seed)) % 19001u) * .127f);
    return FMath::PerlinNoise2D(P) * 940.f;
}
void AVoyagerWorld::EvaluateLOD()
{
    struct FCandidate { uint64 K; double Score; };
    TArray<FCandidate> Leaves;
    TMap<uint64,double> Distances;
    Distances.Reserve(TargetPatchNodes*FMath::Clamp(Views.Num(),1,4));
    DesiredNodes.Reset();
    auto Score = [this,&Distances](uint64 K)
    {
        if (PatchLevel(K) >= MaxPatchLevel) return 0.0;
        if (PatchLevel(K) == ColumnLevel() && ForcedColumns.Contains(K)) return 0.0;
        const double Distance=PatchDistance(BuiltSystem,K,Views);
        Distances.Add(K,Distance);
        return PatchWidth(BuiltSystem, K) / FMath::Max(80.0, Distance);
    };
    for (int32 P = 0; P < Voyager::PlanetCount; ++P)
        for (int32 F = 0; F < 6; ++F)
        {
            const uint64 K = PatchKey(P, F, 0, 0, 0);
            DesiredNodes.Add(K); Leaves.Add({K, Score(K)});
        }
    const int32 NodeBudget = TargetPatchNodes * FMath::Clamp(Views.Num(), 1, 4);
    while (DesiredNodes.Num() + 4 <= NodeBudget)
    {
        int32 Best = INDEX_NONE; double BestScore = .85;
        for (int32 I = 0; I < Leaves.Num(); ++I)
            if (Leaves[I].Score > BestScore) { Best = I; BestScore = Leaves[I].Score; }
        if (Best == INDEX_NONE) break;
        const uint64 K = Leaves[Best].K;
        Leaves.RemoveAtSwap(Best);
        for (int32 I = 0; I < 4; ++I)
        {
            const uint64 C = Child(K, I);
            DesiredNodes.Add(C); Leaves.Add({C, Score(C)});
        }
    }
    InjectForcedNodes();
    DesiredOrder = DesiredNodes.Array();
    // Only terminal leaves and injected excavation branches lack a score.
    for (uint64 K : DesiredOrder)
        if(!Distances.Contains(K))Distances.Add(K, PatchDistance(BuiltSystem, K, Views));
    const bool InOrbit=!Views.IsEmpty()&&!Views.ContainsByPredicate([this](const FVector& Eye)
    {
        return Voyager::SurfaceAltitude(BuiltSystem,Voyager::NearestPlanet(BuiltSystem,Eye),Eye)<Voyager::AtmosphereHeight;
    });
    DesiredOrder.Sort([&Distances,InOrbit](uint64 A, uint64 B)
    {
        const int32 LA = PatchLevel(A), LB = PatchLevel(B);
        if (LA == 0 || LB == 0) return LA == LB ? A < B : LA < LB;
        // In orbit, finish each quartet before building grandchildren.
        // Near-first order could reveal an entire hidden subtree in one
        // render frame. A surface observer still needs nearest-first collision.
        if(InOrbit)
        {
            if(LA!=LB)return LA<LB;
            const uint64 PA=Parent(A),PB=Parent(B);
            if(PA==PB)return A<B;
            const double DA=Distances.FindChecked(PA),DB=Distances.FindChecked(PB);
            return DA==DB?PA<PB:DA<DB;
        }
        // Near branches win; an ancestor is always generated before its descendants.
        const double DA = Distances.FindChecked(A), DB = Distances.FindChecked(B);
        if (DA != DB) return DA < DB;
        return LA == LB ? A < B : LA < LB;
    });
    TArray<uint64> Existing;
    Chunks.GetKeys(Existing);
    for (uint64 K : Existing) if (!DesiredNodes.Contains(K)) RemovePatch(K);
    UpdatePatchVisibility();
}
bool AVoyagerWorld::InstallPatch(FVoyagerPatchMesh&& Mesh, bool bAsyncCook)
{
    if (Chunks.Contains(Mesh.Key)) return false;
    if (Chunks.Num() >= MaxResidentPatches)
    {
        const double Now = FPlatformTime::Seconds();
        if (ForcedNodes.Contains(Mesh.Key) && Now - LastForcedLog >= 1.0)
        {
            LastForcedLog = Now;
            UE_LOG(LogTemp, Warning, TEXT("VOYAGER EXCAVATION FORCED_BUDGET_EXHAUSTED resident=%d forced=%d"), Chunks.Num(), ForcedNodes.Num());
        }
        return false;
    }
    FVoyagerTerrainChunk& Chunk=Chunks.Add(Mesh.Key);
    CreatePatch(Chunk,MoveTemp(Mesh),bAsyncCook,BuiltSystem,BuiltRevision,GroundMaterials[PatchPlanet(Mesh.Key)]);
    return true;
}
void AVoyagerWorld::CreatePatch(FVoyagerTerrainChunk& Chunk,FVoyagerPatchMesh&& Mesh,bool bAsyncCook,
    int32 System,int32 Revision,UMaterialInstanceDynamic* Material)
{
    Chunk.Origin = Mesh.Origin;
    Chunk.bCollision = Mesh.bCollision;
    Chunk.bVisible = false;
    const FString Name = FString::Printf(TEXT("SpherePatch_%llu_%d"), Mesh.Key, Revision);
    auto* Terrain = Component<UProceduralMeshComponent>(this, Name, Chunk.Components);
    Chunk.Terrain = Terrain;
    Terrain->SetRelativeLocation(Mesh.Origin);
    // Carry only the fractional 4m tile origin into the shader. Near vertices
    // remain precise even when their planet is thousands of kilometres away.
    const FVector TextureOrigin=(Mesh.Origin-Voyager::PlanetCenter(System,PatchPlanet(Mesh.Key)))/400.0;
    Terrain->SetCustomPrimitiveDataVector3(0,FVector(TextureOrigin.X-FMath::FloorToDouble(TextureOrigin.X),
        TextureOrigin.Y-FMath::FloorToDouble(TextureOrigin.Y),TextureOrigin.Z-FMath::FloorToDouble(TextureOrigin.Z)));
    Terrain->SetCollisionProfileName(TEXT("BlockAll"));
    Terrain->SetCollisionObjectType(ECC_WorldStatic);
    Terrain->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Terrain->SetCanEverAffectNavigation(false);
    Terrain->bUseComplexAsSimpleCollision = true;
    Terrain->bUseAsyncCooking = bAsyncCook;
    Terrain->SetMobility(EComponentMobility::Static);
    Terrain->SetMaterial(0, Material);
    Terrain->SetVisibility(false);
    Terrain->RegisterComponent();
    TArray<FLinearColor> Colors;
    TArray<FProcMeshTangent> Tangents;
    // Startup needs solid ground immediately. During play the parent remains
    // visible and collidable until all four children pass IsPatchReady.
    if (bAsyncCook && Mesh.bCollision)
    {
        Chunk.SetupBeforeUpload = Terrain->ProcMeshBodySetup;
        Chunk.bCookPending = true;
        Chunk.CookStarted = FPlatformTime::Seconds();
        CookPending.Add(Mesh.Key);
    }
    const double Started = FPlatformTime::Seconds();
    Terrain->CreateMeshSection_LinearColor(0, Mesh.Vertices, Mesh.Indices, Mesh.Normals, Mesh.UVs, Colors, Tangents, Mesh.bCollision);
    const double Ms = (FPlatformTime::Seconds() - Started) * 1000.0;
    ++TerrainCosts.Installs; TerrainCosts.InstallMs += Ms; TerrainCosts.MaxInstallMs = FMath::Max(TerrainCosts.MaxInstallMs, Ms);
    TerrainCosts.MaxTriangles = FMath::Max(TerrainCosts.MaxTriangles, Mesh.Indices.Num() / 3);
    if (bAsyncCook && ForcedNodes.Contains(Mesh.Key)) { ++ForcedInstalls; ForcedInstallMaxMs = FMath::Max(ForcedInstallMaxMs, Ms); }
}
bool AVoyagerWorld::IsPatchReady(const FVoyagerTerrainChunk& Chunk) const
{
    if (!Chunk.bCookPending || !Chunk.bCollision) return true;
    const UBodySetup* Setup = Chunk.Terrain ? Chunk.Terrain->ProcMeshBodySetup.Get() : nullptr;
    return Setup && Setup != Chunk.SetupBeforeUpload.Get() && Setup->bCreatedPhysicsMeshes && Setup->TriMeshGeometries.Num() > 0;
}
void AVoyagerWorld::PollCooks()
{
    if (CookPending.IsEmpty()) return;
    bool bAnyReady = false;
    const double Now = FPlatformTime::Seconds();
    bool bRetried = false;
    for (auto It = CookPending.CreateIterator(); It; ++It)
    {
        FVoyagerTerrainChunk* Chunk = Chunks.Find(*It);
        if (!Chunk) { It.RemoveCurrent(); continue; }
        if (!IsPatchReady(*Chunk))
        {
            // UE drops a failed asynchronous cook without replacing the setup.
            // Never let one bad tile monopolise a slot. Rebuild from the same
            // section once, on at most one tile per frame. This invalidates any
            // older async callback. Terrain has no simple convex collision.
            constexpr double CookTimeoutSeconds = 5.;
            if (bRetried || Now - Chunk->CookStarted < CookTimeoutSeconds) continue;
            bRetried = true;
            UE_LOG(LogTemp, Warning, TEXT("VOYAGER TERRAIN retry collision system=%d key=%llu"), BuiltSystem, *It);
            auto* Terrain = Chunk->Terrain.Get();
            if (IsValid(Terrain))
            {
                Terrain->bUseAsyncCooking = false;
                Terrain->ClearCollisionConvexMeshes();
                Chunk->SetupBeforeUpload.Reset();
            }
            if (!IsPatchReady(*Chunk))
            {
                // Keep the parent active. A future visit can regenerate the tile.
                UE_LOG(LogTemp, Error, TEXT("VOYAGER TERRAIN collision failed system=%d key=%llu"), BuiltSystem, *It);
                It.RemoveCurrent();
                continue;
            }
        }
        Chunk->bCookPending = false; It.RemoveCurrent(); bAnyReady = true;
    }
    if (bAnyReady) UpdatePatchVisibility();
}
void AVoyagerWorld::SetForcedColumns(const TSet<uint64>& Columns)
{
    ExternalForcedColumns = Columns;
    ForcedColumns = ExternalForcedColumns.Union(PresenterForcedColumns);
    LODCountdown = 0.f;
}
void AVoyagerWorld::SetPresenterForcedColumns(const TSet<uint64>& Columns)
{
    PresenterForcedColumns = Columns;
    ForcedColumns = ExternalForcedColumns.Union(PresenterForcedColumns);
    LODCountdown = 0.f;
}
uint64 AVoyagerWorld::ColumnKeyOf(int32 Planet, const FVector& Direction, int32 Level)
{
    const int32 Face = VoyagerExcavation::DominantFace(Direction);
    double U = 0, V = 0;
    if (!FaceUV(Direction, Face, U, V)) return 0;
    const int32 N = 1 << Level;
    const int32 X = FMath::Clamp(int32(FMath::Floor((U + 1.0) * .5 * N)), 0, N - 1);
    const int32 Y = FMath::Clamp(int32(FMath::Floor((V + 1.0) * .5 * N)), 0, N - 1);
    return PatchKey(Planet, Face, Level, X, Y);
}
bool AVoyagerWorld::IsColumnChainReady(uint64 ColumnKey) const
{
    // The whole pinned chain: at every level the four children of the ancestor above, since the
    // quadtree shows a leaf only when all four siblings under its parent are installed and cooked.
    for (uint64 K = ColumnKey; PatchLevel(K) > 0; K = Parent(K))
        for (int32 I = 0; I < 4; ++I)
        {
            const FVoyagerTerrainChunk* Chunk = Chunks.Find(Child(Parent(K), I));
            if (!Chunk || !IsPatchReady(*Chunk)) return false;
        }
    // Cook completion alone is insufficient: a deferred LOD pass may still display
    // an ancestor over this column. Wait for that cover to retire before opening a hole.
    for(uint64 K=Parent(ColumnKey);;K=Parent(K))
    {
        const auto* Cover=Chunks.Find(K);
        if(!Cover||Cover->bVisible)return false;
        if(PatchLevel(K)==0)break;
    }
    const FVoyagerTerrainChunk* Root = Chunks.Find(PatchKey(PatchPlanet(ColumnKey), PatchFace(ColumnKey), 0, 0, 0));
    return Root && IsPatchReady(*Root);
}
int32 AVoyagerWorld::VisibleUncookedPatchCount() const
{
    int32 Count = 0;
    for (const auto& Entry : Chunks) if (Entry.Value.bVisible && Entry.Value.bCookPending && !IsPatchReady(Entry.Value)) ++Count;
    return Count;
}
void AVoyagerWorld::InjectForcedNodes()
{
    // Every forced column pins its chain: at each level the four children of its ancestor, so the
    // quadtree stays a tree. Nearest columns first until the forced allowance is spent; the rest
    // are dropped this pass and stay lids.
    ForcedNodes.Reset();
    if (ForcedColumns.IsEmpty()) return;
    TArray<uint64> Columns = ForcedColumns.Array();
    TMap<uint64, double> Distances;
    for (uint64 K : Columns) Distances.Add(K, PatchDistance(BuiltSystem, K, Views));
    Columns.Sort([&Distances](uint64 A, uint64 B) { const double DA = Distances[A], DB = Distances[B]; return DA != DB ? DA < DB : A < B; });
    int32 Dropped = 0;
    for (uint64 Column : Columns)
    {
        if (PatchLevel(Column) != ColumnLevel()) continue;
        TArray<uint64> Chain;
        for (uint64 K = Column; PatchLevel(K) > 0; K = Parent(K))
            for (int32 I = 0; I < 4; ++I) Chain.Add(Child(Parent(K), I));
        int32 Fresh = 0;
        for (uint64 K : Chain) if (!ForcedNodes.Contains(K)) ++Fresh;
        if (ForcedNodes.Num() + Fresh > MaxForcedPatchNodes) { ++Dropped; continue; }
        for (uint64 K : Chain) { ForcedNodes.Add(K); DesiredNodes.Add(K); }
    }
    if (Dropped > 0)
    {
        DroppedForcedColumns += Dropped;
        const double Now = FPlatformTime::Seconds();
        if (Now - LastForcedLog >= 1.0)
        {
            LastForcedLog = Now;
            UE_LOG(LogTemp, Warning, TEXT("VOYAGER EXCAVATION FORCED_BUDGET_EXHAUSTED dropped_columns=%d forced_nodes=%d"), Dropped, ForcedNodes.Num());
        }
    }
}
void AVoyagerWorld::RemovePatch(uint64 K)
{
    if (FVoyagerTerrainChunk* Chunk = Chunks.Find(K)) Dispose(this, Chunk->Components);
    Chunks.Remove(K);
    CookPending.Remove(K);
}
void AVoyagerWorld::StreamPatches()
{
    PollCooks();
    if (bVisibilityDeferred) UpdatePatchVisibility();          // the rest of a budgeted pass
    int32 Installed = 0;
    double InstalledMs = 0;
    // Install oldest-ready first. Replenishing the tail every frame must
    // never starve a ready sibling, which holds up a complete LOD swap.
    for (int32 I = 0; I < PendingMeshes.Num();)
    {
        auto& Job = *PendingMeshes[I];
        if (!Job.Future.IsReady()) { ++I; continue; }
        const uint64 Key = Job.Key;
        if (!DesiredNodes.Contains(Key))
        {
            PendingMeshes.RemoveAt(I,1,EAllowShrinking::No);
            continue;
        }
        const bool Collision = Job.Future.Get().bCollision;
        if (Collision && CookPending.Num() >= MaxInFlightCooks) { ++I; continue; }

        // Ordinary near-field meshes used to cook four trimeshes synchronously
        // on a descent frame. Reuse the existing bounded excavation cook queue
        // and charge every upload against the same game-thread time allowance.
        const double Started = FPlatformTime::Seconds();
        FVoyagerPatchMesh Result = Job.Future.Consume();
        PendingMeshes.RemoveAt(I,1,EAllowShrinking::No);
        InstallPatch(MoveTemp(Result),Collision || ForcedNodes.Contains(Key));
        InstalledMs += (FPlatformTime::Seconds() - Started) * 1000.0;
        if (++Installed >= MaxMeshJobs || InstalledMs >= InstallBudgetMs) break;
    }
    if (Installed > 0) UpdatePatchVisibility();
    for (uint64 K : DesiredOrder)
    {
        if (PendingMeshes.Num() >= MaxMeshJobs || Chunks.Num() + PendingMeshes.Num() >= MaxResidentPatches) break;
        if (Chunks.Contains(K) || (PatchLevel(K) > 0 && !Chunks.Contains(Parent(K)))) continue;
        bool bPending = false;
        for (const auto& Job : PendingMeshes) if (Job->Key == K) { bPending = true; break; }
        if (bPending) continue;
        auto Job = MakeUnique<FVoyagerPatchJob>();
        Job->Key = K;
        const int32 System = BuiltSystem;
        Job->Future = Async(EAsyncExecution::ThreadPool, [System, K]() { return GeneratePatch(System, K); });
        PendingMeshes.Add(MoveTemp(Job));
    }
}
void AVoyagerWorld::ShowBranch(uint64 K, bool bParentVisible)
{
    FVoyagerTerrainChunk* Chunk = Chunks.Find(K);
    if (!Chunk || !Chunk->Terrain) return;
    if (PatchLevel(K) == ColumnLevel() && IsColumnPresented(K))
    {
        if (Chunk->bVisible)
        {
            if (VisibilityToggles + 5 > VisibilityToggleBudget) { bVisibilityDeferred = true; return; }
            ++TerrainCosts.Toggles; ++VisibilityToggles; Chunk->bVisible = false;
            Chunk->Terrain->SetVisibility(false); Chunk->Terrain->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        }
        for (int32 I = 0; I < 4; ++I) ShowBranch(Child(K, I), false);
        return;
    }
    bool bChildrenReady = PatchLevel(K) < MaxPatchLevel;
    for (int32 I = 0; I < 4 && bChildrenReady; ++I)
    {
        const FVoyagerTerrainChunk* ChildChunk = Chunks.Find(Child(K, I));
        bChildrenReady = DesiredNodes.Contains(Child(K, I)) && ChildChunk && IsPatchReady(*ChildChunk);
    }
    const bool bShow = bParentVisible && !bChildrenReady;
    if (bShow != Chunk->bVisible)
    {
        // A swap is this patch and its four children together; it waits whole when the pass is spent.
        if (VisibilityToggles + 5 > VisibilityToggleBudget) { bVisibilityDeferred = true; return; }
        ++TerrainCosts.Toggles; ++VisibilityToggles;
        Chunk->bVisible = bShow;
        Chunk->Terrain->SetVisibility(bShow);
        Chunk->Terrain->SetCollisionEnabled(bShow && Chunk->bCollision ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
    }
    if (PatchLevel(K) < MaxPatchLevel)
        for (int32 I = 0; I < 4; ++I) ShowBranch(Child(K, I), bParentVisible && bChildrenReady);
}
void AVoyagerWorld::UpdatePatchVisibility()
{
    // Showing a collision patch creates its trimesh body here, synchronously.
    const double Started = FPlatformTime::Seconds();
    VisibilityToggles = 0; bVisibilityDeferred = false;
    for (int32 P = 0; P < Voyager::PlanetCount; ++P)
        for (int32 F = 0; F < 6; ++F) ShowBranch(PatchKey(P, F, 0, 0, 0), true);
    const double Ms = (FPlatformTime::Seconds() - Started) * 1000.0;
    ++TerrainCosts.VisibilityPasses; TerrainCosts.VisibilityMs += Ms; TerrainCosts.MaxVisibilityMs = FMath::Max(TerrainCosts.MaxVisibilityMs, Ms);
}

void AVoyagerWorld::BuildLighting()
{
    if (GetNetMode() == NM_DedicatedServer) return;
    auto* Sun = Component<UDirectionalLightComponent>(this, TEXT("VoyagerSun"), SceneComponents);
    Sun->SetMobility(EComponentMobility::Movable);
    Sun->SetRelativeRotation(FRotator(-32.f, -47.f, 0.f));
    Sun->SetLightColor(FLinearColor(1.f, .965f, .91f));
    Sun->SetIntensity(9.f); SunLight = Sun;
    Sun->SetCastShadows(true);
    Sun->SetAtmosphereSunLight(true);
    Sun->SetAtmosphereSunLightIndex(0);
    Sun->SetForwardShadingPriority(1);
    Sun->DynamicShadowDistanceMovableLight = 65000.f;
    Sun->DynamicShadowCascades = 4;
    Sun->bUseRayTracedDistanceFieldShadows = false;
    Sun->bPerPixelAtmosphereTransmittance = true;
    Sun->bCastCloudShadows = true;
    Sun->CloudShadowExtent = 35.f;
    Sun->CloudShadowStrength = .42f;
    Sun->LightSourceAngle = .5357f;
    Sun->ContactShadowLength = .03f;
    Sun->RegisterComponent();
    auto* Fill = Component<UDirectionalLightComponent>(this, TEXT("StellarAmbient"), SceneComponents);
    Fill->SetMobility(EComponentMobility::Movable);
    Fill->SetRelativeRotation(FRotator(-50.f, 138.f, 0.f));
    Fill->SetLightColor(FLinearColor(.37f, .54f, .82f));
    Fill->SetIntensity(.12f);
    Ambient = Fill;
    Fill->SetCastShadows(false);
    Fill->SetAtmosphereSunLight(false);
    Fill->SetForwardShadingPriority(0);
    Fill->RegisterComponent();
    Atmosphere = Component<USkyAtmosphereComponent>(this, TEXT("PhysicalPlanetAtmosphere"), SceneComponents);
    Atmosphere->SetMobility(EComponentMobility::Movable);
    Atmosphere->TransformMode = ESkyAtmosphereTransformMode::PlanetCenterAtComponentTransform;
    Atmosphere->SetAtmosphereHeight(float(Voyager::AtmosphereHeight / Voyager::CentimetersPerKm));
    Atmosphere->SetRayleighExponentialDistribution(4.8f);
    Atmosphere->SetMieExponentialDistribution(1.2f);
    // These are extinction coefficients per kilometer, not unit multipliers.
    // Earth-like optical depth keeps daylight blue and distant terrain visible.
    Atmosphere->SetRayleighScatteringScale(.0331f);
    Atmosphere->SetMieScatteringScale(.003996f);
    Atmosphere->SetMieAbsorptionScale(.000444f);
    Atmosphere->MultiScatteringFactor = 1.f;
    Atmosphere->TraceSampleCountScale = 2.f;
    Atmosphere->RegisterComponent();
    if(auto* CloudBase=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Cosmos/MI_CosmosWeather.MI_CosmosWeather")))
    {
        Clouds=Component<UVolumetricCloudComponent>(this,TEXT("PlanetaryWeather"),SceneComponents);
        Clouds->SetMobility(EComponentMobility::Movable);
        CloudMaterial=UMaterialInstanceDynamic::Create(CloudBase,this);
        Clouds->SetMaterial(CloudMaterial);
        // The atmosphere floor is 3km beneath nominal terrain, so clouds start 2.2km above it.
        Clouds->SetLayerBottomAltitude(5.2f);Clouds->SetLayerHeight(3.2f);
        Clouds->SetTracingStartMaxDistance(20000.f);Clouds->SetTracingMaxDistance(220.f);
        Clouds->SetViewSampleCountScale(1.5f);Clouds->SetShadowViewSampleCountScale(.6f);
        Clouds->SetShadowTracingDistance(8.f);Clouds->SetReflectionViewSampleCountScale(.2f);
        Clouds->SetSkyLightCloudBottomOcclusion(.25f);
        Clouds->SetVisibleInRealTimeSkyCaptures(true);
        Clouds->SetbUsePerSampleAtmosphericLightTransmittance(true);
        Clouds->RegisterComponent();
        // Register resolves the component's soft material reference; rebind the
        // transient runtime instance afterwards so its lifetime is explicit.
        Clouds->SetMaterial(CloudMaterial);
        UE_LOG(LogTemp,Display,TEXT("VOYAGER CLOUD BIND material=%s expected=%s visible=%d"),
            *GetNameSafe(Clouds->GetMaterial()),*GetNameSafe(CloudMaterial),Clouds->IsVisible());
    }
    Skylight = Component<USkyLightComponent>(this, TEXT("PlanetSkylight"), SceneComponents);
    Skylight->SetMobility(EComponentMobility::Movable);
    Skylight->SetIntensity(1.f);
    Skylight->bRealTimeCapture = true;
    Skylight->RegisterComponent();
    auto* Post = Component<UPostProcessComponent>(this, TEXT("VoyagerExposure"), SceneComponents);
    Post->bUnbound = true;
    Post->Settings.bOverride_AutoExposureMethod = true;
    Post->Settings.AutoExposureMethod = EAutoExposureMethod::AEM_Histogram;
    Post->Settings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
    Post->Settings.AutoExposureApplyPhysicalCameraExposure = false;
    Post->Settings.bOverride_AutoExposureBias = true;
    Post->Settings.AutoExposureBias = -.15f;
    // A restrained four-stop adaptation range keeps interiors readable without
    // turning the night side into daylight. These are luminance, not EV100 units.
    Post->Settings.bOverride_AutoExposureMinBrightness = true;
    Post->Settings.AutoExposureMinBrightness = .08f;
    Post->Settings.bOverride_AutoExposureMaxBrightness = true;
    Post->Settings.AutoExposureMaxBrightness = 1.25f;
    Post->Settings.bOverride_AutoExposureSpeedUp = true;
    Post->Settings.AutoExposureSpeedUp = 3.f;
    Post->Settings.bOverride_AutoExposureSpeedDown = true;
    Post->Settings.AutoExposureSpeedDown = 1.f;
    Post->Settings.bOverride_BloomIntensity = true;
    Post->Settings.BloomIntensity = .12f;
    Post->Settings.bOverride_VignetteIntensity = true;
    Post->Settings.VignetteIntensity = .16f;
    Post->Settings.bOverride_MotionBlurAmount = true;
    Post->Settings.MotionBlurAmount = 0.f;
    Post->Settings.bOverride_AmbientOcclusionIntensity = true;
    Post->Settings.AmbientOcclusionIntensity = .65f;
    Post->Settings.bOverride_AmbientOcclusionRadius = true;
    Post->Settings.AmbientOcclusionRadius = 120.f;
    Post->Settings.bOverride_AmbientOcclusionQuality = true;
    Post->Settings.AmbientOcclusionQuality = 75.f;
    Post->Settings.bOverride_ReflectionMethod = true;
    Post->Settings.ReflectionMethod = EReflectionMethod::ScreenSpace;
    Post->Settings.bOverride_ScreenSpaceReflectionQuality = true;
    Post->Settings.ScreenSpaceReflectionQuality = 65.f;
    Post->RegisterComponent();

    // A world has at most one nearby vent. Retain both batches across transits.
    auto* Dust=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Cosmos/M_CosmosDust.M_CosmosDust"));
    auto* Sphere=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    if(!Dust||!Sphere){UE_LOG(LogTemp,Warning,TEXT("Voyager vent visual assets unavailable"));return;}
    auto MakeBatch=[&](const TCHAR* Name,UMaterialInterface* Mat,int32 Count)
    {
        auto* Batch=Component<UInstancedStaticMeshComponent>(this,Name,SceneComponents);
        Batch->SetMobility(EComponentMobility::Movable);
        Batch->SetStaticMesh(Sphere);
        Batch->SetMaterial(0,Mat);
        Batch->SetForcedLodModel(2);
        Batch->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Batch->SetCanEverAffectNavigation(false);
        Batch->SetCastShadow(false);
        Batch->SetVisibility(false);
        for(int32 I=0;I<Count;++I)Batch->AddInstance(FTransform::Identity);
        Batch->RegisterComponent();
        return Batch;
    };
    auto* Haze=UMaterialInstanceDynamic::Create(Dust,this);
    Haze->SetScalarParameterValue(TEXT("DustOpacity"),.48f);
    Haze->SetVectorParameterValue(TEXT("DustTint"),FLinearColor(.109f,.091f,.081f));
    Ash=MakeBatch(TEXT("VolcanicAsh"),Haze,19);
    Cinders=MakeBatch(TEXT("VolcanicCinders"),RiftVisual::Material(this,FLinearColor(2.8f,.49f,.037f),true),32);
}

bool AVoyagerWorld::IsVentVisible() const
{
    return Ash&&Ash->IsVisible()&&Cinders&&Cinders->IsVisible();
}

void AVoyagerWorld::UpdateVent(int32 Planet,const FVector& Eye)
{
    if(!Ash||!Cinders)return;
    const FVector Up=Voyager::SummitDirection(BuiltSystem,Planet);
    const FVector Vent=Voyager::PlanetCenter(BuiltSystem,Planet)+Up*(Voyager::PlanetRadius(BuiltSystem,Planet)+122000.);
    const double Range=FVector::DistSquared(Eye,Vent);
    const bool Active=Voyager::Biome(BuiltSystem,Planet)==3&&Range<FMath::Square(1200000.);
    const bool Sparks=Active&&Range<FMath::Square(480000.);
    if(Ash->IsVisible()!=Active)Ash->SetVisibility(Active);
    if(Cinders->IsVisible()!=Sparks)Cinders->SetVisibility(Sparks);
    if(!Active)return;
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State)return;
    const double Time=State->GetServerWorldTimeSeconds();
    const FQuat Frame=FQuat::FindBetweenNormals(FVector::UpVector,Up);
    const double Fade=1.-FMath::SmoothStep(780000.,1200000.,FMath::Sqrt(Range));
    Ash->SetWorldLocationAndRotation(Vent,Frame);
    for(int32 I=0;I<Ash->GetInstanceCount();++I)
    {
        // The rising column widens and shears downwind as it cools.
        const double Phase=I*2.399963;
        const double Age=FMath::Frac(Time/53.+I*.618034);
        const double Size=(102.+190.*Age)*Fade*FMath::SmoothStep(0.,.13,Age)*(1.-FMath::SmoothStep(.71,1.,Age));
        const FVector At(51000.*Age*Age+6000.*FMath::Cos(Phase+Age*3.),
                         7600.*FMath::Sin(Phase+Age*3.),135000.*Age);
        Ash->UpdateInstanceTransform(I,FTransform(FQuat::Identity,At,FVector(Size*2.3,Size*1.8,Size*1.6)),
            false,I+1==Ash->GetInstanceCount(),true);
    }
    if(!Sparks)return;
    Cinders->SetWorldLocationAndRotation(Vent,Frame);
    const double LOD=1.-FMath::SmoothStep(290000.,480000.,FMath::Sqrt(Range));
    for(int32 I=0;I<Cinders->GetInstanceCount();++I)
    {
        // Ballistic spray in the local radial frame, presentation only.
        const double Phase=I*2.399963;
        const double Speed=5500.+3700.*FMath::Frac(I*.377);
        const double Period=Speed*2./981.;
        const double Age=FMath::Frac((Time+I*.57)/(Period+2.));
        const double T=FMath::Min(Age*(Period+2.),Period);
        const double Height=T*(Speed-490.5*T);
        const double Size=LOD*(2.+FMath::Frac(I*.276)*5.)*FMath::SmoothStep(0.,1800.,Height);
        const FVector At((3000.+610.*T)*FMath::Cos(Phase),(3000.+610.*T)*FMath::Sin(Phase),Height);
        Cinders->UpdateInstanceTransform(I,FTransform(FQuat::Identity,At,FVector(Size,Size,Size*1.42)),
            false,I+1==Cinders->GetInstanceCount(),true);
    }
}
void AVoyagerWorld::UpdateAtmosphere(bool bArrival)
{
    if (!Atmosphere || Views.IsEmpty()) return;
    FVector Eye = Views[0];
    if(!bArrival&&ArrivalGrace<=0.f)
    {
        for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
            if (const APlayerController* PC = It->Get())
                if (PC->IsLocalController()) { FRotator Rotation; PC->GetPlayerViewPoint(Eye, Rotation); break; }
    }
    const int32 Nearest = Voyager::NearestPlanet(BuiltSystem, Eye);
    UpdateVent(Nearest,Eye);
    // A capture at the universe origin samples black space on remote planets.
    // Follow the local camera in bounded increments; real-time capture refreshes it.
    if(Skylight&&FVector::DistSquared(Skylight->GetComponentLocation(),Eye)>FMath::Square(5000.0))
        Skylight->SetWorldLocation(Eye);
    const double Altitude = Voyager::SurfaceAltitude(BuiltSystem, Nearest, Eye);
    const FVector Up = Voyager::SurfaceNormal(BuiltSystem, Nearest, Eye);
    const double Daylight = FVector::DotProduct(Up, -FRotator(-32.f, -47.f, 0.f).Vector());
    if(DeepSky&&DeepSkyMaterial)
    {
        // The shell is translation invariant. Avoid updating its enormous
        // bounds on small camera movements. Fade by air column and daylight.
        if(FVector::DistSquared(DeepSky->GetComponentLocation(),Eye)>FMath::Square(50000000.))
            DeepSky->SetWorldLocation(Eye);
        const float Escape=float(FMath::SmoothStep(1300000.,5500000.,Altitude));
        const float Night=float(1.-FMath::SmoothStep(-.22,.05,Daylight));
        const float Brightness=FMath::Lerp(Night*.48f*(1.f-SkyDimming),1.f,Escape);
        const bool Visible=Brightness>.001f;
        if(DeepSky->IsVisible()!=Visible)DeepSky->SetVisibility(Visible);
        if(Visible)DeepSkyMaterial->SetScalarParameterValue(TEXT("Visibility"),Brightness);
    }
    // D-048 A1 S6: authored darkness underground. The enclosure factor rises as the open-sky
    // floor above the eye sinks past 1 m over it, and saturates at 4 m of cover (S8: a 4 m tunnel
    // read 41% of the surface luminance with the earlier 3-15 m ramp); the renderer has no
    // GI and runtime meshes no distance fields, so the skylight, the ambient fill and the ocean
    // shell answer to it. Only an eye below the analytic surface can be enclosed.
    {
        const FVector Centre = Voyager::PlanetCenter(BuiltSystem, Nearest);
        const FVector Relative = Eye - Centre;
        const double Length = Relative.Size();
        const bool InBarracks=Voyager::IsHostilePlanet(BuiltSystem,Nearest)&&AVoyagerRedoubt::Inside(Eye);
        double Target = InBarracks ? 1. : 0.;
        if (!InBarracks && Presenter && Altitude < 0 && Length > 1.0)
        {
            const FVector Dir = Relative / Length;
            const double Hs = Voyager::PlanetRadius(BuiltSystem, Nearest) + Voyager::TerrainHeight(BuiltSystem, Nearest, Dir);
            FVector Top;
            if (ExcavationGroundBelow(Nearest, Centre + Dir * (Hs + 1.0), 0.0, FMath::Max(0.0, Hs - Length + 300.0), Top))
                Target = FMath::Clamp(((Top - Centre).Size() - Length - 100.0) / 300.0, 0.0, 1.0);
        }
        Enclosure += (Target - Enclosure) * FMath::Clamp(double(GetWorld()->GetDeltaSeconds()) / .4, 0.0, 1.0);
        // A local blend prevents unshadowed sunlight from flooding the cavity.
        // Keep the sky and planet visible through the two openings.
        const FVector VesperEye=Eye-VoyagerHollow::Origin;
        const double Vault=BuiltSystem==Voyager::HomeSystem?
            (1.-FMath::SmoothStep(111000.,165000.,FMath::Abs(VesperEye.X)))*
            (1.-FMath::SmoothStep(70000.,102000.,FVector2D(VesperEye.Y,VesperEye.Z-13500.).Size())):0.;
        if (Skylight) Skylight->SetIntensity(float((1.-.8*Vault)*(1.0 - .92 * Enclosure) * (1.0 - .78 * SkyDimming)));
        if (Ambient) Ambient->SetIntensity(float(.12 * (1.-.74*Vault)*(1.0 - Enclosure) * (1.0 - .6 * SkyDimming)));
        // Runtime cavity meshes have no distance fields; cascaded shadows can leak
        // through thin roofs at planetary coordinates. Like the local skylight
        // fallback above, this affects presentation only and never simulation.
        // Probe only underground, at 10 Hz, and preserve sunlight through openings.
        if (InBarracks) bUndergroundSunBlocked = true;
        else if (Enclosure < .05) bUndergroundSunBlocked = false;
        else if (GetWorld()->TimeSeconds >= NextUndergroundSunProbe)
        {
            NextUndergroundSunProbe = GetWorld()->TimeSeconds + .1;
            FHitResult Roof;
            FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerUndergroundSun), true);
            if (const auto* PC = GetWorld()->GetFirstPlayerController()) Query.AddIgnoredActor(PC->GetPawn());
            const FVector Sunward = -FRotator(-32.f, -47.f, 0.f).Vector();
            bUndergroundSunBlocked = GetWorld()->LineTraceSingleByChannel(Roof, Eye, Eye + Sunward * 20000., ECC_Visibility, Query) && Roof.GetActor() == this;
        }
        const double SunTarget = bUndergroundSunBlocked ? 1.0 : 0.0;
        UndergroundSunOcclusion += (SunTarget - UndergroundSunOcclusion) * FMath::Clamp(double(GetWorld()->GetDeltaSeconds()) / .2, 0.0, 1.0);
        // Reduce solar glare on the ship and bright ice when most of the
        // camera frame is dark space. No change to surface lighting.
        const float SpaceLight=float(FMath::Lerp(1.,.47,FMath::SmoothStep(2100000.,8200000.,Altitude)));
        const float SunTransmission = float((1.0 - .88 * SkyDimming) * (1.0 - UndergroundSunOcclusion)*(1.-.96*Vault))*SpaceLight;
        if (SunLight && !FMath::IsNearlyEqual(SunDimmingApplied, SunTransmission, .0001f))
        { SunDimmingApplied = SunTransmission; SunLight->SetIntensity(9.f * SunTransmission); }
        if (OceanShells.IsValidIndex(Nearest)) if (UProceduralMeshComponent* Ocean = OceanShells[Nearest])
        {
            const double SeaRadius = Voyager::PlanetRadius(BuiltSystem, Nearest) + Voyager::SeaLevel;
            const bool bHide = Enclosure > .5;
            if (Ocean->IsVisible() == bHide) Ocean->SetVisibility(!bHide);
            // Aim the dense polar cap without regenerating any vertices. Transport
            // the existing frame to avoid twisting the far mesh at the south pole.
            if(!bHide&&Length<SeaRadius+3000000.)
            {
                const FVector Cap=Ocean->GetUpVector();
                if((Up-Cap).SizeSquared()>FMath::Square(48000./SeaRadius))
                    Ocean->SetWorldRotation((FQuat::FindBetweenNormals(Cap,Up)*Ocean->GetComponentQuat()).GetNormalized());
            }
            if(auto* Surface=Cast<UMaterialInstanceDynamic>(Ocean->GetMaterial(0)))
                Surface->SetScalarParameterValue(TEXT("Sunlight"),SunTransmission);
        }
    }
    // Crossfade a global layer of cloud fronts over the local volumetric
    // cloud deck. Keep the orbital layer active for all distant worlds.
    if(Clouds&&CloudMaterial&&CloudShells.IsValidIndex(Nearest))
    {
        const float Orbital=float(FMath::SmoothStep(1800000.,8200000.,Altitude));
        if(auto* Shell=CloudShells[Nearest].Get())
        {
            if(Shell->IsVisible()!=(Orbital>.001f))Shell->SetVisibility(Orbital>.001f);
            if(auto* Layer=Cast<UMaterialInstanceDynamic>(Shell->GetMaterial(0)))
                Layer->SetScalarParameterValue(TEXT("CloudFade"),Orbital);
        }
        CloudMaterial->SetScalarParameterValue(TEXT("Cloud_GlobalDensity"),.008f*(1.f-Orbital));
        if(Clouds->IsVisible()!=(Orbital<.999f))Clouds->SetVisibility(Orbital<.999f);
    }
    if (Nearest == AtmospherePlanet) return;
    AtmospherePlanet = Nearest;
    Atmosphere->SetWorldLocation(Voyager::PlanetCenter(BuiltSystem, Nearest));
    // The terrain includes valleys below nominal radius; the atmosphere ground must not clip them.
    Atmosphere->SetBottomRadius(float((Voyager::PlanetRadius(BuiltSystem, Nearest) - 300000.0) / Voyager::CentimetersPerKm));
    Atmosphere->SetAtmosphereHeight(float((Voyager::AtmosphereHeight + 300000.0) / Voyager::CentimetersPerKm));
    Atmosphere->SetGroundAlbedo(FColor(90, 95, 85));
    Atmosphere->SetSkyLuminanceFactor(FLinearColor::White);
    // Rayleigh coefficients preserve blue daylight and reddened grazing paths;
    // humidity/dust vary Mie scattering without tinting the whole scene cyan.
    const int32 Climate=Voyager::Biome(BuiltSystem,Nearest);
    static const float Rayleigh[]={.028f,.023f,.027f,.020f,.029f};
    static const float Aerosol[]={.0042f,.008f,.0027f,.011f,.005f};
    static const float MieHeight[]={1.4f,2.0f,1.05f,1.8f,1.55f};
    Atmosphere->SetRayleighScattering(FLinearColor(.1753f,.4096f,1.f));
    // The optical ground is below valleys; compensate that 3km offset so the
    // nominal terrain still receives the intended sea-level density profile.
    const float RayleighBase=Rayleigh[Climate]*FMath::Exp(3.f/4.8f);
    const float AerosolBase=Aerosol[Climate]*FMath::Exp(3.f/MieHeight[Climate]);
    Atmosphere->SetRayleighScatteringScale(RayleighBase);
    Atmosphere->SetMieScatteringScale(AerosolBase);
    Atmosphere->SetMieAbsorptionScale(AerosolBase*.11f);
    Atmosphere->SetMieAnisotropy(.78f);
    Atmosphere->SetMieExponentialDistribution(MieHeight[Climate]);
    Atmosphere->SetOtherAbsorptionScale(.001881f);
    if(Clouds&&CloudMaterial)
    {
        const FVector C=Voyager::PlanetCenter(BuiltSystem,Nearest);
        const uint32 Seed=uint32(Voyager::PlanetSeed(BuiltSystem,Nearest));
        Clouds->SetWorldLocation(C);
        Clouds->SetPlanetRadius(float(Voyager::PlanetRadius(BuiltSystem,Nearest)/Voyager::CentimetersPerKm));
        Clouds->SetGroundAlbedo(Voyager::BiomeColor(Voyager::Biome(BuiltSystem,Nearest)).ToFColor(true));
        // Native cloud shader uses spherical sample altitude and a weather texture
        // field. These instance controls vary each world's coverage and erosion.
        static const float Coverage[]={.02f,-.23f,-.08f,-.30f,-.04f};
        CloudMaterial->SetScalarParameterValue(TEXT("Cloud_GlobalCoverage"),Coverage[Voyager::Biome(BuiltSystem,Nearest)]);
        CloudMaterial->SetScalarParameterValue(TEXT("Layout_CloudGlobalScale"),192.f+float(Seed%65));
        CloudMaterial->SetVectorParameterValue(TEXT("Cloud_AlbedoColor"),FLinearColor(.98f,.985f,1.f,.5f));
    }
    for (int32 P = 0; P < AtmosphereShells.Num(); ++P)
        if (AtmosphereShells[P]) AtmosphereShells[P]->SetVisibility(P != Nearest);
    for(int32 P=0;P<OceanShells.Num();++P)
        if(P!=Nearest&&OceanShells[P])
        {
            OceanShells[P]->SetVisibility(true);
            if(auto* Surface=Cast<UMaterialInstanceDynamic>(OceanShells[P]->GetMaterial(0)))
                Surface->SetScalarParameterValue(TEXT("Sunlight"),.47f);
        }
    for(int32 P=0;P<CloudShells.Num();++P)
        if(P!=Nearest&&CloudShells[P])
        {
            CloudShells[P]->SetVisibility(true);
            if(auto* Layer=Cast<UMaterialInstanceDynamic>(CloudShells[P]->GetMaterial(0)))
                Layer->SetScalarParameterValue(TEXT("CloudFade"),1.f);
        }
}
void AVoyagerWorld::BuildBackdrop()
{
    if (GetNetMode() == NM_DedicatedServer) return;
    if(!DeepSky)
    {
        auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Cosmos/M_CosmosDeepSky.M_CosmosDeepSky"));
        auto* Sphere=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Sphere.Sphere"));
        if(Base&&Sphere)
        {
            DeepSkyMaterial=UMaterialInstanceDynamic::Create(Base,this);
            DeepSky=Component<UStaticMeshComponent>(this,TEXT("GalacticSky"),SceneComponents);
            DeepSky->SetMobility(EComponentMobility::Movable);
            DeepSky->SetStaticMesh(Sphere);
            DeepSky->SetRelativeScale3D(FVector(2.e10/50.));
            DeepSky->SetReverseCulling(true);
            DeepSky->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            DeepSky->SetGenerateOverlapEvents(false);
            DeepSky->SetCanEverAffectNavigation(false);
            DeepSky->SetCastShadow(false);
            DeepSky->bVisibleInRealTimeSkyCaptures=false;
            DeepSky->SetTranslucentSortPriority(-100);
            DeepSky->SetMaterial(0,DeepSkyMaterial);
            DeepSky->RegisterComponent();
        }
        else UE_LOG(LogTemp,Error,TEXT("VOYAGER COSMOS MISSING DEEP SKY"));
    }
    if(DeepSkyMaterial)DeepSkyMaterial->SetScalarParameterValue(TEXT("Seed"),float(Voyager::Hash(BuiltSystem)%32767)*.001f);

    // Only the scale, placement and material parameters change with the
    // system. Rebuilding dense, identical ocean topology cost tens of ms.
    static constexpr double ReferenceRadius=750.*Voyager::CentimetersPerKm;
    auto MakeShell=[this](const FString& Name,const TCHAR* Asset,int32 Resolution,FVector Center,double Radius,bool bOcean)
    {
        auto* Base=LoadObject<UMaterialInterface>(nullptr,Asset);
        if(!Base){UE_LOG(LogTemp,Error,TEXT("VOYAGER COSMOS MISSING %s"),Asset);return (UProceduralMeshComponent*)nullptr;}
        auto* Shell=Component<UProceduralMeshComponent>(this,Name,SceneComponents);
        Shell->SetMobility(EComponentMobility::Movable);
        Shell->SetRelativeLocation(Center);
        Shell->SetRelativeScale3D(FVector(Radius/ReferenceRadius));
        Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Shell->SetGenerateOverlapEvents(false);
        Shell->SetCanEverAffectNavigation(false);
        Shell->SetCastShadow(false);
        Shell->SetMaterial(0,UMaterialInstanceDynamic::Create(Base,this));
        Shell->RegisterComponent();
        TArray<FVector> V,N;
        TArray<int32> T;
        TArray<FVector2D> UV;
        if(bOcean)
        {
            // A 160x160 cube face dips up to 35 m below sea level between
            // vertices. Reallocate its triangle budget to concentric rings.
            // A quadratic cap holds the first kilometre to centimetre scales.
            // The animated ripples use world coordinates, independent of rotation.
            // Three oceans together stay below the old two-shell triangle budget.
            constexpr int32 Sectors=352,Rings=288,CapRings=72;
            constexpr double Limit=.020;
            V.Reserve(Sectors*(Rings-1)+2);N.Reserve(V.Max());T.Reserve(Sectors*(Rings-1)*6);
            V.Add(FVector::UpVector*ReferenceRadius);N.Add(FVector::UpVector);
            TArray<FVector> Spokes;
            Spokes.Reserve(Sectors);
            for(int32 X=0;X<Sectors;++X)
            {
                const double A=2.*UE_DOUBLE_PI*X/Sectors;
                Spokes.Emplace(FMath::Cos(A),FMath::Sin(A),0.);
            }
            for(int32 Y=1;Y<Rings;++Y)
            {
                const double Angle=Y<=CapRings?Limit*FMath::Square(double(Y)/CapRings):
                    Limit+(UE_DOUBLE_PI-Limit)*double(Y-CapRings)/(Rings-CapRings);
                const double Horizontal=FMath::Sin(Angle),Vertical=FMath::Cos(Angle);
                const int32 BaseIndex=V.Num();
                for(int32 X=0;X<Sectors;++X)
                {
                    const FVector Axis=Spokes[X]*Horizontal+FVector::UpVector*Vertical;
                    V.Add(Axis*ReferenceRadius);N.Add(Axis);
                    const int32 A=BaseIndex+X,B=BaseIndex+(X+1)%Sectors;
                    if(Y==1)T.Append({0,B,A});
                    else T.Append({A-Sectors,B-Sectors,A,B-Sectors,B,A});
                }
            }
            const int32 Pole=V.Add(-FVector::UpVector*ReferenceRadius);
            N.Add(-FVector::UpVector);
            for(int32 X=0;X<Sectors;++X)
                T.Append({Pole-Sectors+X,Pole-Sectors+(X+1)%Sectors,Pole});
            Shell->SetTranslucentSortPriority(-12);
            Shell->bVisibleInRealTimeSkyCaptures=false;
            Shell->CreateMeshSection_LinearColor(0,V,T,N,UV,{}, {},false);
            return Shell;
        }
        const int32 Stride=Resolution+1;
        V.Reserve(6*Stride*Stride);N.Reserve(6*Stride*Stride);UV.Reserve(6*Stride*Stride);
        T.Reserve(36*Resolution*Resolution);
        for(int32 Face=0;Face<6;++Face)
        {
            const int32 Start=V.Num();
            for(int32 Y=0;Y<=Resolution;++Y)for(int32 X=0;X<=Resolution;++X)
            {
                const FVector Up=CubeDirection(Face,-1.+2.*X/Resolution,-1.+2.*Y/Resolution);
                V.Add(Up*ReferenceRadius);N.Add(Up);UV.Add(FVector2D(double(X)/Resolution,double(Y)/Resolution));
            }
            for(int32 Y=0;Y<Resolution;++Y)for(int32 X=0;X<Resolution;++X)
            {
                const int32 A=Start+Y*Stride+X,E=A+Stride;
                T.Append({A,E,A+1,A+1,E,E+1});
            }
        }
        Shell->CreateMeshSection_LinearColor(0,V,T,N,UV,{}, {},false);
        return Shell;
    };
    AtmosphereShells.SetNum(Voyager::PlanetCount);
    CloudShells.SetNum(Voyager::PlanetCount);
    OceanShells.Reset();
    OceanShells.SetNum(Voyager::PlanetCount);
    int32 SeaIndex=0;
    for(int32 P=0;P<Voyager::PlanetCount;++P)
    {
        const FVector Center=Voyager::PlanetCenter(BuiltSystem,P);
        const double Radius=Voyager::PlanetRadius(BuiltSystem,P);
        const auto Place=[&](TObjectPtr<UProceduralMeshComponent>& Mesh,const FString& Name,const TCHAR* Asset,int32 Resolution,double Height)
        {
            if(!Mesh)Mesh=MakeShell(Name,Asset,Resolution,Center,Radius+Height,Height==Voyager::SeaLevel);
            else
            {
                Mesh->SetWorldTransform(FTransform(FQuat::Identity,Center,FVector((Radius+Height)/ReferenceRadius)));
                Mesh->SetVisibility(true);
            }
            return Mesh?Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(0)):nullptr;
        };
        if(auto* Rim=Place(AtmosphereShells[P],FString::Printf(TEXT("AtmosphereShell%d"),P),
            TEXT("/Game/Cosmos/M_CosmosLimb.M_CosmosLimb"),48,Voyager::AtmosphereHeight*.16))
        {
            Rim->SetVectorParameterValue(TEXT("Tint"),FLinearColor(.17f,.39f,.86f));
            Rim->SetVectorParameterValue(TEXT("SunDirection"),FLinearColor(-FRotator(-32.f,-47.f,0.f).Vector()));
        }
        const int32 Climate=Voyager::Biome(BuiltSystem,P);
        if(auto* Veil=Place(CloudShells[P],FString::Printf(TEXT("DistantClouds%d"),P),
            TEXT("/Game/Cosmos/M_CosmosCloudDistant.M_CosmosCloudDistant"),48,500000.))
        {
            const uint32 Seed=uint32(Voyager::PlanetSeed(BuiltSystem,P));
            Veil->SetVectorParameterValue(TEXT("SeedOffset"),FLinearColor(float(Seed%97)*.117f,float(Seed%73)*.131f,float(Seed%53)*.109f,0));
            static const float Coverage[]={.398f,.52f,.426f,.55f,.412f};
            Veil->SetScalarParameterValue(TEXT("CoverageStart"),Coverage[Climate]);
        }
        if(Voyager::HasOcean(BuiltSystem,P))
        {
            if(!SeaPool.IsValidIndex(SeaIndex))SeaPool.Add(nullptr);
            if(auto* Sea=Place(SeaPool[SeaIndex],FString::Printf(TEXT("PlanetaryOcean%d"),SeaIndex),
                TEXT("/Game/Cosmos/M_CosmosOcean.M_CosmosOcean"),0,Voyager::SeaLevel))
            {
                const bool Polar=Voyager::IsCityPlanet(BuiltSystem,P);
                Sea->SetVectorParameterValue(TEXT("Tint"),Polar?FLinearColor(.008f,.047f,.091f):
                    Climate==0?FLinearColor(.004f,.052f,.074f):FLinearColor(.018f,.026f,.082f));
                Sea->SetVectorParameterValue(TEXT("Shelf"),Polar?FLinearColor(.072f,.325f,.406f):
                    Climate==0?FLinearColor(.028f,.395f,.327f):FLinearColor(.06f,.228f,.315f));
                Sea->SetScalarParameterValue(TEXT("Sunlight"),.47f);
                OceanShells[P]=SeaPool[SeaIndex];
            }
            ++SeaIndex;
        }
    }
    // Home may add one wet world to the two normal climate slots. Reserve
    // its hidden shell on startup so returning home never rebuilds it in flight.
    if(SeaPool.Num()<3&&BuiltSystem!=Voyager::HomeSystem)
    {
        const FString Name=FString::Printf(TEXT("PlanetaryOcean%d"),SeaPool.Num());
        SeaPool.Add(MakeShell(Name,TEXT("/Game/Cosmos/M_CosmosOcean.M_CosmosOcean"),0,
                              FVector::ZeroVector,ReferenceRadius,true));
    }
    for(;SeaIndex<SeaPool.Num();++SeaIndex)if(SeaPool[SeaIndex])SeaPool[SeaIndex]->SetVisibility(false);
}

void AVoyagerWorld::StreamDetails(bool bSynchronous)
{
    TSet<uint64> Wanted;
    for (FVector View : Views)
    {
        const int32 P = Voyager::NearestPlanet(BuiltSystem, View);
        if(Voyager::IsCityPlanet(BuiltSystem,P)&&
            FVector::DistSquared(View,Voyager::SurfacePoint(BuiltSystem,P,FVector::UpVector))<FMath::Square(460000.))continue;
        if (Voyager::SurfaceAltitude(BuiltSystem, P, View) > 35000.0) continue;
        const FVector Up = Voyager::SurfaceNormal(BuiltSystem, P, View);
        const int32 Face = VoyagerExcavation::DominantFace(Up), Count = 1 << DetailLevel;
        double U = 0, V = 0;
        FaceUV(Up, Face, U, V);
        const int32 CX = FMath::Clamp(FMath::FloorToInt((U + 1.0) * .5 * Count), 0, Count - 1);
        const int32 CY = FMath::Clamp(FMath::FloorToInt((V + 1.0) * .5 * Count), 0, Count - 1);
        for (int32 Y = -4; Y <= 4; ++Y)
            for (int32 X = -4; X <= 4; ++X)
            {
                // Directions outside one cube face naturally remap onto its neighbour.
                const FVector Direction = CubeDirection(Face, -1.0 + (CX + X + .5) * 2.0 / Count,
                    -1.0 + (CY + Y + .5) * 2.0 / Count);
                const int32 F = VoyagerExcavation::DominantFace(Direction);
                double DU = 0, DV = 0;
                FaceUV(Direction, F, DU, DV);
                const int32 DX = FMath::Clamp(FMath::FloorToInt((DU + 1.0) * .5 * Count), 0, Count - 1);
                const int32 DY = FMath::Clamp(FMath::FloorToInt((DV + 1.0) * .5 * Count), 0, Count - 1);
                Wanted.Add(PatchKey(P, F, DetailLevel, DX, DY));
            }
    }
    TArray<uint64> Order = Wanted.Array();
    TMap<uint64, double> Distances;
    for (uint64 K : Order) Distances.Add(K, PatchDistance(BuiltSystem, K, Views));
    Order.Sort([&Distances](uint64 A, uint64 B)
    {
        const double DA = Distances.FindChecked(A), DB = Distances.FindChecked(B);
        return DA == DB ? A < B : DA < DB;
    });
    if (Order.Num() > MaxDetailCells) Order.SetNum(MaxDetailCells);
    Wanted.Reset();
    for (uint64 K : Order) Wanted.Add(K);
    TArray<uint64> Old;
    DetailCells.GetKeys(Old);
    for (uint64 K : Old) if (!Wanted.Contains(K)) RemoveDetailCell(K);
    int32 Added = 0;
    for (uint64 K : Order)
        if (!DetailCells.Contains(K))
        {
            BuildDetailCell(K);
            if (!bSynchronous && ++Added >= 4) break;
        }
}
void AVoyagerWorld::RemoveDetailCell(uint64 K)
{
    FVoyagerTerrainChunk* Cell = DetailCells.Find(K);
    if (!Cell) return;
    if (HasAuthority()) for (AVoyagerResource* Resource : Cell->Resources) if (IsValid(Resource)) Resource->Destroy();
    Dispose(this, Cell->Components);
    DetailCells.Remove(K);
}
void AVoyagerWorld::BuildDetailCell(uint64 K)
{
    if (DetailCells.Contains(K) || DetailCells.Num() >= MaxDetailCells) return;
    FVoyagerTerrainChunk& Cell = DetailCells.Add(K);
    const int32 P = PatchPlanet(K), F = PatchFace(K), B = Voyager::Biome(BuiltSystem, P);
    const double Count = double(1 << DetailLevel), Span = 2.0 / Count;
    const double U0 = -1.0 + PatchX(K) * Span, V0 = -1.0 + PatchY(K) * Span;
    const double Radius = Voyager::PlanetRadius(BuiltSystem, P);
    Cell.Origin = Voyager::SurfacePoint(BuiltSystem, P, PatchDirection(K));
    const uint32 Seed = Voyager::Hash(uint32(Voyager::PlanetSeed(BuiltSystem, P)) ^ uint32(K) ^ uint32(K >> 32));
    // Natural decoration is streamed by AVoyagerVegetation; these cells own resources.
    if (!HasAuthority()) return;
    int32 ResourceCount = 0;
    for (const auto& Pair : DetailCells)
        for (AVoyagerResource* Resource : Pair.Value.Resources) if (IsValid(Resource)) ++ResourceCount;
    FRandomStream ResourceRandom(int32(Seed ^ 0x31857a91u));
    for (int32 I = 0; I < 3 && ResourceCount < MaxResources; ++I)
    {
        const uint64 ResourceID = (K << 2) | uint64(I + 1);
        FVector Up = CubeDirection(F, U0 + Span * ResourceRandom.FRandRange(.15f, .85f), V0 + Span * ResourceRandom.FRandRange(.15f, .85f));
        const int32 ResourceValue=12+ResourceRandom.RandRange(0,12);
        if(HarvestedResources.Contains(ResourceID))continue;
        if (F == 4 && PatchX(K) == (1 << (DetailLevel - 1)) - 1 && PatchY(K) == (1 << (DetailLevel - 1)))
            Up = FVector(-700.0 - I * 210.0, 500.0 + I * 230.0, Radius).GetSafeNormal();
        else if ((Up - FVector::UpVector).Size() * Radius < 900.0) continue;
        if(AVoyagerSettlement::IsWithinSite(BuiltSystem,P,Up,600.0))continue;
        const bool Home=Voyager::IsCityPlanet(BuiltSystem,P);
        if(Home&&(Up-FVector::UpVector).Size()*Radius<500000.)continue;
        // Keep the hot volcanic bowl clear, matching the vegetation exclusion.
        if(B==3&&FVector::DistSquared(Up,Voyager::SummitDirection(BuiltSystem,P))<FMath::Square(40000./Radius))continue;
        // Asterion protects its subsurface for metro tunnels. Only expose surface finds.
        if(Home&&I==2)continue;
        const bool Buried=I==2;
        const double Depth=500.+double(Voyager::Hash(Seed^0x75bd19u)%1501);
        FVector Location = Voyager::SurfacePoint(BuiltSystem, P, Up, Buried?-Depth:AVoyagerResource::StandHeightCm);
        // Test the bottom of the deposit, including its burial depth. A dry
        // patch of sand can sit only a few metres above the water table.
        if(Voyager::HasOcean(BuiltSystem,P)&&FVector::DistSquared(Location,Voyager::PlanetCenter(BuiltSystem,P))<
            FMath::Square(Radius+Voyager::SeaLevel+150.+AVoyagerResource::StandHeightCm))continue;
        // D-067: a surface crystal whose footing was dug away rests on the ground left under it.
        if (!Buried && !AVoyagerResource::RestingLocation(GetWorld(), BuiltSystem, P, Location, Location)) continue;
        const FTransform Transform(Voyager::TangentRotation(Up), Location);
        AVoyagerResource* Resource = GetWorld()->SpawnActorDeferred<AVoyagerResource>(AVoyagerResource::StaticClass(),
            Transform, this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
        if (!Resource) continue;
        Resource->Kind = (B + I) % 3;
        // Keep the existing location/value stream and resource keys intact.
        const uint32 Style = Voyager::Hash(Seed ^ 0xb8c63e51u);
        Resource->RockSeed = uint16((Voyager::Hash(Style + I) & 0xfffcu) | ((Style + I) & 3u));
        Resource->bBuried=Buried;
        Resource->Value = ResourceValue*(Buried?3:1);
        Resource->ResourceKey = ResourceID;
        UGameplayStatics::FinishSpawningActor(Resource, Transform);
        Cell.Resources.Add(Resource);
        ++ResourceCount;
    }
}
void AVoyagerWorld::MarkResourceHarvested(uint64 Key)
{
    if (!HasAuthority() || HarvestedResources.Contains(Key)) return;
    // Remember recent extraction without placing a hard resource-generation limit on exploration.
    if (HarvestedOrder.Num() >= 4096)
    {
        HarvestedResources.Remove(HarvestedOrder[0]);
        HarvestedOrder.RemoveAt(0);
    }
    HarvestedResources.Add(Key);
    HarvestedOrder.Add(Key);
}
void AVoyagerWorld::BuildLandmarks()
{
    for (int32 P = 0; P < Voyager::PlanetCount; ++P)
    {
        const double Radius = Voyager::PlanetRadius(BuiltSystem, P);
        const auto GroundAt = [this, P, Radius](double X, double Y, double H)
        {
            return Voyager::SurfacePoint(BuiltSystem, P, FVector(X, Y, Radius).GetSafeNormal(), H);
        };
        const FLinearColor Metal(.12f, .19f, .23f), Light(.2f, .85f, 1.f), Stone(.31f, .33f, .3f);
        const FString Prefix = FString::Printf(TEXT("Planet%d_"), P);
        // Every part is a whole-instance breakable (D-050); the pad and archive break as pieces.
        auto Landmark = [&](const FString& Name, UStaticMeshComponent* Mesh, FVector Location, FVector Scale, FRotator Rotation, FLinearColor Tint, bool bGlow, uint8 Visual)
        { RecordLandmark(P, Name, Mesh, INDEX_NONE, Location, Rotation.Quaternion(), Scale * 100.0, Tint, bGlow, Visual); };
        const FRotator PadRotation = FRotator::ZeroRotator;
        Landmark(Prefix + TEXT("LandingPad"), Part(this, LandmarkComponents, Prefix + TEXT("LandingPad"), TEXT("Cylinder"), GroundAt(400, 0, -16),
            FVector(12.f, 12.f, .3f), Metal), GroundAt(400, 0, -16), FVector(12.f, 12.f, .3f), PadRotation, Metal, false, 7);
        auto* Markers = Instances(this, LandmarkComponents, Prefix + TEXT("LandingLights"), TEXT("Cube"), Light,
            Voyager::SurfacePoint(BuiltSystem, P, FVector::UpVector), true);
        for (int32 I = 0; I < 12; ++I)
        {
            const double A = I * UE_TWO_PI / 12.0;
            const FVector At = GroundAt(400 + FMath::Cos(A) * 570, FMath::Sin(A) * 570, 4);
            const FRotator Rotation(0, float(FMath::RadiansToDegrees(A) + 90), 0);
            Instance(Markers, At - Markers->GetComponentLocation(), FVector(.8f, .15f, .055f), Rotation);
            RecordLandmark(P, Prefix + TEXT("LandingLights"), Markers, I, At, Rotation.Quaternion(), FVector(80, 15, 5.5), Light, true, 0);
        }
        const FVector Ruin = GroundAt(2100, 900, 0);
        const FVector Up = Voyager::SurfaceNormal(BuiltSystem, P, Ruin);
        const FQuat Frame = Voyager::TangentRotation(Up).Quaternion();
        Landmark(Prefix + TEXT("ArchiveBase"), Part(this, LandmarkComponents, Prefix + TEXT("ArchiveBase"), TEXT("Cylinder"), Ruin + Up * 8,
            FVector(9.f, 9.f, .16f), Stone, false, Frame.Rotator(), true), Ruin + Up * 8, FVector(9.f, 9.f, .16f), Frame.Rotator(), Stone, false, 7);
        for (int32 I = 0; I < 4; ++I)
        {
            const double A = I * UE_HALF_PI;
            const FVector Offset = Frame.RotateVector(FVector(FMath::Cos(A) * 280, FMath::Sin(A) * 280, 0));
            const FString Pillar = Prefix + FString::Printf(TEXT("ArchivePillar%d"), I), Rune = Prefix + FString::Printf(TEXT("ArchiveRune%d"), I);
            Landmark(Pillar, Part(this, LandmarkComponents, Pillar, TEXT("Cube"), Ruin + Offset + Up * 220, FVector(.95f, .95f, 4.4f), Stone, false, Frame.Rotator(), true),
                Ruin + Offset + Up * 220, FVector(.95f, .95f, 4.4f), Frame.Rotator(), Stone, false, 0);
            Landmark(Rune, Part(this, LandmarkComponents, Rune, TEXT("Cube"), Ruin + Offset + Up * 235 - Frame.GetAxisY() * 49, FVector(.23f, .05f, 1.9f), Light, true, Frame.Rotator()),
                Ruin + Offset + Up * 235 - Frame.GetAxisY() * 49, FVector(.23f, .05f, 1.9f), Frame.Rotator(), Light, true, 0);
        }
        Landmark(Prefix + TEXT("ArchiveCore"), Part(this, LandmarkComponents, Prefix + TEXT("ArchiveCore"), TEXT("Sphere"), Ruin + Up * 205, FVector(1.45f), Light, true),
            Ruin + Up * 205, FVector(1.45f), FRotator::ZeroRotator, Light, true, 8);
        Landmark(Prefix + TEXT("ArchiveCanopy"), Part(this, LandmarkComponents, Prefix + TEXT("ArchiveCanopy"), TEXT("Cube"), Ruin + Up * 445,
            FVector(6.9f, 6.9f, .4f), Stone, false, Frame.Rotator(), true), Ruin + Up * 445, FVector(6.9f, 6.9f, .4f), Frame.Rotator(), Stone, false, 0);
    }
    if (const auto* Breakage = AVoyagerBreakage::Find(GetWorld()))
        for (FVoyagerLandmark& Landmark : Landmarks)
            if (Breakage->IsBroken(BuiltSystem, Landmark.Planet, uint8(lc::BreakKind::Landmark), Landmark.Key)) HideLandmark(Landmark);
}
void AVoyagerWorld::RecordLandmark(int32 Planet,const FString& Name,UPrimitiveComponent* Mesh,int32 Instance,const FVector& Position,const FQuat& Rotation,const FVector& SizeCm,FLinearColor Tint,bool bGlow,uint8 Visual)
{
    FVoyagerLandmark& Landmark = Landmarks.AddDefaulted_GetRef();
    Landmark.Key = (uint64(uint32(Planet)) << 48) | (uint64(FCrc::StrCrc32(*Name)) << 8) | uint64(uint32(Instance + 1) & 0xff);
    Landmark.Planet = Planet; Landmark.Mesh = Mesh; Landmark.Instance = Instance; Landmark.Position = Position; Landmark.Rotation = Rotation;
    Landmark.SizeCm = SizeCm; Landmark.Tint = Tint; Landmark.bGlow = bGlow; Landmark.Visual = Visual;
}
void AVoyagerWorld::HideLandmark(FVoyagerLandmark& Landmark)
{
    if (Landmark.bHidden) return; Landmark.bHidden = true;
    auto* Mesh = Landmark.Mesh.Get(); if (!Mesh) return;
    if (auto* Instances = Cast<UInstancedStaticMeshComponent>(Mesh))
    {
        FTransform Original;
        if (Landmark.Instance >= 0 && Instances->GetInstanceTransform(Landmark.Instance, Original, false))
            Instances->UpdateInstanceTransform(Landmark.Instance, FTransform(Original.GetRotation(), Original.GetLocation(), FVector(.001)), false, true, true);
        return;
    }
    Mesh->SetVisibility(false, true); Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}
bool AVoyagerWorld::LandmarkTarget(const FVoyagerLandmark& Landmark,FVoyagerBreakTarget& Out) const
{
    if (Landmark.bHidden) return false;
    Out = FVoyagerBreakTarget();
    Out.Planet = Landmark.Planet; Out.Kind = uint8(lc::BreakKind::Landmark); Out.Key = Landmark.Key;
    Out.Position = Landmark.Position; Out.Rotation = Landmark.Rotation; Out.Up = Voyager::SurfaceNormal(BuiltSystem, Landmark.Planet, Landmark.Position);
    Out.SizeCm = Landmark.SizeCm; Out.ThresholdSizeCm = FMath::RoundToInt(Landmark.SizeCm.GetAbsMax()); Out.Tint = Landmark.Tint; Out.bGlow = Landmark.bGlow;
    Out.Material = Landmark.bGlow ? uint8(EVoyagerDebrisMaterial::Metal) : uint8(EVoyagerDebrisMaterial::Concrete); Out.VisualMesh = Landmark.Visual;
    // Slabs shatter; pillars and lights are thrown whole.
    Out.Pieces = Landmark.SizeCm.GetAbsMax() > 600 ? 6 : 1;
    return true;
}
void AVoyagerWorld::CollectBreakables(int32 Planet,const FVector& Centre,double Reach,TArray<FVoyagerBreakTarget>& Out)
{
    for (const FVoyagerLandmark& Landmark : Landmarks)
    {
        if (Landmark.Planet != Planet || FVector::DistSquared(Landmark.Position, Centre) > FMath::Square(Reach + Landmark.SizeCm.GetAbsMax() * .5)) continue;
        FVoyagerBreakTarget Target; if (LandmarkTarget(Landmark, Target)) Out.Add(Target);
    }
}
bool AVoyagerWorld::ResolveBreakableHit(const FHitResult& Hit,FVoyagerBreakTarget& Out)
{
    if (Hit.GetActor() != this) return false;
    for (const FVoyagerLandmark& Landmark : Landmarks)
        if (Landmark.Mesh.Get() == Hit.GetComponent() && (Landmark.Instance == INDEX_NONE || Landmark.Instance == Hit.Item)) return LandmarkTarget(Landmark, Out);
    return false;
}
void AVoyagerWorld::PresentBroken(int32 Planet,uint8 Kind,uint64 Key,bool bFresh)
{
    if (Kind != uint8(lc::BreakKind::Landmark)) return;
    for (FVoyagerLandmark& Landmark : Landmarks) if (Landmark.Planet == Planet && Landmark.Key == Key) { HideLandmark(Landmark); return; }
}
bool AVoyagerWorld::FindNearestLandmark(const FVector& From,double Range,FVoyagerBreakTarget& Out,bool bCollidableOnly) const
{
    double Best = Range * Range; bool bFound = false;
    for (const FVoyagerLandmark& Landmark : Landmarks)
    {
        const double Distance = FVector::DistSquared(Landmark.Position, From); if (Landmark.bHidden || Distance >= Best) continue;
        if (bCollidableOnly && !IsLandmarkCollisionEnabled(Landmark.Key)) continue;
        FVoyagerBreakTarget Target; if (!LandmarkTarget(Landmark, Target)) continue;
        Best = Distance; Out = Target; bFound = true;
    }
    return bFound;
}
bool AVoyagerWorld::IsLandmarkHidden(uint64 Key) const
{
    for (const FVoyagerLandmark& Landmark : Landmarks) if (Landmark.Key == Key) return Landmark.bHidden;
    return false;
}
int32 AVoyagerWorld::HiddenLandmarkCount() const
{
    int32 Count = 0; for (const FVoyagerLandmark& Landmark : Landmarks) if (Landmark.bHidden) ++Count; return Count;
}
bool AVoyagerWorld::IsLandmarkCollisionEnabled(uint64 Key) const
{
    for (const FVoyagerLandmark& Landmark : Landmarks)
    {
        if (Landmark.Key != Key) continue;
        const auto* Mesh = Landmark.Mesh.Get(); if (!Mesh) return false;
        if (const auto* Instances = Cast<UInstancedStaticMeshComponent>(Mesh))
        {
            FTransform Current;
            return Instances->IsCollisionEnabled() && Landmark.Instance >= 0 && Instances->GetInstanceTransform(Landmark.Instance, Current, false) && Current.GetScale3D().X >= .01;
        }
        return Mesh->IsCollisionEnabled();
    }
    return false;
}

AVoyagerResource::AVoyagerResource()
{
    PrimaryActorTick.bCanEverTick=true;
    PrimaryActorTick.TickInterval=.25f;
    bReplicates = true;
    SetReplicateMovement(false);
    SetNetCullDistanceSquared(FMath::Square(35000.f));
    // The resource anchor is part of the excavation contract. Keep the varied
    // height, heading and embedded portion on the collision mesh below it.
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("DepositAnchor")));
    Stone = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("OreOutcrop"));
    Stone->SetupAttachment(RootComponent);
    Stone->SetCollisionProfileName(TEXT("BlockAll"));
    Stone->SetCollisionObjectType(ECC_WorldStatic);
    Stone->SetCanEverAffectNavigation(false);
}

bool AVoyagerResource::IsNetRelevantFor(const AActor* RealViewer,const AActor* ViewTarget,const FVector& SrcLocation) const
{
    // Hidden, collisionless actors normally drop out of replication. A nearby
    // scanner still needs a buried deposit's survey point before the first dig.
    if(bBuried && !bHarvested) return IsWithinNetRelevancyDistance(SrcLocation);
    return Super::IsNetRelevantFor(RealViewer,ViewTarget,SrcLocation);
}

void AVoyagerResource::BeginPlay()
{
    Super::BeginPlay();
    SurveyPoint = GetActorLocation();
    SetActorTickEnabled(bBuried);
    RefreshExposure();
    OnRep_State();
}

void AVoyagerResource::RefreshExposure()
{
    if(!HasAuthority() || !bBuried || bHarvested) return;
    const auto* State = GetWorld()->GetGameState<AVoyagerState>();
    const auto* Store = UVoyagerExcavationSubsystem::Find(GetWorld());
    if(!State || !Store) return;
    const int32 System = State->SystemSeed;
    const int32 Planet = Voyager::NearestPlanet(System,SurveyPoint);
    const FVector Local = SurveyPoint - Voyager::PlanetCenter(System,Planet);
    const bool Exposed = Store->IsCarvedAuthoritative(System,Planet,Local);
    if(bExposed == Exposed) return;
    // The survey point stays fixed even after the outcrop falls into a cut.
    // Replaying the same cuts on a reloaded cell therefore finds the same floor.
    FVector Rest = SurveyPoint;
    if(Exposed && !RestingLocation(GetWorld(),System,Planet,SurveyPoint+Local.GetSafeNormal()*StandHeightCm,Rest)) return;
    RestLocation = Rest;
    OnRep_Rest();
    bExposed = Exposed;
    OnRep_State();
    ForceNetUpdate();
}

void AVoyagerResource::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    RefreshExposure();
    UpdateVisibility();
}

void AVoyagerResource::UpdateVisibility()
{
    bool Visible = CanCollect();
    if(bBuried && Visible)
    {
        // Do not show a replicated deposit through intact local terrain while
        // the excavation presenter catches up. Probe inside the exposed stone.
        auto* Terrain = AVoyagerWorld::Find(GetWorld());
        auto* State = GetWorld()->GetGameState<AVoyagerState>();
        const FVector Probe = GetActorLocation() - GetActorUpVector()*(StandHeightCm-20.);
        Visible = Terrain && State && Terrain->ExcavationSolidDepth(Voyager::NearestPlanet(State->SystemSeed,Probe),Probe)<=0;
    }
    if(IsHidden()==Visible) SetActorHiddenInGame(!Visible);
    if(GetActorEnableCollision()!=Visible) SetActorEnableCollision(Visible);
}

FVector AVoyagerResource::OreAimPoint() const
{
    return GetActorLocation()+GetActorUpVector()*(50.*Stone->GetRelativeScale3D().Z-StandHeightCm);
}

void AVoyagerResource::OnRep_State()
{
    if(DisplayKind!=Kind || DisplaySeed!=RockSeed)
    {
        const int32 Shape = RockSeed & 3;
        AVoyagerWorld* Terrain = Cast<AVoyagerWorld>(GetOwner());
        if(!Terrain) Terrain=AVoyagerWorld::Find(GetWorld());
        // A remote actor channel can open before the replicated world owner.
        UStaticMesh* Host = Terrain ? Terrain->OreShape(Shape) : LoadObject<UStaticMesh>(nullptr,OrePaths[Shape]);
        if(!Host) UE_LOG(LogTemp,Error,TEXT("VOYAGER missing ore shape=%d seed=%u"),Shape,uint32(RockSeed));
        Stone->SetStaticMesh(Host);
        FRandomStream R(RockSeed ^ 0x174b91);
        const double Width = R.FRandRange(.64f,1.16f);
        const double Depth = Width*R.FRandRange(.84f,1.12f);
        constexpr double Heights[] = {.68,1.13,.93,1.05};
        const double Height = Heights[Shape]*R.FRandRange(.72f,1.23f);
        Stone->SetRelativeTransform(FTransform(FRotator(0.,R.FRandRange(0.f,360.f),0.),
            FVector(0.,0.,-StandHeightCm),FVector(Width,Depth,Height)));
        static const FLinearColor Minerals[] = {{.026f,.48f,.57f},{.91f,.39f,.073f},{.49f,.213f,.71f}};
        static const FLinearColor Hosts[] = {{.72f,.62f,.51f},{.55f,.62f,.68f},{.34f,.38f,.44f},{.72f,.53f,.40f}};
        if(UMaterialInstanceDynamic* Surface=Stone->CreateDynamicMaterialInstance(0))
        {
            Surface->SetVectorParameterValue(TEXT("StoneTint"),Hosts[Shape]*R.FRandRange(.7f,1.24f));
            Surface->SetVectorParameterValue(TEXT("Vein"),Minerals[FMath::Clamp(Kind,0,2)]);
        }
        DisplayKind=Kind;
        DisplaySeed=RockSeed;
    }
    UpdateVisibility();
}
FString AVoyagerResource::ResourceName() const
{
    static const TCHAR* Names[] = {TEXT("AZURITE DEPOSIT"), TEXT("SOLARITE DEPOSIT"), TEXT("VOID QUARTZ")};
    return Names[FMath::Clamp(Kind, 0, 2)];
}
bool AVoyagerResource::RestingLocation(const UWorld* World,int32 System,int32 Planet,FVector Location,FVector& Out)
{
    Out=Location;
    const UVoyagerExcavationSubsystem* Store=UVoyagerExcavationSubsystem::Find(World);if(!Store)return true;
    constexpr double FootingProbeCm=4.0,SinkCm=6.0,StepCm=10.0,MaxDropCm=41000.0;
    const FVector Centre=Voyager::PlanetCenter(System,Planet);
    const FVector Up=(Location-Centre).GetSafeNormal();
    const FVector Footing=Location-Centre-Up*StandHeightCm;
    if(!Store->IsCarvedAuthoritative(System,Planet,Footing-Up*FootingProbeCm))return true;
    // March down the vertical through carved space to the first solid point, then halve the last
    // step to a centimetre: that is the floor. The footing sinks a little into it, as the
    // generated one sits on the analytic surface with no gap under its rim.
    const FVector Deepest=Footing-Up*MaxDropCm;
    TArray<lc::ExcavationPrimitive> Cuts;
    Store->GatherNearby(System,Planet,FBox(Footing.ComponentMin(Deepest)-FVector(StepCm),Footing.ComponentMax(Deepest)+FVector(StepCm)),Cuts);
    const std::span<const lc::ExcavationPrimitive> All(Cuts.GetData(),Cuts.Num());
    auto Carved=[&](double Depth)
    {
        const FVector P=Footing-Up*Depth;
        return lc::ExcavationCarved(All,lc::i32(FMath::RoundToInt64(P.X)),lc::i32(FMath::RoundToInt64(P.Y)),lc::i32(FMath::RoundToInt64(P.Z)));
    };
    double Air=FootingProbeCm,Solid=-1.0;
    for(double Depth=StepCm;Depth<=MaxDropCm;Depth+=StepCm)
    {
        if(!Carved(Depth)){Solid=Depth;break;}
        Air=Depth;
    }
    if(Solid<0.0)return false;
    while(Solid-Air>1.0){const double Mid=(Air+Solid)*.5;if(Carved(Mid))Air=Mid;else Solid=Mid;}
    Out=Centre+Footing-Up*(Solid+SinkCm)+Up*StandHeightCm;
    return true;
}
void AVoyagerResource::OnRep_Rest()
{
    if(!RestLocation.IsZero())SetActorLocation(RestLocation,false,nullptr,ETeleportType::TeleportPhysics);
}
void AVoyagerResource::Undermine()
{
    if (!HasAuthority() || bHarvested) return;
    if(bBuried && !bExposed){RefreshExposure();return;}
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();if(!State)return;
    const int32 Planet=Voyager::NearestPlanet(State->SystemSeed,GetActorLocation());
    FVector Rest;
    if(RestingLocation(GetWorld(),State->SystemSeed,Planet,GetActorLocation(),Rest))
    {
        // D-067: it drops into the hole dug under it and stays collectable, crediting no one.
        if(FVector::DistSquared(Rest,GetActorLocation())<1.0)return;
        RestLocation=Rest;OnRep_Rest();ForceNetUpdate();
        return;
    }
    bHarvested = true; Value = 0;
    if (AVoyagerWorld* Builder = Cast<AVoyagerWorld>(GetOwner())) Builder->MarkResourceHarvested(ResourceKey);
    OnRep_State();
    ForceNetUpdate();
    SetLifeSpan(.15f);
}
bool AVoyagerWorld::ColumnOf(const FVector& Direction, int32& Face, double& U, double& V)
{
    Face = VoyagerExcavation::DominantFace(Direction);
    return FaceUV(Direction, Face, U, V);
}
float AVoyagerResource::TakeDamage(float DamageAmount, const FDamageEvent& DamageEvent,
    AController* EventInstigator, AActor* DamageCauser)
{
    if (!HasAuthority() || !CanCollect() || !FMath::IsFinite(DamageAmount) || DamageAmount <= 0.f) return 0.f;
    Health -= DamageAmount;
    if (Health <= 0.f)
    {
        bHarvested = true;
        if (AVoyagerWorld* Builder = Cast<AVoyagerWorld>(GetOwner())) Builder->MarkResourceHarvested(ResourceKey);
        if (EventInstigator)
            if (AVoyagerPlayerState* PlayerState = EventInstigator->GetPlayerState<AVoyagerPlayerState>()) PlayerState->AddMinerals(Value);
        OnRep_State();
        ForceNetUpdate();
        SetLifeSpan(.15f);
    }
    return DamageAmount;
}
void AVoyagerResource::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AVoyagerResource, bBuried);
    DOREPLIFETIME(AVoyagerResource, bExposed);
    DOREPLIFETIME(AVoyagerResource, Value);
    DOREPLIFETIME(AVoyagerResource, Kind);
    DOREPLIFETIME_CONDITION(AVoyagerResource, RockSeed, COND_InitialOnly);
    DOREPLIFETIME(AVoyagerResource, bHarvested);
    DOREPLIFETIME(AVoyagerResource, Health);
    DOREPLIFETIME(AVoyagerResource, RestLocation);
}
