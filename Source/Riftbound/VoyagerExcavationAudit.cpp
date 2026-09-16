#include "VoyagerWorld.h"
#include "VoyagerGameMode.h"
#include "VoyagerData.h"
#include "VoyagerExcavation.h"
#include "VoyagerSettlement.h"
#include "VoyagerDestruction.h"
#include "livingcity/world/Excavation.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/StrongObjectPtr.h"
#include <limits>
#include "ProceduralMeshComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/Package.h"

// D-048 option A, step S0: measure before any excavation budget is fixed. Runtime mesh
// components with the settings voxel chunks will use are installed on the real world actor,
// cooked asynchronously with inert collision, flipped to blocking, shown and disposed. Nothing
// here changes gameplay; every probe sits far above the explorer and is removed.
namespace VoyagerExcavationAudit
{
struct FCase
{
    const TCHAR* Name;
    int32 GridQuads;   // heightfield of GridQuads x GridQuads quads; 0 for the tube
    int32 Burst;       // components installed in the same frame
    int32 Samples;
};
const FCase Cases[]={
    {TEXT("grid_2k"),32,1,20},{TEXT("grid_4k"),45,1,20},{TEXT("grid_8k"),64,1,20},{TEXT("grid_16k"),90,1,20},
    {TEXT("tube_4k"),0,1,20},{TEXT("burst8_4k"),45,8,6}};
constexpr int32 CaseCount=UE_ARRAY_COUNT(Cases);

struct FStats
{
    TArray<double> InstallMs,CookMs,CookFrames,FinishFrameMs,FlipMs,FlipOverlapMs,PreShowFrameMs,DisposeMs;
    int32 Triangles=0,Failures=0;
    int64 CpuBytes=0,CollisionBytes=0;
};
struct FProbe
{
    TWeakObjectPtr<UProceduralMeshComponent> Mesh;
    TWeakObjectPtr<UBodySetup> SetupBefore;
    double Installed=0;uint64 InstallFrame=0;bool bReady=false;
};
enum class EStep{Settle,Create,WaitReady,Flip,PreShow,MeasurePreShow,Dispose,Done};
struct FRun
{
    TWeakObjectPtr<UWorld> World;
    EStep Step=EStep::Settle;
    int32 Case=0,Sample=0,Checks=0;
    double Started=0,StepStarted=0,LastTick=0,FrameMs=0;
    uint64 Frame=0;
    TArray<double> IdleFrames;
    TArray<FProbe> Probes;
    FStats Stats[CaseCount];
    bool Finished=false;
};
TUniquePtr<FRun> Run;
void Pass(const TCHAR* Name){++Run->Checks;UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT PASS %s"),Name);}
void Fail(const TCHAR* Name){Run->Finished=true;UE_LOG(LogTemp,Error,TEXT("VOYAGER EXCAVATION AUDIT FAIL %s"),Name);FPlatformMisc::RequestExit(false);}

double Percentile(TArray<double> Values,double P)
{
    if(Values.IsEmpty())return 0;
    Values.Sort();
    return Values[FMath::Clamp(FMath::CeilToInt(P*Values.Num())-1,0,Values.Num()-1)];
}
/** A rolling heightfield or a closed tube, in component space, with triangles facing outward. */
void BuildMesh(const FCase& Case,int32 Sample,TArray<FVector>& Vertices,TArray<int32>& Indices,TArray<FVector>& Normals,TArray<FVector2D>& UVs)
{
    const double Phase=Sample*.37;
    if(Case.GridQuads>0)
    {
        const int32 N=Case.GridQuads;
        for(int32 Y=0;Y<=N;++Y)for(int32 X=0;X<=N;++X)
        {
            const double U=double(X)/N,V=double(Y)/N;
            Vertices.Add(FVector(U*1100.0,V*1100.0,120.0*FMath::Sin(U*9.1+Phase)*FMath::Cos(V*7.3-Phase)+35.0*FMath::Sin(U*41.0+V*29.0)));
            Normals.Add(FVector::UpVector);UVs.Add(FVector2D(U,V));
        }
        for(int32 Y=0;Y<N;++Y)for(int32 X=0;X<N;++X)
        {
            const int32 A=Y*(N+1)+X,B=A+1,C=A+N+1,D=C+1;
            Indices.Append({A,C,B,B,C,D});
        }
        return;
    }
    // A tunnel bore: 32 sides, 63 rings, facing its axis.
    constexpr int32 Sides=32,Rings=63;
    for(int32 R=0;R<=Rings;++R)for(int32 S=0;S<Sides;++S)
    {
        const double A=S*2.0*PI/Sides,Radius=110.0+8.0*FMath::Sin(R*.9+S*1.7+Phase);
        const FVector Out(FMath::Cos(A),FMath::Sin(A),0);
        Vertices.Add(Out*Radius+FVector(0,0,R*17.0));Normals.Add(-Out);UVs.Add(FVector2D(double(S)/Sides,double(R)/Rings));
    }
    for(int32 R=0;R<Rings;++R)for(int32 S=0;S<Sides;++S)
    {
        const int32 A=R*Sides+S,B=R*Sides+(S+1)%Sides,C=A+Sides,D=B+Sides;
        Indices.Append({A,B,C,B,D,C});
    }
}
bool IsCookReady(const FProbe& Probe)
{
    const UProceduralMeshComponent* Mesh=Probe.Mesh.Get();if(!Mesh)return false;
    const UBodySetup* Setup=Mesh->ProcMeshBodySetup;
    return Setup&&Setup!=Probe.SetupBefore.Get()&&Setup->bCreatedPhysicsMeshes&&Setup->TriMeshGeometries.Num()>0&&
        Mesh->GetBodyInstance()&&Mesh->GetBodyInstance()->IsValidBodyInstance();
}
void Dispose(AActor* Owner,UProceduralMeshComponent* Mesh)
{
    Owner->RemoveInstanceComponent(Mesh);Mesh->DestroyComponent();Mesh->SetFlags(RF_Transient);
    const FName Name=MakeUniqueObjectName(GetTransientPackage(),Mesh->GetClass(),TEXT("RetiredExcavationProbe"));
    Mesh->Rename(*Name.ToString(),GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional|REN_DoNotDirty|REN_SkipComponentRegWork);
}
void WriteReport()
{
    TSharedRef<FJsonObject> Root=MakeShared<FJsonObject>();
    Root->SetNumberField(TEXT("idle_frame_ms_p50"),Percentile(Run->IdleFrames,.5));
    Root->SetNumberField(TEXT("idle_frame_ms_p95"),Percentile(Run->IdleFrames,.95));
    TArray<TSharedPtr<FJsonValue>> CaseValues;
    for(int32 Index=0;Index<CaseCount;++Index)
    {
        const FStats& S=Run->Stats[Index];
        TSharedRef<FJsonObject> Object=MakeShared<FJsonObject>();
        Object->SetStringField(TEXT("case"),Cases[Index].Name);
        Object->SetNumberField(TEXT("burst"),Cases[Index].Burst);
        Object->SetNumberField(TEXT("samples"),S.InstallMs.Num());
        Object->SetNumberField(TEXT("triangles"),S.Triangles);
        Object->SetNumberField(TEXT("failures"),S.Failures);
        Object->SetNumberField(TEXT("cpu_section_bytes"),double(S.CpuBytes));
        Object->SetNumberField(TEXT("collision_bytes"),double(S.CollisionBytes));
        auto Add=[&](const TCHAR* Name,const TArray<double>& Values)
        {
            Object->SetNumberField(FString(Name)+TEXT("_p50"),Percentile(Values,.5));
            Object->SetNumberField(FString(Name)+TEXT("_p95"),Percentile(Values,.95));
            Object->SetNumberField(FString(Name)+TEXT("_max"),Percentile(Values,1.));
        };
        Add(TEXT("install_ms"),S.InstallMs);Add(TEXT("cook_ms"),S.CookMs);Add(TEXT("cook_frames"),S.CookFrames);
        Add(TEXT("finish_frame_ms"),S.FinishFrameMs);Add(TEXT("flip_ms"),S.FlipMs);Add(TEXT("flip_overlap_ms"),S.FlipOverlapMs);
        Add(TEXT("preshow_frame_ms"),S.PreShowFrameMs);Add(TEXT("dispose_ms"),S.DisposeMs);
        CaseValues.Add(MakeShared<FJsonValueObject>(Object));
        UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION PROBE case=%s burst=%d samples=%d tris=%d install_ms_p95=%.3f install_ms_max=%.3f cook_ms_p95=%.1f cook_frames_p95=%.0f finish_frame_ms_p95=%.3f finish_frame_ms_max=%.3f flip_ms_p95=%.4f flip_overlap_ms_p95=%.4f preshow_frame_ms_p95=%.3f dispose_ms_p95=%.3f cpu_bytes=%lld collision_bytes=%lld failures=%d"),
            Cases[Index].Name,Cases[Index].Burst,S.InstallMs.Num(),S.Triangles,Percentile(S.InstallMs,.95),Percentile(S.InstallMs,1.),Percentile(S.CookMs,.95),
            Percentile(S.CookFrames,.95),Percentile(S.FinishFrameMs,.95),Percentile(S.FinishFrameMs,1.),Percentile(S.FlipMs,.95),Percentile(S.FlipOverlapMs,.95),
            Percentile(S.PreShowFrameMs,.95),Percentile(S.DisposeMs,.95),S.CpuBytes,S.CollisionBytes,S.Failures);
    }
    Root->SetArrayField(TEXT("cases"),CaseValues);
    FString Json;auto Writer=TJsonWriterFactory<>::Create(&Json);FJsonSerializer::Serialize(Root,Writer);
    FString Folder;if(!FParse::Value(FCommandLine::Get(),TEXT("VoyagerExcavationOutput="),Folder))Folder=FPaths::ProjectLogDir();
    IFileManager::Get().MakeDirectory(*Folder,true);
    FFileHelper::SaveStringToFile(Json,*(Folder/TEXT("VoyagerExcavationProbe.json")));
}
void TickProbe(UWorld* World,ELevelTick Type,float Delta)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerExcavationAudit"))||!FParse::Param(FCommandLine::Get(),TEXT("VoyagerExcavationProbe"))||!World||!World->IsGameWorld())return;
    auto* PC=World->GetFirstPlayerController();
    AVoyagerWorld* Terrain=nullptr;for(TActorIterator<AVoyagerWorld> It(World);It;++It){Terrain=*It;break;}
    if(!PC||!PC->GetPawn()||!Terrain||World->GetTimeSeconds()<8.f)return;
    if(!Run){Run=MakeUnique<FRun>();Run->World=World;Run->Started=Run->StepStarted=Run->LastTick=FPlatformTime::Seconds();}
    if(Run->Finished||Run->World.Get()!=World)return;
    // Wall time between post-actor ticks: this frame's whole game-thread cost, including work
    // the engine defers past any timer placed around a call.
    const double Now=FPlatformTime::Seconds();
    Run->FrameMs=(Now-Run->LastTick)*1000.0;Run->LastTick=Now;++Run->Frame;
    if(Now-Run->Started>240){Fail(TEXT("TIMEOUT"));return;}
    const FCase& Case=Cases[FMath::Min(Run->Case,CaseCount-1)];
    FStats& Stats=Run->Stats[FMath::Min(Run->Case,CaseCount-1)];
    const auto* State=World->GetGameState<AVoyagerState>();if(!State)return;
    const FVector Explorer=PC->GetPawn()->GetActorLocation();
    const FVector Up=Voyager::SurfaceNormal(State->SystemSeed,Voyager::NearestPlanet(State->SystemSeed,Explorer),Explorer);

