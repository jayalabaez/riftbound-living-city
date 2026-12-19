// Opt-in reproducible scene sampler. Rendering measurements never enter simulation state.
#include "VoyagerCharacter.h"
#include "VoyagerShip.h"
#include "VoyagerGameMode.h"
#include "VoyagerCityLife.h"
#include "VoyagerCitizen.h"
#include "VoyagerSettlement.h"
#include "VoyagerData.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/HUD.h"
#include "HAL/IConsoleManager.h"
#include "GPUProfiler.h"
#include "RenderTimer.h"
#include "RHI.h"
#include "RHIStats.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformMisc.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "VoyagerWorld.h"
#include "ProceduralMeshComponent.h"
#include "VoyagerExcavation.h"
#include "VoyagerUrbanTraffic.h"
#include "VoyagerMetropolis.h"
#include "UnrealClient.h"

namespace VoyagerBenchmark {
const TCHAR* Names[]={TEXT("Wilderness"),TEXT("CityExterior"),TEXT("Interior"),TEXT("Orbit"),TEXT("Excavation")};
constexpr int32 SceneCount=5;
struct FRun {TWeakObjectPtr<UWorld> World;int32 Scene=-1;double Start=0,Previous=0,TransitionMaxMs=0;int32 TransitionOver50=0;bool Done=false;
    FRotator Camera=FRotator::ZeroRotator;
    TArray<double> Frames,GPU,Presenter;double GameMs=0,RenderMs=0;FRHIGPUFrameTimeHistory::FState GPUState;
    TArray<TSharedPtr<FJsonValue>> Results;
    int32 ExcavationCuts=0;FVector ExcavationEye=FVector::ZeroVector;};
TUniquePtr<FRun> Run;
void Place(UWorld* W,AVoyagerController* PC,AVoyagerCharacter* Pawn,int32 Scene) {
    auto State=W->GetGameState<AVoyagerState>();const int32 S=State->SystemSeed,P=State->PlanetIndex;
    FVector Up=FVector::UpVector,Forward=FVector::ForwardVector,At;
    if(Scene==0)At=Voyager::SurfacePoint(S,P,FVector::UpVector)+FVector(-22000,12000,130);
    else if(Scene==1)At=AVoyagerSettlement::StreetPoint(S,P,0,4,3,120);
    else if(Scene==2){FVoyagerBuildingInfo Info;AVoyagerSettlement::GetBuildingInfo(S,P,0,0,Info);At=Info.InteriorPoint+Voyager::SurfaceNormal(S,P,Info.InteriorPoint)*110;}
    else if(Scene==4&&Voyager::IsCityPlanet(S,P))
    {
        Up=VoyagerMetropolis::Direction(VoyagerMetropolis::Park(0));
        At=Voyager::SurfacePoint(S,P,Up,130);Forward=FVector(1,0,0);
    }
    else if(Scene==4)
    {
        // D-048 A1 S8: a seeded 300 m tunnel network and 16 craters 1.2 km from the pole, then the
        // eye inside the main tunnel looking along it, with two branches and the crater field in view.
        // The field's base: the first of 32 points on rings 1.2-3.0 km from the pole, eight per
        // ring, whose distance to every protected volume exceeds 450 m, so the whole 340 m field
        // is diggable on any planet; the pole point itself otherwise.
        FVector Base=Voyager::SurfacePoint(S,P,FVector::UpVector);
        if(auto* Store=UVoyagerExcavationSubsystem::Find(W))
        {
            const FVector Centre=Voyager::PlanetCenter(S,P);bool bFound=false;
            for(int32 Ring=0;Ring<4&&!bFound;++Ring)for(int32 K=0;K<8&&!bFound;++K)
            {
                const double Reach=120000.0+Ring*60000.0,Angle=K*UE_PI/4.0;
                const FVector Dir=(Base+FVector(Reach*FMath::Cos(Angle),Reach*FMath::Sin(Angle),0)-Centre).GetSafeNormal();
                if(Store->ProtectionDistanceCm(S,P,Dir*(Voyager::PlanetRadius(S,P)+Voyager::TerrainHeight(S,P,Dir)))>45000.0){Base=Voyager::SurfacePoint(S,P,Dir);bFound=true;}
            }
            if(!bFound)UE_LOG(LogTemp,Warning,TEXT("VOYAGER BENCHMARK EXCAVATION no unprotected field within 3 km of the pole"));
        }
        const FVector Up0=Voyager::SurfaceNormal(S,P,Base);const FQuat Frame=FQuat::FindBetweenNormals(FVector::UpVector,Up0);
        if(auto* Store=UVoyagerExcavationSubsystem::Find(W))if(Run->ExcavationCuts==0)
        {
            auto CutAt=[&](const FVector& Offset,double Depth,double Radius,uint8 Kind)
            {
                const FVector Dir=(Base+Frame.RotateVector(Offset)-Voyager::PlanetCenter(S,P)).GetSafeNormal();
                FVoyagerExcavationCutRequest Cut;Cut.WorldCentre=Voyager::SurfacePoint(S,P,Dir,Depth);Cut.RadiusCm=Radius;Cut.Kind=Kind;Cut.Source=EVoyagerCutSource::Audit;
                FVoyagerExcavationCutOutcome Outcome;if(Store->CutNow(Cut,Outcome))++Run->ExcavationCuts;
            };
            FRandomStream Seeded(S*31+P);
            for(int32 I=0;I<150;++I)CutAt(FVector(I*200.0,0,0),-400,110,1);                       // 300 m main tunnel
            for(int32 I=0;I<60;++I)CutAt(FVector(10000,I*200.0,0),-400,110,1);                    // 120 m branch
            for(int32 I=0;I<60;++I)CutAt(FVector(20000,-I*200.0,0),-400-I*30.0,110,1);            // 120 m sloping branch
            for(int32 I=0;I<16;++I)CutAt(FVector(Seeded.FRandRange(-4000,34000),Seeded.FRandRange(2000,9000),0),-Seeded.FRandRange(150,300),Seeded.FRandRange(300,600),0);
            const FVector EyeDir=(Base+Frame.RotateVector(FVector(400,0,0))-Voyager::PlanetCenter(S,P)).GetSafeNormal();
            Run->ExcavationEye=Voyager::SurfacePoint(S,P,EyeDir,-400)-Up0*30;
            UE_LOG(LogTemp,Display,TEXT("VOYAGER BENCHMARK EXCAVATION cuts=%d"),Run->ExcavationCuts);
        }
        At=Run->ExcavationEye;Forward=Frame.RotateVector(FVector(1,0,0));
    }
    else {At=Voyager::SurfacePoint(S,P,FVector::UpVector,9000000);Forward=FVector(1,0,-.65).GetSafeNormal();}
    const bool Home=Voyager::IsCityPlanet(S,P);
    if(Home&&Scene==0){At=Voyager::SurfacePoint(S,P,AVoyagerSettlement::SiteDirection(S,P),75000);Forward=FVector(1,.5,-.2).GetSafeNormal();}
    Up=Voyager::SurfaceNormal(S,P,At);const auto Facing=Voyager::TangentRotation(Up,Forward);
    Pawn->GetCharacterMovement()->StopMovementImmediately();Pawn->GetCharacterMovement()->SetGravityDirection(-Up);
    Pawn->GetCharacterMovement()->SetMovementMode(Scene==3||(Home&&Scene==0)?MOVE_Flying:MOVE_Falling);
    Run->Camera=Scene==3||(Home&&Scene==0)?Forward.Rotation():Facing;
    PC->SetIgnoreLookInput(true);PC->SetIgnoreMoveInput(true);
    if(PC->GetHUD())PC->GetHUD()->bShowHUD=Home; // home measurements include the live minimap
    Pawn->SetActorLocationAndRotation(At,Facing,false,nullptr,ETeleportType::TeleportPhysics);PC->SetControlRotation(Run->Camera);
}
void FinishScene(UWorld* W,AVoyagerController* PC) {
    auto Row=MakeShared<FJsonObject>();Row->SetStringField(TEXT("scene"),Names[Run->Scene]);
    FVector Eye;FRotator View;PC->GetPlayerViewPoint(Eye,View);
    Row->SetNumberField(TEXT("view_alignment"),FVector::DotProduct(View.Vector(),Run->Camera.Vector()));
    Row->SetStringField(TEXT("camera_position"),Eye.ToString());
    auto Summarize=[&](const TCHAR* Prefix,TArray<double>& Values) {
        if(Values.IsEmpty()){Row->SetField(FString(Prefix)+TEXT("_mean_ms"),MakeShared<FJsonValueNull>());return;}
        double Sum=0;for(double V:Values)Sum+=V;Values.Sort();
        Row->SetNumberField(FString(Prefix)+TEXT("_mean_ms"),Sum/Values.Num());
        Row->SetNumberField(FString(Prefix)+TEXT("_p95_ms"),Values[FMath::Min(Values.Num()-1,FMath::FloorToInt(Values.Num()*.95))]);
        Row->SetNumberField(FString(Prefix)+TEXT("_max_ms"),Values.Last());
    };
    Summarize(TEXT("wall_frame"),Run->Frames);Summarize(TEXT("gpu_busy"),Run->GPU);
    Row->SetNumberField(TEXT("frames"),Run->Frames.Num());Row->SetNumberField(TEXT("gpu_samples"),Run->GPU.Num());
    Row->SetNumberField(TEXT("game_thread_mean_ms"),Run->GameMs/FMath::Max(1,Run->Frames.Num()));
    Row->SetNumberField(TEXT("render_thread_mean_ms"),Run->RenderMs/FMath::Max(1,Run->Frames.Num()));
    Row->SetNumberField(TEXT("process_resident_mib"),FPlatformMemory::GetStats().UsedPhysical/1048576.0);
    int32 Actors=0,Components=0;for(TActorIterator<AActor> It(W);It;++It){++Actors;Components+=It->GetComponents().Num();}
    int32 Vehicles=0;for(TActorIterator<AVoyagerUrbanTraffic> It(W);It;++It)Vehicles+=It->VehicleCount();
    Row->SetNumberField(TEXT("ambient_vehicles"),Vehicles);
    Row->SetNumberField(TEXT("settle_frame_max_ms"),Run->TransitionMaxMs);
    Row->SetNumberField(TEXT("settle_frames_over_50ms"),Run->TransitionOver50);
    int32 Buildings=0;
    for(TActorIterator<AVoyagerSettlement> It(W);It;++It)Buildings+=It->ActiveBuildingCount();
    Row->SetNumberField(TEXT("loaded_buildings"),Buildings);
    int32 Citizens=0;for(TActorIterator<AVoyagerCitizen> It(W);It;++It)if(It->IsAlive())++Citizens;
    Row->SetNumberField(TEXT("embodied_citizens"),Citizens);
    Row->SetNumberField(TEXT("actors"),Actors);Row->SetNumberField(TEXT("components"),Components);
    Row->SetNumberField(TEXT("last_rhi_draw_calls"),GNumDrawCallsRHI[0]);
    FTextureMemoryStats Memory;RHIGetTextureMemoryStats(Memory);
    Row->SetNumberField(TEXT("streaming_texture_mib"),Memory.StreamingMemorySize/1048576.0);
    Row->SetNumberField(TEXT("nonstreaming_texture_mib"),Memory.NonStreamingMemorySize/1048576.0);
    if(auto Life=AVoyagerCityLife::Find(W))Row->SetNumberField(TEXT("last_city_worker_ms"),Life->BuildView(PC).TickMilliseconds);
    // D-048 A1 S8: the presenter's share of the sampled frames and its state at the scene's end.
    if(auto* Terrain=AVoyagerWorld::Find(W))
    {
        const FVoyagerExcavationPresenterStats Stats=Terrain->ExcavationStats();
        TArray<double> Presenter=Run->Presenter;Presenter.Sort();
        Row->SetNumberField(TEXT("presenter_ms_p95"),Presenter.Num()?Presenter[FMath::Min(Presenter.Num()-1,FMath::FloorToInt(Presenter.Num()*.95))]:0.0);
        Row->SetNumberField(TEXT("presenter_ms_max"),Presenter.Num()?Presenter.Last():0.0);
        Row->SetNumberField(TEXT("excavation_chunks"),Stats.Chunks);Row->SetNumberField(TEXT("excavation_seals"),Stats.Seals);
        Row->SetNumberField(TEXT("commit_flips_max"),Stats.WorstCommitFlips);Row->SetNumberField(TEXT("install_ms_max"),Stats.WorstInstallMs);
        Row->SetNumberField(TEXT("worker_ms_max"),Stats.WorstWorkerMs);Row->SetNumberField(TEXT("chunk_mib"),Stats.ChunkMiB);
        Row->SetNumberField(TEXT("forced_patch_nodes"),Terrain->ForcedNodeCount());Row->SetNumberField(TEXT("excavation_cuts"),Run->ExcavationCuts);
        Row->SetNumberField(TEXT("sync_bytes_per_s"),0.0);
        // S8: the engine's own resource size of the voxel chunks and of every terrain patch, once
        // at the scene's end (GetResourceSizeBytes costs 1-2 ms per component; never per frame),
        // so the presenter's per-vertex estimate can be calibrated against a measurement.
        double VoxelBytes=0,PatchBytes=0;int32 VoxelCount=0,PatchCount=0;
        for(UActorComponent* Component:Terrain->GetComponents())
            if(auto* Mesh=Cast<UProceduralMeshComponent>(Component))
            {
                FResourceSizeEx Size(EResourceSizeMode::EstimatedTotal);Mesh->GetResourceSizeEx(Size);
                const FString Name=Mesh->GetName();
                if(Name.StartsWith(TEXT("Vox_"))||Name.StartsWith(TEXT("Seal_"))){VoxelBytes+=double(Size.GetTotalMemoryBytes());++VoxelCount;}
                else if(Name.StartsWith(TEXT("SpherePatch_"))){PatchBytes+=double(Size.GetTotalMemoryBytes());++PatchCount;}
            }
        Row->SetNumberField(TEXT("voxel_resource_mib"),VoxelBytes/1048576.0);Row->SetNumberField(TEXT("voxel_components"),VoxelCount);
        Row->SetNumberField(TEXT("patch_resource_mib"),PatchBytes/1048576.0);Row->SetNumberField(TEXT("patch_components"),PatchCount);
    }
    Run->Results.Add(MakeShared<FJsonValueObject>(Row));
    FString Folder;FParse::Value(FCommandLine::Get(),TEXT("VoyagerBenchmarkOutput="),Folder);
    FScreenshotRequest::RequestScreenshot(Folder/(FString(Names[Run->Scene])+TEXT(".png")),false,false);
    UE_LOG(LogTemp,Display,TEXT("VOYAGER BENCHMARK SCENE %s frames=%d gpu_samples=%d"),Names[Run->Scene],Run->Frames.Num(),Run->GPU.Num());
}
// Keep the flight recorder independent of scene placement, screenshots and
// resource walks. One possessed ship, normal 120 Hz input and no position
// correction between the first lift command and the return to the pad.
struct FFlightRecorder
{
    TWeakObjectPtr<AVoyagerShip> Ship;
    double Previous=0,Start=0;
    int32 Phase=0,Planet=0,Destination=INDEX_NONE;
    struct FSample {int32 Phase;double Altitude,Wall,Game,Render,Presenter;};
    TArray<FSample> Samples;

