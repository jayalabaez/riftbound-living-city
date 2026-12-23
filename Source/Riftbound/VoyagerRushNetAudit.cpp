// The only messages exchanged are normal ship inputs and Rush toggles.
// Both processes must observe the same transitions before the runner passes.
#include "VoyagerRush.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"

namespace VoyagerRushNetAudit
{
    struct FRun
    {
        int32 Step=0, Epoch=0, Balance=0;
        double Since=0.;
        void Next(double Now) { ++Step; Since=Now; }
        void Fail(const TCHAR* Why)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER RUSH NET FAIL stage=%d reason=%s"),Step,Why);
            Step=-1;
            FPlatformMisc::RequestExit(false);
        }

        void Client(AVoyagerController* Pilot, AVoyagerShip* Ship, AVoyagerPlayerState* PS, double Now)
        {
            const auto& V=Pilot->Rush->View;
            if(Step && PS->Minerals!=Balance)return Fail(TEXT("CLIENT_REWARD"));
            switch(Step)
            {
                case 0:
                    if(!Ship->IsLocallyControlled() || Ship->bLanded || Ship->GetFlightEpoch()<1 ||
                       FMath::Abs(Ship->SurfaceAltitude()-10000.)>200.)return;
                    Ship->DisableInput(Pilot);
                    Ship->SetFlightTestInput(0,0,false);
                    Epoch=Ship->GetFlightEpoch();
                    Balance=PS->Minerals;
                    Pilot->Rush->Toggle();
                    Next(Now);
                    return;
                case 1:
                    if(V.Phase!=ERushPhase::Ready)return;
                    if(V.Course.IsEmpty() || V.Next!=0 || V.RadiusCm<=0 || V.Gates[0].Equals(V.Gates[1]))
                        return Fail(TEXT("CLIENT_COURSE"));
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER RUSH NET CLIENT READY %s"),*V.Course);
                    Ship->SetFlightTestInput(1,0,false);
                    Next(Now);
                    return;
                case 2:
                    if(V.Phase!=ERushPhase::Racing)return;
                    if(V.Next!=1 || !V.bCenter || V.Score<=0 || Ship->Speed<=0)return Fail(TEXT("CLIENT_GATE"));
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER RUSH NET CLIENT GATE score=%d"),V.Score);
                    Ship->SetFlightTestInput(-1,0,false);
                    Pilot->Rush->Toggle();
                    Next(Now);
                    return;
                case 3:
                    if(V.Phase!=ERushPhase::Idle || Ship->Speed>1. || Now-Since<1.3)return;
                    if(V.Score || V.Next || V.Reward)return Fail(TEXT("CLIENT_ABORT"));
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER RUSH NET CLIENT ABORT"));
                    Ship->SetFlightTestInput(0,0,false);
                    Pilot->Rush->Toggle();
                    Next(Now);
                    return;
                case 4:
                    if(V.Phase==ERushPhase::Ready)Next(Now);
                    return;
                case 5:
                    if(V.Phase!=ERushPhase::Idle || Ship->GetFlightEpoch()==Epoch)return;
                    if(V.Score || V.Next || V.Reward)return Fail(TEXT("CLIENT_RESET"));
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER RUSH NET CLIENT PASS"));
                    Ship->ClearFlightTestInput();
                    Step=-1;
                    FPlatformMisc::RequestExit(false);
                    return;
            }
        }

