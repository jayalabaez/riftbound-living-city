#include "VoyagerCharacter.h"
#include "VoyagerWorld.h"
#include "VoyagerExcavation.h"
#include "VoyagerGameMode.h"
#include "VoyagerBreakage.h"
#include "VoyagerVegetation.h"
#include "VoyagerData.h"
#include "Engine/DamageEvents.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "HAL/PlatformMisc.h"
// Isolated end-to-end regression: generated buried ore, hotbar authority, excavation
// plus a scorch with no collision (a collision-only test cannot detect the old black lid).
namespace VoyagerUXAudit {
int32 Stage=0,Planet=0,Cuts=0,Minerals=0,Value=0;double At=0,Start=0,Depth=0;
bool Done=false;FVector Ground,Up,Ore;TWeakObjectPtr<AVoyagerResource> Deposit;
void Fail(const TCHAR* Why){Done=true;UE_LOG(LogTemp,Error,TEXT("VOYAGER UX FAIL %s stage=%d"),Why,Stage);FPlatformMisc::RequestExit(false);}
void Pass(const TCHAR* What){UE_LOG(LogTemp,Display,TEXT("VOYAGER UX PASS %s"),What);}
void Capture(const TCHAR* Name){if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("UXAudit")/(FString(Name)+TEXT(".png")),true,false);}
bool ScorchesClear(UWorld* W,int32 System){
    const auto* Store=UVoyagerExcavationSubsystem::Find(W);const FVector Centre=Voyager::PlanetCenter(System,Planet);
    for(TActorIterator<AVoyagerVegetation> It(W);It;++It){TArray<UInstancedStaticMeshComponent*> Parts;It->GetComponents(Parts);
        for(auto* Part:Parts)if(Part->ComponentHasTag(TEXT("ExcavationScorch")))for(int32 I=0;I<Part->GetInstanceCount();++I){FTransform T;Part->GetInstanceTransform(I,T,true);
            for(int32 Y=-2;Y<=2;++Y)for(int32 X=-2;X<=2;++X)if(X*X+Y*Y<=4){const FVector P=T.TransformPosition(FVector(X*24.,Y*24.,0));
                if(Store->IsCarved(System,Planet,P-Centre))return false;}}}
    return true;
}
void Tick(UWorld* W,ELevelTick,float){
    if(Done||!W||!W->IsGameWorld()||W->GetNetMode()!=NM_Standalone||!FParse::Param(FCommandLine::Get(),TEXT("VoyagerUXAudit")))return;
    auto* PC=Cast<AVoyagerController>(W->GetFirstPlayerController());auto* Pawn=PC?Cast<AVoyagerCharacter>(PC->GetPawn()):nullptr;auto* State=W->GetGameState<AVoyagerState>();
    auto* Terrain=AVoyagerWorld::Find(W);auto* Store=UVoyagerExcavationSubsystem::Find(W);auto* Breakage=AVoyagerBreakage::Find(W);auto* PS=PC?PC->GetPlayerState<AVoyagerPlayerState>():nullptr;
    if(!Pawn||!State||!Terrain||!Store||!Breakage||!PS)return;const double Now=W->TimeSeconds;if(Start==0)Start=Now;if(Now-Start>180){Fail(TEXT("TIMEOUT"));return;}
    auto Place=[&](FVector P,FVector Look){Pawn->GetCharacterMovement()->StopMovementImmediately();Pawn->GetCharacterMovement()->SetMovementMode(MOVE_None);Pawn->GetCharacterMovement()->SetGravityDirection(-Up);Pawn->SetActorLocationAndRotation(P,Voyager::TangentRotation(Up));PC->SetControlRotation((Look-Pawn->GetPawnViewLocation()).Rotation());};
    if(Stage==0){if(Now<12)return;double Nearest=1e30;
        for(TActorIterator<AVoyagerResource> It(W);It;++It)if(It->bBuried&&!It->bHarvested){const int32 P=Voyager::NearestPlanet(State->SystemSeed,It->GetActorLocation());const auto C=Voyager::PlanetCenter(State->SystemSeed,P);
            if(Store->ProtectionDistanceCm(State->SystemSeed,P,It->GetActorLocation()-C)<3000)continue;const double D=FVector::DistSquared(It->GetActorLocation(),Pawn->GetActorLocation());if(D<Nearest){Nearest=D;Deposit=*It;Planet=P;}}
        if(!Deposit.IsValid())return;Ore=Deposit->GetActorLocation();Up=Voyager::SurfaceNormal(State->SystemSeed,Planet,Ore);Ground=Voyager::SurfacePoint(State->SystemSeed,Planet,Up);Depth=FVector::DotProduct(Ground-Ore,Up);
        if(Depth<499||Depth>2001||Deposit->CanCollect()||!Deposit->IsHidden()){Fail(TEXT("BURIAL_DEPTH_OR_VISIBILITY"));return;}
        Minerals=PS->Minerals;Deposit->TakeDamage(999,FDamageEvent(),PC,Pawn);if(Deposit->bHarvested||PS->Minerals!=Minerals){Fail(TEXT("MINED_THROUGH_SOLID"));return;}Pass(TEXT("GENERATED_ORE_BURIED_AND_PROTECTED"));
        Pawn->ServerSelectQuickSlot(1);if(Pawn->QuickSlot()!=1){Fail(TEXT("SIDEARM_SLOT"));return;}Pawn->ServerSelectQuickSlot(99);if(Pawn->QuickSlot()!=1){Fail(TEXT("INVALID_SLOT"));return;}
        PC->bCityPhoneVisible=true;PC->SelectQuickSlot(0);PC->bCityPhoneVisible=false;if(Pawn->QuickSlot()!=1){Fail(TEXT("PHONE_INPUT_CONFLICT"));return;}
        PS->AddItem(EVoyagerItem::CookedMeat,1);Pawn->ServerSelectQuickSlot(2);const int32 Food=PS->ItemCount(EVoyagerItem::CookedMeat);Pawn->ServerUseHeldSupply(int32(EVoyagerItem::CookedMeat));if(PS->ItemCount(EVoyagerItem::CookedMeat)!=Food-1){Fail(TEXT("SUPPLY_USE"));return;}
        PC->Magazine=0;Pawn->ServerSelectQuickSlot(6);Pawn->ServerUseHeldSupply(int32(EVoyagerItem::EnergyCell));if(!Pawn->bWeaponMode||PC->ReloadRemaining<=0){Fail(TEXT("AMMUNITION_SLOT_RELOAD"));return;}
        Pawn->ServerSelectQuickSlot(0);Pass(TEXT("HOTBAR_SELECT_VALIDATE_MODAL_AND_CONSUME"));Place(Ground+Up*1500+Voyager::TangentRotation(Up).Vector()*450,Ground);At=Now;Stage=1;return;}
    if(Stage==1){if(Now-At<8)return;
        Breakage->ApplyBlast(Ground+Up*10,1400,120,nullptr);if(Breakage->ScorchCount(State->SystemSeed,Planet)<1){Fail(TEXT("SCORCH_FIXTURE_MISSING"));return;}Capture(TEXT("BeforeExcavation"));At=Now;Stage=2;return;}
    if(Stage==2){if(Now-At<1)return;
        FVoyagerExcavationCutRequest Cut;Cut.WorldCentre=Ground-Up*(Cuts*220);Cut.RadiusCm=480;FVoyagerExcavationCutOutcome O;Store->CutNow(Cut,O);++Cuts;
        if(Cuts*220>Depth+220){At=Now;Stage=3;}return;}
    if(Stage==3){if(Now-At<12)return;
        if(!Deposit.IsValid()||!Deposit->CanCollect()||Deposit->IsHidden()){Fail(TEXT("ORE_NOT_REVEALED"));return;}
        if(Terrain->ExcavationSolidDepth(Planet,Ore)>0){Fail(TEXT("ORE_STILL_IN_ROCK"));return;}
        if(!ScorchesClear(W,State->SystemSeed)){Fail(TEXT("NONCOLLIDING_SCORCH_COVERS_HOLE"));return;}Pass(TEXT("SCORCH_GEOMETRY_DOES_NOT_SPAN_EXCAVATION"));
        Place(Ground+Up*1700+Voyager::TangentRotation(Up).Vector()*450,Ground);At=Now;Stage=30;return;}
    if(Stage==30){if(Now-At<2)return;Capture(TEXT("ExcavationFromAbove"));At=Now;Stage=4;return;}
    if(Stage==4){if(Now-At<3)return;auto* Save=NewObject<UVoyagerSave>();Breakage->SaveTo(Save);Breakage->RestoreFrom(Save);At=Now;Stage=5;return;}
    if(Stage==5){if(Now-At<5)return;if(!ScorchesClear(W,State->SystemSeed)){Fail(TEXT("RESTORED_SCORCH_LID"));return;}Pass(TEXT("RESTORED_SCORCH_REMAINS_CLEAR"));
        Capture(TEXT("RestoredExcavationFromAbove"));At=Now;Stage=6;return;}
    if(Stage==6){if(Now-At<3)return;Place(Ore+Up*180+Voyager::TangentRotation(Up).Vector()*130,Ore);At=Now;Stage=7;return;}
    if(Stage==7){if(Now-At<3)return;Capture(TEXT("ExposedCrystalAndHotbar"));At=Now;Stage=70;return;}
    if(Stage==70){if(Now-At<2)return;Value=Deposit->Value;Minerals=PS->Minerals;Pawn->ServerInteract();
        if(!Deposit->bHarvested||PS->Minerals!=Minerals+Value){Fail(TEXT("E_COLLECT_REVEALED_CRYSTAL"));return;}
        Deposit->TakeDamage(999,FDamageEvent(),PC,Pawn);if(PS->Minerals!=Minerals+Value){Fail(TEXT("DOUBLE_REWARD"));return;}Pass(TEXT("DIG_REVEAL_E_COLLECT_EXACTLY_ONCE"));At=Now;Stage=8;return;}
    if(Stage==8){if(Now-At<2)return;Done=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER UX COMPLETE"));FPlatformMisc::RequestExit(false);}
}
struct FRegistration{FDelegateHandle H;FRegistration(){H=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(H);}} Registration;
}
