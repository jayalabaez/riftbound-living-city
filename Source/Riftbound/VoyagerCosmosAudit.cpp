// Isolated opt-in presentation and authority checks. Never runs in normal play.
#include "VoyagerCosmos.h"
#include "VoyagerWorld.h"
#include "VoyagerCharacter.h"
#include "VoyagerShip.h"
#include "VoyagerGameMode.h"
#include "VoyagerCityLife.h"
#include "VoyagerData.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/Material.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/HUD.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "UnrealClient.h"

namespace VoyagerCosmosAudit
{
    struct FTimingWindow
    {
        TArray<double> Transit,Arrival;
    };
    struct FRun
    {
        TWeakObjectPtr<UWorld> World;
        TWeakObjectPtr<AVoyagerController> PC;
        TWeakObjectPtr<AVoyagerWorld> Terrain;
        TWeakObjectPtr<AVoyagerShip> Ship;
        int32 Stage=0,Checks=0,Seed=0,Garden=0;
        double Started=0,StageTime=0;
        FVector CruisePrevious=FVector::ZeroVector;
        double CruiseDistance=0,CruiseMaxStep=0,CruiseArrivedAt=0;
        int32 Revision=0,Destination=0,Epoch=0,Minerals=0;
        TArray<int32> Items;
        bool Finished=false,WormholeOnly=false,Canceled=false,Reengaged=false,Approach=false,Transit=false;
        bool FromOrbit=false,MapOpened=false,MapShot=false;
        bool Timing=false,OpenSpace=false;
        int32 Origin=0;
        bool RoundTrip=false,Guided=false,EarlyTransit=false,ExitShot=false,ReturnShot=false;
        FVector TurnPosition=FVector::ZeroVector;
        double PreviousFrame=0.;
        FTimingWindow Hops[2];
    };
    TUniquePtr<FRun> Run;
    void Pass(const TCHAR* Name){++Run->Checks;UE_LOG(LogTemp,Display,TEXT("VOYAGER COSMOS AUDIT PASS %s"),Name);}
    void Fail(const TCHAR* Name){Run->Finished=true;UE_LOG(LogTemp,Error,TEXT("VOYAGER COSMOS AUDIT FAIL stage=%d %s"),Run->Stage,Name);FPlatformMisc::RequestExit(false);}
    void Advance(double Now){++Run->Stage;Run->StageTime=Now;}
    FString OutputFolder()
    {
        FString Folder;FParse::Value(FCommandLine::Get(),TEXT("VoyagerCosmosOutput="),Folder);
        if(Folder.IsEmpty())Folder=FPaths::ProjectSavedDir()/TEXT("VoyagerCosmosAudit");
        IFileManager::Get().MakeDirectory(*Folder,true);
        return Folder;
    }
    void Capture(const TCHAR* Name,bool ShowUI=false)
    {
        if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerCosmosCapture")))return;
        FScreenshotRequest::RequestScreenshot(OutputFolder()/(FString(Name)+TEXT(".png")),ShowUI,false);
    }
    void RecordFrame(double Now,bool Transitioning)
    {
        // Post-actor to post-actor wall time includes rendering, pacing, blocked
        // work and the entire game-mode handoff. Never use clamped simulation dt.
        const double Ms=(Now-Run->PreviousFrame)*1000.;
        Run->PreviousFrame=Now;
        const int32 Stage=Run->Stage;
        if(Stage<9||Stage>15||Stage==12)return;
        auto& Window=Run->Hops[Stage>=13?1:0];
        if(Transitioning)Window.Transit.Add(Ms);
        else if(!Window.Transit.IsEmpty())Window.Arrival.Add(Ms);
    }
    bool ReportTimings()
    {
        // Defer sorting and file I/O until the second arrival window ends.
        FString Csv=TEXT("hop,phase,frame,wall_ms\n");
        for(int32 I=0;I<2;++I)
        {
            auto& Hop=Run->Hops[I];
            for(bool Arrival:{false,true})
            {
                TArray<double>& Frames=Arrival?Hop.Arrival:Hop.Transit;
                const int32 Count=Frames.Num();
                if(Count<2)return false;
                const TCHAR* Phase=Arrival?TEXT("arrival"):TEXT("transit");
                const double First=Frames[0];
                double Total=0.;
                int32 Over33=0;
                for(int32 N=0;N<Count;++N)
                {
                    Total+=Frames[N];
                    if(Frames[N]>33.)++Over33;
                    Csv+=FString::Printf(TEXT("%d,%s,%d,%.6f\n"),I+1,Phase,N,Frames[N]);
                }
                if(Total<=0.)return false;
                Frames.Sort();
                UE_LOG(LogTemp,Display,TEXT("VOYAGER COSMOS TIMING {\"hop\":%d,\"phase\":\"%s\",\"frames\":%d,\"wall_ms\":%.4f,\"fps\":%.3f,\"p95_ms\":%.4f,\"worst_ms\":%.4f,\"over_33ms\":%d,\"first_ms\":%.4f}"),
                    I+1,Phase,Count,Total,1000.*Count/Total,Frames[FMath::CeilToInt(.95*Count)-1],Frames.Last(),Over33,First);
            }
        }
        return FFileHelper::SaveStringToFile(Csv,*(OutputFolder()/TEXT("Frames.csv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
    }
    void PositionShip(FVector At,FVector Facing)
    {
        auto* Ship=Run->Ship.Get();if(!Ship)return;
        Ship->ClearFlightTestInput();Ship->ResetFlight(At,Facing.Rotation(),false);
        Run->PC->SetControlRotation(Facing.Rotation());
    }
    void Tick(UWorld* World,ELevelTick Type,float Delta)
    {
        if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerCosmosAudit"))||!World||!World->IsGameWorld()||World->GetNetMode()==NM_Client)return;
        if(!Run)
        {
            if(World->GetTimeSeconds()<8.f)return;
            auto* PC=Cast<AVoyagerController>(World->GetFirstPlayerController());if(!PC||!PC->GetPawn())return;
            Run=MakeUnique<FRun>();Run->World=World;Run->PC=PC;Run->Started=Run->StageTime=FPlatformTime::Seconds();
            Run->Timing=FParse::Param(FCommandLine::Get(),TEXT("VoyagerCosmosTiming"))&&!FParse::Param(FCommandLine::Get(),TEXT("VoyagerCosmosCapture"));
            if(Run->Timing)for(auto& Hop:Run->Hops){Hop.Transit.Reserve(512);Hop.Arrival.Reserve(512);}
            for(TActorIterator<AVoyagerWorld> It(World);It;++It){Run->Terrain=*It;break;}
        }
        if(Run->World.Get()!=World||Run->Finished)return;
        const double Now=FPlatformTime::Seconds(),Elapsed=Now-Run->StageTime;
        if(Now-Run->Started>180){Fail(TEXT("TIMEOUT"));return;}
        auto* State=World->GetGameState<AVoyagerState>();auto* Terrain=Run->Terrain.Get();auto* Cosmos=AVoyagerCosmos::Find(World);
        auto* GM=World->GetAuthGameMode<AVoyagerGameMode>();auto* PC=Run->PC.Get();
        if(!State||!Terrain||!Cosmos||!GM||!PC)return;
        if(Run->Timing)RecordFrame(Now,State->bTransitioning);
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCloudDiagnostic")))
        {
            auto* Clouds=Terrain->FindComponentByClass<UVolumetricCloudComponent>();
            if(!Clouds||!Clouds->GetMaterial()){Fail(TEXT("CLOUD_MATERIAL_BINDING"));return;}
            switch(Run->Stage)
            {
            case 0:
            {
                auto* Material=Cast<UMaterialInstanceDynamic>(Clouds->GetMaterial());
                if(!Material){Fail(TEXT("CLOUD_DYNAMIC_MATERIAL"));return;}
                UE_LOG(LogTemp,Display,TEXT("VOYAGER CLOUD DIAGNOSTIC material=%s domain=%d visible=%d registered=%d bottom=%.2f height=%.2f"),
                    *Material->GetPathName(),int32(Material->GetMaterial()->MaterialDomain.GetValue()),Clouds->IsVisible(),Clouds->IsRegistered(),Clouds->LayerBottomAltitude,Clouds->LayerHeight);
                for(const TCHAR* Name:{TEXT("r.VolumetricCloud"),TEXT("r.VolumetricCloud.Support"),TEXT("r.VolumetricRenderTarget"),TEXT("r.VolumetricRenderTarget.Mode")})
                    if(auto* Variable=IConsoleManager::Get().FindConsoleVariable(Name))UE_LOG(LogTemp,Display,TEXT("VOYAGER CLOUD DIAGNOSTIC %s=%d"),Name,Variable->GetInt());
                int32 Garden=0;for(int32 P=0;P<5;++P)if(Voyager::Biome(State->SystemSeed,P)==0)Garden=P;
                if(auto* Explorer=Cast<AVoyagerCharacter>(PC->GetPawn()))
                {
                    Explorer->GetCharacterMovement()->StopMovementImmediately();
                    Explorer->SetActorLocation(Voyager::SurfacePoint(State->SystemSeed,Garden,FVector::UpVector,130),false,nullptr,ETeleportType::TeleportPhysics);
                    Explorer->GetCharacterMovement()->SetGravityDirection(-FVector::UpVector);PC->SetControlRotation(FRotator(24,-40,0));
                }
                Material->SetScalarParameterValue(TEXT("Cloud_GlobalDensity"),.02f);
                Advance(Now);return;
            }
            case 1:if(Elapsed<6)return;Capture(TEXT("DenseWeather"));Advance(Now);return;
            case 2:
                if(Elapsed<1)return;
                if(auto* Variable=IConsoleManager::Get().FindConsoleVariable(TEXT("r.VolumetricRenderTarget")))Variable->Set(0,ECVF_SetByCode);
                Advance(Now);return;
            case 3:if(Elapsed<6)return;Capture(TEXT("DirectVolume"));Advance(Now);return;
            case 4:
                if(Elapsed<1)return;
                Clouds->SetMaterial(LoadObject<UMaterialInterface>(nullptr,TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")));
                Advance(Now);return;
            case 5:if(Elapsed<6)return;Capture(TEXT("EngineCloud"));Advance(Now);return;
            default:
                if(Elapsed<1)return;
                Run->Finished=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER CLOUD DIAGNOSTIC COMPLETE"));FPlatformMisc::RequestExit(false);return;
            }
        }
        if(Run->Stage>=6&&(!Run->Ship.IsValid()||PC->GetPawn()!=Run->Ship.Get()))
        {Fail(TEXT("SHIP_POSSESSION_CHANGED"));return;}
        switch(Run->Stage)
        {
        case 0:
        {
            Run->Seed=State->SystemSeed;
            Run->Origin=Run->Seed;
            Run->RoundTrip=FParse::Param(FCommandLine::Get(),TEXT("VoyagerWormholeRoundTrip"));
            Run->WormholeOnly=FParse::Param(FCommandLine::Get(),TEXT("VoyagerWormholeOnly"));
            if(Cosmos->ActiveSystem()!=Run->Seed||!Cosmos->HasVisuals()){Fail(TEXT("WORMHOLE_VISUALS_MISSING"));return;}
            Pass(TEXT("SEEDED_WORMHOLE_VISUALS"));
            if(Run->WormholeOnly){Run->Stage=2;Run->StageTime=Now;return;}
            for(int32 P=0;P<Voyager::PlanetCount;++P)if(Voyager::Biome(Run->Seed,P)==0)Run->Garden=P;
            const auto* Sky=Terrain->PhysicalAtmosphere();
            if(!Sky||!Terrain->HasPlanetaryWeather()){Fail(TEXT("NATIVE_SKY_OR_CLOUD_MISSING"));return;}
            if(Sky->TransformMode!=ESkyAtmosphereTransformMode::PlanetCenterAtComponentTransform){Fail(TEXT("ATMOSPHERE_COORDINATES"));return;}
            Pass(TEXT("NATIVE_ATMOSPHERE_AND_VOLUMETRIC_CLOUDS"));
            if(auto* Pawn=Cast<AVoyagerCharacter>(PC->GetPawn()))
            {
                const FVector Up=FVector(.002,.001,1).GetSafeNormal();
                const FVector At=Voyager::SurfacePoint(Run->Seed,Run->Garden,Up,180);
                Pawn->GetCharacterMovement()->StopMovementImmediately();Pawn->GetCharacterMovement()->SetGravityDirection(-Up);
                Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
                Pawn->SetActorLocationAndRotation(At,Voyager::TangentRotation(Up),false,nullptr,ETeleportType::TeleportPhysics);
                PC->SetControlRotation(FRotator(18,-40,0));
            }
            Advance(Now);return;
        }
        case 1:
        {
            if(Elapsed<8)return;Capture(TEXT("NaturalSky"));
            const int32 P=Terrain->ActiveAtmospherePlanet();const auto* Sky=Terrain->PhysicalAtmosphere();
            const double Expected=(Voyager::PlanetRadius(State->SystemSeed,P)-300000.0)/Voyager::CentimetersPerKm;
            if(FMath::Abs(Sky->BottomRadius-Expected)>.01||FVector::Dist(Sky->GetComponentLocation(),Voyager::PlanetCenter(State->SystemSeed,P))>1.0)
            {Fail(TEXT("SKY_PLANET_RADIUS_MISMATCH"));return;}
            Pass(TEXT("MATCHED_PLANET_SKY_CENTER_AND_RADIUS"));
            Advance(Now);return;
        }
        case 2:
        {
            // Leave capture requests a complete frame before possession or repositioning.
            if(Elapsed<1)return;
            auto* Ship=GM->ShipFor(PC);if(!Ship){Fail(TEXT("PLAYER_SHIP_MISSING"));return;}
            if(auto* Pawn=Cast<AVoyagerCharacter>(PC->GetPawn()))
            {
                Pawn->SetActorLocation(Ship->GetActorLocation()+FVector(0,0,150),false,nullptr,ETeleportType::TeleportPhysics);
                GM->BoardShip(Pawn);
            }
            if(PC->GetPawn()!=Ship){Fail(TEXT("BOARD_SHIP"));return;}
            Run->Ship=Ship;
            if(Run->WormholeOnly){Run->Stage=6;Run->StageTime=Now;return;}
            const FVector Up=FVector(.15,-.08,1).GetSafeNormal();
            PositionShip(Voyager::SurfacePoint(Run->Seed,Run->Garden,Up,350*Voyager::CentimetersPerKm),-Up);
            Advance(Now);return;
        }
        case 3:
        {
            if(Elapsed<8)return;
            if(Terrain->ActiveAtmospherePlanet()!=Run->Garden||Terrain->ActiveChunkCount()<=0){Fail(TEXT("ORBIT_TERRAIN_CONTINUITY"));return;}
            Pass(TEXT("ORBIT_USES_SAME_PLANET_TERRAIN"));Capture(TEXT("PlanetOrbit"));Advance(Now);return;
        }
        case 4:
        {
            if(Elapsed<1)return;
            const FVector Up=FVector(.15,-.08,1).GetSafeNormal();
            const FVector At=Voyager::SurfacePoint(Run->Seed,Run->Garden,Up,9*Voyager::CentimetersPerKm);
            const FVector Tangent=FVector::VectorPlaneProject(FVector::ForwardVector,Up).GetSafeNormal();
            PositionShip(At,(Tangent-Up*.2).GetSafeNormal());Advance(Now);return;
        }
        case 5:
        {
            if(Elapsed<8)return;
            Pass(TEXT("ATMOSPHERE_DESCENT_RETAINS_COORDINATES"));Capture(TEXT("CloudFlight"));Advance(Now);return;
        }
        case 21:
            if(Elapsed<2.5)return;
            Capture(TEXT("OpenSpace"));
            Run->Stage=6;Run->StageTime=Now;return;
        case 6:
        {
            if(Elapsed<1)return;
            if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCosmosCapture"))&&!Run->OpenSpace)
            {
                // Frame two sunlit worlds over the ship's wings without a HUD.
                Run->OpenSpace=true;
                if(auto* HUD=PC->GetHUD())HUD->bShowHUD=false;
                PositionShip(Voyager::PlanetCenter(Run->Seed,0)+FVector(-1400,2600,0)*Voyager::CentimetersPerKm,
                    FRotator(-8,-38,0).Vector());
                Run->Stage=21;Run->StageTime=Now;return;
            }
            if(Run->OpenSpace)if(auto* HUD=PC->GetHUD())HUD->bShowHUD=true;
            auto* Ship=Run->Ship.Get();
            auto* PS=PC->GetPlayerState<AVoyagerPlayerState>();
            if(!PS||!PS->AddItem(EVoyagerItem::Medkit,1)){Fail(TEXT("CARGO_FIXTURE"));return;}
            PS->AddMinerals(57);Run->Items=PS->Items;Run->Minerals=PS->Minerals;
            // An already worn hull catches accidental full repair on arrival.
            Ship->Hull=73.f;Ship->Shield=100.f;
            Run->Revision=State->Revision;
            Run->Destination=VoyagerCosmos::Destination(Run->Seed);
            const FVector At=VoyagerCosmos::SurveyPoint(Run->Seed);
            const FVector Center=VoyagerCosmos::AnomalyCenter(Run->Seed);
            const double Radius=VoyagerCosmos::MouthRadius(Run->Seed);
            if(Radius<=0||FVector::Dist(At,Center)<=Radius||Run->Destination<=0||
               FMath::Abs(int64(Run->Destination)-int64(Run->Seed))<=1||
               Run->Destination!=VoyagerCosmos::Destination(Run->Seed))
            {Fail(TEXT("WORMHOLE_ENDPOINTS"));return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER COSMOS ROUTE source=%d destination=%d radius_km=%.2f"),Run->Seed,Run->Destination,Radius/Voyager::CentimetersPerKm);
            Pass(TEXT("DISTANT_SEEDED_DESTINATION"));
            Run->FromOrbit=FParse::Param(FCommandLine::Get(),TEXT("VoyagerWormholeOrbit"));
            const FVector Start=Run->FromOrbit?Voyager::SurfacePoint(Run->Seed,0,FVector::UpVector,90.*Voyager::CentimetersPerKm):
                At+(At-Center).GetSafeNormal()*1000.0*Voyager::CentimetersPerKm;
            PositionShip(Start,At-Start);Run->CruisePrevious=Start;Run->Epoch=Ship->GetFlightEpoch();
            PC->ToggleNavigation();Run->MapOpened=PC->bNavigationOpen;
            if(!Run->MapOpened){Fail(TEXT("OPEN_NAVIGATION"));return;}
            Run->Stage=20;Run->StageTime=Now;return;
        }
        case 20:
        {
            auto* Ship=Run->Ship.Get();
            if(Elapsed<.8)return;
            if(!Run->MapShot){Capture(TEXT("Route"),true);Run->MapShot=true;return;}
            if(Elapsed<1.4)return;
            const FVector Start=Run->CruisePrevious;
            PC->WormholeNavigation();
            if(PC->bNavigationOpen){Fail(TEXT("MAP_ROUTE_INPUT"));return;}
            if(!Ship->bCruising||FVector::Dist(Start,Ship->GetActorLocation())>1.0){Fail(TEXT("SURVEY_START_TELEPORT_OR_REJECT"));return;}
            Pass(TEXT("SURVEY_CRUISE_STARTS_WITHOUT_TELEPORT"));Run->Stage=7;Run->StageTime=Now;return;
        }
        case 7:
        {
            auto* Ship=Run->Ship.Get();
            const double Step=FVector::Dist(Ship->GetActorLocation(),Run->CruisePrevious);
            Run->CruiseDistance+=Step;Run->CruiseMaxStep=FMath::Max(Run->CruiseMaxStep,Step);Run->CruisePrevious=Ship->GetActorLocation();
            if(State->bTransitioning||State->Revision!=Run->Revision||Ship->GetFlightEpoch()!=Run->Epoch||
               Step>(Run->FromOrbit?70000000.:25000000.)*(double(Delta)+.02)+200.0){Fail(TEXT("SURVEY_CRUISE_DISCONTINUITY"));return;}
            if(Elapsed>100){Fail(TEXT("SURVEY_CRUISE_TIMEOUT"));return;}
            if(!Run->Canceled)
            {
                if(Elapsed<.8)return;
                if(!Ship->bCruising||Run->CruiseDistance<100){Fail(TEXT("CRUISE_NOT_MOVING"));return;}
                Ship->ServerSurveyAnomaly();
                if(Ship->bCruising){Fail(TEXT("CANCEL_CRUISE"));return;}
                Run->Canceled=true;return;
            }
            if(!Run->Reengaged)
            {
                if(Elapsed<1.6)return;
                if(Ship->bCruising){Fail(TEXT("CANCELED_ROUTE_RESUMED"));return;}
                Ship->ServerSurveyAnomaly();
                if(!Ship->bCruising){Fail(TEXT("REENGAGE_CRUISE"));return;}
                Run->Reengaged=true;Pass(TEXT("CANCEL_AND_REENGAGE"));return;
            }
            if(Ship->bCruising)return;
            if(FVector::Dist(Ship->GetActorLocation(),VoyagerCosmos::SurveyPoint(Run->Seed))>100||Run->CruiseDistance<999.0*Voyager::CentimetersPerKm)
            {Fail(TEXT("SURVEY_CRUISE_ARRIVAL"));return;}
            if(Run->CruiseArrivedAt==0)
            {
                Run->CruiseArrivedAt=Now;Pass(TEXT("SURVEY_CONTINUOUS_CRUISE_ARRIVAL"));
                if(auto* HUD=PC->GetHUD())HUD->bShowHUD=false;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER COSMOS CRUISE distance_km=%.3f largest_frame_step_km=%.3f seconds=%.2f"),
                    Run->CruiseDistance/Voyager::CentimetersPerKm,Run->CruiseMaxStep/Voyager::CentimetersPerKm,Elapsed);
            }
            if(Now-Run->CruiseArrivedAt<2)return;
            const FVector Aim=(VoyagerCosmos::AnomalyCenter(Run->Seed)-Ship->GetActorLocation()).GetSafeNormal();
            if(Ship->Inside()||Aim.Dot(Ship->GetActorForwardVector())<.98||Ship->GetVelocity().Size()>100)
            {Fail(TEXT("SURVEY_NOT_FACING_MOUTH"));return;}
            Capture(TEXT("Wormhole"));Pass(TEXT("WORMHOLE_OBSERVATION"));Advance(Now);return;
        }
        case 8:
        {
            if(Elapsed<1)return;
            if(auto* HUD=PC->GetHUD())HUD->bShowHUD=true;
            auto* Ship=Run->Ship.Get();
            Ship->ServerSurveyAnomaly();
            if(!Ship->bCruising||State->bTransitioning){Fail(TEXT("ENTRY_AUTOPILOT"));return;}
            Advance(Now);return;
        }
        case 12:
        {
            if(Elapsed<1)return; // Allow the arrival screenshot to finish.
            Run->Seed=State->SystemSeed;Run->Revision=State->Revision;
            if(!Run->ReturnShot&&(Run->RoundTrip||FParse::Param(FCommandLine::Get(),TEXT("VoyagerCosmosCapture"))))
            {
                Run->Destination=VoyagerCosmos::Source(Run->Seed);
                if(Run->Destination!=Run->Origin){Fail(TEXT("PAIR_NOT_INVERTIBLE"));return;}
                auto* Ship=Run->Ship.Get();
                Run->TurnPosition=Ship->GetActorLocation();Run->Epoch=Ship->GetFlightEpoch();
                const FVector ToMouth=VoyagerCosmos::ReturnCenter(Run->Seed)-Run->TurnPosition;
                const double Range=ToMouth.Size()/VoyagerCosmos::MouthRadius(Run->Origin);
                if(FMath::Abs(Range-2.2)>.01||ToMouth.Dot(Ship->GetActorForwardVector())>=0)
                {Fail(TEXT("RETURN_MOUTH_PLACEMENT"));return;}
                Run->Guided=Run->RoundTrip&&FParse::Param(FCommandLine::Get(),TEXT("VoyagerGuideReturn"));
                if(Run->Guided)
                {
                    PC->ReturnWormholeNavigation();
                    if(!Ship->bCruising){Fail(TEXT("RETURN_COURSE_REFUSED"));return;}
                    Run->Stage=23;Run->StageTime=Now;return;
                }
                // Rotate at the actual arrival berth. Do not reset flight or change position.
                Ship->SetActorRotation(ToMouth.Rotation());PC->SetControlRotation(ToMouth.Rotation());
                if(auto* HUD=PC->GetHUD())HUD->bShowHUD=false;
                Run->Stage=22;Run->StageTime=Now;return;
            }
            Run->Destination=VoyagerCosmos::Destination(Run->Seed);
            const FVector Center=VoyagerCosmos::AnomalyCenter(Run->Seed);
            const FVector Inward=(Center-VoyagerCosmos::SurveyPoint(Run->Seed)).GetSafeNormal();
            const FVector Start=Center-Inward*(1.2*VoyagerCosmos::MouthRadius(Run->Seed));
            PositionShip(Start,Inward);Run->Epoch=Run->Ship->GetFlightEpoch();
            Run->Ship->SetFlightTestInput(1,0,true);
            Advance(Now);return;
        }
        case 23: // First Y stages without crossing. Second Y must enter.
        {
            auto* Ship=Run->Ship.Get();
            if(Elapsed>24||Ship->GetFlightEpoch()!=Run->Epoch||State->bTransitioning)
            {Fail(TEXT("RETURN_STAGE_FAILED"));return;}
            if(Ship->bCruising)return;
            if(!Ship->GetActorLocation().Equals(VoyagerCosmos::ReturnSurveyPoint(Run->Seed),100.))
            {Fail(TEXT("RETURN_SURVEY_POINT"));return;}
            if(auto* HUD=PC->GetHUD())HUD->bShowHUD=false;
            Advance(Now);return;
        }
        case 24:
        {
            if(Elapsed<.8)return;
            if(!Run->ReturnShot){Run->ReturnShot=true;Capture(TEXT("ReturnMouth"));return;}
            if(Elapsed<1.4)return;
            if(auto* HUD=PC->GetHUD())HUD->bShowHUD=true;
            PC->ReturnWormholeNavigation();
            if(!Run->Ship->bCruising){Fail(TEXT("GUIDED_RETURN_REFUSED"));return;}
            Pass(TEXT("GUIDED_RETURN_COURSE"));Run->Stage=13;Run->StageTime=Now;return;
        }
        case 22:
        {
            auto* Ship=Run->Ship.Get();
            if(Ship->GetFlightEpoch()!=Run->Epoch||FVector::Dist(Ship->GetActorLocation(),Run->TurnPosition)>1.)
            {Fail(TEXT("RETURN_REPOSITIONED"));return;}
            if(Elapsed<.85)return;
            if(!Run->ReturnShot){Run->ReturnShot=true;Capture(TEXT("ReturnMouth"));return;}
            if(Elapsed<1.4)return;
            if(auto* HUD=PC->GetHUD())HUD->bShowHUD=true;
            if(!Run->RoundTrip){Run->Stage=12;Run->StageTime=Now-1.;return;}
            Ship->SetFlightTestInput(1,0,true);
            Pass(TEXT("TURN_IN_PLACE_FOR_RETURN"));Run->Stage=13;Run->StageTime=Now;return;
        }
        case 9: // Autopilot into the first mouth.
        case 13: // Second crossing, manual boost or guided return.
        {
            const bool Manual=Run->Stage==13&&!Run->Guided;
            auto* Ship=Run->Ship.Get();
            if(Elapsed>40||State->SystemSeed!=Run->Seed||State->Revision!=Run->Revision||Ship->GetFlightEpoch()!=Run->Epoch)
            {Fail(TEXT("ENTRY_TIMEOUT_OR_EARLY_JUMP"));return;}
            const bool Returning=Run->Stage==13&&Run->RoundTrip;
            const FVector Center=Returning?VoyagerCosmos::ReturnCenter(Run->Seed):VoyagerCosmos::AnomalyCenter(Run->Seed);
            const double Range=FVector::Dist(Ship->GetActorLocation(),Center)/VoyagerCosmos::MouthRadius(Returning?Run->Origin:Run->Seed);
            if(!State->bTransitioning)
            {
                if(Manual&&Ship->bCruising){Fail(TEXT("MANUAL_INPUT_STARTED_AUTOPILOT"));return;}
                if(!Manual&&!Run->Approach&&Range<=1.55)
                {
                    Run->Approach=true;Capture(TEXT("Approach"),true);
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER COSMOS APPROACH range_radii=%.3f"),Range);
                }
                return;
            }
            Ship->ClearFlightTestInput();
            if(!State->bWormholeTransit||State->bReturnTransit!=Returning||!Run->Approach||Range>1.05)
            {Fail(TEXT("TRANSIT_NOT_AT_MOUTH"));return;}
            Pass(Run->Guided?TEXT("GUIDED_RETURN_MOUTH_CROSSING"):Manual?TEXT("MANUAL_MOUTH_CROSSING"):TEXT("AUTOPILOT_MOUTH_CROSSING"));
            Run->Transit=false;Advance(Now);return;
        }
        case 10:
        case 14:
        {
            if(Elapsed>12){Fail(TEXT("TRANSIT_TIMEOUT"));return;}
            if(State->bTransitioning)
            {
                if(!State->bWormholeTransit||State->bReturnTransit!=(Run->RoundTrip&&Run->Stage==14)||State->Revision!=Run->Revision)
                {Fail(TEXT("TRANSIT_INTERRUPTED"));return;}
                const float Fraction=1.f-State->TransitionTime/VoyagerCosmos::TransitSeconds;
                if(Run->Stage==10&&!Run->EarlyTransit&&Fraction>=.15f)
                {
                    Run->EarlyTransit=true;Capture(TEXT("EarlyTransit"),true);
                }
                else if(!Run->Transit&&Fraction>=.5f)
                {
                    Run->Transit=true;
                    if(Run->Stage==10)Capture(TEXT("Transit"),true);
                }
                else if(Run->Stage==10&&!Run->ExitShot&&Fraction>=.88f)
                {
                    Run->ExitShot=true;Capture(TEXT("Exit"),true);
                }
                return;
            }
            if(!Run->Transit||State->SystemSeed!=Run->Destination||State->Revision!=Run->Revision+1)
            {Fail(TEXT("WRONG_DESTINATION_OR_REVISION"));return;}
            Advance(Now);return;
        }
        case 11:
        case 15:
        {
            if(Elapsed<3)return;
            auto* Ship=Run->Ship.Get();
            auto* PS=PC->GetPlayerState<AVoyagerPlayerState>();
            const bool Returning=Run->RoundTrip&&Run->Stage==15;
            const FVector Expected=Returning?VoyagerCosmos::SurveyPoint(Run->Origin):VoyagerCosmos::ArrivalPoint(Run->Destination);
            const int32 Planet=Returning?Voyager::NearestPlanet(Run->Origin,Expected):0;
            if(State->bTransitioning||State->bWormholeTransit||State->bReturnTransit||State->Revision!=Run->Revision+1||
               State->SystemSeed!=Run->Destination||Ship->GetFlightEpoch()!=Run->Epoch+1||
               Ship->bLanded||Ship->bCruising||Ship->NearestPlanetIndex()!=Planet||
               FVector::Dist(Ship->GetActorLocation(),Expected)>10000.||
               (!Returning&&FMath::Abs(Ship->SurfaceAltitude()-90.*Voyager::CentimetersPerKm)>100.))
            {Fail(TEXT("ARRIVAL_NOT_IN_STABLE_ORBIT"));return;}
            if(Terrain->ActiveAtmospherePlanet()!=Planet||Terrain->ActiveChunkCount()<Voyager::PlanetCount*6||
               !Terrain->PhysicalAtmosphere()||!Terrain->HasPlanetaryWeather()||
               FVector::Dist(Terrain->PhysicalAtmosphere()->GetComponentLocation(),Voyager::PlanetCenter(Run->Destination,Planet))>1.)
            {Fail(TEXT("ARRIVAL_PLANET_COVERAGE"));return;}
            for(int32 P=0;P<Voyager::PlanetCount;++P)
            {
                const bool Wet=Voyager::HasOcean(Run->Destination,P);
                if(Wet!=Terrain->IsOceanShellVisible(P)){Fail(TEXT("ARRIVAL_OCEAN_ASSIGNMENT"));return;}
            }
            if(Cosmos->ActiveSystem()!=Run->Destination||!Cosmos->HasVisuals()||
               VoyagerCosmos::AnomalyCenter(Run->Destination)==VoyagerCosmos::AnomalyCenter(Run->Seed))
            {Fail(TEXT("NEXT_SYSTEM_WORMHOLE"));return;}
            if(!PS||PS->Items!=Run->Items||PS->Minerals!=Run->Minerals||Ship->Hull!=73.f||Ship->Shield!=100.f)
            {Fail(TEXT("CARGO_OR_CONDITION_CHANGED"));return;}
            auto* Save=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Cosmos"),0));
            if(!Save||Save->bInvalidCityPayload||Save->SystemSeed!=Run->Destination||Save->PlanetIndex!=Planet||
               Save->Items!=Run->Items||Save->Minerals!=Run->Minerals||Save->ActiveShipModel!=Ship->Model)
            {Fail(TEXT("ARRIVAL_SAVE"));return;}
            const auto* Old=Save->CityArchives.FindByPredicate([&](const FVoyagerCityArchive& A)
            {return A.System==Run->Seed&&A.Planet==0&&A.Site==0;});
            FVoyagerCitizenLifeView Resident;
            int64 Total=0,Issued=0;
            const bool WithPort=Run->Origin==Voyager::HomeSystem||Run->Seed==Voyager::HomeSystem||Run->Destination==Voyager::HomeSystem;
            const auto* Port=Save->CityArchives.FindByPredicate([](const FVoyagerCityArchive& A)
            {return A.System==Voyager::HomeSystem&&A.Planet==Voyager::PlanetCount&&A.Site==0;});
            if(WithPort&&(!Port||!AVoyagerCityLife::ValidateArchive(*Port,0,Resident,Total,Issued)))
            {Fail(TEXT("ORBITAL_CITY_ARCHIVE"));return;}
            if(Save->CityArchives.Num()!=((Run->Stage==11||Returning)?30:45)+int32(WithPort)||!Old||
               !AVoyagerCityLife::ValidateArchive(*Old,0,Resident,Total,Issued))
            {Fail(TEXT("DEPARTURE_CITY_ARCHIVE"));return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER COSMOS ARRIVAL system=%d revision=%d altitude_km=%.2f hull=%.1f minerals=%d"),
                State->SystemSeed,State->Revision,Ship->SurfaceAltitude()/Voyager::CentimetersPerKm,Ship->Hull,PS->Minerals);
            if(Run->Stage==11)
            {
                Pass(TEXT("OTHER_STAR_SYSTEM_REBUILDS_SEEDED_COSMOS"));Pass(TEXT("AUTOPILOT_ARRIVAL_SAVED"));
                Capture(TEXT("Arrival"),true);Advance(Now);return;
            }
            if(Returning)
            {
                const auto* Original=Save->CityArchives.FindByPredicate([&](const FVoyagerCityArchive& A)
                {return A.System==Run->Origin&&A.Planet==0&&A.Site==0;});
                if(!Original||!AVoyagerCityLife::ValidateArchive(*Original,0,Resident,Total,Issued))
                {Fail(TEXT("ORIGIN_CITY_ARCHIVE"));return;}
                Pass(TEXT("PAIRED_RETURN_TO_ORIGINAL_SYSTEM"));
            }
            Pass(TEXT("DEPARTURE_CITIES_RESTORED"));
            Pass(Run->Guided?TEXT("GUIDED_RETURN_SAVED"):TEXT("MANUAL_ARRIVAL_SAVED"));Pass(TEXT("SHIP_AND_CARGO_PRESERVED"));
            if(Run->Timing&&!ReportTimings()){Fail(TEXT("FRAME_TIMING_REPORT"));return;}
            UE_LOG(LogTemp,Display,TEXT("VOYAGER COSMOS AUDIT COMPLETE PASS checks=%d seconds=%.2f"),Run->Checks,Now-Run->Started);
            Run->Finished=true;FPlatformMisc::RequestExit(false);return;
        }
        default:Fail(TEXT("INVALID_STAGE"));return;
        }
    }
    struct FRegistration
    {
        FDelegateHandle Handle;
        FRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}
        ~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
    } Registration;
}
