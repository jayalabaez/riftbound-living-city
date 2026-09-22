#include "VoyagerWorld.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "VoyagerData.h"
#include "VoyagerExcavation.h"
#include "VoyagerExcavationField.h"
#include "VoyagerExcavationMesher.h"
#include "ProceduralMeshComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "Components/SkyLightComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Async/Async.h"
#include <vector>

// D-048 A1 S5: the voxel presenter. Every machine presents the excavations its records
// describe: targeted columns are meshed on workers from an immutable snapshot, installed as inert
// hidden components with asynchronous collision, and committed in bounded groups only when every
// chunk and every seal toward a differing neighbour has cooked. Chaos never decides anything:
// the records did (R7). Nothing here allocates per frame beyond the engine's own component work.

using namespace VoyagerExcavation;

namespace
{
    constexpr int32 MaxExcavationJobs = 3;
    constexpr int32 MaxInFlightVoxelCooks = 2;
    constexpr double VoxelInstallBudgetMs = 0.8;
    constexpr int32 DefaultCommitMaxFlips = 12;
    constexpr int32 DefaultPerViewCap = 192;
    constexpr double StreamInCm = 30000.0, StreamOutCm = 36000.0, PinCm = 3000.0;
    constexpr double CookTimeoutSeconds = 5.0, SealWaitSeconds = .15;
    constexpr int32 MaxCookFailures = 3;
    constexpr int32 DisposePerFrame = 4;
    constexpr double ClientChunkMiB = 192.0, ServerChunkMiB = 384.0;

    uint64 Fnv(uint64 Hash, uint64 Value)
    {
        for (int32 I = 0; I < 8; ++I) { Hash ^= (Value >> (I * 8)) & 0xFFu; Hash *= 1099511628211ull; }
        return Hash;
    }
    /** The readiness predicate of the plan §3.7 (BodySetup.h, BodyInstance.h), verified in S0. */
    bool ChunkCookReady(const UProceduralMeshComponent* Mesh, const UBodySetup* SetupBefore)
    {
        if (!Mesh) return false;
        const UBodySetup* Setup = Mesh->ProcMeshBodySetup;
        return Setup && Setup != SetupBefore && Setup->bCreatedPhysicsMeshes && Setup->TriMeshGeometries.Num() > 0 &&
            Mesh->GetBodyInstance() && Mesh->GetBodyInstance()->IsValidBodyInstance();
    }
    /** Chunk memory, estimated: about 150 B per procedural mesh vertex, 4 B per index and 64 B
     * per collision triangle, which gives 0.62 MB for a 4k-triangle chunk against the 0.57 MB
     * S0 measured. The engine's own estimate serialises the component and costs 1.3-2.4 ms. */
    int64 EstimateChunkBytes(int32 Vertices, int32 Indices) { return int64(Vertices) * 150 + int64(Indices) * 4 + int64(Indices / 3) * 64; }
    /** The wall opposite to Wall on the neighbour's side. */
    int32 OppositeWall(int32 Wall) { return Wall ^ 1; }
    /** The neighbour across a wall, on the same face only (cube-edge walls are analytic by INV-2
     * when the neighbour is uncovered; a covered neighbour across a cube edge is treated as a
     * lid, which seals conservatively). */
    uint64 NeighbourAcross(uint64 Column, int32 Wall)
    {
        const int32 N = 1 << VoyagerExcavation::ColumnLevel;
        int32 X = PatchX(Column), Y = PatchY(Column);
        switch (Wall) { case 0: --X; break; case 1: ++X; break; case 2: --Y; break; default: ++Y; break; }
        if (X < 0 || X >= N || Y < 0 || Y >= N) return 0;
        return PatchKey(PatchPlanet(Column), PatchFace(Column), VoyagerExcavation::ColumnLevel, X, Y);
    }
}

struct FVoyagerPendingChunk
{
    uint64 Key = 0, Digest = 0;
    TWeakObjectPtr<UProceduralMeshComponent> Mesh;
    TWeakObjectPtr<UBodySetup> SetupBefore;
    bool bReused = false;                       // the presented chunk already has this content
    bool bReady = false;
    int32 Triangles = 0;
    int64 Bytes = 0;
};
struct FVoyagerVoxelSeal
{
    uint64 Key = 0, Column = 0; int32 Wall = 0;
    uint64 DigestA = 0, DigestB = 0;
    TWeakObjectPtr<UProceduralMeshComponent> Mesh;
    TWeakObjectPtr<UBodySetup> SetupBefore;
    bool bReady = false, bLive = false, bBuilding = false;
    double Requested = 0;
    int64 Bytes = 0;
    TFuture<VoyagerMesher::FSealMesh> Future;
    FVector Origin = FVector::ZeroVector;
};
struct FVoyagerExcavationColumn
{
    uint64 Key = 0; int32 Planet = 0;
    bool bDirty = true, bTargeted = false, bPinned = false, bFailed = false;
    int32 Failures = 0;
    double Distance = 0;
    FVector SurfaceCentre = FVector::ZeroVector;    // world space, computed once
    bool bSurfaceKnown = false;
    // Presented generation: a lid when PresentedSnapshot is null.
    TSharedPtr<const FColumnSnapshot> PresentedSnapshot;
    TMap<uint64, TWeakObjectPtr<UProceduralMeshComponent>> PresentedChunks;
    TMap<uint64, uint64> PresentedDigests;
    TMap<uint64, int64> PresentedBytes;
    uint64 PresentedWalls[4] = {0, 0, 0, 0};
    int32 LowestBand = 0, HighestBand = 0;
    // Pending generation.
    bool bPending = false, bPendingLid = false, bPendingReady = false, bPreShown = false;
    TSharedPtr<const FColumnSnapshot> PendingSnapshot;
    TArray<FVoyagerPendingChunk> PendingChunks;
    uint64 PendingWalls[4] = {0, 0, 0, 0};
    int32 PendingLowestBand = 0, PendingHighestBand = 0;
    double PendingStarted = 0, PendingInstalled = 0;
    TArray<FVoyagerVoxelChunkMesh> PendingMeshes;     // not yet installed (install budget)
    int32 PendingTriangles = 0;
};
struct FVoyagerColumnJob
{
    uint64 Column = 0;
    TFuture<FVoyagerColumnBuild> Future;
    double Started = 0;
};
/** Coverage of one record cell, cached by its digest so a cut recomputes one cell, not the planet. */
struct FVoyagerCellCoverage
{
    uint64 Digest = 0;
    int32 Planet = 0;
    TArray<lc::ExcavationPrimitive> Primitives;
    TArray<TPair<int32, uint64>> Entries;      // (primitive index, covered column)
};
struct FVoyagerExcavationPresenter
{
    TMap<uint64, FVoyagerExcavationColumn> Columns;
    TMap<uint64, FVoyagerCellCoverage> CellCoverage;                // by dedup key
    TMap<uint64, TArray<lc::ExcavationPrimitive>> ColumnPrimitives; // the snapshot input per column
    TArray<TUniquePtr<FVoyagerColumnJob>> Jobs;         // consumed at the head, in order
    TMap<uint64, FVoyagerVoxelSeal> Seals;
    TArray<TWeakObjectPtr<UProceduralMeshComponent>> DisposeQueue;
    TArray<uint64> PreShownGroup;
    TSet<uint64> Covered;                                 // every covered column of the active planet set
    TMap<int32, TArray<lc::ExcavationPrimitive>> PlanetPrimitives;
    int32 RegistryRevision = -1;
    double LastPlan = 0;
    int32 CommitMaxFlips = DefaultCommitMaxFlips, PerViewCap = DefaultPerViewCap;
    int32 Generation = 0;
    int64 ChunkBytes = 0;
    int64 NameSerial = 0;                                  // component names never repeat: a retiring one may still be disposing
    FVoyagerExcavationPresenterStats Stats;
    TArray<double> FrameHistory;
};

