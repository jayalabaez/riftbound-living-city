#include "VoyagerMetro.h"
#include "VoyagerMetroLayout.h"
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
#include "livingcity/world/MetroTransit.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/CommandLine.h"
namespace VoyagerMetroNetworkAudit {
int32 Stage=0;double At=0;bool Done=false;
void Tick(UWorld* W,ELevelTick,float){
    if(Done||!W||!W->IsGameWorld()||!FParse::Param(FCommandLine::Get(),TEXT("VoyagerMetroNetAudit")))return;
    auto* M=AVoyagerMetro::Find(W);auto* S=W->GetGameState<AVoyagerState>();if(!M||!S||!M->bReady)return;
    auto* PC=W->GetFirstPlayerController();auto* Local=PC?Cast<AVoyagerCharacter>(PC->GetPawn()):nullptr;
    const auto Phase=lc::CapitalMetroPhase(uint64(FMath::Max(0.,double(S->GetServerWorldTimeSeconds()))*20.));
    const double Now=W->TimeSeconds;
    static bool bCapped=false;if(PC&&!bCapped){PC->ConsoleCommand(TEXT("t.MaxFPS 60"),false);bCapped=true;}
    static double LastProbe=0;if(Now-LastProbe>10){LastProbe=Now;UE_LOG(LogTemp,Display,TEXT("METRO NET PROBE net=%d stage=%d riders=%d local=%s station=%d"),W->GetNetMode(),Stage,M->Riders.Num(),Local?*VoyagerMetroLayout::Local(Local->GetActorLocation()).ToString():TEXT("none"),Phase.station);}
    if(W->GetNetMode()==NM_Client){if(!Local)return;const auto L=VoyagerMetroLayout::Local(Local->GetActorLocation());
        if(Stage==0&&Phase.station==0&&L.Z<-2200&&FMath::Abs(L.Y+26000)<1700&&Now-At>1){Local->ServerInteract();At=Now;}
        if(M->Riders.Contains(Local))Stage=1;
        if(Stage==1&&Phase.station==1&&FMath::Abs(L.Y-26000)<200&&Now-At>1){Local->ServerInteract();At=Now;Stage=2;}
        if(Stage==2&&!M->Riders.Contains(Local)&&Now-At>3){if(FMath::Abs(L.Y-26000)>250||L.Z>-2200){UE_LOG(LogTemp,Error,TEXT("VOYAGER METRO NETWORK FAIL client_position"));Done=true;return;}UE_LOG(LogTemp,Display,TEXT("VOYAGER METRO NETWORK CLIENT PASS"));Done=true;}return;}
    TArray<AVoyagerCharacter*> Players;for(FConstPlayerControllerIterator It=W->GetPlayerControllerIterator();It;++It)if(auto* C=It->Get())if(auto* P=Cast<AVoyagerCharacter>(C->GetPawn()))Players.Add(P);
    if(Players.Num()!=4)return;
    if(Stage==0||Stage==10){
        if(Stage==10&&Now-At<20)return;
        for(int32 I=0;I<4;++I){auto* P=Players[I];P->SetBase(static_cast<FMovementBaseInterfaceData*>(nullptr));P->GetCharacterMovement()->StopMovementImmediately();
            const FVector Position=VoyagerMetroLayout::Point(FVector(1300,-26000+I*220,Stage==0?150:-2455));
            const FRotator Facing=Voyager::TangentRotation(VoyagerMetroLayout::Basis().GetAxisZ(),VoyagerMetroLayout::Basis().GetAxisY());
            P->SetActorLocationAndRotation(Position,Facing,false,nullptr,ETeleportType::TeleportPhysics);P->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
            if(auto* C=Cast<APlayerController>(P->GetController())){C->ClientSetLocation(Position,Facing);C->ClientSetRotation(Facing,true);}P->ForceNetUpdate();}
        Stage=Stage==0?10:1;At=Now;UE_LOG(LogTemp,Display,TEXT("VOYAGER METRO NETWORK FIXTURE stage=%d"),Stage);return;}
    if(Stage==1){if(Phase.station==0&&Now-At>12&&Local&&!M->Riders.Contains(Local))Local->ServerInteract();if(M->Riders.Num()==4){UE_LOG(LogTemp,Display,TEXT("VOYAGER METRO NETWORK FOUR RIDERS"));Stage=2;}return;}
    if(Stage==2){if(Phase.station==1&&Local&&M->Riders.Contains(Local))Local->ServerInteract();if(Phase.station==1&&M->Riders.Num()==0){bool Valid=true;for(auto* P:Players){const auto L=VoyagerMetroLayout::Local(P->GetActorLocation());Valid&=FMath::Abs(L.Y-26000)<300&&L.Z<-2200;}if(!Valid){UE_LOG(LogTemp,Error,TEXT("VOYAGER METRO NETWORK FAIL host_position"));Done=true;return;}UE_LOG(LogTemp,Display,TEXT("VOYAGER METRO NETWORK HOST PASS"));Done=true;}return;}
}
struct FRegistration{FDelegateHandle H;FRegistration(){H=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(H);}} Registration;
}
