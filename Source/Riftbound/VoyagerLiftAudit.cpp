#include "VoyagerLifts.h"
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
#include "VoyagerData.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"
#include "UnrealClient.h"
namespace VoyagerLiftAudit {
int32 Stage=0,Building=INDEX_NONE,Target=0;double Start=0,At=0;bool Done=false;FVoyagerBuildingInfo Info;
void Fail(const TCHAR* Why){Done=true;UE_LOG(LogTemp,Error,TEXT("VOYAGER LIFT FAIL %s stage=%d"),Why,Stage);FPlatformMisc::RequestExit(false);}
void Capture(const TCHAR* Name){if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("LiftAudit")/(FString(Name)+TEXT(".png")),true,false);}
void Tick(UWorld* W,ELevelTick,float){
    if(Done||!W||!W->IsGameWorld()||!FParse::Param(FCommandLine::Get(),TEXT("VoyagerLiftAudit")))return;
    auto* PC=W->GetFirstPlayerController();auto* Local=PC?Cast<AVoyagerCharacter>(PC->GetPawn()):nullptr;auto* State=W->GetGameState<AVoyagerState>();if(!State||!Local)return;
    const double Now=W->TimeSeconds;static bool Capped=false;if(!Capped&&Now>3){PC->ConsoleCommand(TEXT("t.MaxFPS 60"),false);Capped=true;}if(!Start)Start=Now;if(Now-Start>330){Fail(TEXT("TIMEOUT"));return;}
    if(Building==INDEX_NONE){for(int32 B=0;B<AVoyagerSettlement::BuildingCount();++B)if(AVoyagerSettlement::GetBuildingInfo(Voyager::HomeSystem,0,0,B,Info)&&Info.Role==4&&AVoyagerLifts::Supports(Info)){Building=B;Target=Info.FloorCount-1;break;}if(Building==INDEX_NONE){Fail(TEXT("NO_TOWER"));return;}}
    AVoyagerLifts* Lift=nullptr;for(TActorIterator<AVoyagerLifts> It(W);It;++It)if(It->City==0&&It->Building==Building){Lift=*It;break;}
    static double ProbeAt=0;if(Now-ProbeAt>10){ProbeAt=Now;UE_LOG(LogTemp,Display,TEXT("VOYAGER LIFT PROBE net=%d stage=%d lift=%d riders=%d pos=%s prompt=%s"),W->GetNetMode(),Stage,Lift!=nullptr,Lift?Lift->Cars[0].Riders.Num():-1,*Local->GetActorLocation().ToString(),Lift?*Lift->Prompt(Local):TEXT("none"));}
    auto Place=[&](AVoyagerCharacter* P,FVector Pos){const FRotator Facing=Voyager::TangentRotation(Info.Up,-Info.Right);P->GetCharacterMovement()->StopMovementImmediately();P->SetActorLocationAndRotation(Pos,Facing,false,nullptr,ETeleportType::TeleportPhysics);P->GetCharacterMovement()->SetGravityDirection(-Info.Up);P->GetCharacterMovement()->SetMovementMode(MOVE_Falling);if(auto* C=Cast<APlayerController>(P->GetController())){C->ClientSetLocation(Pos,Facing);C->ClientSetRotation(Facing,true);}P->ForceNetUpdate();};
    if(W->GetNetMode()==NM_Client){if(!Lift)return;const bool Aboard=Lift->Cars[0].Riders.Contains(Local);
        if(Stage==0&&!Aboard&&!Lift->Cars[0].Riders.IsEmpty()&&Now-At>1&&!Lift->Prompt(Local).IsEmpty()){Local->ServerInteract();At=Now;}
        if(Stage==0&&Aboard)Stage=1;
        if(Stage==1&&Lift->ArrivedFloor(0)==Target&&Now-At>1){Local->ServerInteract();At=Now;Stage=2;}
        if(Stage==2&&!Aboard&&Now-At>3){const double Height=FVector::DotProduct(Local->GetActorLocation()-Info.Floor,Info.Up);if(FMath::Abs(Height-(Target*Info.FloorHeight+96))>120){Fail(TEXT("CLIENT_RIDE_HEIGHT"));return;}UE_LOG(LogTemp,Display,TEXT("VOYAGER LIFT NETWORK CLIENT PASS"));Done=true;}return;}
    TArray<AVoyagerCharacter*> Players;for(FConstPlayerControllerIterator It=W->GetPlayerControllerIterator();It;++It)if(auto* C=It->Get())if(auto* P=Cast<AVoyagerCharacter>(C->GetPawn()))Players.Add(P);
    const bool Network=W->GetNetMode()==NM_ListenServer;if(Network&&Players.Num()!=4)return;
    static double JoinedAt=0;if(Network){if(JoinedAt==0){JoinedAt=Now;return;}if(Now-JoinedAt<3)return;}
    if(Stage==0){if(Now<12)return;for(int32 I=0;I<Players.Num();++I)Place(Players[I],Info.Floor-Info.Forward*600+Info.Right*(-Info.Depth*.5+130)+Info.Up*98+Info.Forward*((I%2)*90-45)+Info.Right*((I/2)*90));Stage=1;At=Now;return;}
    if(!Lift)return;
    if(Stage==1){if(Now-At<15)return;if(!Lift->Cars[0].Riders.Contains(Local))Local->ServerInteract();if(Lift->Cars[0].Riders.Num()!=Players.Num())return;
        for(int32 F=1;F<Target;++F)Local->ServerLiftFloor(1);Local->ServerInteract();if(Lift->Cars[0].To!=Target){Fail(TEXT("FLOOR_SELECTION"));return;}Capture(TEXT("CabinDeparture"));At=Now;Stage=2;return;}
    if(Stage==2){if(Lift->ArrivedFloor(0)!=Target)return;const double Height=FVector::DotProduct(Local->GetActorLocation()-Info.Floor,Info.Up);
        if(FMath::Abs(Height-(Target*Info.FloorHeight+96))>10){Fail(TEXT("RIDER_HEIGHT"));return;}Local->ServerInteract();At=Now;Stage=3;return;}
    if(Stage==3){if(Now-At<5||Lift->Occupied())return;
        for(auto* P:Players){const double H=FVector::DotProduct(P->GetActorLocation()-Info.Floor,Info.Up);if(FMath::Abs(H-(Target*Info.FloorHeight+96))>120){Fail(TEXT("EXIT_NOT_ON_FLOOR"));return;}}
        if(Network){UE_LOG(LogTemp,Display,TEXT("VOYAGER LIFT NETWORK HOST PASS"));Done=true;return;}
        Capture(TEXT("TopFloorArrival"));At=Now;Stage=31;return;}
    if(Stage==31){if(Now-At<2)return;Place(Local,Lift->Landing(1,Target));At=Now;Stage=4;return;}
    if(Stage==4){if(Now-At<3)return;Local->ServerInteract();if(Lift->Cars[1].To!=Target||!Lift->Cars[1].Riders.IsEmpty()){Fail(TEXT("SECOND_CAR_CALL"));return;}At=Now;Stage=5;return;}
    if(Stage==5){if(Lift->ArrivedFloor(1)!=Target)return;Local->ServerInteract();if(!Lift->Cars[1].Riders.Contains(Local)){Fail(TEXT("SECOND_CAR_BOARD"));return;}Local->ServerInteract();At=Now;Stage=6;return;}
    if(Stage==6){if(Lift->ArrivedFloor(1)!=0)return;Local->ServerInteract();At=Now;Stage=7;return;}
    if(Stage==7){if(Now-At<3)return;const double H=FVector::DotProduct(Local->GetActorLocation()-Info.Floor,Info.Up);if(H<20||H>160){Fail(TEXT("GROUND_RETURN"));return;}
        // Real walking through the apartment aisle following the ride, no movement lock remains.
        Local->AddMovementInput(Info.Right);if(Now-At<6)return;Capture(TEXT("TwinLiftLobby"));UE_LOG(LogTemp,Display,TEXT("VOYAGER LIFT PASS BOTH_CARS_TOP_FLOOR_CALL_BOARD_RIDE_EXIT_WALK"));At=Now;Stage=8;return;}
    if(Stage==8){if(Now-At<2)return;Done=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER LIFT COMPLETE"));FPlatformMisc::RequestExit(false);}
}
struct FRegistration{FDelegateHandle H;FRegistration(){H=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(H);}} Registration;
}