// ---------------------------------------------------------------- lifecycle and hooks
AVoyagerWorld* AVoyagerWorld::Find(const UWorld* World)
{
    // Units, debris and pawns ask every tick; the answer is cached per world.
    static TWeakObjectPtr<AVoyagerWorld> Cached;
    if (!World) return nullptr;
    if (AVoyagerWorld* Hit = Cached.Get()) if (Hit->GetWorld() == World && IsValid(Hit)) return Hit;
    for (TActorIterator<AVoyagerWorld> It(const_cast<UWorld*>(World)); It; ++It) { Cached = *It; return *It; }
    return nullptr;
}
FVoyagerExcavationPresenter& AVoyagerWorld::PresenterState()
{
    if (!Presenter) Presenter = MakeShared<FVoyagerExcavationPresenter>();
    return *Presenter;
}
void AVoyagerWorld::ResetExcavationPresenter()
{
    if (!Presenter) return;
    for (auto& Entry : Presenter->Columns)
    {
        for (auto& Chunk : Entry.Value.PresentedChunks) if (auto* Mesh = Chunk.Value.Get()) DisposeVoxelComponent(Mesh);
        for (auto& Pending : Entry.Value.PendingChunks) if (!Pending.bReused) if (auto* Mesh = Pending.Mesh.Get()) DisposeVoxelComponent(Mesh);
    }
    for (auto& Entry : Presenter->Seals) if (auto* Mesh = Entry.Value.Mesh.Get()) DisposeVoxelComponent(Mesh);
    for (auto& Weak : Presenter->DisposeQueue) if (auto* Mesh = Weak.Get()) DisposeVoxelComponent(Mesh);
    Presenter = MakeShared<FVoyagerExcavationPresenter>();
}
void AVoyagerWorld::MarkExcavationDirty(int32 Planet, const FBox& PlanetRelativeBounds)
{
    // The next plan pass diffs the changed cells against their cached coverage and marks exactly
    // the columns whose primitives changed.
    PresenterState().RegistryRevision = -1;
}
int32 AVoyagerWorld::VisibleUncookedVoxelCount() const
{
    int32 Count = 0;
    if (!Presenter) return 0;
    for (const auto& Entry : Presenter->Columns)
        for (const FVoyagerPendingChunk& Chunk : Entry.Value.PendingChunks)
            if (!Chunk.bReused && !Chunk.bReady) if (const auto* Mesh = Chunk.Mesh.Get()) if (Mesh->IsVisible()) ++Count;
    return Count;
}
FString AVoyagerWorld::DescribeColumn(uint64 Column) const
{
    if (!Presenter) return TEXT("no presenter");
    const FVoyagerExcavationColumn* C = Presenter->Columns.Find(Column);
    const TArray<lc::ExcavationPrimitive>* Bucket = Presenter->ColumnPrimitives.Find(Column);
    int32 Jobs = 0; for (const auto& Job : Presenter->Jobs) if (Job->Column == Column) ++Jobs;
    if (!C) return FString::Printf(TEXT("unknown covered=%d bucket=%d"), Presenter->Covered.Contains(Column), Bucket ? Bucket->Num() : 0);
    int32 Ready = 0; for (const FVoyagerPendingChunk& Chunk : C->PendingChunks) if (Chunk.bReady) ++Ready;
    return FString::Printf(TEXT("covered=%d bucket=%d targeted=%d pinned=%d dirty=%d failed=%d failures=%d pending=%d lid=%d pending_ready=%d preshown=%d pending_chunks=%d ready=%d meshes_waiting=%d presented=%d chunks=%d distance_m=%.0f jobs=%d chain_ready=%d"),
        Presenter->Covered.Contains(Column), Bucket ? Bucket->Num() : 0, C->bTargeted, C->bPinned, C->bDirty, C->bFailed, C->Failures, C->bPending, C->bPendingLid, C->bPendingReady, C->bPreShown,
        C->PendingChunks.Num(), Ready, C->PendingMeshes.Num(), C->PresentedSnapshot.IsValid(), C->PresentedChunks.Num(), C->Distance / 100.0, Jobs, IsColumnChainReady(Column));
}
float AVoyagerWorld::SkylightIntensity() const { return Skylight ? Skylight->Intensity : 0.f; }
bool AVoyagerWorld::IsOceanShellVisible(int32 Planet) const
{
    return OceanShells.IsValidIndex(Planet) && OceanShells[Planet] && OceanShells[Planet]->IsVisible();
}
bool AVoyagerWorld::IsColumnCovered(uint64 Column) const
{
    return Presenter && Presenter->Covered.Contains(Column);
}
int32 AVoyagerWorld::PresentedColumnCount() const
{
    int32 Count = 0;
    if (!Presenter) return 0;
    for (const auto& Entry : Presenter->Columns) if (Entry.Value.PresentedSnapshot.IsValid()) ++Count;
    return Count;
}
bool AVoyagerWorld::IsColumnPresented(uint64 Column) const
{
    const FVoyagerExcavationColumn* C = Presenter ? Presenter->Columns.Find(Column) : nullptr;
    return C && C->PresentedSnapshot.IsValid();
}
FVoyagerExcavationPresenterStats AVoyagerWorld::ExcavationStats() const
{
    return Presenter ? Presenter->Stats : FVoyagerExcavationPresenterStats();
}
void AVoyagerWorld::SetExcavationPerViewCap(int32 Cap) { PresenterState().PerViewCap = FMath::Max(1, Cap); }
void AVoyagerWorld::SetExcavationCommitMaxFlips(int32 Flips) { PresenterState().CommitMaxFlips = FMath::Max(1, Flips); }
void AVoyagerWorld::DisposeVoxelComponent(UProceduralMeshComponent* Mesh)
{
    if (!IsValid(Mesh)) return;
    VoxelComponents.RemoveSwap(Mesh);
    RemoveInstanceComponent(Mesh);
    Mesh->DestroyComponent();
    Mesh->SetFlags(RF_Transient);
    const FName Name = MakeUniqueObjectName(GetTransientPackage(), Mesh->GetClass(), TEXT("RetiredVoxelChunk"));
    Mesh->Rename(*Name.ToString(), GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty | REN_SkipComponentRegWork);
}
UProceduralMeshComponent* AVoyagerWorld::CreateVoxelComponent(const FString& Name, int32 Planet, const FVector& Origin)
{
    auto* Mesh = NewObject<UProceduralMeshComponent>(this, FName(*Name));
    Mesh->SetNetAddressable();
    AddInstanceComponent(Mesh);
    Mesh->SetupAttachment(GetRootComponent());
    VoxelComponents.Add(Mesh);
    Mesh->SetRelativeLocation(Origin);
    if (GroundMaterials.IsValidIndex(Planet)) Mesh->SetMaterial(0, GroundMaterials[Planet]);
    const FVector TextureOrigin = (Origin - Voyager::PlanetCenter(BuiltSystem, Planet)) / 400.0;
    Mesh->SetCustomPrimitiveDataVector3(0, FVector(TextureOrigin.X - FMath::FloorToDouble(TextureOrigin.X), TextureOrigin.Y - FMath::FloorToDouble(TextureOrigin.Y), TextureOrigin.Z - FMath::FloorToDouble(TextureOrigin.Z)));
    // Inert until committed: queries and physics exist so the cook can land, every channel ignores.
    Mesh->SetCollisionProfileName(TEXT("BlockAll"));
    Mesh->SetCollisionObjectType(ECC_WorldStatic);
    Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);
    Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    Mesh->SetGenerateOverlapEvents(false);
    Mesh->SetCanEverAffectNavigation(false);
    Mesh->bUseComplexAsSimpleCollision = true;
    Mesh->bUseAsyncCooking = true;
    // Cavity triangles face the excavated air. Their back faces must still
    // occlude sunlight arriving through the solid rock above a tunnel.
    Mesh->bCastShadowAsTwoSided = true;
    Mesh->SetMobility(EComponentMobility::Static);
    Mesh->SetVisibility(false);
    Mesh->RegisterComponent();
    return Mesh;
}