    switch(Run->Step)
    {
    case EStep::Settle:
        if(Now-Run->StepStarted<2.0)return;
        Run->IdleFrames.Add(Run->FrameMs);
        if(Run->IdleFrames.Num()<240)return;
        Pass(TEXT("EXCAVATION_PROBE_READY"));
        Run->Step=EStep::Create;return;
    case EStep::Create:
    {
        Run->Probes.Reset();
        for(int32 Index=0;Index<Case.Burst;++Index)
        {
            TArray<FVector> Vertices;TArray<int32> Indices;TArray<FVector> Normals;TArray<FVector2D> UVs;
            BuildMesh(Case,Run->Sample+Index,Vertices,Indices,Normals,UVs);
            const double Started=FPlatformTime::Seconds();
            // The settings voxel chunks will use: inert async collision, no overlaps, hidden.
            const FString Name=FString::Printf(TEXT("ExcavationProbe_%d_%d_%d"),Run->Case,Run->Sample,Index);
            auto* Mesh=NewObject<UProceduralMeshComponent>(Terrain,FName(*Name));
            Mesh->SetNetAddressable();Terrain->AddInstanceComponent(Mesh);Mesh->SetupAttachment(Terrain->GetRootComponent());
            Mesh->SetRelativeLocation(PC->GetPawn()->GetActorLocation()+Up*(500000.0+Index*3000.0));
            Mesh->SetCollisionProfileName(TEXT("BlockAll"));Mesh->SetCollisionObjectType(ECC_WorldStatic);
            Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);Mesh->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
            Mesh->SetGenerateOverlapEvents(false);Mesh->SetCanEverAffectNavigation(false);
            Mesh->bUseComplexAsSimpleCollision=true;Mesh->bUseAsyncCooking=true;Mesh->SetMobility(EComponentMobility::Static);
            Mesh->SetVisibility(false);Mesh->RegisterComponent();
            FProbe& Probe=Run->Probes.AddDefaulted_GetRef();Probe.Mesh=Mesh;Probe.SetupBefore=Mesh->ProcMeshBodySetup;
            TArray<FLinearColor> Colors;TArray<FProcMeshTangent> Tangents;
            Mesh->CreateMeshSection_LinearColor(0,Vertices,Indices,Normals,UVs,Colors,Tangents,true);
            Stats.InstallMs.Add((FPlatformTime::Seconds()-Started)*1000.0);
            Probe.Installed=FPlatformTime::Seconds();Probe.InstallFrame=Run->Frame;
            Stats.Triangles=Indices.Num()/3;
            Stats.CpuBytes=int64(Vertices.Num())*sizeof(FProcMeshVertex)+int64(Indices.Num())*sizeof(uint32);
        }
        Run->Step=EStep::WaitReady;Run->StepStarted=Now;return;
    }
    case EStep::WaitReady:
    {
        bool bAll=true,bAnyNew=false;
        for(FProbe& Probe:Run->Probes)
        {
            if(Probe.bReady)continue;
            if(IsCookReady(Probe))
            {
                Probe.bReady=true;bAnyNew=true;
                Stats.CookMs.Add((Now-Probe.Installed)*1000.0);Stats.CookFrames.Add(double(Run->Frame-Probe.InstallFrame));
            }
            else bAll=false;
        }
        // The frame on which a cook finished carries the engine's physics-state recreation.
        if(bAnyNew)Stats.FinishFrameMs.Add(Run->FrameMs);
        if(!bAll)
        {
            if(Now-Run->StepStarted>5.0){++Stats.Failures;UE_LOG(LogTemp,Error,TEXT("VOYAGER EXCAVATION PROBE COOK TIMEOUT case=%s sample=%d"),Case.Name,Run->Sample);Run->Step=EStep::Dispose;}
            return;
        }
        if(Stats.CollisionBytes==0)
            if(const auto* Mesh=Run->Probes[0].Mesh.Get())if(Mesh->ProcMeshBodySetup)
                Stats.CollisionBytes=Mesh->ProcMeshBodySetup->GetResourceSizeBytes(EResourceSizeMode::EstimatedTotal);
        Run->Step=EStep::Flip;return;
    }
    case EStep::Flip:
        for(FProbe& Probe:Run->Probes)if(auto* Mesh=Probe.Mesh.Get())
        {
            double Started=FPlatformTime::Seconds();
            Mesh->SetCollisionResponseToAllChannels(ECR_Block);
            Stats.FlipMs.Add((FPlatformTime::Seconds()-Started)*1000.0);
            // The same flip when overlap events are left on, which re-queries overlaps.
            Mesh->SetCollisionResponseToAllChannels(ECR_Ignore);Mesh->SetGenerateOverlapEvents(true);
            Started=FPlatformTime::Seconds();
            Mesh->SetCollisionResponseToAllChannels(ECR_Block);
            Stats.FlipOverlapMs.Add((FPlatformTime::Seconds()-Started)*1000.0);
            Mesh->SetGenerateOverlapEvents(false);
        }
        Run->Step=EStep::PreShow;return;
    case EStep::PreShow:
        // Showing builds the scene proxy at the end of this frame, outside any timer here.
        for(FProbe& Probe:Run->Probes)if(auto* Mesh=Probe.Mesh.Get())Mesh->SetVisibility(true);
        Run->Step=EStep::MeasurePreShow;return;
    case EStep::MeasurePreShow:
        Stats.PreShowFrameMs.Add(Run->FrameMs);
        Run->Step=EStep::Dispose;return;
    case EStep::Dispose:
        for(FProbe& Probe:Run->Probes)if(auto* Mesh=Probe.Mesh.Get())
        {
            const double Started=FPlatformTime::Seconds();
            Dispose(Terrain,Mesh);
            Stats.DisposeMs.Add((FPlatformTime::Seconds()-Started)*1000.0);
        }
        Run->Probes.Reset();
        if(++Run->Sample>=Case.Samples){Run->Sample=0;++Run->Case;}
        Run->Step=Run->Case>=CaseCount?EStep::Done:EStep::Create;return;
    case EStep::Done:
    {
        WriteReport();
        int32 Failures=0;for(const FStats& S:Run->Stats)Failures+=S.Failures;
        if(Failures>0){Fail(TEXT("EXCAVATION_PROBE_COOK_TIMEOUTS"));return;}
        Pass(TEXT("EXCAVATION_PROBE_ALL_COOKS_READY"));
        Run->Finished=true;
        UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT COMPLETE PASS checks=%d seconds=%.2f"),Run->Checks,Now-Run->Started);
        FPlatformMisc::RequestExit(false);return;
    }
    }
}

