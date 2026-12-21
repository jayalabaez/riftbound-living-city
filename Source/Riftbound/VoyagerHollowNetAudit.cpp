#include "VoyagerHollowLayout.h"
#include "VoyagerLifts.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "VoyagerCharacter.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/CommandLine.h"

namespace
{
// The host remains at the mouth. Only the client requests flight, disembark,
// discovery, lift travel and boarding. Both peers must independently observe
// every phase. Relocate the walker only between the west pad and the lobby.
struct FHollowNetAudit
{
    FDelegateHandle Handle;
    int32 Phase=0;
    double Since=0.;
    bool Sent=false;
    FVector Hatch=FVector::ZeroVector;
    bool SawRise=false;
    static constexpr int32 TestTower=18;
    static constexpr int32 ApartmentLevel=1;
    static constexpr int32 Finished=11;
    FHollowNetAudit(){Handle=FWorldDelegates::OnWorldPostActorTick.AddRaw(this,&FHollowNetAudit::Tick);}
    ~FHollowNetAudit(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}
    void Tick(UWorld* World,ELevelTick,float)
    {
        static const bool Active=FParse::Param(FCommandLine::Get(),TEXT("VoyagerHollowNet"))&&
            FParse::Param(FCommandLine::Get(),TEXT("VoyagerHollowAudit"));
        if(!Active||Phase>=Finished||!World||!World->IsGameWorld())return;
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
            Phase=Finished;return;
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
        else if(Phase>=4&&Phase<=9)
        {
            if(!Walker)return;
            const auto* B=VoyagerHollow::Tower(TestTower);
            if(!B)return;
            auto* Movement=Walker->GetCharacterMovement();
            const FVector At=Walker->GetActorLocation();
            auto Place=[&](FVector Point,FRotator Facing)
            {
                Movement->StopMovementImmediately();
                Walker->SetActorLocationAndRotation(Point,Facing,false,nullptr,ETeleportType::TeleportPhysics);
                Movement->SetMovementMode(MOVE_Falling);
                Remote->ClientSetLocation(Point,Facing);
                Walker->ForceNetUpdate();
            };
            if(Phase==4)
            {
                if(Host&&!Sent&&Elapsed>.8&&VoyagerHollow::Apron(At)&&Movement->IsMovingOnGround())
                {
                    Hatch=At;
                    Place(B->DoorThreshold+B->Forward*AVoyagerLifts::CarX(0)+B->Right*302.+B->Up*104.,(-B->Right).Rotation());
                    Sent=true;
                }
                int32 Floor;
                if(VoyagerHollow::FindTower(At,Floor)==TestTower&&Floor==0&&Movement->IsMovingOnGround())Advance();
                return;
            }
            auto* Lift=AVoyagerLifts::ForPawn(Walker);
            if(!Lift||Lift->City!=VoyagerHollow::LiftCity||Lift->Building!=TestTower||Lift->Cars.Num()!=2)return;
            const bool Riding=Lift->Cars[0].Riders.Contains(Walker);
            if(Phase==5)
            {
                if(!Host&&!Sent&&Elapsed>.8&&!Lift->Prompt(Walker).IsEmpty()&&
                    Remote->CityLifeView.CityKey==VoyagerHollow::CityKey&&Remote->CityLifeView.CurrentBuilding==TestTower&&
                    Remote->HollowResidents.Num()<=64&&Remote->HollowResidents.ContainsByPredicate([](const auto& R)
                    {return !R.bAtHome&&R.Goal==TestTower&&R.Work==TestTower;}))
                {
                    Walker->ServerInteract();
                    Sent=true;
                }
                if(Riding&&Lift->ArrivedFloor(0)==0&&Lift->Cars[0].Selected==ApartmentLevel)Advance();
            }
            else if(Phase==6)
            {
                if(!Host&&!Sent&&Riding&&Elapsed>.8)
                {
                    Walker->ServerInteract();
                    Sent=true;
                }
                if(Riding&&Lift->Cars[0].To==ApartmentLevel&&Lift->ArrivedFloor(0)==INDEX_NONE)Advance();
            }
            else if(Phase==7)
            {
                if(!Riding)return;
                const double Rise=(At-B->Floor).Dot(B->Up)-96.;
                const double Trip=ApartmentLevel*B->FloorHeight;
                if(Rise>Trip*.2&&Rise<Trip*.8)SawRise=true;
                if(SawRise&&Lift->ArrivedFloor(0)==ApartmentLevel&&FMath::Abs(Rise-Trip)<10.)Advance();
            }
            else if(Phase==8)
            {
                if(!Host&&!Sent&&Elapsed>.8&&Riding)
                {
                    Walker->ServerInteract();
                    Sent=true;
                }
                int32 Floor;
                if(!Riding&&Movement->IsMovingOnGround()&&VoyagerHollow::FindTower(At,Floor)==TestTower&&Floor==ApartmentLevel)
                    Advance();
            }
            else
            {
                // Inspect the released pawn after a movement correction window.
                if(Riding||!Movement->IsMovingOnGround()||Elapsed<(Host?1.8:.7))return;
                const FVector Delta=At-Lift->Landing(0,ApartmentLevel);
                if(FMath::Abs(Delta.Dot(B->Forward))>110.||FMath::Abs(Delta.Dot(B->Up))>20.||
                    Delta.Dot(B->Right)<-20.||Delta.Dot(B->Right)>110.)return;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER HOLLOW NETWORK %s lift ride PASS tower=%d apartment_level=%d"),
                    Host?TEXT("HOST"):TEXT("CLIENT"),TestTower,ApartmentLevel);
                if(Host)Place(Hatch+FVector(0,0,12),FRotator::ZeroRotator);
                Advance();
            }
        }
        else
        {
            if(!Host&&Walker&&!Sent&&Elapsed>.6&&VoyagerHollow::Apron(Walker->GetActorLocation())&&
               Walker->GetCharacterMovement()->IsMovingOnGround()){Walker->ServerInteract();Sent=true;}
            if(!Ship||!Ship->bLanded||!VoyagerHollow::Apron(Ship->GetActorLocation()))return;
            if(PS->Discoveries!=1||PS->Minerals!=30)return;
            UE_LOG(LogTemp,Display,TEXT("VOYAGER HOLLOW NETWORK %s PASS berth=1 scan=1 reboard=1"),
                Host?TEXT("HOST"):TEXT("CLIENT"));
            Advance();
        }
    }
} HollowNetAudit;
}