// ---------------------------------------------------------------- coverage and targets
void AVoyagerWorld::PlanExcavationTargets()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(Excavation.Targets);
    FVoyagerExcavationPresenter& P = PresenterState();
    auto* Store = UVoyagerExcavationSubsystem::Find(GetWorld());
    if (!Store) return;
    if (P.RegistryRevision != Store->Revision())
    {
        P.RegistryRevision = Store->Revision();
        // Cells whose digest changed recompute their coverage; the columns they touched before
        // or after are dirty. Removed cells release theirs.
        TSet<uint64> Dirty; TSet<uint64> Seen; bool bRebuild = false;
        for (const auto& Entry : Store->Cells())
        {
            const FVoyagerExcavationCellData& Cell = Entry.Value;
            if (Cell.System != BuiltSystem || !Cell.Fields.IsValid()) continue;
            Seen.Add(Entry.Key);
            FVoyagerCellCoverage* Cached = P.CellCoverage.Find(Entry.Key);
            if (Cached && Cached->Digest == Cell.Digest) continue;
            const int32 Planet = lc::ExcavationKeyPlanet(Cell.Key);
            FVoyagerCellCoverage Fresh; Fresh.Digest = Cell.Digest; Fresh.Planet = Planet;
            const TArray<int32>& Fields = *Cell.Fields;
            for (int32 Slot = 0; Slot + 5 <= Fields.Num(); Slot += 5) Fresh.Primitives.Add(lc::UnpackExcavationPrimitive(Fields.GetData() + Slot));
            // Unchanged primitives keep their cached columns; only new ones run the coverage rule.
            TMap<uint64, int32> Previous;
            if (Cached) for (int32 I = 0; I < Cached->Primitives.Num(); ++I) { lc::i32 F[5]; lc::PackExcavationPrimitive(Cached->Primitives[I], F); Previous.Add(Fnv(Fnv(Fnv(Fnv(Fnv(1469598103934665603ull, uint64(uint32(F[0]))), uint64(uint32(F[1]))), uint64(uint32(F[2]))), uint64(uint32(F[3]))), uint64(uint32(F[4]))), I); }
            TSet<int32> Reused;
            for (int32 I = 0; I < Fresh.Primitives.Num(); ++I)
            {
                lc::i32 F[5]; lc::PackExcavationPrimitive(Fresh.Primitives[I], F);
                const uint64 Hash = Fnv(Fnv(Fnv(Fnv(Fnv(1469598103934665603ull, uint64(uint32(F[0]))), uint64(uint32(F[1]))), uint64(uint32(F[2]))), uint64(uint32(F[3]))), uint64(uint32(F[4])));
                if (const int32* Old = Previous.Find(Hash))
                {
                    Reused.Add(*Old);
                    for (const auto& E : Cached->Entries) if (E.Key == *Old) Fresh.Entries.Add(TPair<int32, uint64>(I, E.Value));
                    continue;
                }
                TSet<uint64> Cols; CoveredColumns(Planet, Fresh.Primitives[I], Cols);
                for (uint64 Col : Cols) { Fresh.Entries.Add(TPair<int32, uint64>(I, Col)); Dirty.Add(Col); }
            }
            if (Cached) for (const auto& E : Cached->Entries) if (!Reused.Contains(E.Key)) Dirty.Add(E.Value);
            P.CellCoverage.Add(Entry.Key, MoveTemp(Fresh)); bRebuild = true;
        }
        for (auto It = P.CellCoverage.CreateIterator(); It; ++It)
            if (!Seen.Contains(It->Key)) { for (const auto& E : It->Value.Entries) Dirty.Add(E.Value); It.RemoveCurrent(); bRebuild = true; }
        if (bRebuild)
        {
            // The per-column buckets and the covered set, from the cache.
            P.ColumnPrimitives.Reset(); P.Covered.Reset(); P.PlanetPrimitives.Reset();
            for (const auto& Entry : P.CellCoverage)
            {
                TArray<lc::ExcavationPrimitive>& PlanetList = P.PlanetPrimitives.FindOrAdd(Entry.Value.Planet);
                PlanetList.Append(Entry.Value.Primitives);
                for (const auto& E : Entry.Value.Entries) { P.ColumnPrimitives.FindOrAdd(E.Value).Add(Entry.Value.Primitives[E.Key]); P.Covered.Add(E.Value); }
            }
            for (uint64 Column : P.Covered)
            {
                FVoyagerExcavationColumn& C = P.Columns.FindOrAdd(Column);
                if (C.Key == 0) { C.Key = Column; C.Planet = PatchPlanet(Column); C.bDirty = true; }
            }
            for (uint64 Column : Dirty) if (FVoyagerExcavationColumn* C = P.Columns.Find(Column)) C->bDirty = true;
        }
    }
    // Targets: covered columns within stream-in of a view (out at stream-out), nearest first
    // per view up to the cap; columns within PinCm of a pawn are pinned past the cap.
    const FVector LocalView = Views.Num() ? Views[0] : FVector::ZeroVector;
    for (auto& Entry : P.Columns)
    {
        FVoyagerExcavationColumn& C = Entry.Value;
        if (!C.bSurfaceKnown)
        {
            const FVector Direction = CubeDirection(PatchFace(C.Key), -1.0 + (PatchX(C.Key) + .5) * 2.0 / double(1 << VoyagerExcavation::ColumnLevel), -1.0 + (PatchY(C.Key) + .5) * 2.0 / double(1 << VoyagerExcavation::ColumnLevel));
            C.SurfaceCentre = Voyager::SurfacePoint(BuiltSystem, C.Planet, Direction); C.bSurfaceKnown = true;
        }
        const FVector& Surface = C.SurfaceCentre;
        double Best = TNumericLimits<double>::Max();
        for (const FVector& View : Views) Best = FMath::Min(Best, FVector::Dist(View, Surface));
        C.Distance = Best;
        C.bPinned = Best <= PinCm;
        const bool bCovered = P.Covered.Contains(C.Key);
        const double Limit = C.bTargeted ? StreamOutCm : StreamInCm;
        C.bTargeted = bCovered && Best <= Limit;
    }
    // Per-view cap: keep the nearest PerViewCap targeted columns per view (approximated by the
    // nearest across views), always keeping pinned ones.
    TArray<FVoyagerExcavationColumn*> Targeted;
    for (auto& Entry : P.Columns) if (Entry.Value.bTargeted) Targeted.Add(&Entry.Value);
    Targeted.Sort([](const FVoyagerExcavationColumn& A, const FVoyagerExcavationColumn& B) { return A.Distance != B.Distance ? A.Distance < B.Distance : A.Key < B.Key; });
    const int32 Cap = P.PerViewCap * FMath::Clamp(Views.Num(), 1, 4);
    for (int32 I = Cap; I < Targeted.Num(); ++I) if (!Targeted[I]->bPinned) Targeted[I]->bTargeted = false;
    // The forced patch chains: targeted or presented columns.
    TSet<uint64> Forced;
    for (auto& Entry : P.Columns) if (Entry.Value.bTargeted || Entry.Value.PresentedSnapshot.IsValid() || Entry.Value.bPending) Forced.Add(Entry.Key);
    if (!Forced.Difference(PresenterForcedColumns).IsEmpty() || !PresenterForcedColumns.Difference(Forced).IsEmpty()) SetPresenterForcedColumns(Forced);
    P.Stats.Covered = P.Covered.Num();
    int32 T = 0, Pr = 0; for (const auto& Entry : P.Columns) { if (Entry.Value.bTargeted) ++T; if (Entry.Value.PresentedSnapshot.IsValid()) ++Pr; }
    P.Stats.Targeted = T; P.Stats.Presented = Pr;
}

