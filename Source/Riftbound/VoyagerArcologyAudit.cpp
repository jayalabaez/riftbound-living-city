// Opt-in real geometry/destruction qualification; isolated from expedition saves.
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "VoyagerDestruction.h"
#include "VoyagerData.h"
#include "livingcity/destruct/BuildingStructure.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "HAL/PlatformMisc.h"
#include "UnrealClient.h"

namespace VoyagerArcologyAudit {
int32 Stage=0,Before=0;double At=0,Start=0;bool Done=false;FVoyagerBuildingInfo B,East;FVector GalleryMiddle,GalleryGoal;
void Fail(const TCHAR* Reason){Done=true;UE_LOG(LogTemp,Error,TEXT("VOYAGER ARCOLOGY FAIL %s stage=%d"),Reason,Stage);FPlatformMisc::RequestExit(false);}
void Capture(const TCHAR* Name){if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("ArcologyAudit")/(FString(Name)+TEXT(".png")),true,false);}
void Tick(UWorld* W,ELevelTick,float) {
    if(Done||!W||!W->IsGameWorld()||!FParse::Param(FCommandLine::Get(),TEXT("VoyagerArcologyAudit")))return;
    auto* PC=W->GetFirstPlayerController();auto* Pawn=PC?Cast<AVoyagerCharacter>(PC->GetPawn()):nullptr;
    auto* Damage=AVoyagerDestruction::Find(W);AVoyagerSettlement* City=nullptr;
    for(TActorIterator<AVoyagerSettlement> It(W);It;++It){City=*It;break;}
    if(!Pawn||!Damage||!City)return;
    const double Now=W->TimeSeconds;if(!Start)Start=Now;if(Now-Start>130){Fail(TEXT("TIMEOUT"));return;}
    auto Point=[&](double X,double Y,double Z){return B.Floor+B.Rotation.RotateVector(FVector(X,Y,Z));};
    auto Trace=[&](double Y,double Z){FHitResult Hit;FCollisionQueryParams Q;Q.AddIgnoredActor(Pawn);
        const bool Blocked=W->LineTraceSingleByObjectType(Hit,Point(B.Width*.5+500,Y,Z),Point(B.Width*.5-150,Y,Z),FCollisionObjectQueryParams(ECC_WorldStatic),Q);
        if(Blocked)UE_LOG(LogTemp,Display,TEXT("VOYAGER ARCOLOGY TRACE stage=%d component=%s actor=%s local=%s"),Stage,*GetNameSafe(Hit.GetComponent()),*GetNameSafe(Hit.GetActor()),*B.Rotation.UnrotateVector(Hit.ImpactPoint-B.Floor).ToString());
        return Blocked;};
    if(Stage==0){if(Now<10)return;
        if(!AVoyagerSettlement::GetBuildingInfo(Voyager::HomeSystem,0,0,0,B)||B.FloorCount!=256){Fail(TEXT("LANDMARK_PLAN"));return;}
        PC->ConsoleCommand(TEXT("t.MaxFPS 60"),false);
        Pawn->GetCharacterMovement()->StopMovementImmediately();Pawn->GetCharacterMovement()->SetGravityDirection(-B.Up);Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
        Pawn->SetActorLocation(Point(B.Width*.5+1600,0,200*480+160));PC->SetControlRotation(Voyager::TangentRotation(B.Up,-B.Forward));
        At=Now;Stage=1;return;
    }
    if(Now-At<3)return;
    if(Stage==1){if(!Trace(0,200*480+60)){Fail(TEXT("UPPER_FACADE_MISSING"));return;}
        Before=City->VisiblePieceCount(0,0,0);Capture(TEXT("HighFloorIntact"));
        const FVector Impact=Point(B.Width*.5,0,200*480+60);
        if(!Damage->DamageBuilding(Voyager::HomeSystem,0,0,0,34,Impact,nullptr,false)){Fail(TEXT("HIGH_IMPACT_REJECTED"));return;}
        At=Now;Stage=2;return;
    }
    if(Stage==2){const auto* D=Damage->FindDamage(Voyager::HomeSystem,0,0,0);
        if(!D||D->Breaches.Num()<lc::StructureBreachFields||lc::UnpackBreach(D->Breaches.GetData()).z<90000){Fail(TEXT("HIGH_OPENING_WRONG_HEIGHT"));return;}
        if(Trace(0,200*480+60)){Fail(TEXT("HIGH_OPENING_STILL_SOLID"));return;}
        Capture(TEXT("HighFloorBreach"));
        // Three separate regional supports, not global integrity, cause the collapse.
        for(int32 I=0;I<3;++I){const FVector P=Point((I&1?1:-1)*B.Width*.5,(I&2?1:-1)*B.Depth*.5,200*480+200);
            if(!Damage->BlastBuilding(Voyager::HomeSystem,0,0,0,1200,P,2200,nullptr,240)){Fail(TEXT("HIGH_SUPPORT_BLAST_REJECTED"));return;}}
        At=Now;Stage=3;return;
    }
    if(Stage==3){const auto* D=Damage->FindDamage(Voyager::HomeSystem,0,0,0);
        if(!D||D->CollapsedFromFloor!=200||D->SupportDamage.Num()!=lc::StructureSupportCount){Fail(TEXT("UPPER_CHAIN_DID_NOT_COLLAPSE"));return;}
        if(Trace(B.Depth*.2,210*480+60)||!Trace(B.Depth*.2,190*480+60)){Fail(TEXT("COLLAPSE_COLLISION_BOUNDARY"));return;}
        if(City->VisiblePieceCount(0,0,0)>=Before||Damage->DebrisCount()>AVoyagerDestruction::MaxDebrisBodies()){Fail(TEXT("PRESENTATION_OR_PHYSICS_BUDGET"));return;}
        auto* Save=NewObject<UVoyagerSave>();Save->WrittenSchema=UVoyagerSave::CurrentSchema;Damage->SaveTo(Save);
        TArray<uint8> Bytes;if(!UGameplayStatics::SaveGameToMemory(Save,Bytes)){Fail(TEXT("SAVE"));return;}
        auto* Loaded=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromMemory(Bytes));if(!Loaded){Fail(TEXT("LOAD"));return;}
        Damage->RestoreFrom(Loaded);D=Damage->FindDamage(Voyager::HomeSystem,0,0,0);
        if(!D||D->CollapsedFromFloor!=200||D->SupportDamage.Num()!=lc::StructureSupportCount){Fail(TEXT("RESTORE_LOST_UPPER_DAMAGE"));return;}
        Capture(TEXT("HighFloorCollapse"));At=Now;Stage=4;return;
    }
    if(Stage==4){
        if(!AVoyagerSettlement::GetBuildingInfo(Voyager::HomeSystem,0,0,9,B)||!AVoyagerSettlement::GetBuildingInfo(Voyager::HomeSystem,0,0,10,East)){Fail(TEXT("GALLERY_PLAN"));return;}
        const FVector WestEnd=B.Floor+B.Forward*(B.Width*.5)+B.Up*(16*480);
        const FVector EastEnd=East.Floor-East.Forward*(East.Width*.5)+East.Up*(16*480);
        GalleryMiddle=(WestEnd+EastEnd)*.5;GalleryGoal=EastEnd+East.Forward*600+East.Up*96;
        Pawn->SetActorLocation(WestEnd-B.Forward*600+B.Up*98);
        Pawn->GetCharacterMovement()->SetGravityDirection(-B.Up);Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
        PC->SetControlRotation(Voyager::TangentRotation(B.Up,B.Forward));At=Now;Stage=5;return;
    }
    if(Stage==5){
        const double Height=FVector::DotProduct(Pawn->GetActorLocation()-B.Floor,B.Up);
        if(Height<16*480-180){Fail(TEXT("GALLERY_WALK_FELL"));return;}
        if(Now-At>45){
            FHitResult Block;FCollisionQueryParams Q;Q.AddIgnoredActor(Pawn);
            W->LineTraceSingleByObjectType(Block,Pawn->GetActorLocation(),Pawn->GetActorLocation()+B.Forward*250,FCollisionObjectQueryParams(ECC_WorldStatic),Q);
            UE_LOG(LogTemp,Error,TEXT("VOYAGER ARCOLOGY blocked_local=%s component=%s"),*B.Rotation.UnrotateVector(Pawn->GetActorLocation()-B.Floor).ToString(),*GetNameSafe(Block.GetComponent()));
            Fail(TEXT("GALLERY_PORTAL_BLOCKED"));return;
        }
        if(FVector::DotProduct(GalleryGoal-Pawn->GetActorLocation(),B.Forward)>100){Pawn->AddMovementInput(B.Forward);return;}
        Pawn->GetCharacterMovement()->StopMovementImmediately();Capture(TEXT("GalleryArrival"));
        FHitResult Hit;FCollisionQueryParams Q;Q.AddIgnoredActor(Pawn);
        if(!W->LineTraceSingleByObjectType(Hit,GalleryMiddle+B.Up*80,GalleryMiddle-B.Up*120,FCollisionObjectQueryParams(ECC_WorldStatic),Q)){Fail(TEXT("GALLERY_DECK_MISSING"));return;}
        for(int32 I=0;I<3;++I){const FVector P=Point((I&1?1:-1)*B.Width*.5,(I&2?1:-1)*B.Depth*.5,15*480+200);
            if(!Damage->BlastBuilding(Voyager::HomeSystem,0,0,9,1200,P,2200,nullptr,240)){Fail(TEXT("GALLERY_SUPPORT_DAMAGE"));return;}}
        At=Now;Stage=6;return;
    }
    if(Stage==6){FHitResult Hit;FCollisionQueryParams Q;Q.AddIgnoredActor(Pawn);
        if(W->LineTraceSingleByObjectType(Hit,GalleryMiddle+B.Up*80,GalleryMiddle-B.Up*120,FCollisionObjectQueryParams(ECC_WorldStatic),Q)){Fail(TEXT("UNSUPPORTED_GALLERY_REMAINS"));return;}
        Done=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER ARCOLOGY COMPLETE upper_floor=200 height_cm=122880 bounded_chaos=1 save_round_trip=1 gallery_walk=1 gallery_support_loss=1"));FPlatformMisc::RequestExit(false);}
}
struct FRegistration{FDelegateHandle Handle;FRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}} Registration;
}
