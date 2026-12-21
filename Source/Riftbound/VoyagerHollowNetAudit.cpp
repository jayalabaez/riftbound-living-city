#include "VoyagerHollowSite.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "VoyagerCharacter.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/CommandLine.h"

namespace
{
// The host remains at the mouth. Only the client requests flight, disembark,
// discovery and boarding. Both peers must independently observe every phase.
struct FHollowNetAudit
{
    FDelegateHandle Handle;
    int32 Phase=0;
    double Since=0.;
    bool Sent=false;
    FHollowNetAudit(){Handle=FWorldDelegates::OnWorldPostActorTick.AddRaw(this,&FHollowNetAudit::Tick);}
    ~FHollowNetAudit(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
    void Tick(UWorld* World,ELevelTick,float)
    {
        static const bool Active=FParse::Param(FCommandLine::Get(),TEXT("VoyagerHollowNet"))&&
            FParse::Param(FCommandLine::Get(),TEXT("VoyagerHollowAudit"));
        if(!Active||Phase>=5||!World||!World->IsGameWorld())return;
        const bool Host=World->GetNetMode()==NM_ListenServer;
        if(!Host&&World->GetNetMode()!=NM_Client)return;
        AVoyagerController* Remote=nullptr;
        for(auto It=World->GetPlayerControllerIterator();It;++It)
        {
            auto* Player=Cast<AVoyagerController>(It->Get());
            if(Player&&Player->IsLocalController()!=Host){Remote=Player;break;}
        }
        if(!Remote||!Remote->GetPawn())return;
        auto* PS=Remote->GetPlayerState<AVoyagerPlayerState>();
        if(!PS)return;
        const double Now=World->TimeSeconds;
        if(!Since)Since=Now;
        const double Elapsed=Now-Since;
        if(Elapsed>(Phase==1?65.:20.))
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER HOLLOW NETWORK FAIL phase=%d site=%s minerals=%d"),
                Phase,*(Remote->GetPawn()->GetActorLocation()-VoyagerHollow::Origin).ToString(),PS->Minerals);
            Phase=5;return;
        }
        auto* Ship=Cast<AVoyagerShip>(Remote->GetPawn());
        auto* Walker=Cast<AVoyagerCharacter>(Remote->GetPawn());
        auto Advance=[&]()
        {
            UE_LOG(LogTemp,Display,TEXT("VOYAGER HOLLOW NETWORK %s phase=%d elapsed=%.2f site=%s"),
                Host?TEXT("HOST"):TEXT("CLIENT"),Phase,Elapsed,*(Remote->GetPawn()->GetActorLocation()-VoyagerHollow::Origin).ToString());
            ++Phase;Since=Now;Sent=false;
        };
        if(Phase==0)
        {
            if(!Ship||Elapsed<2.||!Ship->GetActorLocation().Equals(VoyagerHollow::Approach,3100.))return;
            if(!Host&&!Sent){Ship->ServerHollow();Sent=true;}
            if(Ship->HollowDocking())Advance();
        }
        else if(Phase==1)
        {
            if(!Ship||Ship->bCruising||!Ship->GetActorLocation().Equals(VoyagerHollow::Berth,60.))return;
            Advance();
        }
        else if(Phase==2)
        {
            // Press E on the first frame after guidance releases the helm.
            // A fixed wait hides premature client-side arrival.
            if(!Host&&Ship&&!Sent){Ship->ServerInteract();Sent=true;}
            if(Walker&&VoyagerHollow::Apron(Walker->GetActorLocation())&&Walker->GetCharacterMovement()->IsMovingOnGround())
                Advance();
        }
        else if(Phase==3)
        {
            if(!Host&&Walker&&!Sent&&Elapsed>.6){Walker->ServerScan();Walker->ServerScan();Sent=true;}
            if(PS->Discoveries==1&&PS->Minerals==30&&(!Host||PS->Visited.Contains(VoyagerHollow::Discovery)))Advance();
        }
        else
        {
            if(!Host&&Walker&&!Sent&&Elapsed>.6){Walker->ServerInteract();Sent=true;}
            if(!Ship||!Ship->bLanded||!VoyagerHollow::Apron(Ship->GetActorLocation()))return;
            if(PS->Discoveries!=1||PS->Minerals!=30)return;
            UE_LOG(LogTemp,Display,TEXT("VOYAGER HOLLOW NETWORK %s PASS berth=1 scan=1 reboard=1"),
                Host?TEXT("HOST"):TEXT("CLIENT"));
            Advance();
        }
    }
} HollowNetAudit;
}