// ---------------------------------------------------------------- jobs
void AVoyagerWorld::StartExcavationJobs()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(Excavation.JobStart);
    FVoyagerExcavationPresenter& P = PresenterState();
    if (P.Jobs.Num() >= MaxExcavationJobs) return;
    // Nearest dirty targeted column with no pending build, or a presented column that is no
    // longer targeted (a retire is a pending lid and needs no job).
    TArray<FVoyagerExcavationColumn*> Candidates;
    for (auto& Entry : P.Columns)
    {
        FVoyagerExcavationColumn& C = Entry.Value;
        if (C.bFailed || C.bPending) continue;
        bool bQueued = false; for (const auto& Job : P.Jobs) if (Job->Column == C.Key) { bQueued = true; break; }
        if (bQueued) continue;
        if (C.bTargeted && C.bDirty) Candidates.Add(&C);
    }
    Candidates.Sort([](const FVoyagerExcavationColumn& A, const FVoyagerExcavationColumn& B) { return A.Distance != B.Distance ? A.Distance < B.Distance : A.Key < B.Key; });
    const bool bAttributes = GetNetMode() != NM_DedicatedServer;
    for (FVoyagerExcavationColumn* C : Candidates)
    {
        if (P.Jobs.Num() >= MaxExcavationJobs) break;
        const TArray<lc::ExcavationPrimitive>* Bucket = P.ColumnPrimitives.Find(C->Key);
        static const TArray<lc::ExcavationPrimitive> Empty;
        TSharedRef<FColumnSnapshot> Snapshot = MakeShared<FColumnSnapshot>();
        SnapshotColumn(BuiltSystem, C->Planet, C->Key, Bucket ? *Bucket : Empty, *Snapshot);
        C->bDirty = false;
        // Unchanged content: nothing to build.
        if (C->PresentedSnapshot.IsValid() && C->PresentedSnapshot->Digest == Snapshot->Digest) continue;
        if (!C->PresentedSnapshot.IsValid() && Snapshot->Primitives.IsEmpty()) continue;
        auto Job = MakeUnique<FVoyagerColumnJob>();
        Job->Column = C->Key; Job->Started = FPlatformTime::Seconds();
        TSharedRef<const FColumnSnapshot> Input = Snapshot;
        Job->Future = Async(EAsyncExecution::ThreadPool, [Input, bAttributes]() { return BuildColumn(*Input, bAttributes); });
        P.Jobs.Add(MoveTemp(Job));
        // The snapshot the pending generation will present.
        C->PendingSnapshot = Input;
    }
}
void AVoyagerWorld::ConsumeExcavationJobs()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(Excavation.JobConsume);
    FVoyagerExcavationPresenter& P = PresenterState();
    // FIFO: the head result only, in enqueue order (R10), never in readiness order.
    while (P.Jobs.Num() > 0 && P.Jobs[0]->Future.IsReady())
    {
        TUniquePtr<FVoyagerColumnJob> Job = MoveTemp(P.Jobs[0]); P.Jobs.RemoveAt(0);
        FVoyagerColumnBuild Build = Job->Future.Consume();          // moved, never copied
        FVoyagerExcavationColumn* C = P.Columns.Find(Job->Column);
        if (!C || !C->PendingSnapshot.IsValid() || C->PendingSnapshot->Digest != Build.SnapshotDigest) continue;
        P.Stats.WorkerMsTotal += Build.WorkerMs; ++P.Stats.Builds;
        P.Stats.WorstWorkerMs = FMath::Max(P.Stats.WorstWorkerMs, Build.WorkerMs);
        C->bPending = true; C->bPendingLid = false; C->bPendingReady = false; C->bPreShown = false;
        C->PendingChunks.Reset(); C->PendingMeshes = MoveTemp(Build.Chunks);
        for (int32 W = 0; W < 4; ++W) C->PendingWalls[W] = Build.WallDigests[W];
        C->PendingLowestBand = Build.LowestBand; C->PendingHighestBand = Build.HighestBand;
        C->PendingStarted = FPlatformTime::Seconds(); C->PendingTriangles = 0;
        // Chunks whose content the presented generation already has are reused, not rebuilt.
        for (int32 I = C->PendingMeshes.Num() - 1; I >= 0; --I)
        {
            const FVoyagerVoxelChunkMesh& M = C->PendingMeshes[I];
            const uint64* Presented = C->PresentedDigests.Find(M.Key);
            if (Presented && *Presented == M.ContentDigest && C->PresentedChunks.Contains(M.Key))
            {
                FVoyagerPendingChunk Reuse; Reuse.Key = M.Key; Reuse.Digest = M.ContentDigest; Reuse.Mesh = C->PresentedChunks[M.Key]; Reuse.bReused = true; Reuse.bReady = true;
                Reuse.Bytes = C->PresentedBytes.FindRef(M.Key);
                C->PendingChunks.Add(Reuse); C->PendingMeshes.RemoveAt(I);
            }
        }
    }
}
void AVoyagerWorld::InstallPendingVoxels()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(Excavation.Install);
    FVoyagerExcavationPresenter& P = PresenterState();
    const double Started = FPlatformTime::Seconds();
    int32 Cooking = 0;
    for (const auto& Entry : P.Columns) for (const FVoyagerPendingChunk& Chunk : Entry.Value.PendingChunks) if (!Chunk.bReady && !Chunk.bReused) ++Cooking;
    for (const auto& Seal : P.Seals) if (Seal.Value.Mesh.IsValid() && !Seal.Value.bReady) ++Cooking;
    TArray<FVoyagerExcavationColumn*> Waiting;
    for (auto& Entry : P.Columns) if (Entry.Value.bPending && Entry.Value.PendingMeshes.Num() > 0) Waiting.Add(&Entry.Value);
    Waiting.Sort([](const FVoyagerExcavationColumn& A, const FVoyagerExcavationColumn& B) { return A.Distance < B.Distance; });
    for (FVoyagerExcavationColumn* C : Waiting)
    {
        while (C->PendingMeshes.Num() > 0)
        {
            if (Cooking >= MaxInFlightVoxelCooks || (FPlatformTime::Seconds() - Started) * 1000.0 >= VoxelInstallBudgetMs) return;
            FVoyagerVoxelChunkMesh Mesh = MoveTemp(C->PendingMeshes.Last()); C->PendingMeshes.Pop();
            const FString Name = FString::Printf(TEXT("Vox_%llx_%llx_%lld"), Mesh.Key, Mesh.ContentDigest, ++P.NameSerial);
            const double CreateStarted = FPlatformTime::Seconds();
            UProceduralMeshComponent* Component = CreateVoxelComponent(Name, C->Planet, Mesh.Origin);
            const double CreateMs = (FPlatformTime::Seconds() - CreateStarted) * 1000.0;
            FVoyagerPendingChunk Pending; Pending.Key = Mesh.Key; Pending.Digest = Mesh.ContentDigest; Pending.Mesh = Component;
            Pending.SetupBefore = Component->ProcMeshBodySetup; Pending.Triangles = Mesh.Indices.Num() / 3;
            TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
            const double InstallStarted = FPlatformTime::Seconds();
            Component->CreateMeshSection_LinearColor(0, Mesh.Vertices, Mesh.Indices, Mesh.Normals, Mesh.UVs, Colors, Tangents, true);
            const double Ms = (FPlatformTime::Seconds() - InstallStarted) * 1000.0;
            Pending.Bytes = EstimateChunkBytes(Mesh.Vertices.Num(), Mesh.Indices.Num());
            static double LastInstallLog = 0;
            if (CreateMs + Ms > 1.0 && FPlatformTime::Seconds() - LastInstallLog > .5)
            {
                LastInstallLog = FPlatformTime::Seconds();
                UE_LOG(LogTemp, Warning, TEXT("VOYAGER EXCAVATION INSTALL SLOW create_ms=%.2f upload_ms=%.2f triangles=%d"), CreateMs, Ms, Pending.Triangles);
            }
            C->PendingChunks.Add(Pending); C->PendingTriangles += Pending.Triangles;
            ++P.Stats.Installs; P.Stats.InstallMsTotal += Ms; P.Stats.WorstInstallMs = FMath::Max(P.Stats.WorstInstallMs, Ms);
            ++Cooking;
        }
        C->PendingInstalled = FPlatformTime::Seconds();
    }
}
void AVoyagerWorld::PollVoxelReadiness()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(Excavation.CookReady);
    FVoyagerExcavationPresenter& P = PresenterState();
    const double Now = FPlatformTime::Seconds();
    for (auto& Entry : P.Columns)
    {
        FVoyagerExcavationColumn& C = Entry.Value;
        if (!C.bPending || C.bPendingReady) continue;
        // Chunks are polled whether or not the column still has meshes to install: a finished
        // cook frees an in-flight slot for the next mesh. A column with more chunks than the
        // in-flight cap would otherwise never progress.
        bool bAll = true;
        for (FVoyagerPendingChunk& Chunk : C.PendingChunks)
        {
            if (Chunk.bReady) continue;
            if (ChunkCookReady(Chunk.Mesh.Get(), Chunk.SetupBefore.Get())) { Chunk.bReady = true; ++P.Stats.CooksFinished; }
            else bAll = false;
        }
        if (C.PendingMeshes.Num() > 0) continue;                   // still installing
        if (bAll && IsColumnChainReady(C.Key)) { C.bPendingReady = true; continue; }
        // Cooked but waiting for the forced chain, which streams under its own budget: not a
        // timeout. The S8 benchmark's 60 columns at once timed out 125 times this way and rebuilt.
        if (bAll) { C.PendingInstalled = Now; continue; }
        if (Now - C.PendingInstalled > CookTimeoutSeconds && C.PendingInstalled > 0)
        {
            // Rebuild after a timeout; give up after three, leaving the lid.
            for (FVoyagerPendingChunk& Chunk : C.PendingChunks) if (!Chunk.bReused) if (auto* Mesh = Chunk.Mesh.Get()) P.DisposeQueue.Add(Mesh);
            C.PendingChunks.Reset(); C.bPending = false; C.PendingSnapshot.Reset(); C.bDirty = true;
            if (++C.Failures >= MaxCookFailures) { C.bFailed = true; ++P.Stats.Failures; UE_LOG(LogTemp, Error, TEXT("VOYAGER EXCAVATION COOK FAILED column=%llx"), C.Key); }
            else UE_LOG(LogTemp, Warning, TEXT("VOYAGER EXCAVATION COOK TIMEOUT column=%llx attempt=%d"), C.Key, C.Failures);
        }
    }
    for (auto& Entry : P.Seals)
    {
        FVoyagerVoxelSeal& Seal = Entry.Value;
        if (Seal.bBuilding && Seal.Future.IsReady() && (FPlatformTime::Seconds() - Now) * 1000.0 < VoxelInstallBudgetMs)
        {
            VoyagerMesher::FSealMesh Mesh = Seal.Future.Consume(); Seal.bBuilding = false;
            const FString Name = FString::Printf(TEXT("Seal_%llx_%d_%llx_%lld"), Seal.Column, Seal.Wall, Seal.DigestA ^ Seal.DigestB, ++P.NameSerial);
            UProceduralMeshComponent* Component = CreateVoxelComponent(Name, PatchPlanet(Seal.Column), Seal.Origin);
            Seal.Mesh = Component; Seal.SetupBefore = Component->ProcMeshBodySetup;
            TArray<FVector> Vertices; TArray<int32> Indices; TArray<FVector> Normals; TArray<FVector2D> UVs; TArray<FLinearColor> Colors; TArray<FProcMeshTangent> Tangents;
            for (size_t V = 0; V < Mesh.Positions.size() / 3; ++V) Vertices.Add(FVector(Mesh.Positions[V * 3], Mesh.Positions[V * 3 + 1], Mesh.Positions[V * 3 + 2]));
            for (uint32_t I : Mesh.Indices) Indices.Add(int32(I));
            const double InstallStarted = FPlatformTime::Seconds();
            Component->CreateMeshSection_LinearColor(0, Vertices, Indices, Normals, UVs, Colors, Tangents, Indices.Num() > 0);
            const double Ms = (FPlatformTime::Seconds() - InstallStarted) * 1000.0;
            ++P.Stats.Installs; P.Stats.InstallMsTotal += Ms; P.Stats.WorstInstallMs = FMath::Max(P.Stats.WorstInstallMs, Ms);
            Seal.Bytes = EstimateChunkBytes(Vertices.Num(), Indices.Num());
            if (Indices.Num() == 0) Seal.bReady = true;              // an empty seal needs no cook
            ++P.Stats.SealsBuilt;
        }
        if (!Seal.bReady && Seal.Mesh.IsValid() && ChunkCookReady(Seal.Mesh.Get(), Seal.SetupBefore.Get())) Seal.bReady = true;
    }
}