        void Host(UWorld* World, AVoyagerController* Local, double Now)
        {
            if(Local->Rush->View.Phase!=ERushPhase::Idle || Local->Rush->View.Next ||
               !Local->Rush->View.Course.IsEmpty())return Fail(TEXT("HOST_OWNER_LEAK"));
            if(Step==7)
            {
                if(Now-Since<3.)return;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER RUSH NET HOST PASS"));
                Step=-1;
                FPlatformMisc::RequestExit(false);
                return;
            }
            for(FConstPlayerControllerIterator It=World->GetPlayerControllerIterator();It;++It)
            {
                auto* Peer=Cast<AVoyagerController>(It->Get());
                if(!Peer || Peer->IsLocalController() || !Peer->Rush || !Peer->GetPawn())continue;
                auto* PS=Peer->GetPlayerState<AVoyagerPlayerState>();
                auto* GM=World->GetAuthGameMode<AVoyagerGameMode>();
                if(!PS || !GM)return;
                if(Step==0)
                {
                    if(Peer->AcknowledgedPawn==Peer->GetPawn())Next(Now);
                    return;
                }
                if(Step==1)
                {
                    if(Now-Since<1.5)return;
                    auto* Ship=GM->ShipFor(Peer);
                    auto* Explorer=Cast<AVoyagerCharacter>(Peer->GetPawn());
                    if(!Ship || !Explorer)return Fail(TEXT("NO_GUEST_SHIP"));
                    Explorer->SetActorLocation(Ship->GetActorLocation()+FVector(0,0,150),false,nullptr,ETeleportType::TeleportPhysics);
                    GM->BoardShip(Explorer);
                    if(Peer->GetPawn()!=Ship)return Fail(TEXT("GUEST_BOARD"));
                    constexpr int32 Seed=Voyager::HomeSystem, Garden=3;
                    const FVector Up=FVector(-65000.,-13000.,Voyager::PlanetRadius(Seed,Garden)).GetSafeNormal();
                    Ship->ResetFlight(Voyager::SurfacePoint(Seed,Garden,Up,10000.),Voyager::TangentRotation(Up),false);
                    Balance=PS->Minerals;
                    Next(Now);
                    return;
                }
                auto* Ship=Cast<AVoyagerShip>(Peer->GetPawn());
                if(!Ship || PS->Minerals!=Balance || !PS->RushRecords.IsEmpty())return Fail(TEXT("GUEST_REWARD_OR_SEAT"));
                const auto& V=Peer->Rush->View;
                if(Step==2 && V.Phase==ERushPhase::Ready)Next(Now);
                else if(Step==3 && V.Phase==ERushPhase::Racing)
                {
                    if(V.Next!=1 || V.Score<=0 || !V.bCenter)return Fail(TEXT("HOST_GATE"));
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER RUSH NET HOST GATE score=%d"),V.Score);
                    Next(Now);
                }
                else if(Step==4 && V.Phase==ERushPhase::Idle)Next(Now);
                else if(Step==5 && V.Phase==ERushPhase::Ready)
                {
                    if(Now-Since<2.8)return;
                    Ship->ResetFlight(Ship->GetActorLocation(),Ship->GetActorRotation(),false);
                    Next(Now);
                }
                else if(Step==6 && V.Phase==ERushPhase::Idle)
                {
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER RUSH NET HOST EPOCH RESET"));
                    Next(Now);
                }
                return;
            }
        }
    };

    void Tick(UWorld* W,ELevelTick,float)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("VoyagerRushAudit")) &&
            FParse::Param(FCommandLine::Get(),TEXT("VoyagerRushNet"));
        if(!Enabled || !W || !W->IsGameWorld() || W->GetTimeSeconds()<2.)return;
        static FRun Run;
        if(Run.Step<0)return;
        const double Now=FPlatformTime::Seconds();
        if(!Run.Since)Run.Since=Now;
        if(Now-Run.Since>60.)return Run.Fail(TEXT("TIMEOUT"));
        auto* PC=Cast<AVoyagerController>(W->GetFirstPlayerController());
        if(!PC || !PC->IsLocalController() || !PC->Rush)return;
        if(W->GetNetMode()==NM_ListenServer)Run.Host(W,PC,Now);
        if(W->GetNetMode()==NM_Client)
        {
            auto* Ship=Cast<AVoyagerShip>(PC->GetPawn());
            auto* PS=PC->GetPlayerState<AVoyagerPlayerState>();
            if(Ship && PS)Run.Client(PC,Ship,PS,Now);
        }
    }

    struct FRegistration
    {
        FDelegateHandle Handle;
        FRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}
        ~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
    } Registration;
}
