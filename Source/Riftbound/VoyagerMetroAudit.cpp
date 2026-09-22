#include "VoyagerMetro.h"
#include "VoyagerMetroLayout.h"
#include "VoyagerResidential.h"
#include "VoyagerWorld.h"
#include "VoyagerExcavation.h"
#include "VoyagerExcavationField.h"
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
#include "VoyagerCityLife.h"
#include "livingcity/world/MetroTransit.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"
namespace VoyagerMetroAudit {
int32 Stage=0,Rescues=0,Home=0;double At=0,Start=0;bool Done=false;
void Fail(const TCHAR* Why){Done=true;UE_LOG(LogTemp,Error,TEXT("VOYAGER METRO FAIL %s stage=%d"),Why,Stage);FPlatformMisc::RequestExit(false);}
void Capture(const TCHAR* Name){if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("MetroAudit")/(FString(Name)+TEXT(".png")),false,false);}
void Tick(UWorld* W,ELevelTick,float){
    if(Done||!W||!W->IsGameWorld()||W->GetNetMode()!=NM_Standalone||!FParse::Param(FCommandLine::Get(),TEXT("VoyagerMetroAudit")))return;
    auto* PC=Cast<AVoyagerController>(W->GetFirstPlayerController());auto* Pawn=PC?Cast<AVoyagerCharacter>(PC->GetPawn()):nullptr;auto* Metro=AVoyagerMetro::Find(W);auto* State=W->GetGameState<AVoyagerState>();if(!Pawn||!Metro||!State)return;
    const double Now=W->TimeSeconds;if(Start==0)Start=Now;if(Now-Start>230){Fail(TEXT("TIMEOUT"));return;}
    auto Place=[&](FVector Position,FVector Direction){Pawn->SetBase(static_cast<FMovementBaseInterfaceData*>(nullptr));Pawn->GetCharacterMovement()->StopMovementImmediately();Pawn->SetActorLocationAndRotation(Position,Voyager::TangentRotation(VoyagerMetroLayout::Basis().GetAxisZ(),Direction));Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Falling);PC->SetControlRotation(Pawn->GetActorRotation());};
    if(Stage==0){if(!Metro->bReady||Now<15)return;Place(VoyagerMetroLayout::Point(VoyagerMetroLayout::Stairs(0,0)+FVector(180,0,100)),-VoyagerMetroLayout::Basis().GetAxisX());Rescues=Pawn->RescueCount();At=Now;Stage=1;return;}
    if(Stage==1){if(Now-At<12)return;Capture(TEXT("StationEntrance"));At=Now;Stage=2;return;}
    if(Stage==2){
        const auto L=VoyagerMetroLayout::Local(Pawn->GetActorLocation());if(Now-At>30){UE_LOG(LogTemp,Error,TEXT("METRO STAIR at=%s rescues=%d"),*L.ToString(),Pawn->RescueCount()-Rescues);Fail(TEXT("STAIRS_BLOCKED"));return;}
        if(L.X>1500)Pawn->AddMovementInput(-VoyagerMetroLayout::Basis().GetAxisX());else {Pawn->GetCharacterMovement()->StopMovementImmediately();if(L.Z>-2250){Fail(TEXT("NOT_UNDERGROUND"));return;}UE_LOG(LogTemp,Display,TEXT("VOYAGER METRO PASS WALKED_STAIRS"));Stage=3;At=Now;}return;}
    if(Stage==3){const auto P=lc::CapitalMetroPhase(uint64(Now*20));if(P.station!=0)return;
        if(!Metro->TryInteract(Pawn)||!Metro->Riders.Contains(Pawn)){Fail(TEXT("BOARDING"));return;}Capture(TEXT("TrainInterior"));Stage=4;At=Now;return;}
    if(Stage==4){const auto P=lc::CapitalMetroPhase(uint64(Now*20));if(P.station!=1)return;
        const auto L=VoyagerMetroLayout::Local(Pawn->GetActorLocation());if(FMath::Abs(L.Y-26000)>150){Fail(TEXT("RIDER_NOT_TRANSPORTED"));return;}
        if(!Metro->TryInteract(Pawn)||Metro->Riders.Contains(Pawn)){Fail(TEXT("EXIT"));return;}
        UE_LOG(LogTemp,Display,TEXT("VOYAGER METRO PASS BOARDED_TRAVELLED_520M_EXITED"));At=Now;Stage=5;return;}
    if(Stage==5){if(Now-At<3)return;if(Pawn->RescueCount()!=Rescues){Fail(TEXT("TUNNEL_RESCUE"));return;}
        auto* Store=UVoyagerExcavationSubsystem::Find(W);FVoyagerExcavationCutRequest Cut;Cut.WorldCentre=Pawn->GetActorLocation();Cut.RadiusCm=1000;FVoyagerExcavationCutOutcome Outcome;
        if(Store->CutNow(Cut,Outcome)||!Outcome.bProtected){Fail(TEXT("PLAYER_PROTECTION"));return;}
        FVoyagerExcavationSaveInput Input;Store->CaptureSaveInput(Input);if(!Input.ActiveCells.IsEmpty()){Fail(TEXT("INFRASTRUCTURE_IN_SAVE_DELTA"));return;}
        auto* Life=AVoyagerCityLife::Find(W);const auto View=Life->BuildView(PC);Home=View.HomeBuilding;
        FVoyagerBuildingInfo B;if(!AVoyagerSettlement::GetBuildingInfo(Voyager::HomeSystem,0,View.CityKey,Home,B)){Fail(TEXT("APARTMENT"));return;}
        const auto U=VoyagerResidential::Unit(B.Width,B.Depth,0);
        Place(B.Floor+B.Forward*U.X()+B.Right*(-80)+B.Up*(2*B.FloorHeight+95),-B.Right);PC->SetControlRotation(Voyager::TangentRotation(B.Up,-B.Right));
        UE_LOG(LogTemp,Display,TEXT("VOYAGER METRO PASS PROTECTION_AND_SEED_DERIVED_INFRASTRUCTURE"));At=Now;Stage=6;return;}
    if(Stage==6){if(Now-At<4)return;Capture(TEXT("ApartmentEntrance"));At=Now;Stage=7;return;}
    if(Stage==7){if(Now-At<2)return;Done=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER METRO COMPLETE"));FPlatformMisc::RequestExit(false);}
}
struct FRegistration{FDelegateHandle H;FRegistration(){H=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(H);}} Registration;
}