// ---------------------------------------------------------------- seals
uint64 AVoyagerWorld::SealKeyFor(uint64 Column, int32 Wall, uint64 DigestA, uint64 DigestB)
{
    return Fnv(Fnv(Fnv(Fnv(1469598103934665603ull, Column), uint64(Wall)), DigestA), DigestB);
}
void AVoyagerWorld::RequestSeal(FVoyagerExcavationColumn& C, int32 Wall, const FVoyagerExcavationColumn* Neighbour)
{
    FVoyagerExcavationPresenter& P = PresenterState();
    const uint64 DigestA = C.PendingWalls[Wall];
    const uint64 DigestB = Neighbour && Neighbour->PresentedSnapshot.IsValid() ? Neighbour->PresentedWalls[OppositeWall(Wall)] : 0;
    const uint64 Key = SealKeyFor(C.Key, Wall, DigestA, DigestB);
    if (P.Seals.Contains(Key)) return;
    FVoyagerVoxelSeal& Seal = P.Seals.Add(Key);
    Seal.Key = Key; Seal.Column = C.Key; Seal.Wall = Wall; Seal.DigestA = DigestA; Seal.DigestB = DigestB; Seal.bBuilding = true; Seal.Requested = FPlatformTime::Seconds();
    // The job's immutable inputs: both sides' primitives, the wall's lattice and the radial range.
    TSharedRef<const FColumnSnapshot> A = C.PendingSnapshot.ToSharedRef();
    TSharedPtr<const FColumnSnapshot> B = Neighbour ? Neighbour->PresentedSnapshot : nullptr;
    const int32 System = BuiltSystem, Planet = C.Planet, Face = PatchFace(C.Key);
    const double N = double(1 << VoyagerExcavation::ColumnLevel), Span = 2.0 / N;
    const double U0 = -1.0 + PatchX(C.Key) * Span, V0 = -1.0 + PatchY(C.Key) * Span;
    const int32 LowBand = C.PendingLowestBand, HighBand = C.PendingHighestBand;
    const FVector Origin = Voyager::SurfacePoint(System, Planet, CubeDirection(Face, U0 + Span * .5, V0 + Span * .5));
    Seal.Origin = Origin;
    Seal.Future = Async(EAsyncExecution::ThreadPool, [A, B, System, Planet, Face, U0, V0, Span, Wall, LowBand, HighBand, Origin]()
    {
        const int32 PlanetRadiusCm = int32(Voyager::PlanetRadius(System, Planet));
        const double R = double(PlanetRadiusCm); const int32 T = LayerCm(PlanetRadiusCm);
        const int32 W = LatticeCells, H = (HighBand - LowBand + 1) * LatticeCells;
        const double RadiusBase = R + LowBand * double(LatticeCells * T);
        const FVector Centre = Voyager::PlanetCenter(System, Planet);
        std::vector<uint8_t> Mask(size_t(W) * H, 0), Above(size_t(W + 1) * (H + 1), 0);
        std::vector<double> Corners(size_t(W + 1) * (H + 1) * 3), Surface(size_t(W + 1) * 3);
        std::vector<FVector> Dirs(size_t(W + 1)); std::vector<double> Hs(size_t(W + 1));
        for (int32 I = 0; I <= W; ++I)
        {
            const double U = Wall == 0 ? U0 : Wall == 1 ? U0 + Span : U0 + Span * I / W;
            const double V = Wall == 2 ? V0 : Wall == 3 ? V0 + Span : V0 + Span * I / W;
            Dirs[size_t(I)] = CubeDirection(Face, U, V); Hs[size_t(I)] = R + Voyager::TerrainHeight(System, Planet, Dirs[size_t(I)]);
            const FVector S = Centre + Dirs[size_t(I)] * Hs[size_t(I)] - Origin; Surface[size_t(I) * 3] = S.X; Surface[size_t(I) * 3 + 1] = S.Y; Surface[size_t(I) * 3 + 2] = S.Z;
        }
        std::vector<uint8_t> AirA(size_t(W + 1) * (H + 1), 0), SolidB(size_t(W + 1) * (H + 1), 0);
        static const TArray<lc::ExcavationPrimitive> Empty;
        const TArray<lc::ExcavationPrimitive>& PA = A->Primitives; const TArray<lc::ExcavationPrimitive>& PB = B.IsValid() ? B->Primitives : Empty;
        for (int32 K = 0; K <= H; ++K)
        {
            const double Radius = RadiusBase + K * T;
            for (int32 I = 0; I <= W; ++I)
            {
                const size_t Index = size_t(K) * (W + 1) + size_t(I);
                const FVector Rel = Dirs[size_t(I)] * Radius; const FVector Pos = Centre + Rel - Origin;
                Corners[Index * 3] = Pos.X; Corners[Index * 3 + 1] = Pos.Y; Corners[Index * 3 + 2] = Pos.Z;
                Above[Index] = Radius > Hs[size_t(I)] ? 1 : 0;
                AirA[Index] = Density(System, Planet, Rel, PA) <= 0 ? 1 : 0;
                SolidB[Index] = Density(System, Planet, Rel, PB) > 0 ? 1 : 0;
            }
        }
        for (int32 K = 0; K < H; ++K) for (int32 I = 0; I < W; ++I)
        {
            const size_t C00 = size_t(K) * (W + 1) + size_t(I), C01 = C00 + W + 1;
            const size_t Cs[4] = {C00, C00 + 1, C01, C01 + 1};
            bool bFlag = false; for (size_t Cn : Cs) if (AirA[Cn] && SolidB[Cn]) bFlag = true;
            if (bFlag) Mask[size_t(K) * W + size_t(I)] = 1;
        }
        VoyagerMesher::FSealMesh Out;
        VoyagerMesher::BuildWallSeal(W, H, Mask, Corners, Surface, Above, Out);
        return Out;
    });
}

