// A stationary remote pilot waits for the replicated lock and shield hit
// before firing normal laser RPCs. No test-only network messages.
#include "VoyagerBastion.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerGarrison.h"
#include "VoyagerRedoubt.h"
#include "VoyagerShip.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "ProceduralMeshComponent.h"

namespace VoyagerBastionNetAudit
{
    // The starting craft is outside the fort's sensor radius. Validate the
    // registered presentation meshes before sending the guest into combat.
    // NullRHI cannot tell us which pixels would pass depth or distance culling.
    bool BodyReady(const AActor* Unit,bool Human)
    {
        if(!Unit->HasActorBegunPlay()||Unit->IsHidden()||!Unit->GetIsReplicated()||
            Unit->HasAuthority()!=(Unit->GetNetMode()==NM_ListenServer))return false;
        if(Human)
        {
            const auto* Body=Unit->FindComponentByClass<USkeletalMeshComponent>();
            return Body&&Body->IsRegistered()&&Body->IsVisible()&&Body->GetSkeletalMeshAsset()&&
                Body->GetComponentLocation().Equals(Unit->GetActorLocation(),1.);
        }
        TInlineComponentArray<UProceduralMeshComponent*> Parts(Unit);
        for(auto* Part:Parts)
        {
            if(!Part->IsVisible()||!Part->IsRegistered()||
                !Part->GetComponentLocation().Equals(Unit->GetActorLocation(),1.))continue;
            for(int32 I=0;I<Part->GetNumSections();++I)
                if(auto* Section=Part->GetProcMeshSection(I);Section&&Section->bSectionVisible&&Section->ProcIndexBuffer.Num()>24)
                    return true;
        }
        return false;
    }

    struct FRun
    {
        enum class EStage : uint8 { Wait, Approach, Lock, Damage, Destroy, Confirm, Done };
        EStage Stage=EStage::Wait;
        double Since=0., NextShot=0.;
        int32 Shots=0;
        int32 Samples=0;
        double NextSample=0.;
        FVector FirstHunter=FVector::ZeroVector;
        bool Moved=false;

        bool TeamReady(UWorld* World,double Now)
        {
            if(Now<NextSample)return false;
            NextSample=Now+.05;
            const FVector Pole=AVoyagerBastion::Center();
            // Pilot, parked craft, hunter and both barracks lanes. The stream
            // budget can split the initial squad across multiple polls.
            const AActor* Units[5]{};
            for(TActorIterator<AVoyagerBastion> It(World);It;++It)
            {
                if(It->Post!=0||It->Health<=0||It->Slot<9||It->Slot>11)continue;
                const int32 Index=It->Slot==11?0:It->Slot-6;
                if(Units[Index]){Fail(TEXT("DUPLICATE_CREW"));return false;}
                Units[Index]=*It;
            }
            for(TActorIterator<AVoyagerGarrison> It(World);It;++It)
            {
                if(It->Post!=0||It->Health<=0)continue;
                const int32 Index=It->bShip?1:2;
                if(Units[Index]){Fail(TEXT("DUPLICATE_CRAFT"));return false;}
                if(It->bShip&&(It->Flying()||It->Boarding()))return false;
                Units[Index]=*It;
            }
            bool HasVault=false;
            for(TActorIterator<AVoyagerRedoubt> It(World);It;++It)
                if(BodyReady(*It,false)&&It->GetActorLocation().Equals(AVoyagerRedoubt::SurfaceDoor(),10.))HasVault=true;
            if(!HasVault)return false;
            FString Positions;
            for(int32 I=0;I<5;++I)
            {
                if(!Units[I]||!BodyReady(Units[I],I==0||I>=3))return false;
                const FVector At=Units[I]->GetActorLocation();
                if(At.ContainsNaN())return false;
                if(I>=3)
                {
                    if(!AVoyagerRedoubt::Inside(At)||FMath::PointDistToSegment(At,
                        AVoyagerRedoubt::Station(I-3,0),AVoyagerRedoubt::Station(I-3,1))>12.)return false;
                }
                else
                {
                    const double Altitude=Voyager::SurfaceAltitude(Voyager::HomeSystem,Voyager::BastionPlanet,At);
                    if((I==0&&FMath::Abs(Altitude-2.)>15.)||(I==1&&FMath::Abs(Altitude-180.)>15.)||
                       (I==2&&(Altitude<300.||Altitude>2500.))||FVector::DistSquared(At,Pole)>FMath::Square(25000.))return false;
                }
                const FVector Local=At-Pole;
                Positions+=FString::Printf(TEXT("%s%d,%d,%d"),I?TEXT(","):TEXT(""),FMath::RoundToInt32(Local.X),
                    FMath::RoundToInt32(Local.Y),FMath::RoundToInt32(Local.Z));
            }
            const double Separation=FVector::Distance(Units[0]->GetActorLocation(),Units[1]->GetActorLocation());
            if(Separation<600.||Separation>1800.)return false;
            const FVector Hunter=Units[2]->GetActorLocation();
            if(!Samples)FirstHunter=Hunter;
            Moved|=FVector::DistSquared(Hunter,FirstHunter)>FMath::Square(100.);
            ++Samples;
            UE_LOG(LogTemp,Display,TEXT("VOYAGER BASTION NET TEAM ms=%lld cm=%s"),
                static_cast<long long>(FDateTime::UtcNow().GetTicks()/10000),*Positions);
            return Samples>=8&&Moved;
        }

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
            if(Stage==EStage::Wait||Stage==EStage::Approach)TeamReady(PC->GetWorld(),Now);
            if(Stage==EStage::Done)return;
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
                else if(Stage==EStage::Approach&&Now-Since>4.)
                {
                    if(Samples<8||!Moved)return Fail(TEXT("HOST_TEAM"));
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
                if(!TeamReady(PC->GetWorld(),Now))return;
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
