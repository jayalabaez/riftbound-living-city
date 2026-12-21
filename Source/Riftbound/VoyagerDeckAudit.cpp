#include "VoyagerShip.h"
#include "VoyagerCockpit.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Misc/Crc.h"
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
#include "VoyagerData.h"
#include "Camera/CameraTypes.h"
#include "GameFramework/InputSettings.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

struct FVoyagerDeckAudit
{
    int32 Step=0;
    double At=0;
    int32 Epoch=0;
    FVector Start=FVector::ZeroVector;
    bool Done=false;
    int32 Probe=0;
    float TurnScale=0,PitchScale=0;
    FQuat Before=FQuat::Identity;
    double InputTime=0;
    TArray<double> AscentMs;
    double AscentStart=0,LastSample=0;

    uint32 ParkedSpeed=0;

    // Read the Kestrel velocity digits only, excluding buttons, title and
    // vertical speed. Keep all GPU synchronization outside the timed ascent.
    bool CheckSpeed(AVoyagerShip* Ship,bool Cruise)
    {
        if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))return true;
        const auto* RT=Ship->Deck.Display.Get();
        TArray<FColor> Pixels;
        if(!RT||!UKismetRenderingLibrary::ReadRenderTarget(Ship,Ship->Deck.Display.Get(),Pixels)||
           Pixels.Num()!=RT->SizeX*RT->SizeY)return false;
        const auto Area=VoyagerDeck::Helm::Instrument(Ship->Model,2).Pixels;
        if(Area.Max.X>RT->SizeX||Area.Max.Y>RT->SizeY)return false;
        uint32 CRC=0;
        for(int32 Y=Area.Min.Y+66;Y<Area.Min.Y+149;++Y)
            CRC=FCrc::MemCrc32(Pixels.GetData()+Y*RT->SizeX+Area.Min.X,Area.Width()*sizeof(FColor),CRC);
        UE_LOG(LogTemp,Display,TEXT("VOYAGER DECK SPEED cruise=%d mps=%.2f pixels=%08x"),
            int32(Cruise),Ship->GetVelocity().Size()*.01,CRC);
        if(!Cruise)ParkedSpeed=CRC;
        return !Cruise||(Ship->bCruising&&Ship->GetVelocity().Size()>100&&ParkedSpeed!=CRC);
    }

    void Fail(const TCHAR* Reason)
    {
        Done=true;
        UE_LOG(LogTemp,Error,TEXT("VOYAGER DECK FAIL step=%d %s"),Step,Reason);
        FPlatformMisc::RequestExit(false);
    }
    void Capture(const TCHAR* Name)
    {
        if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))
            FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("DeckAudit")/(FString(Name)+TEXT(".png")),true,false);
    }
    void Tick(UWorld* W,ELevelTick,float Delta)
    {
        if(Done||!W||!W->IsGameWorld()||!FParse::Param(FCommandLine::Get(),TEXT("VoyagerDeckAudit"))||W->GetNetMode()!=NM_Standalone)return;
        auto* PC=W->GetFirstPlayerController();
        auto* GM=W->GetAuthGameMode<AVoyagerGameMode>();
        if(!PC||!GM||!PC->GetPawn())return;
        const double Now=W->TimeSeconds;
        const double Elapsed=Now-At;
        if(Now<10)return;
        if(Elapsed>70){Fail(TEXT("timeout"));return;}
        auto Next=[&]{UE_LOG(LogTemp,Display,TEXT("VOYAGER DECK PASS step=%d elapsed=%.2f"),Step,Elapsed);++Step;At=Now;};
        auto* Ship=GM->ShipFor(PC);
        if(!Ship)return;
        auto& D=Ship->Deck;
        if(Step==0)
        {
            auto* Walker=Cast<AVoyagerCharacter>(PC->GetPawn());
            if(!Walker){Fail(TEXT("missing walker"));return;}
            if(Ship->NearestPlanetIndex()==0&&W->GetGameState<AVoyagerState>()->SystemSeed==Voyager::HomeSystem)
            {
                Walker->SetActorLocation(Ship->GetActorTransform().TransformPosition({-1000,0,-42}),false);
            }
            Walker->ServerEnterDeck();
            if(PC->GetPawn()!=Ship||!Ship->WalkingDeck()||!D.AtHatch()){Fail(TEXT("boarding"));return;}
            Next();return;
        }
        if(Step==1)
        {
            if(Elapsed<2)return;
            Capture(TEXT("DeckEntry"));Next();return;
        }
        if(Step==2)
        {
            D.Move(1,0,Delta,false);
            if(Elapsed<3.5)return;
            if(!D.AtSeat()||D.Feet.X>265){Fail(TEXT("seat approach"));return;}
            Ship->Interact();
            if(!Ship->Inside()||Ship->WalkingDeck()){Fail(TEXT("take helm"));return;}
            Next();return;
        }
        if(Step==3)
        {
            if(Elapsed<2)return;
            if(!CheckSpeed(Ship,false)){Fail(TEXT("parked speed readback"));return;}
            Capture(TEXT("Bridge"));Next();return;
        }
        if(Step==4)
        {
            if(Elapsed<.8)return;
            // Keep the existing step 4 -> 5 interval. No screenshots or
            // extra scene changes between lift-off and the orbital threshold.
            AscentMs.Reserve(1024);
            AscentStart=LastSample=FPlatformTime::Seconds();
            Ship->SetFlightTestInput(0,1,true);Next();return;
        }
        if(Step==5)
        {
            const double Clock=FPlatformTime::Seconds();
            AscentMs.Add((Clock-LastSample)*1000.);
            LastSample=Clock;
            if(Ship->SurfaceAltitude()<Voyager::AtmosphereHeight*1.25)return;
            const int32 Count=AscentMs.Num();
            if(Count<2||Clock<=AscentStart||D.Mode!=VoyagerDeck::EMode::Cockpit)
            {Fail(TEXT("cockpit ascent samples"));return;}
            Ship->ClearFlightTestInput();
            Ship->FreeLook();
            D.Look=(D.KeyCentre(0)-VoyagerDeck::Eye()).Rotation();
            Next();
            AscentMs.Sort();
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DECK ASCENT {\"frames\":%d,\"fps\":%.3f,\"p95_ms\":%.3f,\"worst_ms\":%.3f}"),
                Count,Count/(Clock-AscentStart),AscentMs[FMath::CeilToInt(.95*Count)-1],AscentMs.Last());
            return;
        }
        if(Step==6)
        {
            if(Elapsed<1.2)return;
            Capture(TEXT("FlightPanel"));
            Next();return;
        }
        if(Step==7)
        {
            if(Elapsed<.6)return;
            if(!Ship->UseConsole()||Ship->TargetPlanet!=1){Fail(TEXT("target button"));return;}
            D.Look=(D.KeyCentre(1)-VoyagerDeck::Eye()).Rotation();
            if(!Ship->UseConsole()||!Ship->bCruising){Fail(TEXT("cruise button"));return;}
            D.Look=(D.KeyCentre(0)-VoyagerDeck::Eye()).Rotation();
            if(!Ship->UseConsole()||Ship->TargetPlanet!=1||!Ship->bCruising)
            {Fail(TEXT("target changed during cruise"));return;}
            Ship->CentreView();
            Epoch=Ship->GetFlightEpoch();
            Start=Ship->GetActorLocation();
            Next();return;
        }
        if(Step>=8&&Step<=15&&(Ship!=PC->GetPawn()||Ship->GetFlightEpoch()!=Epoch)){Fail(TEXT("travel continuity"));return;}
        if(Step==8)
        {
            if(Elapsed<3.15)return;
            if(!CheckSpeed(Ship,true)){Fail(TEXT("velocity unchanged in cruise"));return;}
            Capture(TEXT("Underway"));Next();return;
        }
        if(Step==9)
        {
            if(Elapsed<.6)return;
            Ship->ToggleView();
            if(Ship->Inside()){Fail(TEXT("chase"));return;}
            Next();return;
        }
        if(Step==10)
        {
            if(Elapsed<1)return;
            Capture(TEXT("Exterior"));Next();return;
        }
        if(Step==11)
        {
            if(Elapsed<.6)return;
            Ship->ToggleDeck();Next();return;
        }
        if(Step==12)
        {
            if(D.Feet.X>0){D.Move(1,0,Delta,false);return;}
            D.Look=FRotator(-21,89,0);
            Next();return;
        }
        if(Step==13)
        {
            D.Move(1,0,Delta,false);
            if(Elapsed<1.3)return;
            if(D.Feet.Y<180||D.Feet.Y>196||!Ship->WalkingDeck()||!Ship->bCruising||
                FVector::Dist(Start,Ship->GetActorLocation())<100000){Fail(TEXT("gallery transit"));return;}
            FVector View;FRotator Facing;
            PC->GetPlayerViewPoint(View,Facing);
            if(!FParse::Param(FCommandLine::Get(),TEXT("NullRHI"))&&
                FVector::Dist(View,Ship->GetActorTransform().TransformPosition(D.LocalEye()))>15){Fail(TEXT("camera drift"));return;}
            D.Move(-1,0,.1f,true);
            D.Move(-1,0,.1f,true);
            D.Move(-1,0,.1f,true);
            D.Look=FRotator(-11,95,0);Next();return;
        }
        if(Step==14)
        {
            if(Elapsed<1)return;
            Capture(TEXT("Gallery"));Next();return;
        }
        if(Step==15)
        {
            if(Elapsed<1)return;
            Ship->ToggleDeck();
            if(!Ship->Inside()||Ship->WalkingDeck()||!Ship->bCruising){Fail(TEXT("resume helm"));return;}
            Ship->FreeLook();
            D.Look=(D.KeyCentre(1)-VoyagerDeck::Eye()).Rotation();
            Ship->StartFire();
            if(Ship->bFiring){Fail(TEXT("cruise key fired weapon"));return;}
            Ship->CentreView();
            if(Ship->bCruising){Fail(TEXT("cancel cruise"));return;}
            // Feed bound axis values at the same point as the game input
            // callbacks. Unreal's viewport reports physical up as +MouseY.
            auto AxisScale=[](FName Axis,const FKey& Key)
            {
                TArray<FInputAxisKeyMapping> Mappings;
                UInputSettings::GetInputSettings()->GetAxisMappingByName(Axis,Mappings);
                for(const auto& M:Mappings)if(M.Key==Key)return M.Scale;
                return 0.f;
            };
            TurnScale=AxisScale(TEXT("Turn"),EKeys::MouseX);
            PitchScale=AxisScale(TEXT("LookUp"),EKeys::MouseY);
            if(!TurnScale||!PitchScale){Fail(TEXT("unbound mouse axis"));return;}
            const int32 System=W->GetGameState<AVoyagerState>()->SystemSeed;
            Ship->ResetFlight(Voyager::SurfacePoint(System,0,FVector::UpVector,140.*Voyager::CentimetersPerKm),
                FRotator(20,35,135),false);
            Ship->SetFlightTestInput(0,0,false);
            Ship->ToggleDeck();
            Next();return;
        }
        if(Step==16)
        {
            // Normal game ticks (including SpringArm) must run between samples.
            // Test each direction against what the pilot actually sees.
            if(Elapsed<.1||Ship->GetSimulatedFlightSeconds()<=InputTime)return;
            FMinimalViewInfo View;
            Ship->CalcCamera(Delta,View);
            const FQuat CameraFrame=View.Rotation.Quaternion();
            if(Probe%3)
            {
                const double Sign=Probe%3==1?1.:-1.;
                const FVector Direction=Before.UnrotateVector(CameraFrame.GetForwardVector());
                if(Sign*Direction.Y<.001||Sign*Direction.Z<.001)
                {
                    UE_LOG(LogTemp,Error,TEXT("VOYAGER DECK mouse probe=%d projected=%s"),Probe,*Direction.ToString());
                    Fail(TEXT("screen-relative pointer reversal"));return;
                }
            }
            if(Probe%3==2)
            {
                ++Probe;
                // Walk facing aft, free-look at the helm, pilot banked,
                // switch to chase inverted, then repeat looking up the pole.
                switch(Probe/3)
                {
                    case 1: Ship->ToggleDeck();Ship->FreeLook();break;
                    case 2: Ship->CentreView();break;
                    case 3: Ship->SetActorRotation(FRotator(0,32,180));Ship->ToggleView();break;
                    case 4: Ship->SetActorRotation(FRotator(90,0,0));Ship->ToggleView();break;
                    case 5: Ship->ToggleView();break;
                    default: Next();return;
                }
                At=Now;
                return;
            }
            if(Probe>=6&&!CameraFrame.Equals(Ship->GetActorQuat(),.0005))
            {Fail(TEXT("camera did not return to ship axes"));return;}
            Before=CameraFrame;
            InputTime=Ship->GetSimulatedFlightSeconds();
            const float Direction=Probe%3==0?1.f:-1.f;
            Ship->Turn(Direction*TurnScale);
            Ship->Look(Direction*PitchScale);
            ++Probe;
            return;
        }
        if(Step==17)
        {
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DECK POINTER PASS walk free-look banked inverted vertical chase cockpit"));
            UE_LOG(LogTemp,Display,TEXT("VOYAGER DECK COMPLETE"));
            Done=true;
            FPlatformMisc::RequestExit(false);
        }
    }
};
namespace
{
struct FDeckRegistration
{
    FVoyagerDeckAudit Audit;
    FDelegateHandle Handle;
    FDeckRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddRaw(&Audit,&FVoyagerDeckAudit::Tick);}
    ~FDeckRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
} DeckRegistration;
}