// ---------------------------------------------------------------- planner
void AVoyagerWorld::CommitPreShownGroup()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(Excavation.Commit);
    FVoyagerExcavationPresenter& P = PresenterState();
    if (P.PreShownGroup.IsEmpty()) return;
    const double Started = FPlatformTime::Seconds();
    int32 Flips = 0;
    FBox Changed(ForceInit);
    const int32 ChangedPlanet=PatchPlanet(P.PreShownGroup[0]);
    for (uint64 Key : P.PreShownGroup)
    {
        FVoyagerExcavationColumn* C = P.Columns.Find(Key); if (!C) continue;
        // New chunks block; replaced chunks go inert and hidden, then to disposal. Only a chunk
        // the new generation reuses keeps its mesh: a rebuilt chunk with the same key replaces
        // the old mesh, which a first version left visible and blocking (a stale wall at the
        // face of a tunnel dug live, found by the S7 bore).
        TSet<uint64> Kept;
        for (FVoyagerPendingChunk& Chunk : C->PendingChunks)
        {
            if (Chunk.bReused) Kept.Add(Chunk.Key);
            if (auto* Mesh = Chunk.Mesh.Get()) { if (!Chunk.bReused) { Mesh->SetVisibility(true); Mesh->SetCollisionResponseToAllChannels(ECR_Block); ++Flips; } }
        }
        for (auto& Old : C->PresentedChunks)
        {
            if (Kept.Contains(Old.Key)) continue;
            if (auto* Mesh = Old.Value.Get()) { Mesh->SetCollisionResponseToAllChannels(ECR_Ignore); Mesh->SetVisibility(false); P.DisposeQueue.Add(Mesh); ++Flips; P.ChunkBytes -= C->PresentedBytes.FindRef(Old.Key); }
        }
        // Swap the surface lid in the same transaction as its cooked voxel replacement.
        // A generic LOD visibility budget must not leave a solid cap above an open crater.
        if(auto* Lid=Chunks.Find(Key);Lid&&Lid->Terrain)
        {
            Lid->bVisible=C->bPendingLid;
            Lid->Terrain->SetVisibility(C->bPendingLid);
            Lid->Terrain->SetCollisionEnabled(C->bPendingLid&&Lid->bCollision?ECollisionEnabled::QueryAndPhysics:ECollisionEnabled::NoCollision);
        }
        C->PresentedChunks.Reset(); C->PresentedDigests.Reset(); C->PresentedBytes.Reset();
        for (const FVoyagerPendingChunk& Chunk : C->PendingChunks)
        {
            C->PresentedChunks.Add(Chunk.Key, Chunk.Mesh); C->PresentedDigests.Add(Chunk.Key, Chunk.Digest); C->PresentedBytes.Add(Chunk.Key, Chunk.Bytes);
            if (!Chunk.bReused) P.ChunkBytes += Chunk.Bytes;
        }
        for (int32 W = 0; W < 4; ++W) C->PresentedWalls[W] = C->PendingWalls[W];
        C->LowestBand = C->PendingLowestBand; C->HighestBand = C->PendingHighestBand;
        C->PresentedSnapshot = C->bPendingLid ? nullptr : C->PendingSnapshot;
        // A retired column builds again when it is targeted again.
        if (C->bPendingLid) C->bDirty = true;
        C->PendingSnapshot.Reset(); C->PendingChunks.Reset(); C->bPending = false; C->bPendingReady = false; C->bPreShown = false;
        const double N = double(1 << VoyagerExcavation::ColumnLevel), Span = 2.0 / N;
        const FVector Dir = CubeDirection(PatchFace(Key), -1.0 + (PatchX(Key) + .5) * Span, -1.0 + (PatchY(Key) + .5) * Span);
        const FVector Surface = Voyager::SurfacePoint(BuiltSystem, C->Planet, Dir) - Voyager::PlanetCenter(BuiltSystem, C->Planet);
        const double Reach=Voyager::PlanetRadius(BuiltSystem,C->Planet)*Span;
        Changed += FBox(Surface-FVector(Reach),Surface+FVector(Reach));
    }
    // Seals: the group's seals go live; seals whose wall no longer differs retire.
    for (auto& Entry : P.Seals)
    {
        FVoyagerVoxelSeal& Seal = Entry.Value;
        if (!P.PreShownGroup.Contains(Seal.Column) || !Seal.bReady) continue;
        if (auto* Mesh = Seal.Mesh.Get()) { Mesh->SetVisibility(true); Mesh->SetCollisionResponseToAllChannels(ECR_Block); ++Flips; }
        Seal.bLive = true;
    }
    RetireStaleSeals();
    ++P.Generation; ++P.Stats.Commits; P.Stats.LastCommitFlips = Flips; P.Stats.WorstCommitFlips = FMath::Max(P.Stats.WorstCommitFlips, Flips);
    P.PreShownGroup.Reset();
    // Presented columns hide their level-17 patch; retired ones show it again, in this frame.
    UpdatePatchVisibility();
    const double Ms = (FPlatformTime::Seconds() - Started) * 1000.0;
    P.Stats.CommitMsTotal += Ms; P.Stats.WorstCommitMs = FMath::Max(P.Stats.WorstCommitMs, Ms);
    if (Changed.IsValid) OnExcavationPresented.Broadcast(ChangedPlanet, Changed);
}
void AVoyagerWorld::RetireStaleSeals()
{
    FVoyagerExcavationPresenter& P = PresenterState();
    for (auto It = P.Seals.CreateIterator(); It; ++It)
    {
        FVoyagerVoxelSeal& Seal = It->Value;
        const FVoyagerExcavationColumn* C = P.Columns.Find(Seal.Column);
        const uint64 Neighbour = NeighbourAcross(Seal.Column, Seal.Wall);
        const FVoyagerExcavationColumn* Nb = Neighbour ? P.Columns.Find(Neighbour) : nullptr;
        const uint64 WantA = C ? C->PresentedWalls[Seal.Wall] : 0;
        const uint64 WantB = Nb && Nb->PresentedSnapshot.IsValid() ? Nb->PresentedWalls[OppositeWall(Seal.Wall)] : 0;
        const bool bWanted = C && C->PresentedSnapshot.IsValid() && WantA != WantB && Seal.DigestA == WantA && Seal.DigestB == WantB;
        if (bWanted || Seal.bBuilding || (!Seal.bLive && FPlatformTime::Seconds() - Seal.Requested < 10.0)) continue;
        if (auto* Mesh = Seal.Mesh.Get()) { Mesh->SetCollisionResponseToAllChannels(ECR_Ignore); Mesh->SetVisibility(false); P.DisposeQueue.Add(Mesh); }
        It.RemoveCurrent();
    }
}
void AVoyagerWorld::PlanExcavationCommit()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(Excavation.PreShow);
    FVoyagerExcavationPresenter& P = PresenterState();
    if (!P.PreShownGroup.IsEmpty()) return;
    const double Now = FPlatformTime::Seconds();
    // Retires: a presented column no longer targeted becomes a pending lid.
    for (auto& Entry : P.Columns)
    {
        FVoyagerExcavationColumn& C = Entry.Value;
        if (!C.bTargeted && C.PresentedSnapshot.IsValid() && !C.bPending)
        {
            C.bPending = true; C.bPendingLid = true; C.bPendingReady = true; C.PendingChunks.Reset(); C.PendingMeshes.Reset();
            for (int32 W = 0; W < 4; ++W) C.PendingWalls[W] = 0;
            C.PendingLowestBand = C.LowestBand; C.PendingHighestBand = C.HighestBand; C.PendingStarted = Now;
            C.PendingSnapshot = MakeShared<FColumnSnapshot>();       // an empty snapshot: the lid
        }
    }
    // Seed: the nearest column whose pending build is fully ready.
    FVoyagerExcavationColumn* Seed = nullptr;
    for (auto& Entry : P.Columns)
    {
        FVoyagerExcavationColumn& C = Entry.Value;
        if (!C.bPending || !C.bPendingReady) continue;
        if (!C.bPendingLid && !IsColumnChainReady(C.Key)) continue;
        if (!Seed || C.Distance < Seed->Distance) Seed = &C;
    }
    if (!Seed) return;
    // Grow: breadth-first over ready neighbours whose pending wall digests match on the shared
    // wall, until the flip count would exceed the cap. One column is never split.
    TArray<uint64> Group; Group.Add(Seed->Key);
    auto FlipsOf = [&](const FVoyagerExcavationColumn& C)
    {
        int32 Flips = 0; for (const FVoyagerPendingChunk& Chunk : C.PendingChunks) if (!Chunk.bReused) ++Flips;
        for (const auto& Old : C.PresentedChunks) { bool bKept = false; for (const FVoyagerPendingChunk& Chunk : C.PendingChunks) if (Chunk.Key == Old.Key) bKept = true; if (!bKept) ++Flips; }
        return Flips;
    };
    int32 Flips = FlipsOf(*Seed);
    if (Flips > P.CommitMaxFlips) UE_LOG(LogTemp, Display, TEXT("VOYAGER EXCAVATION COMMIT single column exceeds flips cap column=%llx flips=%d"), Seed->Key, Flips);
    for (int32 I = 0; I < Group.Num(); ++I)
    {
        const FVoyagerExcavationColumn* C = P.Columns.Find(Group[I]); if (!C) continue;
        for (int32 Wall = 0; Wall < 4; ++Wall)
        {
            const uint64 Nk = NeighbourAcross(C->Key, Wall); if (!Nk || Group.Contains(Nk)) continue;
            FVoyagerExcavationColumn* Nb = P.Columns.Find(Nk);
            if (!Nb || !Nb->bPending || !Nb->bPendingReady || (!Nb->bPendingLid && !IsColumnChainReady(Nk))) continue;
            if (Nb->PendingWalls[OppositeWall(Wall)] != C->PendingWalls[Wall]) continue;
            const int32 Extra = FlipsOf(*Nb);
            if (Flips + Extra > P.CommitMaxFlips) continue;
            Flips += Extra; Group.Add(Nk);
        }
    }
    // Seals: every wall from the group to a column outside it whose presented digest differs.
    bool bSealsReady = true;
    for (uint64 Key : Group)
    {
        FVoyagerExcavationColumn* C = P.Columns.Find(Key); if (!C) continue;
        for (int32 Wall = 0; Wall < 4; ++Wall)
        {
            const uint64 Nk = NeighbourAcross(C->Key, Wall);
            if (Nk && Group.Contains(Nk)) continue;
            const FVoyagerExcavationColumn* Nb = Nk ? P.Columns.Find(Nk) : nullptr;
            const uint64 DigestB = Nb && Nb->PresentedSnapshot.IsValid() ? Nb->PresentedWalls[OppositeWall(Wall)] : 0;
            if (C->PendingWalls[Wall] == DigestB) continue;
            if (C->bPendingLid && DigestB == 0) continue;           // both sides plain
            const uint64 SealKey = SealKeyFor(C->Key, Wall, C->PendingWalls[Wall], DigestB);
            const FVoyagerVoxelSeal* Seal = P.Seals.Find(SealKey);
            if (Seal && Seal->bReady) continue;
            // The neighbour is close behind with the same wall: wait a moment rather than seal.
            if (Nb && Nb->bPending && !Nb->bPendingLid && Nb->PendingWalls[OppositeWall(Wall)] == C->PendingWalls[Wall] && Now - Nb->PendingStarted < SealWaitSeconds) { bSealsReady = false; continue; }
            if (!Seal) { if (C->bPendingLid) { /* a lid retire toward carved space needs a seal from the lid's side */ } RequestSeal(*C, Wall, Nb); }
            bSealsReady = false;
        }
    }
    if (!bSealsReady) return;
    // Stage cooked resources; reveal and retire together next frame. Showing both
    // generations here produces coplanar depth/AO artifacts across the untouched rim.
    const bool bLocalViewer = GetNetMode() != NM_DedicatedServer;
    int32 Triangles = 0;
    for (uint64 Key : Group)
    {
        FVoyagerExcavationColumn* C = P.Columns.Find(Key); if (!C) continue;
        for (FVoyagerPendingChunk& Chunk : C->PendingChunks) if (!Chunk.bReused) if (auto* Mesh = Chunk.Mesh.Get()) { Triangles += Chunk.Triangles; }
        C->bPreShown = true;
    }
    P.PreShownGroup = Group; P.Stats.LastPreShowTriangles = Triangles;
    if (!bLocalViewer) CommitPreShownGroup();                       // nothing to show: commit now
}
void AVoyagerWorld::DisposeVoxels()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(Excavation.Dispose);
    FVoyagerExcavationPresenter& P = PresenterState();
    int32 Done = 0;
    while (P.DisposeQueue.Num() > 0 && Done < DisposePerFrame)
    {
        TWeakObjectPtr<UProceduralMeshComponent> Weak = P.DisposeQueue[0]; P.DisposeQueue.RemoveAt(0);
        if (auto* Mesh = Weak.Get()) { DisposeVoxelComponent(Mesh); ++Done; ++P.Stats.Disposed; }
    }
}
void AVoyagerWorld::EnforceExcavationMemory()
{
    FVoyagerExcavationPresenter& P = PresenterState();
    const double CapMiB = GetNetMode() == NM_Client ? ClientChunkMiB : ServerChunkMiB;
    P.Stats.ChunkMiB = double(P.ChunkBytes) / (1024.0 * 1024.0);
    if (P.Stats.ChunkMiB <= CapMiB) return;
    // Evict the farthest unpinned presented column: it retires as a pending lid next plan.
    FVoyagerExcavationColumn* Farthest = nullptr;
    for (auto& Entry : P.Columns) { FVoyagerExcavationColumn& C = Entry.Value; if (C.PresentedSnapshot.IsValid() && !C.bPinned && !C.bPending && (!Farthest || C.Distance > Farthest->Distance)) Farthest = &C; }
    if (Farthest) { Farthest->bTargeted = false; ++P.Stats.Evictions; }
}
void AVoyagerWorld::TickExcavationPresenter(float DeltaSeconds)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(Excavation.Presenter);
    if (BuiltSystem == INDEX_NONE) return;
    FVoyagerExcavationPresenter& P = PresenterState();
    const double Started = FPlatformTime::Seconds();
    // Each phase is timed; a phase over 20 ms is logged with the presenter's counts so a slow
    // frame names its cause.
    double PhaseStart = Started; const TCHAR* Phase = TEXT("");
    auto Mark = [&](const TCHAR* Name)
    {
        const double Now = FPlatformTime::Seconds();
        static double LastSlowLog = 0;
        if ((Now - PhaseStart) * 1000.0 > 2.0 && Now - LastSlowLog > .5 && (LastSlowLog = Now) > 0)
            UE_LOG(LogTemp, Warning, TEXT("VOYAGER EXCAVATION PRESENTER SLOW phase=%s ms=%.1f covered=%d columns=%d targeted=%d jobs=%d seals=%d"), Phase, (Now - PhaseStart) * 1000.0, P.Covered.Num(), P.Columns.Num(), P.Stats.Targeted, P.Jobs.Num(), P.Seals.Num());
        PhaseStart = Now; Phase = Name;
    };
    Phase = TEXT("commit"); CommitPreShownGroup(); Mark(TEXT("consume"));
    ConsumeExcavationJobs(); Mark(TEXT("install"));
    InstallPendingVoxels(); Mark(TEXT("poll"));
    PollVoxelReadiness(); Mark(TEXT("targets"));
    if (Started - P.LastPlan >= .24 || P.RegistryRevision == -1) { P.LastPlan = Started; PlanExcavationTargets(); }
    Mark(TEXT("plan"));
    PlanExcavationCommit(); Mark(TEXT("dispose"));
    DisposeVoxels(); Mark(TEXT("memory"));
    EnforceExcavationMemory(); Mark(TEXT("jobs"));
    StartExcavationJobs(); Mark(TEXT("end"));
    const double Ms = (FPlatformTime::Seconds() - Started) * 1000.0;
    P.Stats.LastFrameMs = Ms; P.Stats.FrameMsTotal += Ms; ++P.Stats.Frames; P.Stats.WorstFrameMs = FMath::Max(P.Stats.WorstFrameMs, Ms);
    P.Stats.Generation = P.Generation; P.Stats.Jobs = P.Jobs.Num(); P.Stats.Seals = P.Seals.Num();
    int32 Pending = 0, ChunkCount = 0; for (const auto& Entry : P.Columns) { if (Entry.Value.bPending) ++Pending; ChunkCount += Entry.Value.PresentedChunks.Num(); }
    P.Stats.PendingBuilds = Pending; P.Stats.Chunks = ChunkCount;
}

