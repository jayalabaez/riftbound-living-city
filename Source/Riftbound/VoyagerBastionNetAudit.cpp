// A stationary remote pilot waits for the replicated lock and shield hit
// before firing normal laser RPCs. No test-only network messages.
#include "VoyagerBastion.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"

namespace VoyagerBastionNetAudit
{
    struct FRun
    {
        enum class EStage : uint8 { Wait, Approach, Lock, Damage, Destroy, Confirm, Done };
        EStage Stage=EStage::Wait;
        double Since=0., NextShot=0.;
        int32 Shots=0;

        void Advance(EStage S,double Now){Stage=S;Since=Now;}
        void Fail(const TCHAR* Why)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER BASTION NET FAIL stage=%d reason=%s"),int32(Stage),Why);
            Stage=EStage::Done;
            FPlatformMisc::RequestExit(false);
        }
        void Complete()
        {
            Stage=EStage::Done;
            FPlatformMisc::RequestExit(false);
        }

        void Host(AVoyagerController* PC,AVoyagerState* State,AVoyagerBastion* Tower,double Now)
        {
            const auto* HostPS=PC->GetPlayerState<AVoyagerPlayerState>();
            const auto* HostShip=Cast<AVoyagerShip>(PC->GetPawn());
            if(!HostPS||!HostShip)return;
            if(HostPS->Minerals||HostPS->WantedStars||HostShip->Shield<100.f||HostShip->Hull<100.f)
                return Fail(TEXT("HOST_AFFECTED"));
            if(Stage==EStage::Confirm)
            {
                if(State->BastionMask!=1||Tower->Health!=0)return Fail(TEXT("HOST_RESET"));
                if(Now-Since<4.)return;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION NET HOST PASS mask=1 host=0 guest=45"));
                return Complete();
            }
            for(FConstPlayerControllerIterator It=PC->GetWorld()->GetPlayerControllerIterator();It;++It)
            {
                auto* Guest=Cast<AVoyagerController>(It->Get());
                if(!Guest||Guest->IsLocalController())continue;
                auto* Craft=Cast<AVoyagerShip>(Guest->GetPawn());
                auto* PS=Guest->GetPlayerState<AVoyagerPlayerState>();
                if(!Craft||!PS||Guest->AcknowledgedPawn!=Craft)return;
                if(PS->WantedStars||Craft->Hull<=0)return Fail(TEXT("GUEST_LAW_OR_DEATH"));
                if(Stage==EStage::Wait)
                {
                    if(State->BastionMask||PS->Minerals||Tower->Health!=Tower->MaxHealth||Craft->Shield<100.f)
                        return Fail(TEXT("INITIAL_STATE"));
                    Advance(EStage::Approach,Now);
                }
                else if(Stage==EStage::Approach&&Now-Since>2.5)
                {
                    const FVector At=AVoyagerBastion::Center()+FVector(-41000,0,10000);
                    const FVector Aim=Tower->GetActorLocation()+Tower->GetActorUpVector()*1800.;
                    Craft->ResetFlight(At,(Aim-At).Rotation(),false);
                    Advance(EStage::Lock,Now);
                }
                else if(Stage==EStage::Lock&&Tower->Targeting(Craft))Advance(EStage::Damage,Now);
                else if(Stage==EStage::Damage&&Craft->Shield<100.f)
                {
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION NET HOST DAMAGE shield=%.0f"),Craft->Shield);
                    Advance(EStage::Destroy,Now);
                }
                else if(Stage==EStage::Destroy&&Tower->Health<=0)
                {
                    if(State->BastionMask!=1||PS->Minerals!=45||Tower->IsCharging())return Fail(TEXT("HOST_PAYOUT"));
                    Advance(EStage::Confirm,Now);
                }
                return;
            }
        }

        void Client(AVoyagerController* PC,AVoyagerState* State,AVoyagerBastion* Tower,double Now)
        {
            auto* Craft=Cast<AVoyagerShip>(PC->GetPawn());
            auto* PS=PC->GetPlayerState<AVoyagerPlayerState>();
            if(!Craft||!PS||!Craft->IsLocallyControlled())return;
            if(PS->WantedStars||Craft->Hull<=0||PS->Minerals>45)return Fail(TEXT("REMOTE_PLAYER"));
            if(Stage==EStage::Wait)
            {
                if(Craft->bLanded||Tower->Health<=0||Craft->SurfaceAltitude()<90000.)return;
                Craft->DisableInput(PC);
                Craft->SetFlightTestInput(0,0,false);
                Advance(EStage::Lock,Now);
            }
            if(Stage==EStage::Lock&&Tower->Targeting(Craft))
            {
                if(FMath::Abs(Craft->SurfaceAltitude()-10000.)>300.)return;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION NET CLIENT LOCK"));
                Advance(EStage::Damage,Now);
            }
            if(Stage==EStage::Damage&&Craft->Shield<100.f)
            {
                UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION NET CLIENT DAMAGE shield=%.0f"),Craft->Shield);
                Advance(EStage::Destroy,Now);
            }
            if(Stage==EStage::Destroy)
            {
                if(Tower->Health>0&&Now>=NextShot)
                {
                    Craft->ServerShoot();
                    ++Shots;
                    NextShot=Now+.21;
                }
                if(Tower->Health==0&&State->BastionMask==1&&PS->Minerals==45&&!Tower->IsCharging())
                    Advance(EStage::Confirm,Now);
            }
            if(Stage==EStage::Confirm&&Now-Since>.65)
            {
                if(Shots<9||Tower->Health||State->BastionMask!=1||PS->Minerals!=45)return Fail(TEXT("CLIENT_PAYOUT"));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION NET CLIENT PASS mask=1 guest=45 shots=%d"),Shots);
                Craft->ClearFlightTestInput();
                Complete();
            }
        }
    };

    void Tick(UWorld* World,ELevelTick,float)
    {
        static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("VoyagerBastionAudit"))&&
            FParse::Param(FCommandLine::Get(),TEXT("VoyagerBastionNet"));
        if(!Enabled||!World||!World->IsGameWorld())return;
        const auto Mode=World->GetNetMode();
        if(Mode!=NM_ListenServer&&Mode!=NM_Client)return;
        static FRun Run;
        if(Run.Stage==FRun::EStage::Done)return;
        const double Now=FPlatformTime::Seconds();
        if(!Run.Since)Run.Since=Now;
        if(Now-Run.Since>40.)return Run.Fail(TEXT("TIMEOUT"));
        auto* PC=Cast<AVoyagerController>(World->GetFirstPlayerController());
        auto* State=World->GetGameState<AVoyagerState>();
        if(!PC||!PC->IsLocalController()||!State||State->SystemSeed!=Voyager::HomeSystem)return;
        for(TActorIterator<AVoyagerBastion> It(World);It;++It)
        {
            if(It->Slot!=0||It->MaxHealth<=0)continue;
            if(Mode==NM_ListenServer)Run.Host(PC,State,*It,Now);
            else Run.Client(PC,State,*It,Now);
            return;
        }
    }

    struct FRegistration
    {
        FDelegateHandle Handle;
        FRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}
        ~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
    } Registration;
}
