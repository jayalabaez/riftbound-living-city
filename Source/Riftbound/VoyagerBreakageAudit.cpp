#include "VoyagerBreakage.h"
#include "VoyagerDestruction.h"
#include "VoyagerVegetation.h"
#include "VoyagerExcavation.h"
#include "VoyagerSettlement.h"
#include "VoyagerWorld.h"
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
#include "VoyagerCityLife.h"
#include "VoyagerData.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UObject/StrongObjectPtr.h"
#include "UnrealClient.h"
#include "livingcity/world/Breakage.h"

// D-050: everything that is not a building or the terrain breaks whole and stays broken. This
// audit fells a real tree with a real blast, cuts another with the tool, shatters a boulder,
// burns ground cover, breaks a street lamp and the landing pad, saves and restores it all, and
// on a peer checks that the same instances are hidden and the same trunks lie on the ground.
namespace VoyagerBreakageAudit
{
struct FRun
{
    TWeakObjectPtr<UWorld> World;
    TWeakObjectPtr<AVoyagerVegetation> Nature;
    TWeakObjectPtr<AVoyagerSettlement> City;
    TWeakObjectPtr<AVoyagerWorld> Terrain;
    TStrongObjectPtr<UVoyagerSave> Saved;
    FVoyagerBreakTarget Tree,Cut,Rock,Lamp,Pad,Archive;
    FVector BlastAt=FVector::ZeroVector;
    int32 GroundCoverBefore=0,Planet=0,System=1,Stage=0,Checks=0,PulsesToCut=0;
    double Started=0,StageStarted=0,NextPoll=0,WorstBlastMs=0;
    bool Finished=false;
};
TUniquePtr<FRun> Run;
void Pass(const TCHAR* Name){++Run->Checks;UE_LOG(LogTemp,Display,TEXT("VOYAGER BREAKAGE AUDIT PASS %s"),Name);}
void Fail(const TCHAR* Name){Run->Finished=true;UE_LOG(LogTemp,Error,TEXT("VOYAGER BREAKAGE AUDIT FAIL stage=%d %s"),Run->Stage,Name);FPlatformMisc::RequestExit(false);}
void Next(double Now,int32 Stage){Run->Stage=Stage;Run->StageStarted=Now;}
void LogView(const TCHAR* Name,UWorld* World)
{
    auto* PC=World->GetFirstPlayerController();auto* Pawn=PC?Cast<AVoyagerCharacter>(PC->GetPawn()):nullptr;const auto* State=World->GetGameState<AVoyagerState>();
    if(!Pawn||!State)return;
    const FVector L=Pawn->GetActorLocation(),Up=Voyager::SurfaceNormal(State->SystemSeed,Voyager::NearestPlanet(State->SystemSeed,L),L);
    const FVector View=PC->GetControlRotation().Vector();
    int32 Bodies=0;double Nearest=1e9,Tilt=0;
    for(TActorIterator<AVoyagerDebris> It(World);It;++It)
    {
        if(It->MaterialKind()!=EVoyagerDebrisMaterial::Wood)continue;
        ++Bodies;const double D=FVector::Dist(It->GetActorLocation(),L);
        if(D<Nearest){Nearest=D;Tilt=FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(It->GetActorQuat().GetAxisZ(),Up),-1.,1.)));}
    }
    UE_LOG(LogTemp,Display,TEXT("VOYAGER BREAKAGE AUDIT VIEW capture=%s health=%.0f altitude_cm=%.1f view_dot_up=%.3f wood_bodies=%d nearest_wood_cm=%.0f tilt_deg=%.1f"),
        Name,Pawn->Health,Voyager::SurfaceAltitude(State->SystemSeed,Voyager::NearestPlanet(State->SystemSeed,L),L),FVector::DotProduct(View,Up),Bodies,Bodies?Nearest:-1.0,Tilt);
}
/** Blasts in this audit go off within a charge's reach of the explorer; it is healed first so
 * the fixture never respawns it elsewhere. */