// ---------------------------------------------------------------- presented-snapshot queries
namespace
{
    const TArray<lc::ExcavationPrimitive>* PresentedPrimitives(const FVoyagerExcavationPresenter* P, int32 Planet, const FVector& PlanetRelative)
    {
        if (!P) return nullptr;
        const uint64 Column = VoyagerExcavation::ColumnOf(Planet, PlanetRelative.GetSafeNormal());
        const FVoyagerExcavationColumn* C = P->Columns.Find(Column);
        return C && C->PresentedSnapshot.IsValid() ? &C->PresentedSnapshot->Primitives : nullptr;
    }
}
double AVoyagerWorld::ExcavationSolidDepth(int32 Planet, const FVector& WorldPoint) const
{
    const FVector Rel = WorldPoint - Voyager::PlanetCenter(BuiltSystem, Planet);
    static const TArray<lc::ExcavationPrimitive> Empty;
    const TArray<lc::ExcavationPrimitive>* Prims = PresentedPrimitives(Presenter.Get(), Planet, Rel);
    return Density(BuiltSystem, Planet, Rel, Prims ? *Prims : Empty);
}
bool AVoyagerWorld::ExcavationGroundBelow(int32 Planet, const FVector& From, double UpCm, double DownCm, FVector& Out) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(Excavation.Query);
    const FVector Centre = Voyager::PlanetCenter(BuiltSystem, Planet);
    const FVector Rel = From - Centre; const double Length = Rel.Size(); if (Length < 1.0) return false;
    const FVector Dir = Rel / Length;
    static const TArray<lc::ExcavationPrimitive> Empty;
    const TArray<lc::ExcavationPrimitive>* Prims = PresentedPrimitives(Presenter.Get(), Planet, Rel);
    // The direction is fixed along a radial march, so the analytic surface is one terrain
    // sample; with no presented primitives the answer is that surface, at no further cost.
    const double Hs = Voyager::PlanetRadius(BuiltSystem, Planet) + Voyager::TerrainHeight(BuiltSystem, Planet, Dir);
    if (!Prims || Prims->IsEmpty())
    {
        if (Hs <= Length + UpCm && Hs >= Length - DownCm) { Out = Centre + Dir * Hs; return true; }
        return false;
    }
    const TArray<lc::ExcavationPrimitive>& List = *Prims;
    auto Solid = [&](double R)
    {
        double D = Hs - R; const FVector P = Dir * R;
        for (const lc::ExcavationPrimitive& Prim : List)
        {
            const FVector A(Prim.ax, Prim.ay, Prim.az), Dd(Prim.dx, Prim.dy, Prim.dz); const double DD = Dd.SizeSquared();
            const double T = DD > 0 ? FMath::Clamp(FVector::DotProduct(P - A, Dd) / DD, 0.0, 1.0) : 0.0;
            D = FMath::Min(D, FVector::Dist(P, A + Dd * T) - double(Prim.radiusCm));
        }
        return D > 0;
    };
    const double Step = FMath::Max(1.0, double(LayerCm(int32(Voyager::PlanetRadius(BuiltSystem, Planet)))) * .5);
    double Previous = Length + UpCm; bool bPreviousSolid = Solid(Previous);
    for (double R = Previous - Step; R >= Length - DownCm; R -= Step)
    {
        const bool bSolid = Solid(R);
        if (bSolid && !bPreviousSolid)
        {
            double Lo = R, Hi = Previous;                            // solid at Lo, air at Hi
            for (int32 I = 0; I < 8; ++I) { const double Mid = (Lo + Hi) * .5; if (Solid(Mid)) Lo = Mid; else Hi = Mid; }
            Out = Centre + Dir * Lo; return true;
        }
        Previous = R; bPreviousSolid = bSolid;
    }
    return false;
}
bool AVoyagerWorld::ExcavationTopSurface(int32 Planet, const FVector& Direction, FVector& Out) const
{
    const FVector Dir = Direction.GetSafeNormal();
    const double Hs = Voyager::PlanetRadius(BuiltSystem, Planet) + Voyager::TerrainHeight(BuiltSystem, Planet, Dir);
    return ExcavationGroundBelow(Planet, Voyager::PlanetCenter(BuiltSystem, Planet) + Dir * (Hs + 1.0), 0.0, 45000.0, Out);
}
bool AVoyagerWorld::IsExcavationHold(const FVector& PawnLocation) const
{
    if (!Presenter) return false;
    const int32 Planet = Voyager::NearestPlanet(BuiltSystem, PawnLocation);
    const FVector Rel = PawnLocation - Voyager::PlanetCenter(BuiltSystem, Planet);
    const uint64 Column = VoyagerExcavation::ColumnOf(Planet, Rel.GetSafeNormal());
    // The pawn's column and its neighbours: targeted but not presented here, holding a
    // primitive within 300 cm of the pawn.
    const TArray<lc::ExcavationPrimitive>* Prims = Presenter->PlanetPrimitives.Find(Planet);
    if (!Prims) return false;
    for (int32 DX = -1; DX <= 1; ++DX) for (int32 DY = -1; DY <= 1; ++DY)
    {
        uint64 K = Column;
        if (DX) K = NeighbourAcross(K, DX < 0 ? 0 : 1); if (!K) continue;
        if (DY) K = NeighbourAcross(K, DY < 0 ? 2 : 3); if (!K) continue;
        const FVoyagerExcavationColumn* C = Presenter->Columns.Find(K);
        if (!C || !C->bTargeted || C->PresentedSnapshot.IsValid()) continue;
        for (const lc::ExcavationPrimitive& P : *Prims)
        {
            const FVector A(P.ax, P.ay, P.az), D(P.dx, P.dy, P.dz); const double DD = D.SizeSquared();
            const double T = DD > 0 ? FMath::Clamp(FVector::DotProduct(Rel - A, D) / DD, 0.0, 1.0) : 0.0;
            if (FVector::Dist(Rel, A + D * T) - P.radiusCm <= 300.0) return true;
        }
    }
    return false;
}
