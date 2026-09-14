#include "VoyagerWorld.h"
#include "VoyagerGameMode.h"
#include "VoyagerData.h"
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
void Tick(UWorld* World,ELevelTick Type,float Delta)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerExcavationAudit"))||!World||!World->IsGameWorld())return;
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
struct FHook{FHook(){FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}} Hook;
}