// ---------------------------------------------------------------- S3: records, protection, persistence
// The default audit (-VoyagerExcavationAudit without -VoyagerExcavationProbe). Cuts come from
// direct subsystem calls: no player input creates cuts before S7.
namespace Records
{
enum class EStage{Settle,CellAddressing,InvalidCuts,AirBurst,DepthLimit,FillCell,CheckFill,Protection,MergeProtection,Persistence,DiskWrite,Debounce,DebounceWait,ForceColumns,WatchForced,ReleaseColumns,WatchRelease,Report,Done,
    ClientGuard,ClientCells,ClientWatch};
struct FRun
{
    TWeakObjectPtr<UWorld> World;
    EStage Stage=EStage::Settle;
    int32 Checks=0,Planet=0,System=1,Fill=0,FillApplied=0,FillOther=0,DebounceBase=0;
    double Started=0,StageStarted=0,LastClientLog=0,RemoteSeen=-1;
    bool bExpectLogged=false;
    uint32 FixtureKey=0;
    int32 LastClientRevision=-1;
    FVector Fixture=FVector::UpVector;
    TArray<FVector> Carved;
    TSet<uint64> Forced;
    int32 ForcedFrames=0;
    FRandomStream Random{7};
    uint64 GoodDigest=0;
    TStrongObjectPtr<UVoyagerSave> Good;
    bool Finished=false;
};
TUniquePtr<FRun> R;
void Pass(const TCHAR* Name){++R->Checks;UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT PASS %s"),Name);}
void Fail(const TCHAR* Name){R->Finished=true;UE_LOG(LogTemp,Error,TEXT("VOYAGER EXCAVATION AUDIT FAIL %s"),Name);FPlatformMisc::RequestExit(false);}
void Next(double Now,EStage Stage){R->Stage=Stage;R->StageStarted=Now;}
FVoyagerExcavationCutRequest Cut(const FVector& WorldCentre,double Radius,uint8 Kind=0)
{
    FVoyagerExcavationCutRequest Q;Q.WorldCentre=WorldCentre;Q.RadiusCm=Radius;Q.Kind=Kind;Q.Source=EVoyagerCutSource::Audit;return Q;
}
FVector At(const FVector& Direction,double Height){return Voyager::SurfacePoint(R->System,R->Planet,Direction,Height);}
/** A direction rotated Degrees from Up about the X axis, then about Z by Turn degrees. */
FVector Tilted(double Degrees,double Turn){return FQuat(FVector::UpVector,FMath::DegreesToRadians(Turn)).RotateVector(FQuat(FVector::ForwardVector,FMath::DegreesToRadians(Degrees)).RotateVector(FVector::UpVector));}
UVoyagerSave* SaveWith(int32 Schema,const TArray<FVoyagerExcavationArchive>& Archives)
{
    auto* Save=NewObject<UVoyagerSave>();Save->WrittenSchema=Schema;Save->ExcavationArchives=Archives;return Save;
}
void LogDigest(const TCHAR* Who,const UVoyagerExcavationSubsystem* Store)
{
    UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT %s DIGEST system=%d cells=%d primitives=%d digest=%016llx rejected=%d"),Who,R->System,Store->CellCount(),Store->PrimitiveCount(),Store->SystemDigest(R->System),Store->RejectedReplicas());
    for(const auto& Entry:Store->Cells())UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT %s CELL key=%u digest=%016llx"),Who,Entry.Value.Key,Entry.Value.Digest);
}
void Tick(UWorld* World,ELevelTick Type,float Delta)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerExcavationAudit"))||FParse::Param(FCommandLine::Get(),TEXT("VoyagerExcavationProbe"))||!World||!World->IsGameWorld())return;
    auto* PC=World->GetFirstPlayerController();
    auto* Store=UVoyagerExcavationSubsystem::Find(World);
    const auto* State=World->GetGameState<AVoyagerState>();
    if(!PC||!PC->GetPawn()||!Store||!State||World->GetTimeSeconds()<8.f)return;
    if(!R){R=MakeUnique<FRun>();R->World=World;R->Started=R->StageStarted=FPlatformTime::Seconds();R->System=State->SystemSeed;R->Planet=State->PlanetIndex;}
    if(R->Finished||R->World.Get()!=World)return;
    const double Now=FPlatformTime::Seconds();
    if(Now-R->Started>300){Fail(TEXT("TIMEOUT"));return;}
    const int32 System=R->System,Planet=R->Planet;
    const double Radius=Voyager::PlanetRadius(System,Planet);
    if(World->GetNetMode()==NM_Client)
    {
        switch(R->Stage)
        {
        case EStage::Settle:
            Next(Now,EStage::ClientGuard);return;
        case EStage::ClientGuard:
            // A late joiner already holds cells; what it must never do is queue or apply a cut.
            if(Store->QueueCut(Cut(At(FVector::UpVector,-100),400))||Store->QueuedCuts()!=0||Store->AppliedCuts()!=0){Fail(TEXT("REMOTE_ACCEPTED_CUT"));return;}
            Pass(TEXT("REMOTE_EXCAVATION_AUTHORITY_GUARD"));Next(Now,EStage::ClientCells);return;
        case EStage::ClientCells:
            if(Store->CellCount()<1)return;
            Pass(TEXT("REMOTE_CELLS_ARRIVE"));Next(Now,EStage::ClientWatch);return;
        case EStage::ClientWatch:
            // Every change is reported; the script compares the last report with the host's.
            if(Store->Revision()!=R->LastClientRevision&&Now-R->LastClientLog>=1.0)
            {
                R->LastClientRevision=Store->Revision();R->LastClientLog=Now;LogDigest(TEXT("CLIENT"),Store);
                if(Store->RejectedReplicas()>0){Fail(TEXT("REMOTE_CELL_REJECTED"));return;}
            }
            return;
        default:return;
        }
    }
    switch(R->Stage)
    {
    case EStage::Settle:
    {
        if(Now-R->StageStarted<2.0)return;
        if(Voyager::IsCityPlanet(System,Planet)){Fail(TEXT("FIXTURE_ON_CITY_PLANET"));return;}
        // A fixture at least 2 km from the pole and from every site: 3 degrees from the pole is
        // about 31 km; turn until no site is within 20 km.
        bool bFound=false;
        for(int32 Turn=0;Turn<12&&!bFound;++Turn)
        {
            const FVector D=Tilted(3.0,Turn*30.0);
            if(AVoyagerSettlement::IsWithinSite(System,Planet,D,2000000.0))continue;
            R->Fixture=D;bFound=true;
        }
        if(!bFound){Fail(TEXT("NO_FIXTURE"));return;}
        // Nudge the fixture until a 90 m square around it lies in one record cell, so the fill
        // stage's craters all land in that cell.
        auto KeyAt=[&](const FVector& D,uint32& Key)
        {
            const FVector Rel=At(D,0)-Voyager::PlanetCenter(System,Planet);
            return lc::ExcavationCellOf(Planet,int32(FMath::RoundToInt64(Rel.X)),int32(FMath::RoundToInt64(Rel.Y)),int32(FMath::RoundToInt64(Rel.Z)),Key);
        };
        uint32 Key=0;bool bOneCell=false;
        for(int32 Nudge=0;Nudge<40&&!bOneCell;++Nudge)
        {
            const FQuat Frame=FQuat::FindBetweenNormals(FVector::UpVector,R->Fixture);
            if(!KeyAt(R->Fixture,Key))break;
            bOneCell=true;
            for(const FVector& Corner:{FVector(4500,4500,0),FVector(-4500,4500,0),FVector(4500,-4500,0),FVector(-4500,-4500,0)})
            {
                uint32 Other=0;
                if(!KeyAt((R->Fixture*Radius+Frame.RotateVector(Corner)).GetSafeNormal(),Other)||Other!=Key){bOneCell=false;break;}
            }
            if(!bOneCell)R->Fixture=(R->Fixture*Radius+Frame.RotateVector(FVector(4000,1500,0))).GetSafeNormal();
        }
        if(!bOneCell){Fail(TEXT("FIXTURE_CELL"));return;}
        const FVector Relative=At(R->Fixture,0)-Voyager::PlanetCenter(System,Planet);
        const double Protection=Store->ProtectionDistanceCm(System,Planet,Relative);
        R->FixtureKey=Key;
        UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT FIXTURE system=%d planet=%d radius_km=%.0f cell=%u protection_distance_m=%.0f cells=%d"),System,Planet,Radius/100000.0,Key,Protection/100.0,Store->CellCount());
        if(Protection<200000.0){Fail(TEXT("FIXTURE_TOO_CLOSE_TO_PROTECTION"));return;}
        Pass(TEXT("EXCAVATION_FIXTURE_READY"));Next(Now,EStage::CellAddressing);return;
    }
    case EStage::CellAddressing:
    {
        // The pure integer cell of a point agrees with the host's face and gnomonic (u, v).
        int32 Sampled=0,Mismatched=0;
        for(int32 I=0;I<10000;++I)
        {
            const FVector D=R->Random.GetUnitVector();
            int32 Face=0;double U=0,V=0;
            if(!AVoyagerWorld::ColumnOf(D,Face,U,V))continue;
            const double CU=(U+1.0)*4096.0,CV=(V+1.0)*4096.0;
            const double FU=CU-FMath::Floor(CU),FV=CV-FMath::Floor(CV);
            if(FU<1e-4||FU>1-1e-4||FV<1e-4||FV>1-1e-4||FMath::Abs(FMath::Abs(U)-1)<1e-6||FMath::Abs(FMath::Abs(V)-1)<1e-6)continue;
            const FVector P=D*Radius;
            uint32 Key=0;
            if(!lc::ExcavationCellOf(Planet,int32(FMath::RoundToInt64(P.X)),int32(FMath::RoundToInt64(P.Y)),int32(FMath::RoundToInt64(P.Z)),Key))continue;
            ++Sampled;
            const int32 X=FMath::Min(8191,int32(FMath::Floor(CU))),Y=FMath::Min(8191,int32(FMath::Floor(CV)));
            if(lc::ExcavationKeyFace(Key)!=Face||lc::ExcavationKeyX(Key)!=X||lc::ExcavationKeyY(Key)!=Y||lc::ExcavationKeyPlanet(Key)!=Planet)++Mismatched;
        }
        UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT ADDRESSING sampled=%d mismatched=%d"),Sampled,Mismatched);
        if(Sampled<9000||Mismatched>0){Fail(TEXT("CORE_CELL_MATCHES_HOST_FACEUV"));return;}
        Pass(TEXT("CORE_CELL_MATCHES_HOST_FACEUV"));Next(Now,EStage::InvalidCuts);return;
    }
    case EStage::InvalidCuts:
    {
        const uint64 Before=Store->SystemDigest(System);const int32 Cells=Store->CellCount();
        FVoyagerExcavationCutOutcome O;
        const FVector Surface=At(R->Fixture,-200);
        bool bClean=true;
        bClean&=!Store->CutNow(Cut(Surface,0),O)&&!O.Changed();
        bClean&=!Store->CutNow(Cut(Surface,std::numeric_limits<double>::infinity()),O)&&!O.Changed();
        bClean&=!Store->CutNow(Cut(Surface,400,7),O)&&!O.Changed();
        bClean&=!Store->CutNow(Cut(FVector(std::numeric_limits<double>::quiet_NaN()),400),O)&&!O.Changed();
        bClean&=!Store->CutNow(Cut(Voyager::PlanetCenter(System,Planet),400),O)&&!O.Changed();
        if(!bClean||Store->SystemDigest(System)!=Before||Store->CellCount()!=Cells){Fail(TEXT("INVALID_CUTS_REJECTED_WITHOUT_MUTATION"));return;}
        Pass(TEXT("INVALID_CUTS_REJECTED_WITHOUT_MUTATION"));Next(Now,EStage::AirBurst);return;
    }
    case EStage::AirBurst:
    {
        const int32 Cells=Store->CellCount();FVoyagerExcavationCutOutcome O;
        if(Store->CutNow(Cut(At(R->Fixture,3000),400),O)||O.Outcome!=2||Store->CellCount()!=Cells){Fail(TEXT("AIR_BURST_LEAVES_NO_CUT"));return;}
        Pass(TEXT("AIR_BURST_LEAVES_NO_CUT"));Next(Now,EStage::DepthLimit);return;
    }
    case EStage::DepthLimit:
    {
        const int32 Cells=Store->CellCount();FVoyagerExcavationCutOutcome O;
        const bool bChanged=Store->CutNow(Cut(At(R->Fixture,-45000),400),O);
        UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT DEPTH outcome=%d radius=%d"),O.Outcome,O.RadiusCm);
        if(bChanged||(O.Outcome!=3&&O.Outcome!=4)||Store->CellCount()!=Cells){Fail(TEXT("DEPTH_LIMIT_REFUSES_WITH_NOTICE"));return;}
        Pass(TEXT("DEPTH_LIMIT_REFUSES_WITH_NOTICE"));Next(Now,EStage::FillCell);return;
    }
    case EStage::FillCell:
    {
        // 1,000 half-buried craters in one cell, 100 per frame, so merges run and nothing carved
        // is ever restored: every earlier crater centre stays carved.
        for(int32 I=0;I<100&&R->Fill<1000;++I,++R->Fill)
        {
            FVector D;uint32 Key=0;
            for(int32 Try=0;Try<64;++Try)
            {
                const FVector Offset=FVector(R->Random.FRandRange(-4000,4000),R->Random.FRandRange(-4000,4000),0);
                D=(R->Fixture*Radius+FQuat::FindBetweenNormals(FVector::UpVector,R->Fixture).RotateVector(Offset)).GetSafeNormal();
                const FVector Rel=At(D,0)-Voyager::PlanetCenter(System,Planet);
                if(lc::ExcavationCellOf(Planet,int32(FMath::RoundToInt64(Rel.X)),int32(FMath::RoundToInt64(Rel.Y)),int32(FMath::RoundToInt64(Rel.Z)),Key)&&Key==R->FixtureKey)break;
                Key=0;
            }
            if(Key!=R->FixtureKey)continue;
            const double Rad=R->Random.FRandRange(300,600);
            const FVector Centre=At(D,-Rad*.5-R->Random.FRandRange(0,3000));
            FVoyagerExcavationCutOutcome O;
            if(Store->CutNow(Cut(Centre,Rad),O)){++R->FillApplied;if(R->Fill>=200&&R->Carved.Num()<300)R->Carved.Add(Centre-Voyager::PlanetCenter(System,Planet));}
            else ++R->FillOther;
            if(O.bRecordFull){Fail(TEXT("FULL_CELL_REFUSALS_ZERO"));return;}
        }
        if(R->Fill<1000)return;
        Next(Now,EStage::CheckFill);return;
    }
    case EStage::CheckFill:
    {
        int32 Restored=0;for(const FVector& P:R->Carved)if(!Store->IsCarvedAuthoritative(System,Planet,P))++Restored;
        int32 Primitives=0;for(const auto& Entry:Store->Cells())if(Entry.Value.Key==R->FixtureKey)Primitives=Entry.Value.PrimitiveCount();
        UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT FILL cuts=%d applied=%d other=%d cell_primitives=%d merges=%d refused_full=%d sampled=%d restored=%d worst_cut_ms=%.3f"),
            R->Fill,R->FillApplied,R->FillOther,Primitives,Store->MergesRun(),Store->RefusedFull(),R->Carved.Num(),Restored,Store->WorstCutMilliseconds());
        if(R->FillApplied<300||Store->MergesRun()<1||R->Carved.Num()<100||Restored>0){Fail(TEXT("FULL_CELL_MERGES_NEVER_RESTORE"));return;}
        Pass(TEXT("FULL_CELL_MERGES_NEVER_RESTORE"));
        if(Store->RefusedFull()>0){Fail(TEXT("FULL_CELL_REFUSALS_ZERO"));return;}
        Pass(TEXT("FULL_CELL_REFUSALS_ZERO"));
        if(Store->WorstCutMilliseconds()>1.0){Fail(TEXT("CUT_WITHIN_BUDGET"));return;}
        Pass(TEXT("CUT_WITHIN_BUDGET"));
        Next(Now,EStage::Protection);return;
    }
    case EStage::Protection:
    {
        FVoyagerExcavationCutOutcome O;
        if(Store->CutNow(Cut(At(FVector::UpVector,-200),400),O)||!O.bProtected||O.Changed()){Fail(TEXT("PROTECTED_POLE_REFUSES_SURFACE_CUT"));return;}
        Pass(TEXT("PROTECTED_POLE_REFUSES_SURFACE_CUT"));
        const FVector Site=AVoyagerSettlement::SiteDirection(System,Planet,0);
        auto* Destruction=AVoyagerDestruction::Find(World);
        auto DamageRecords=[&]{auto* Probe=NewObject<UVoyagerSave>();if(Destruction)Destruction->SaveTo(Probe);return Probe->BuildingDamage.Num();};
        const int32 DamageBefore=DamageRecords();
        if(Store->CutNow(Cut(At(Site,-200),400),O)||!O.bProtected||O.Changed()||DamageRecords()!=DamageBefore){Fail(TEXT("PROTECTED_SITE_REFUSES_SURFACE_CUT_KEEPS_BUILDING_DAMAGE"));return;}
        Pass(TEXT("PROTECTED_SITE_REFUSES_SURFACE_CUT_KEEPS_BUILDING_DAMAGE"));
        const double Floor=AVoyagerSettlement::SiteFootprintMinGroundCm(System,Planet,0)-450.0-4000.0;
        const FVector Deep=Voyager::PlanetCenter(System,Planet)+Site*(Floor-1500.0);
        if(!Store->CutNow(Cut(Deep,110,1),O)||O.bProtected){UE_LOG(LogTemp,Error,TEXT("VOYAGER EXCAVATION AUDIT deep tunnel outcome=%d protected=%d radius=%d"),O.Outcome,O.bProtected,O.RadiusCm);Fail(TEXT("PROTECTED_SITE_ALLOWS_DEEP_TUNNEL"));return;}
        Pass(TEXT("PROTECTED_SITE_ALLOWS_DEEP_TUNNEL"));
        const FVector CityPoint=FVector(0,0,Voyager::PlanetRadius(Voyager::HomeSystem,Voyager::HomePlanet)+100.0);
        if(Store->ProtectionDistanceCm(Voyager::HomeSystem,Voyager::HomePlanet,CityPoint)!=0.0){Fail(TEXT("CITY_PLANET_REFUSES_CUT"));return;}
        Pass(TEXT("CITY_PLANET_REFUSES_CUT"));
        Next(Now,EStage::MergeProtection);return;
    }
    case EStage::MergeProtection:
    {
        // 300 craters just outside the pole clearing; every recorded primitive, merged or not,
        // keeps its bounding sphere outside the protected cap.
        for(int32 I=0;I<300;++I)
        {
            const double Arc=R->Random.FRandRange(8400,11000),Turn=R->Random.FRandRange(0,360);
            const FVector D=Tilted(FMath::RadiansToDegrees(Arc/Radius),Turn);
            FVoyagerExcavationCutOutcome O;Store->CutNow(Cut(At(D,-150),300),O);
        }
        TArray<lc::ExcavationPrimitive> All;Store->GatherNearby(System,Planet,FBox(FVector(-2.0e9),FVector(2.0e9)),All);
        int32 Inside=0;
        for(const lc::ExcavationPrimitive& P:All)
        {
            const FVector Centre(double(P.ax)+P.dx*.5,double(P.ay)+P.dy*.5,double(P.az)+P.dz*.5);
            const double Sphere=FMath::Sqrt(double(P.dx)*P.dx+double(P.dy)*P.dy+double(P.dz)*P.dz)*.5+P.radiusCm;
            if(Store->ProtectionDistanceCm(System,Planet,Centre)<=Sphere)++Inside;
        }
        UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT MERGE_PROTECTION primitives=%d inside=%d refused_protected=%d"),All.Num(),Inside,Store->RefusedProtected());
        if(All.Num()<100||Inside>0){Fail(TEXT("MERGE_NEVER_ENTERS_PROTECTED_VOLUME"));return;}
        Pass(TEXT("MERGE_NEVER_ENTERS_PROTECTED_VOLUME"));Next(Now,EStage::Persistence);return;
    }
    case EStage::Persistence:
    {
        const uint64 Digest=Store->SystemDigest(System);const int32 Cells=Store->CellCount(),Primitives=Store->PrimitiveCount();
        FVoyagerExcavationSaveInput Input;Store->CaptureSaveInput(Input);
        TArray<FVoyagerExcavationArchive> Archives=UVoyagerExcavationSubsystem::Encode(Input);
        if(Archives.Num()!=1||Archives[0].System!=System||!Archives[0].Packed.StartsWith(TEXT("Vlha"))){Fail(TEXT("ENCODE_VEX1"));return;}
        FVoyagerExcavationArchive Other;Other.System=System+1;Other.Packed=TEXT("not-an-archive==");Archives.Add(Other);
        R->Good.Reset(SaveWith(UVoyagerSave::CurrentSchema,Archives));R->GoodDigest=Digest;
        Store->RestoreFrom(R->Good.Get(),System);
        if(Store->SystemDigest(System)!=Digest||Store->CellCount()!=Cells||Store->PrimitiveCount()!=Primitives){Fail(TEXT("RESTORE_HASH_EQUALS_SAVED_HASH"));return;}
        Pass(TEXT("RESTORE_HASH_EQUALS_SAVED_HASH"));
        if(Store->RestoredSignature(System)!=UVoyagerExcavationSubsystem::TerrainSignature(System)){Fail(TEXT("TERRAIN_SIGNATURE_MATCHES"));return;}
        Pass(TEXT("TERRAIN_SIGNATURE_MATCHES"));
        FVoyagerExcavationSaveInput Again;Store->CaptureSaveInput(Again);
        TArray<FVoyagerExcavationArchive> Round=UVoyagerExcavationSubsystem::Encode(Again);
        bool bPassThrough=false;for(const FVoyagerExcavationArchive& A:Round)if(A.System==System+1&&A.Packed==Other.Packed)bPassThrough=true;
        if(!bPassThrough||Round.Num()!=2){Fail(TEXT("OTHER_SYSTEM_ARCHIVES_PASS_THROUGH"));return;}
        Pass(TEXT("OTHER_SYSTEM_ARCHIVES_PASS_THROUGH"));
        // A corrupt archive for the active system: nothing loads, cuts are refused, and the
        // blob is written back unchanged.
        TArray<FVoyagerExcavationArchive> Corrupt;FVoyagerExcavationArchive Bad;Bad.System=System;Bad.Packed=TEXT("Vlha-corrupt==");Corrupt.Add(Bad);
        Store->RestoreFrom(SaveWith(UVoyagerSave::CurrentSchema,Corrupt),System);
        FVoyagerExcavationCutOutcome O;const bool bCut=Store->CutNow(Cut(At(R->Fixture,-200),400),O);
        FVoyagerExcavationSaveInput Kept;Store->CaptureSaveInput(Kept);TArray<FVoyagerExcavationArchive> KeptOut=UVoyagerExcavationSubsystem::Encode(Kept);
        if(Store->CellCount()!=0||Store->IsSystemReadable(System)||bCut||!O.bUnreadable||KeptOut.Num()!=1||KeptOut[0].Packed!=Bad.Packed){Fail(TEXT("CORRUPT_ARCHIVE_PRESERVED_NOT_LOADED"));return;}
        Pass(TEXT("CORRUPT_ARCHIVE_PRESERVED_NOT_LOADED"));
        // A legacy save has no archives: an intact world, digs allowed.
        Store->RestoreFrom(SaveWith(6,TArray<FVoyagerExcavationArchive>()),System);
        if(Store->CellCount()!=0||!Store->IsSystemReadable(System)||!Store->CutNow(Cut(At(R->Fixture,-200),400),O)){Fail(TEXT("LEGACY_SCHEMA_6_LOADS_EMPTY"));return;}
        Pass(TEXT("LEGACY_SCHEMA_6_LOADS_EMPTY"));
        Store->RestoreFrom(R->Good.Get(),System);
        if(Store->SystemDigest(System)!=Digest){Fail(TEXT("RESTORE_AGAIN"));return;}
        Next(Now,EStage::DiskWrite);return;
    }
    case EStage::DiskWrite:
    {
        auto* GM=World->GetAuthGameMode<AVoyagerGameMode>();if(!GM){Fail(TEXT("NO_GAME_MODE"));return;}
        if(!GM->SaveExpedition(true)){Fail(TEXT("DISK_SAVE"));return;}
        TStrongObjectPtr<UVoyagerSave> Loaded(Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Excavation"),0)));
        bool bOurs=false;for(const FVoyagerExcavationArchive& A:Loaded.IsValid()?Loaded->ExcavationArchives:TArray<FVoyagerExcavationArchive>())if(A.System==System&&A.Packed.StartsWith(TEXT("Vlha")))bOurs=true;
        if(!Loaded.IsValid()||Loaded->WrittenSchema!=UVoyagerSave::CurrentSchema||Loaded->WrittenSchema!=8||!bOurs){Fail(TEXT("WRITTEN_TO_DISK_SCHEMA_8_VEX1"));return;}
        Pass(TEXT("WRITTEN_TO_DISK_SCHEMA_8_VEX1"));
        const uint64 Digest=Store->SystemDigest(System);
        Store->RestoreFrom(Loaded.Get(),System);
        if(Store->SystemDigest(System)!=Digest){Fail(TEXT("TEARDOWN_SAVE_KEEPS_EXCAVATION"));return;}
        Pass(TEXT("TEARDOWN_SAVE_KEEPS_EXCAVATION"));
        Next(Now,EStage::Debounce);return;
    }
    case EStage::Debounce:
    {
        if(Now-R->StageStarted<5.5)return;  // let any owed save fire first
        R->DebounceBase=Store->SavesRequested();
        for(int32 I=0;I<20;++I){FVoyagerExcavationCutOutcome O;Store->CutNow(Cut(At(Tilted(3.2+I*.01,45.0),-200),400),O);}
        if(Store->SavesRequested()-R->DebounceBase>1){Fail(TEXT("SAVE_DEBOUNCED_5S"));return;}
        Next(Now,EStage::DebounceWait);return;
    }
    case EStage::DebounceWait:
    {
        if(Now-R->StageStarted<5.5)return;
        UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT DEBOUNCE saves_after_burst=%d"),Store->SavesRequested()-R->DebounceBase);
        if(Store->SavesRequested()-R->DebounceBase<1||Store->SavesRequested()-R->DebounceBase>2){Fail(TEXT("SAVE_DEBOUNCED_5S"));return;}
        Pass(TEXT("SAVE_DEBOUNCED_5S"));Next(Now,EStage::ForceColumns);return;
    }
    case EStage::ForceColumns:
    {
        // S4: a 3x3 block of level-17 columns 600 m from the explorer, beyond where ordinary LOD
        // reaches level 16, so the forced chains are the only reason those patches exist.
        AVoyagerWorld* Terrain=nullptr;for(TActorIterator<AVoyagerWorld> It(World);It;++It){Terrain=*It;break;}
        if(!Terrain){Fail(TEXT("NO_WORLD"));return;}
        const FVector Pawn=PC->GetPawn()->GetActorLocation();
        const FVector Up=Voyager::SurfaceNormal(System,Planet,Pawn);
        const FQuat Frame=FQuat::FindBetweenNormals(FVector::UpVector,Up);
        const FVector Centre=Pawn+Frame.RotateVector(FVector(60000,0,0));
        const double Width=Radius*2.0/double(1<<17);
        R->Forced.Reset();
        for(int32 X=-1;X<=1;++X)for(int32 Y=-1;Y<=1;++Y)
        {
            const FVector P=Centre+Frame.RotateVector(FVector(X*Width,Y*Width,0));
            const uint64 Key=AVoyagerWorld::ColumnKeyOf(Planet,(P-Voyager::PlanetCenter(System,Planet)).GetSafeNormal());
            if(Key)R->Forced.Add(Key);
        }
        for(uint64 Key:R->Forced)if(Terrain->IsPatchInstalled(Key)){Fail(TEXT("FORCED_COLUMN_ALREADY_RESIDENT"));return;}
        Terrain->SetForcedColumns(R->Forced);R->ForcedFrames=0;
        UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT FORCE columns=%d width_m=%.1f distance_m=600"),R->Forced.Num(),Width/100.0);
        Next(Now,EStage::WatchForced);return;
    }
    case EStage::WatchForced:
    {
        AVoyagerWorld* Terrain=nullptr;for(TActorIterator<AVoyagerWorld> It(World);It;++It){Terrain=*It;break;}
        if(!Terrain){Fail(TEXT("NO_WORLD"));return;}
        ++R->ForcedFrames;
        if(Terrain->VisibleUncookedPatchCount()>0){Fail(TEXT("FORCED_CHAIN_SHOWS_ONLY_WHEN_COOKED"));return;}
        // Ready means every chain is cooked and the world has already promoted the last cook,
        // which happens on its own tick before this post-actor-tick sees it.
        bool bReady=Terrain->PendingCookCount()==0;for(uint64 Key:R->Forced)bReady&=Terrain->IsColumnChainReady(Key);
        if(!bReady){if(Now-R->StageStarted>30.0){UE_LOG(LogTemp,Error,TEXT("VOYAGER EXCAVATION AUDIT forced chain not ready: forced_nodes=%d installs=%d pending_cooks=%d dropped=%d"),Terrain->ForcedNodeCount(),Terrain->ForcedInstallCount(),Terrain->PendingCookCount(),Terrain->DroppedForcedColumnCount());Fail(TEXT("FORCED_CHAIN_TIMEOUT"));}return;}
        UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT FORCED ready_seconds=%.2f frames=%d forced_nodes=%d async_installs=%d install_max_ms=%.3f pending_cooks=%d dropped=%d resident=%d"),
            Now-R->StageStarted,R->ForcedFrames,Terrain->ForcedNodeCount(),Terrain->ForcedInstallCount(),Terrain->ForcedInstallMaxMilliseconds(),Terrain->PendingCookCount(),Terrain->DroppedForcedColumnCount(),Terrain->ActiveChunkCount());
        Pass(TEXT("FORCED_CHAIN_SHOWS_ONLY_WHEN_COOKED"));
        if(Terrain->ForcedInstallCount()<9||Terrain->ForcedInstallMaxMilliseconds()>0.8){Fail(TEXT("FORCED_INSTALL_WITHIN_BUDGET"));return;}
        Pass(TEXT("FORCED_INSTALL_WITHIN_BUDGET"));
        bool bLeaves=true;for(uint64 Key:R->Forced)bLeaves&=Terrain->IsPatchVisible(Key);
        if(!bLeaves||Terrain->DroppedForcedColumnCount()>0){Fail(TEXT("FORCED_COLUMNS_VISIBLE_AT_L17"));return;}
        Pass(TEXT("FORCED_COLUMNS_VISIBLE_AT_L17"));
        Next(Now,EStage::ReleaseColumns);return;
    }
    case EStage::ReleaseColumns:
    {
        AVoyagerWorld* Terrain=nullptr;for(TActorIterator<AVoyagerWorld> It(World);It;++It){Terrain=*It;break;}
        if(!Terrain){Fail(TEXT("NO_WORLD"));return;}
        Terrain->SetForcedColumns(TSet<uint64>());
        Next(Now,EStage::WatchRelease);return;
    }
    case EStage::WatchRelease:
    {
        AVoyagerWorld* Terrain=nullptr;for(TActorIterator<AVoyagerWorld> It(World);It;++It){Terrain=*It;break;}
        if(!Terrain){Fail(TEXT("NO_WORLD"));return;}
        bool bGone=true;for(uint64 Key:R->Forced)bGone&=!Terrain->IsPatchInstalled(Key);
        if(!bGone){if(Now-R->StageStarted>10.0)Fail(TEXT("FORCED_RELEASE_RETIRES_CHAIN"));return;}
        if(Terrain->ForcedNodeCount()!=0){Fail(TEXT("FORCED_RELEASE_RETIRES_CHAIN"));return;}
        Pass(TEXT("FORCED_RELEASE_RETIRES_CHAIN"));
        Next(Now,EStage::Report);return;
    }
    case EStage::Report:
    {
        int32 FieldBytes=0;for(const auto& Entry:Store->Cells())FieldBytes+=Entry.Value.PrimitiveCount()*20;
        UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION SYNC cells=%d primitives=%d field_bytes=%d worst_cut_ms=%.3f decode_ms=%.3f"),Store->CellCount(),Store->PrimitiveCount(),FieldBytes,Store->WorstCutMilliseconds(),Store->LastDecodeMilliseconds());
        Pass(TEXT("SYNC_BANDWIDTH_REPORTED"));
        LogDigest(TEXT("HOST"),Store);
        Next(Now,EStage::Done);return;
    }
    case EStage::Done:
    {
        // A peer joins late and needs about 16 s to start and settle before its checks; a listen
        // host waits for it to appear and then gives it that long, or 60 s if none joins.
        int32 Remote=0;for(FConstPlayerControllerIterator It=World->GetPlayerControllerIterator();It;++It)if(It->IsValid()&&!(*It)->IsLocalController())++Remote;
        if(World->GetNetMode()==NM_ListenServer)
        {
            if(Remote>0&&R->RemoteSeen<0)R->RemoteSeen=Now;
            // Once the peer's pawn stands, name every cell within relevancy of it: the peer must
            // hold each of those with the same digest.
            if(R->RemoteSeen>=0&&!R->bExpectLogged&&Now-R->RemoteSeen>=4.0)
            {
                for(FConstPlayerControllerIterator It=World->GetPlayerControllerIterator();It;++It)
                {
                    if(!It->IsValid()||(*It)->IsLocalController()||!(*It)->GetPawn())continue;
                    const FVector Viewer=(*It)->GetPawn()->GetActorLocation();
                    const double Reach=UVoyagerExcavationSubsystem::Settings().RelevancyCm*.9;
                    int32 Expected=0;
                    for(const auto& Entry:Store->Cells())
                    {
                        const FBox WorldBounds=Entry.Value.Bounds.ShiftBy(Voyager::PlanetCenter(System,lc::ExcavationKeyPlanet(Entry.Value.Key)));
                        if(WorldBounds.ComputeSquaredDistanceToPoint(Viewer)>Reach*Reach)continue;
                        ++Expected;UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT HOST EXPECT key=%u digest=%016llx"),Entry.Value.Key,Entry.Value.Digest);
                    }
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT HOST EXPECT cells=%d of %d within %.0f m of the peer"),Expected,Store->CellCount(),Reach/100.0);
                    R->bExpectLogged=true;
                }
            }
            const bool bPeerDone=R->bExpectLogged&&Now-R->RemoteSeen>=16.0;
            if(!bPeerDone&&Now-R->StageStarted<60.0)return;
        }
        else if(Now-R->StageStarted<3.0)return;
        R->Finished=true;
        UE_LOG(LogTemp,Display,TEXT("VOYAGER EXCAVATION AUDIT COMPLETE PASS checks=%d seconds=%.2f"),R->Checks,Now-R->Started);
        FPlatformMisc::RequestExit(false);return;
    }
    default:return;
    }
}
}
struct FHook{FHook(){FWorldDelegates::OnWorldPostActorTick.AddStatic(&TickProbe);FWorldDelegates::OnWorldPostActorTick.AddStatic(&Records::Tick);}} Hook;
}