    void Tick(UWorld* W,AVoyagerController* PC)
    {
        if(Phase==4 || !PC || W->TimeSeconds<12.)return;
        auto* State=W->GetGameState<AVoyagerState>();
        if(!State)return;
        const double Now=FPlatformTime::Seconds();
        if(!Phase)
        {
            auto* GM=W->GetAuthGameMode<AVoyagerGameMode>();
            auto* Pilot=GM?GM->ShipFor(PC):nullptr;
            if(!Pilot)return;
            Planet=State->PlanetIndex;
            if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerTransfer")))
                Destination=Planet==0?1:0;
            APawn* Old=PC->GetPawn();
            PC->Possess(Pilot);
            if(Old && Old!=Pilot)Old->Destroy();
            const FVector Up=AVoyagerSettlement::SiteDirection(State->SystemSeed,Planet,0);
            Pilot->ResetFlight(Voyager::SurfacePoint(State->SystemSeed,Planet,Up,170.),Voyager::TangentRotation(Up),true);
            Ship=Pilot;
            FVector2D Size=FVector2D::ZeroVector;
            if(GEngine && GEngine->GameViewport)GEngine->GameViewport->GetViewportSize(Size);
            UE_LOG(LogTemp,Display,TEXT("VOYAGER FLIGHT DISPLAY width=%d height=%d quality=%d"),int32(Size.X),int32(Size.Y),PC->GraphicsLevel);
            Samples.Reserve(9600);
            Phase=1;
            Start=Previous=Now;
            Pilot->SetFlightTestInput(0,1,true);
            UE_LOG(LogTemp,Display,TEXT("VOYAGER FLIGHT ASCENT planet=%d"),Planet);
            return;
        }
        if(!Ship.IsValid() || PC->GetPawn()!=Ship.Get() || (Phase!=5 && Ship->NearestPlanetIndex()!=Planet) || State->bTransitioning || Now-Start>150.)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER FLIGHT FAIL phase=%d"),Phase);
            Phase=4;FPlatformMisc::RequestExit(false);return;
        }
        const double Alt=Ship->SurfaceAltitude()/100.;
        auto* Terrain=AVoyagerWorld::Find(W);
        const double Presenter=Terrain?Terrain->ExcavationStats().LastFrameMs:0.;
        const double Wall=(Now-Previous)*1000.;
        Previous=Now;
        Samples.Add({Phase,Alt,Wall,FPlatformTime::ToMilliseconds(GGameThreadTime),FPlatformTime::ToMilliseconds(GRenderThreadTime),Presenter});
        if(Wall>25.)UE_LOG(LogTemp,Display,TEXT("VOYAGER FLIGHT SLOW phase=%d altitude_m=%.1f wall_ms=%.2f game_ms=%.2f render_ms=%.2f presenter_ms=%.2f"),
            Phase,Alt,Wall,Samples.Last().Game,Samples.Last().Render,Presenter);
        if(Phase==1 && Alt>=90000. && Destination!=INDEX_NONE)
        {
            Ship->ClearFlightTestInput();
            Ship->StartCruise(Destination);
            Phase=5;
            UE_LOG(LogTemp,Display,TEXT("VOYAGER FLIGHT TRANSFER from=%d to=%d"),Planet,Destination);
        }
        else if((Phase==1 && Alt>=90000.) || (Phase==5 && !Ship->bCruising))
        {
            if(Phase==5)
            {
                if(Ship->NearestPlanetIndex()!=Destination)
                {
                    UE_LOG(LogTemp,Error,TEXT("VOYAGER FLIGHT FAIL wrong destination"));
                    Phase=4;FPlatformMisc::RequestExit(false);return;
                }
                Planet=Destination;
            }
            Phase=2;
            Ship->SetFlightTestInput(0,-1,true);
            UE_LOG(LogTemp,Display,TEXT("VOYAGER FLIGHT DESCENT altitude_m=%.1f"),Alt);
        }
        else if(Phase==2 && Alt<=4.)
        {
            Phase=3;
            Ship->ClearFlightTestInput();
            Start=Now;
        }
        else if(Phase==3 && Now-Start>4.)
        {
            Phase=4;
            FString Folder;
            FParse::Value(FCommandLine::Get(),TEXT("VoyagerBenchmarkOutput="),Folder);
            FString Csv=TEXT("phase,altitude_m,wall_ms,game_ms,render_ms,presenter_ms\n");
            for(const auto& F:Samples)Csv.Appendf(TEXT("%d,%.3f,%.4f,%.4f,%.4f,%.4f\n"),F.Phase,F.Altitude,F.Wall,F.Game,F.Render,F.Presenter);
            const bool Saved=FFileHelper::SaveStringToFile(Csv,*(Folder/TEXT("Flight.csv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
            UE_LOG(LogTemp,Display,TEXT("VOYAGER FLIGHT COMPLETE saved=%d frames=%d planet=%d"),Saved,Samples.Num(),Planet);
            FPlatformMisc::RequestExit(false);
        }
    }
};

void Tick(UWorld* W,ELevelTick,float) {
    if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerBenchmark"))||!W||!W->IsGameWorld()||W->GetNetMode()!=NM_Standalone)return;
    auto PC=Cast<AVoyagerController>(W->GetFirstPlayerController());
    if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerFlightProfile")))
    {
        static FFlightRecorder Flight;
        Flight.Tick(W,PC);
        return;
    }
    auto Pawn=PC?Cast<AVoyagerCharacter>(PC->GetPawn()):nullptr;
    if(!Pawn||W->GetTimeSeconds()<9)return;
    if(!Run){Run=MakeUnique<FRun>();Run->World=W;if(auto* S=W->GetGameState<AVoyagerState>();S&&Voyager::IsCityPlanet(S->SystemSeed,S->PlanetIndex))Names[4]=TEXT("BoulevardPark");}
    if(Run->World.Get()!=W||Run->Done)return;
    const double Now=FPlatformTime::Seconds();
    if(Run->Scene<0){Run->Scene=0;Run->Start=Run->Previous=Now;Place(W,PC,Pawn,0);}
    const double Elapsed=Now-Run->Start;uint64 GPUCycles;
    const auto* StateForSample=W->GetGameState<AVoyagerState>();
    const double Settle=Run->Scene==1&&StateForSample&&StateForSample->SystemSeed==Voyager::HomeSystem?45.:8.;
    if(Elapsed<Settle){
        const double Ms=(Now-Run->Previous)*1000.;
        Run->TransitionMaxMs=FMath::Max(Run->TransitionMaxMs,Ms);
        if(Ms>50.)++Run->TransitionOver50;
        if(Ms>25.)UE_LOG(LogTemp,Display,TEXT("VOYAGER BENCHMARK SLOW scene=%s time=%.3f wall_ms=%.2f game_ms=%.2f render_ms=%.2f"),
            Names[Run->Scene],Elapsed,Ms,FPlatformTime::ToMilliseconds(GGameThreadTime),FPlatformTime::ToMilliseconds(GRenderThreadTime));
    }
    while(Run->GPUState.PopFrameCycles(GPUCycles)!=FRHIGPUFrameTimeHistory::EResult::Empty)
        if(Elapsed>=Settle&&Elapsed<Settle+10&&GPUCycles>0)Run->GPU.Add(FPlatformTime::ToMilliseconds64(GPUCycles));
    if(Elapsed>=Settle&&Elapsed<Settle+10) {
        Run->Frames.Add((Now-Run->Previous)*1000);Run->GameMs+=FPlatformTime::ToMilliseconds(GGameThreadTime);Run->RenderMs+=FPlatformTime::ToMilliseconds(GRenderThreadTime);
        if(auto* Terrain=AVoyagerWorld::Find(W))Run->Presenter.Add(Terrain->ExcavationStats().LastFrameMs);
    }
    Run->Previous=Now;
    if(Elapsed>=Settle+10&&Run->Frames.Num()) {FinishScene(W,PC);Run->Frames.Reset();Run->GPU.Reset();Run->Presenter.Reset();}
    if(Elapsed<Settle+11)return;
    if(++Run->Scene<SceneCount){Run->Start=Now;Run->TransitionMaxMs=0;Run->TransitionOver50=0;Run->GameMs=Run->RenderMs=0;Place(W,PC,Pawn,Run->Scene);return;}
    auto Report=MakeShared<FJsonObject>();auto State=W->GetGameState<AVoyagerState>();
    Report->SetNumberField(TEXT("system"),State->SystemSeed);Report->SetNumberField(TEXT("planet"),State->PlanetIndex);
    Report->SetStringField(TEXT("sampling"),TEXT("8s settle (45s for capital street crowd) + 10s sample; wall frame includes cap/wait; thread times exclude idle; GPU busy from RHI history; counts/memory are end-of-scene samples"));
    Report->SetArrayField(TEXT("scenes"),Run->Results);
    Report->SetNumberField(TEXT("quality_tier"),PC->GraphicsLevel);
    auto Settings=MakeShared<FJsonObject>();
    for(const TCHAR* Name:{TEXT("r.Streaming.PoolSize"),TEXT("r.ViewDistanceScale"),TEXT("r.SkyAtmosphere.SampleCountMax"),TEXT("r.VolumetricCloud.ViewRaySampleMaxCount"),TEXT("r.ScreenPercentage")})
        if(auto Variable=IConsoleManager::Get().FindConsoleVariable(Name))Settings->SetNumberField(Name,Variable->GetFloat());
    Report->SetObjectField(TEXT("render_settings"),Settings);
    FVector2D Size=FVector2D::ZeroVector;if(GEngine&&GEngine->GameViewport)GEngine->GameViewport->GetViewportSize(Size);
    Report->SetNumberField(TEXT("width"),Size.X);Report->SetNumberField(TEXT("height"),Size.Y);
    FString Folder,Text;FParse::Value(FCommandLine::Get(),TEXT("VoyagerBenchmarkOutput="),Folder);FJsonSerializer::Serialize(Report,TJsonWriterFactory<>::Create(&Text));
    const bool Saved=FFileHelper::SaveStringToFile(Text,*(Folder/TEXT("Measurements.json")));
    Run->Done=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER BENCHMARK COMPLETE saved=%d"),Saved);FPlatformMisc::RequestExit(false);
}
struct FRegistration {FDelegateHandle Handle;FRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}} Registration;
}