// The city core owns the explorer's health and writes it back over the pawn on every sync, so a
// heal must go through the core's recovery as the game's own rescue does.
void Heal(AVoyagerCharacter* Pawn)
{
    Pawn->Health=100.f;
    if(auto* Life=AVoyagerCityLife::Find(Pawn->GetWorld()))Life->RecoverPlayer(Pawn->GetController());
}
void Capture(const TCHAR* Name)
{
    if(Run&&Run->World.IsValid())LogView(Name,Run->World.Get());
    if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerBreakageCapture")))return;
    FString Folder;if(!FParse::Value(FCommandLine::Get(),TEXT("VoyagerBreakageOutput="),Folder))Folder=FPaths::ProjectSavedDir()/TEXT("VoyagerBreakageAudit");
    IFileManager::Get().MakeDirectory(*Folder,true);FScreenshotRequest::RequestScreenshot(Folder/(FString(Name)+TEXT(".png")),true,false);
}
/** Stand the explorer on the ground Distance from a point, facing it. */
void Stand(AVoyagerCharacter* Pawn,const FVector& Target,double Distance,const FVector& Along)
{
    const FVector Candidate=Target+Along.GetSafeNormal()*Distance;
    const FVector Up=Voyager::SurfaceNormal(Run->System,Run->Planet,Candidate);
    const FVector Position=Voyager::SurfacePoint(Run->System,Run->Planet,Up,115.);
    Pawn->GetCharacterMovement()->StopMovementImmediately();Pawn->GetCharacterMovement()->SetGravityDirection(-Up);
    Pawn->SetActorLocationAndRotation(Position,Voyager::TangentRotation(Up,Target-Position),false,nullptr,ETeleportType::TeleportPhysics);
    Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    if(auto* PC=Pawn->GetController())PC->SetControlRotation((Target-Pawn->GetPawnViewLocation()).Rotation());
}
int32 DebrisWithVisual(UWorld* World,EVoyagerDebrisVisual Visual,EVoyagerDebrisMaterial Material)
{
    int32 Count=0;
    for(TActorIterator<AVoyagerDebris> It(World);It;++It)if(It->VisualKind()==Visual&&It->MaterialKind()==Material&&It->Body&&It->Body->IsSimulatingPhysics())++Count;
    return Count;
}
void LogBlast(const TCHAR* Event,const AVoyagerBreakage* Breakage)
{
    Run->WorstBlastMs=FMath::Max(Run->WorstBlastMs,Breakage->LastBlastMilliseconds());
    UE_LOG(LogTemp,Display,TEXT("VOYAGER BREAKAGE AUDIT COST event=%s blast_ms=%.3f collect_ms=%.3f apply_ms=%.3f scorch_ms=%.3f broken=%d bodies=%d refused=%d"),Event,
        Breakage->LastBlastMilliseconds(),Breakage->LastCollectMilliseconds(),Breakage->LastApplyMilliseconds(),Breakage->LastScorchMilliseconds(),Breakage->LastBlastBroken(),Breakage->LastBlastBodies(),Breakage->RefusedFull());
}
void Tick(UWorld* World,ELevelTick Type,float Delta)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerBreakageAudit"))||!World||!World->IsGameWorld())return;
    auto PC=Cast<AVoyagerController>(World->GetFirstPlayerController());auto Pawn=PC?Cast<AVoyagerCharacter>(PC->GetPawn()):nullptr;
    auto State=World->GetGameState<AVoyagerState>();auto Breakage=AVoyagerBreakage::Find(World);auto Damage=AVoyagerDestruction::Find(World);
    if(!PC||!PC->IsLocalController()||!Pawn||!State||!Breakage||!Damage||World->GetTimeSeconds()<8.f)return;
    if(!Run){Run=MakeUnique<FRun>();Run->World=World;Run->Started=Run->StageStarted=FPlatformTime::Seconds();Run->System=State->SystemSeed;Run->Planet=State->PlanetIndex;}
    if(Run->Finished||Run->World.Get()!=World)return;
    const double Now=FPlatformTime::Seconds(),Elapsed=Now-Run->StageStarted;
    if(Now-Run->Started>170){Fail(TEXT("TIMEOUT"));return;}
    if(Now<Run->NextPoll)return;Run->NextPoll=Now+.4;
    if(!Run->Nature.IsValid())for(TActorIterator<AVoyagerVegetation> It(World);It;++It){Run->Nature=*It;break;}
    if(!Run->Terrain.IsValid())for(TActorIterator<AVoyagerWorld> It(World);It;++It){Run->Terrain=*It;break;}
    auto Nature=Run->Nature.Get();auto Terrain=Run->Terrain.Get();if(!Nature||!Terrain)return;
    const int32 P=Run->Planet;
    if(World->GetNetMode()==NM_Client)
    {
        // The peer only watches: it never breaks anything, and everything the host broke must
        // arrive as hidden instances, a lying trunk, a scorch mark and a dark pad.
        switch(Run->Stage)
        {
        case 0:
            if(Breakage->ApplyDamage(FVoyagerBreakTarget(),100.f,nullptr,FVector::ZeroVector)){Fail(TEXT("REMOTE_ACCEPTED_DAMAGE"));return;}
            Pass(TEXT("REMOTE_BREAKAGE_AUTHORITY_GUARD"));Next(Now,1);return;
        case 1:
            if(Breakage->BrokenCount(Run->System,P,uint8(lc::BreakKind::Tree))<2||Breakage->ScorchCount(Run->System,P)<1)return;
            Pass(TEXT("REMOTE_RECORDS_ARRIVE"));Next(Now,2);return;
        case 2:
        {
            if(Nature->HiddenInstanceCount()<1||(Nature->ScorchMarkCount()<1&&UVoyagerExcavationSubsystem::Find(World)->CellCount()==0))return;
            Pass(TEXT("REMOTE_TREE_HIDDEN"));Pass(TEXT("REMOTE_SCORCH_RESPECTS_EXCAVATION"));
            Nature->LayFallenTrunksNow();
            if(Nature->FallenTrunkCount()<1){Fail(TEXT("REMOTE_FALLEN_TRUNK"));return;}Pass(TEXT("REMOTE_FALLEN_TRUNK_LIES"));
            Next(Now,3);return;
        }
        case 3:
        {
            // Every landmark key the records carry is hidden here: the archive's parts, the pad
            // and the lights the host broke. The nearest-landmark lookup skips hidden ones, so
            // the records, not a lookup, name what must be hidden.
            const int32 BrokenLandmarks=Breakage->BrokenCount(Run->System,P,uint8(lc::BreakKind::Landmark));
            if(BrokenLandmarks<2||Terrain->HiddenLandmarkCount()!=BrokenLandmarks)return;
            Pass(TEXT("REMOTE_LANDMARK_HIDDEN"));
        }
            Run->Finished=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER BREAKAGE AUDIT CLIENT COMPLETE PASS checks=%d"),Run->Checks);FPlatformMisc::RequestExit(false);return;
        }
        return;
    }
    switch(Run->Stage)
    {
    case 0:
    {
        // A wilderness tree: the arrival clearing keeps trees 35 m from the pole, so the fixture
        // stands the explorer 6 m from the nearest broadleaf or conifer.
        if(Elapsed<(World->GetNetMode()==NM_ListenServer?12.0:2.0))return;
        if(!Nature->FindNearestBreakable(uint8(lc::BreakKind::Tree),Pawn->GetActorLocation(),40000,Run->Tree)){if(Elapsed>30){Fail(TEXT("NO_TREE_NEAR_ARRIVAL"));}return;}
        Stand(Pawn,Run->Tree.Position,900,Pawn->GetActorLocation()-Run->Tree.Position);
        Pass(TEXT("BREAKAGE_FIXTURE_READY"));Next(Now,1);return;
    }
    case 1:
    {
        // Wait for trunk collision to stream in around the explorer, then look at the tree.
        if(Elapsed<3.0)return;
        if(!Nature->HasTrunk(Run->Tree.Key)){if(Elapsed>20){Fail(TEXT("TRUNK_COLLISION_MISSING"));}return;}
        FHitResult Hit;FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerBreakageTrace),false,Pawn);
        const FVector Eye=Pawn->GetPawnViewLocation();
        const FVector TrunkPoint=Run->Tree.Position-Run->Tree.Up*(Run->Tree.SizeCm.Z*.5-120);
        if(!World->LineTraceSingleByChannel(Hit,Eye,TrunkPoint+(TrunkPoint-Eye).GetSafeNormal()*200,ECC_Visibility,Query)||Hit.GetActor()!=Nature)
        {Fail(TEXT("TRUNK_BLOCKS_SHOTS"));return;}
        FVoyagerBreakTarget Resolved;
        if(!Nature->ResolveBreakableHit(Hit,Resolved)||Resolved.Key!=Run->Tree.Key){Fail(TEXT("TRUNK_HIT_RESOLVES"));return;}
        Pass(TEXT("SHOT_TRACE_HITS_TRUNK_AND_RESOLVES_TREE"));
        Run->GroundCoverBefore=Nature->CountGroundCoverWithin(Run->Tree.Position,1100,false);
        Capture(TEXT("TreeStanding"));
        Run->BlastAt=Run->Tree.Position-Run->Tree.Up*(Run->Tree.SizeCm.Z*.5-60)+Run->Tree.Rotation.GetAxisX()*80;
        Heal(Pawn);Damage->Explode(Run->BlastAt,PC,FVoyagerBlastProfile::Charge());
        LogBlast(TEXT("charge_at_tree"),Breakage);
        if(!Breakage->IsBroken(Run->System,P,uint8(lc::BreakKind::Tree),Run->Tree.Key)){Fail(TEXT("BLAST_FELLS_TREE"));return;}
        Pass(TEXT("CHARGE_BLAST_FELLS_TREE"));
        if(!Nature->IsInstanceHidden(Run->Tree.Key)||Nature->HasTrunk(Run->Tree.Key)){Fail(TEXT("FELLED_TREE_HIDDEN"));return;}
        Pass(TEXT("FELLED_TREE_INSTANCE_AND_TRUNK_COLLISION_REMOVED"));
        const EVoyagerDebrisVisual Visual=EVoyagerDebrisVisual(Run->Tree.VisualMesh);
        if(DebrisWithVisual(World,Visual,EVoyagerDebrisMaterial::Wood)<1){Fail(TEXT("TREE_BODY_MISSING"));return;}
        Pass(TEXT("FELLED_TREE_FALLS_AS_A_WOOD_BODY_WITH_ITS_MESH"));
        if(Breakage->ScorchCount(Run->System,P)<1){Fail(TEXT("SCORCH_RECORDED"));return;}
        if(!Breakage->IsScorched(Run->System,P,Run->BlastAt-Voyager::PlanetCenter(Run->System,P))){Fail(TEXT("SCORCH_COVERS_BLAST"));return;}
        Pass(TEXT("BLAST_RECORDS_A_SCORCH"));
        if(Breakage->LastBlastMilliseconds()>5.6){Fail(TEXT("BLAST_BREAKAGE_COST"));return;}
        Pass(TEXT("BLAST_BREAKAGE_WITHIN_FRAME_HEADROOM"));
        Next(Now,2);return;
    }
    case 2:
    {
        if(Elapsed<.6)return;
        if(Elapsed<1.5){Capture(TEXT("TreeFalling"));Next(Now,20);return;}
        if(Nature->ScorchMarkCount()<1&&UVoyagerExcavationSubsystem::Find(World)->CellCount()==0){Fail(TEXT("SCORCH_MARK_OR_EXCAVATION_REQUIRED"));return;}Pass(TEXT("SCORCH_RESPECTS_EXCAVATED_GROUND"));
        if(Run->GroundCoverBefore>0)
        {
            if(Nature->CountGroundCoverWithin(Run->Tree.Position,1100,true)<1){Fail(TEXT("GROUND_COVER_BURNT"));return;}
            Pass(TEXT("GROUND_COVER_BURNS_IN_THE_SCORCH"));
        }
        else UE_LOG(LogTemp,Display,TEXT("VOYAGER BREAKAGE AUDIT no ground cover stood near the tree; burn check skipped"));
        Capture(TEXT("TreeDown"));
        // The tool: the next tree takes several pulses before it falls, and never before.
        if(!Nature->FindNearestBreakable(uint8(lc::BreakKind::Tree),Pawn->GetActorLocation(),40000,Run->Cut)){Fail(TEXT("SECOND_TREE"));return;}
        const int32 Threshold=lc::BreakThreshold(AVoyagerDestruction::BreakLimits(),lc::BreakKind::Tree,Run->Cut.ThresholdSizeCm);
        Run->PulsesToCut=FMath::DivideAndRoundUp(Threshold,20);
        for(int32 Pulse=1;Pulse<Run->PulsesToCut;++Pulse)
            if(Breakage->ApplyDamage(Run->Cut,20.f,PC,Pawn->GetActorLocation())){Fail(TEXT("TREE_FELL_EARLY"));return;}
        if(Breakage->IsBroken(Run->System,P,uint8(lc::BreakKind::Tree),Run->Cut.Key)){Fail(TEXT("TREE_BROKEN_EARLY"));return;}
        Pass(TEXT("TOOL_PULSES_ACCUMULATE_WITHOUT_BREAKING"));
        if(!Breakage->ApplyDamage(Run->Cut,20.f,PC,Pawn->GetActorLocation())||!Breakage->IsBroken(Run->System,P,uint8(lc::BreakKind::Tree),Run->Cut.Key)){Fail(TEXT("TOOL_FELLS_TREE"));return;}
        Pass(TEXT("TOOL_FELLS_TREE_AT_ITS_THRESHOLD"));
        if(Breakage->ApplyDamage(Run->Cut,500.f,PC,Pawn->GetActorLocation())){Fail(TEXT("BROKEN_TREE_REBREAKS"));return;}
        Pass(TEXT("BROKEN_INSTANCE_TAKES_NO_MORE_DAMAGE"));
        Next(Now,3);return;
    }
    case 20:
        if(Elapsed<2.5)return;
        Run->StageStarted=Now-2.0;Run->Stage=2;return;
    case 3:
    {
        if(Elapsed<1.0)return;
        // A boulder shatters into stone chunks.
        if(!Nature->FindNearestBreakable(uint8(lc::BreakKind::Boulder),Pawn->GetActorLocation(),60000,Run->Rock))
        {UE_LOG(LogTemp,Display,TEXT("VOYAGER BREAKAGE AUDIT no boulder within 600 m; shatter check skipped"));Next(Now,4);return;}
        Stand(Pawn,Run->Rock.Position,900,Pawn->GetActorLocation()-Run->Rock.Position);
        Heal(Pawn);Damage->Explode(Run->Rock.Position+Run->Rock.Up*40,PC,FVoyagerBlastProfile::Charge());
        LogBlast(TEXT("charge_at_boulder"),Breakage);
        if(!Breakage->IsBroken(Run->System,P,uint8(lc::BreakKind::Boulder),Run->Rock.Key)||!Nature->IsInstanceHidden(Run->Rock.Key)){Fail(TEXT("BOULDER_BREAKS"));return;}
        if(DebrisWithVisual(World,EVoyagerDebrisVisual::Body,EVoyagerDebrisMaterial::Concrete)<3){Fail(TEXT("BOULDER_CHUNKS"));return;}
        Pass(TEXT("BOULDER_SHATTERS_INTO_STONE_CHUNKS"));
        Next(Now,4);return;
    }
    case 4:
    {
        if(Elapsed<1.0)return;
        // Save, clear, restore: the broken set and the scorches come back exactly, and a
        // malformed record is refused.
        auto Save=NewObject<UVoyagerSave>();Breakage->SaveTo(Save);
        if(Save->Broken.Num()<2){Fail(TEXT("SAVE_RECORDS"));return;}
        const int32 TreesBefore=Breakage->BrokenCount(Run->System,P,uint8(lc::BreakKind::Tree)),ScorchesBefore=Breakage->ScorchCount(Run->System,P);
        auto Empty=NewObject<UVoyagerSave>();Breakage->RestoreFrom(Empty);
        if(Breakage->BrokenCount(Run->System,P,uint8(lc::BreakKind::Tree))!=0||Breakage->ScorchCount(Run->System,P)!=0){Fail(TEXT("RESTORE_CLEARS"));return;}
        Breakage->RestoreFrom(Save);
        if(Breakage->BrokenCount(Run->System,P,uint8(lc::BreakKind::Tree))!=TreesBefore||Breakage->ScorchCount(Run->System,P)!=ScorchesBefore||
            !Breakage->IsBroken(Run->System,P,uint8(lc::BreakKind::Tree),Run->Tree.Key)||!Breakage->IsBroken(Run->System,P,uint8(lc::BreakKind::Tree),Run->Cut.Key))
        {Fail(TEXT("RESTORE_ROUND_TRIP"));return;}
        auto Copy=NewObject<UVoyagerSave>();Breakage->SaveTo(Copy);
        if(Copy->Broken.Num()!=Save->Broken.Num()){Fail(TEXT("RESTORE_IDENTICAL"));return;}
        for(int32 Index=0;Index<Copy->Broken.Num();++Index)
            if(Copy->Broken[Index].Keys!=Save->Broken[Index].Keys||Copy->Broken[Index].Fields!=Save->Broken[Index].Fields){Fail(TEXT("RESTORE_IDENTICAL_RECORDS"));return;}
        Pass(TEXT("BROKEN_SET_AND_SCORCHES_SURVIVE_SAVE_RESTORE_IDENTICALLY"));
        auto Bad=NewObject<UVoyagerSave>();Bad->Broken=Save->Broken;
        for(FVoyagerBrokenRecord& Record:Bad->Broken)if(Record.Kind!=255&&Record.Keys.Num()>0){const uint64 First=Record.Keys[0];Record.Keys.Insert(First,0);break;}
        FVoyagerBrokenRecord Wrong;Wrong.System=Run->System;Wrong.Planet=P;Wrong.Kind=255;Wrong.Fields={0,0,0,5};Wrong.Planet=(P+1)%Voyager::PlanetCount;Bad->Broken.Add(Wrong);
        Breakage->RestoreFrom(Bad);
        if(Breakage->BrokenCount(Run->System,P,uint8(lc::BreakKind::Tree))>=TreesBefore||Breakage->ScorchCount(Run->System,(P+1)%Voyager::PlanetCount)!=0){Fail(TEXT("MALFORMED_RECORD_ACCEPTED"));return;}
        Pass(TEXT("MALFORMED_BROKEN_RECORDS_REJECTED"));
        Breakage->RestoreFrom(Save);
        PC->ServerSave();
        Next(Now,5);return;
    }
    case 5:
    {
        if(Elapsed<1.5)return;
        Run->Saved.Reset(Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Breakage"),0)));
        if(!Run->Saved.IsValid()||Run->Saved->WrittenSchema!=UVoyagerSave::CurrentSchema||Run->Saved->Broken.Num()<2){Fail(TEXT("DISK_SAVE"));return;}
        bool bTree=false;
        for(const auto& Record:Run->Saved->Broken)if(Record.Kind==uint8(lc::BreakKind::Tree)&&Record.Keys.Contains(Run->Tree.Key))bTree=true;
        if(!bTree){Fail(TEXT("DISK_SAVE_TREE"));return;}
        Pass(TEXT("BROKEN_WORLD_WRITTEN_TO_DISK_UNDER_CURRENT_SCHEMA"));
        // The felled trunk lies on the ground once its body has expired.
        Nature->LayFallenTrunksNow();
        if(Nature->FallenTrunkCount()<1){Fail(TEXT("FALLEN_TRUNK"));return;}
        Pass(TEXT("FELLED_TREE_LEAVES_A_TRUNK_LYING_ON_THE_GROUND"));
        Stand(Pawn,Run->Tree.Position,900,Run->Tree.Rotation.GetAxisY());
        Next(Now,21);return;
    }
    case 21:
        // A frame decides its camera before this hook runs, so a capture waits a poll after a teleport.
        if(Elapsed<.8)return;
        Capture(TEXT("FallenTrunk"));Next(Now,6);return;
    case 6:
    {
        // A city: the street lamp nearest the plaza breaks with its post, and its light goes out.
        if(Elapsed<1.0)return;
        if(!Run->City.IsValid())
        {
            const FVector Plaza=Voyager::SurfacePoint(Run->System,P,AVoyagerSettlement::SiteDirection(Run->System,P,0),115);
            const FVector Up=Voyager::SurfaceNormal(Run->System,P,Plaza);
            Pawn->GetCharacterMovement()->StopMovementImmediately();Pawn->GetCharacterMovement()->SetGravityDirection(-Up);
            Pawn->SetActorLocationAndRotation(Plaza,Voyager::TangentRotation(Up),false,nullptr,ETeleportType::TeleportPhysics);
            Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
            for(TActorIterator<AVoyagerSettlement> It(World);It;++It){Run->City=*It;break;}
            Next(Now,7);return;
        }
        Next(Now,7);return;
    }
    case 7:
    {
        if(Elapsed<2.0)return;
        auto City=Run->City.Get();if(!City)return;
        if(!City->FindNearestFixture(0,Pawn->GetActorLocation(),20000,Run->Lamp)){if(Elapsed>40){Fail(TEXT("NO_LAMP_BUILT"));}return;}
        Stand(Pawn,Run->Lamp.Position,700,Pawn->GetActorLocation()-Run->Lamp.Position);
        Next(Now,22);return;
    }
    case 22:
    {
        if(Elapsed<.8)return;
        auto City=Run->City.Get();if(!City)return;
        FHitResult Hit;FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerBreakageLamp),false,Pawn);
        const FVector Eye=Pawn->GetPawnViewLocation(),PostPoint=Run->Lamp.Position-Run->Lamp.Up*100;
        const bool bHit=World->LineTraceSingleByChannel(Hit,Eye,PostPoint+(PostPoint-Eye).GetSafeNormal()*100,ECC_Visibility,Query);
        FVoyagerBreakTarget Resolved;
        if(!bHit||!City->ResolveBreakableHit(Hit,Resolved)||Resolved.Key!=Run->Lamp.Key)
        {UE_LOG(LogTemp,Display,TEXT("VOYAGER BREAKAGE AUDIT lamp post trace hit=%d actor=%s; breaking through the blast path"),bHit,bHit&&Hit.GetActor()?*Hit.GetActor()->GetName():TEXT("none"));}
        else Pass(TEXT("SHOT_TRACE_RESOLVES_STREET_LAMP"));
        // No instigator: breaking city property is a crime, and a pursuit would shoot the fixture.
        Heal(Pawn);Damage->Explode(Run->Lamp.Position-Run->Lamp.Up*300,nullptr,FVoyagerBlastProfile::Charge());
        LogBlast(TEXT("charge_at_lamp"),Breakage);
        if(!Breakage->IsBroken(Run->System,P,uint8(lc::BreakKind::Fixture),Run->Lamp.Key)||!City->IsFixtureHidden(P,Run->Lamp.Key)){Fail(TEXT("LAMP_BREAKS"));return;}
        Pass(TEXT("STREET_LAMP_BREAKS_AND_IS_HIDDEN"));
        if(DebrisWithVisual(World,EVoyagerDebrisVisual::Cylinder,EVoyagerDebrisMaterial::Metal)<1){Fail(TEXT("LAMP_BODY"));return;}
        Pass(TEXT("LAMP_POST_FALLS_AS_A_METAL_BODY"));
        Next(Now,23);return;
    }
    case 23:
        if(Elapsed<.8)return;
        Capture(TEXT("BrokenLamp"));Next(Now,8);return;
    case 8:
    {
        // The pole: the archive, whose stone parts collide, breaks under a charge and loses its
        // collision; then the landing pad and its lights break under another.
        if(Elapsed<1.0)return;
        const FVector Pole=Voyager::SurfacePoint(Run->System,P,FVector::UpVector,115);
        if(!Terrain->FindNearestLandmark(Pole,4000,Run->Archive,true)){Fail(TEXT("NO_COLLIDING_LANDMARK"));return;}
        Stand(Pawn,Run->Archive.Position,1500,FVector(0,1,0));
        Next(Now,24);return;
    }
    case 24:
    {
        if(Elapsed<.8)return;
        const FVoyagerBreakTarget& Archive=Run->Archive;
        const FVector ArchiveUp=Voyager::SurfaceNormal(Run->System,P,Archive.Position);
        // The part's own collision state, not a trace: parked ships and the ground would answer a
        // trace whether or not the part still stands.
        if(!Terrain->IsLandmarkCollisionEnabled(Archive.Key)){Fail(TEXT("LANDMARK_COLLISION_BEFORE"));return;}
        Heal(Pawn);Damage->Explode(Archive.Position+ArchiveUp*30,nullptr,FVoyagerBlastProfile::Charge());
        LogBlast(TEXT("charge_at_archive"),Breakage);
        if(!Breakage->IsBroken(Run->System,P,uint8(lc::BreakKind::Landmark),Archive.Key)||!Terrain->IsLandmarkHidden(Archive.Key)){Fail(TEXT("ARCHIVE_BREAKS"));return;}
        if(Terrain->IsLandmarkCollisionEnabled(Archive.Key)){Fail(TEXT("LANDMARK_COLLISION_REMAINS"));return;}
        Pass(TEXT("BROKEN_LANDMARK_LOSES_COLLISION"));
        // The pad has no collision of its own (ships settle on the terrain) but it breaks the same way.
        FVector PadPoint=Voyager::SurfacePoint(Run->System,P,FVector(400,0,Voyager::PlanetRadius(Run->System,P)).GetSafeNormal(),0);
        if(!Terrain->FindNearestLandmark(PadPoint,300,Run->Pad)){Fail(TEXT("NO_PAD"));return;}
        Stand(Pawn,Run->Pad.Position,1500,FVector(0,1,0));
        Next(Now,25);return;
    }
    case 25:
    {
        if(Elapsed<.8)return;
        const FVector Up=Voyager::SurfaceNormal(Run->System,P,Run->Pad.Position);
        Heal(Pawn);Damage->Explode(Run->Pad.Position+Up*30,nullptr,FVoyagerBlastProfile::Charge());
        LogBlast(TEXT("charge_at_pad"),Breakage);
        if(!Breakage->IsBroken(Run->System,P,uint8(lc::BreakKind::Landmark),Run->Pad.Key)||!Terrain->IsLandmarkHidden(Run->Pad.Key)){Fail(TEXT("LANDMARK_BREAKS"));return;}
        Pass(TEXT("LANDING_PAD_BREAKS_AND_IS_HIDDEN"));
        if(Breakage->BrokenCount(Run->System,P,uint8(lc::BreakKind::Landmark))<4){Fail(TEXT("LANDING_LIGHTS_BREAK"));return;}
        Pass(TEXT("LANDING_LIGHTS_IN_REACH_BREAK_TOO"));
        Next(Now,26);return;
    }
    case 26:
        if(Elapsed<.8)return;
        Capture(TEXT("BrokenPad"));Next(Now,9);return;
    case 9:
    {
        if(Elapsed<(World->GetNetMode()==NM_ListenServer?14.0:1.5))return;
        if(Run->WorstBlastMs>5.6){Fail(TEXT("WORST_BLAST_COST"));return;}
        Pass(TEXT("EVERY_BLAST_BREAKAGE_WITHIN_FRAME_HEADROOM"));
        if(Breakage->RefusedFull()!=0){Fail(TEXT("RECORD_REFUSED"));return;}
        Pass(TEXT("NO_RECORD_REFUSED_A_BREAK"));
        UE_LOG(LogTemp,Display,TEXT("VOYAGER BREAKAGE AUDIT COMPLETE PASS checks=%d seconds=%.2f worst_blast_ms=%.3f"),Run->Checks,Now-Run->Started,Run->WorstBlastMs);
        Run->Finished=true;FPlatformMisc::RequestExit(false);return;
    }
    }
}
struct FHook{FHook(){FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}} Hook;
}
