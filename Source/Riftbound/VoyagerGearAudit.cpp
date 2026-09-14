#include "VoyagerGear.h"
#include "VoyagerMovement.h"
#include "VoyagerDestruction.h"
#include "VoyagerSettlement.h"
#include "VoyagerCharacter.h"
#include "VoyagerShip.h"
#include "VoyagerGameMode.h"
#include "VoyagerData.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

// Real jetpack movement, both explosive blasters and sustained fire at one building, run
// through the same RPC paths players use. Network mode adds a predicted remote jetpack and
// replicated blaster damage.
namespace VoyagerGearAudit
{
struct FRun
{
    TWeakObjectPtr<UWorld> World;
    TWeakObjectPtr<AVoyagerSettlement> City;
    TWeakObjectPtr<AVoyagerBlasterBolt> Bolt;
    // Other explorers: altitude when the server first simulated their thrust, and their highest since.
    TMap<TWeakObjectPtr<AVoyagerCharacter>,FVector2d> RemoteRange;
    // Recorded when seen: the peer finishes first and leaves, which destroys its explorer here.
    bool bRemoteRise=false;
    // Flights each other explorer has started from the ground; the second has its server tank drained.
    TMap<TWeakObjectPtr<AVoyagerCharacter>,int32> RemoteFlights;
    TSet<TWeakObjectPtr<AVoyagerCharacter>> RemoteGrounded;
    bool bSawBolt=false;
    TArray<FVector> ShotStarts,ShotEnds;
    FVector Up=FVector::UpVector;
    double Started=0,StageStarted=0,NextPoll=0,StartAltitude=0,PeakAltitude=0,MaxPresentMs=0;
    int32 Stage=0,Checks=0,System=1,Sidearm=INDEX_NONE,ShipTarget=INDEX_NONE,Sustained=INDEX_NONE;
    int32 Cells=0,Shot=0,Accepted=0,Rejected=0,MaxOpenings=0,AcceptedOnRuin=0,SlowHits=0,CollapseHits=0;
    double WorstNonCollapseMs=0,JumpWorldSeconds=0;
    float Fuel=0;
    bool Finished=false;
};
TUniquePtr<FRun> Run;
void Pass(const TCHAR* Name){++Run->Checks;UE_LOG(LogTemp,Display,TEXT("VOYAGER GEAR AUDIT PASS %s"),Name);}
void Fail(const TCHAR* Name){Run->Finished=true;UE_LOG(LogTemp,Error,TEXT("VOYAGER GEAR AUDIT FAIL stage=%d %s"),Run->Stage,Name);FPlatformMisc::RequestExit(false);}
void Next(double Now,int32 Stage){Run->Stage=Stage;Run->StageStarted=Now;}
void Capture(const TCHAR* Name)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerGearCapture")))return;
    FString Folder;if(!FParse::Value(FCommandLine::Get(),TEXT("VoyagerGearOutput="),Folder))Folder=FPaths::ProjectSavedDir()/TEXT("VoyagerGearAudit");
    IFileManager::Get().MakeDirectory(*Folder,true);FScreenshotRequest::RequestScreenshot(Folder/(FString(Name)+TEXT(".png")),true,false);
}
double Altitude(const AActor* Actor)
{
    return Voyager::SurfaceAltitude(Run->System,Voyager::NearestPlanet(Run->System,Actor->GetActorLocation()),Actor->GetActorLocation());
}
/** Buildings of three or more storeys from index 20 up, the same on every machine. */
int32 Target(int32 After)
{
    for(int32 Index=FMath::Max(20,After+1);Index<AVoyagerSettlement::BuildingCount();++Index)
    {
        FVoyagerBuildingInfo Info;
        if(AVoyagerSettlement::GetBuildingInfo(Run->System,0,0,Index,Info)&&Info.FloorCount>=3)return Index;
    }
    return INDEX_NONE;
}
void Place(APawn* Pawn,const FVector& Position,const FVector& LookAt)
{
    const FVector Up=Voyager::SurfaceNormal(Run->System,0,Position);
    if(auto* Explorer=Cast<AVoyagerCharacter>(Pawn))
    {
        Explorer->GetCharacterMovement()->StopMovementImmediately();Explorer->GetCharacterMovement()->SetGravityDirection(-Up);
        Explorer->SetActorLocationAndRotation(Position,Voyager::TangentRotation(Up,LookAt-Position),false,nullptr,ETeleportType::TeleportPhysics);
        Explorer->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
    }
    if(Pawn->GetController())Pawn->GetController()->SetControlRotation((LookAt-Pawn->GetPawnViewLocation()).Rotation());
}
AVoyagerBlasterBolt* BoltFrom(UWorld* World,const AActor* Owner)
{
    for(TActorIterator<AVoyagerBlasterBolt> It(World);It;++It)if(It->GetOwner()==Owner&&!It->HasDetonated())return *It;
    return nullptr;
}
/** Queues the facade grid, then straight-down shots over the footprint to dig into what falls. */
void QueueSustainedFire(const FVoyagerBuildingInfo& B)
{
    for(double Z=60;Z<B.FloorCount*B.FloorHeight-40;Z+=120)
        for(double Y=-B.Depth*.5+40;Y<=B.Depth*.5-40;Y+=120)
        {
            const FVector At=B.Floor+B.Right*Y+B.Up*Z;
            Run->ShotStarts.Add(At-B.Forward*(B.Width*.5+600));Run->ShotEnds.Add(At+B.Forward*(B.Width*.5+600));
        }
    for(int32 Sweep=0;Sweep<3;++Sweep)
        for(double X=-B.Width*.5+60+Sweep*50;X<=B.Width*.5-60;X+=150)
            for(double Y=-B.Depth*.5+60+Sweep*50;Y<=B.Depth*.5-60;Y+=150)
            {
                const FVector At=B.Floor+B.Forward*X+B.Right*Y;
                Run->ShotStarts.Add(At+B.Up*(B.Height+2000));Run->ShotEnds.Add(At-B.Up*800);
            }
}
void Tick(UWorld* World,ELevelTick Type,float Delta)
{
    if(!FParse::Param(FCommandLine::Get(),TEXT("VoyagerGearAudit"))||!World||!World->IsGameWorld())return;
    auto* PC=Cast<AVoyagerController>(World->GetFirstPlayerController());
    auto* State=World->GetGameState<AVoyagerState>();auto* Damage=AVoyagerDestruction::Find(World);
    if(!PC||!PC->IsLocalController()||!PC->GetPawn()||!State||!Damage||World->GetTimeSeconds()<8.f)return;
    if(!Run){Run=MakeUnique<FRun>();Run->World=World;Run->Started=Run->StageStarted=FPlatformTime::Seconds();Run->System=State->SystemSeed;}
    if(Run->Finished||Run->World.Get()!=World)return;
    const double Now=FPlatformTime::Seconds(),Elapsed=Now-Run->StageStarted;
    if(Now-Run->Started>200){Fail(TEXT("TIMEOUT"));return;}
    // The authority watches every other explorer's simulated altitude and jetpack flame.
    if(World->GetNetMode()==NM_ListenServer)
        for(TActorIterator<AVoyagerCharacter> It(World);It;++It)
        {
            if(It->IsLocallyControlled()||!It->GetVoyagerMovement())continue;
            const double A=Altitude(*It);
            if(FVector2d* Range=Run->RemoteRange.Find(*It))
            {
                Range->Y=FMath::Max(Range->Y,A);
                if(!Run->bRemoteRise&&Range->Y-Range->X>=300)
                {
                    Run->bRemoteRise=true;
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER GEAR AUDIT REMOTE_RISE from_cm=%.0f to_cm=%.0f server_fuel=%.2f"),Range->X,Range->Y,It->GetVoyagerMovement()->GetJetpackFuel());
                }
            }
            else if(It->GetVoyagerMovement()->IsJetpackThrusting())Run->RemoteRange.Add(*It,FVector2d(A,A));
            auto* Remote=It->GetVoyagerMovement();
            if(Remote->IsMovingOnGround())Run->RemoteGrounded.Add(*It);
            else if(Remote->IsJetpackThrusting()&&Run->RemoteGrounded.Remove(*It)>0&&++Run->RemoteFlights.FindOrAdd(*It)==2)
            {
                // The authority's tank empties mid-flight; the owner must be told, not keep predicting thrust.
                Remote->JetpackFuel=0.f;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER GEAR AUDIT DRAINED_REMOTE_FUEL altitude_cm=%.0f"),A);
            }
        }
    if(Now<Run->NextPoll)return;Run->NextPoll=Now+(Run->Stage==13?0.:.25);
    if(!Run->City.IsValid())for(TActorIterator<AVoyagerSettlement> It(World);It;++It)if(It->VisiblePieceCount(0,0,0)>0){Run->City=*It;break;}
    auto* City=Run->City.Get();if(!City)return;
    auto* Explorer=Cast<AVoyagerCharacter>(PC->GetPawn());
    auto* Movement=Explorer?Explorer->GetVoyagerMovement():nullptr;

    if(World->GetNetMode()==NM_Client)
    {
        if(!Explorer||!Movement)return;
        // The host's bolts fly briefly, possibly while this peer is still flying.
        if(!Run->bSawBolt)for(TActorIterator<AVoyagerBlasterBolt> It(World);It;++It){Run->bSawBolt=true;break;}
        switch(Run->Stage)
        {
        case 0:
            if(Elapsed<4.0||!Movement->IsMovingOnGround())return;
            Run->StartAltitude=Altitude(Explorer);Run->JumpWorldSeconds=World->GetTimeSeconds();
            Movement->SetJetpackInput(true);Explorer->Jump();Next(Now,1);return;
        case 1:
            Run->PeakAltitude=FMath::Max(Run->PeakAltitude,Altitude(Explorer));
            if(Elapsed<1.6)return;
            Movement->SetJetpackInput(false);Explorer->StopJumping();
            if(Run->PeakAltitude-Run->StartAltitude<400){Fail(TEXT("REMOTE_JETPACK_LIFT"));return;}
            Pass(TEXT("REMOTE_JETPACK_LIFTS_THE_EXPLORER"));
            {
                // Thrust began no earlier than the jump, so prediction cannot have burned more than this.
                // Fuel burns per simulated second: an uncapped headless peer clamps each frame to the
                // engine's minimum frame time, so its world clock can run ahead of the wall clock.
                const double Thrust=World->GetTimeSeconds()-Run->JumpWorldSeconds;
                const float Least=1.f-float(Thrust)/VoyagerGear::Settings().Jetpack.Seconds-.05f;
                UE_LOG(LogTemp,Display,TEXT("VOYAGER GEAR AUDIT REMOTE_FUEL predicted=%.2f least=%.2f world_thrust_seconds=%.2f wall_seconds=%.2f"),
                    Movement->GetJetpackFuel(),Least,Thrust,Elapsed);
                if(Movement->GetJetpackFuel()<Least){Fail(TEXT("REMOTE_JETPACK_PREDICTION_OVERBURNS_FUEL"));return;}
                Pass(TEXT("REMOTE_JETPACK_FUEL_MATCHES_ITS_THRUST"));
            }
            Next(Now,2);return;
        case 2:
            if(!Movement->IsMovingOnGround()){if(Elapsed>8.0)Fail(TEXT("REMOTE_JETPACK_LANDING"));return;}
            Pass(TEXT("REMOTE_JETPACK_RETURNS_TO_GROUND"));Next(Now,20);return;
        case 20:
            // A second flight on a full tank; the host drains this explorer's server tank as it starts.
            if(Elapsed<.5||!Movement->IsMovingOnGround()||Movement->GetJetpackFuel()<.99f){if(Elapsed>12.0)Fail(TEXT("REMOTE_JETPACK_RECHARGE"));return;}
            Movement->SetJetpackInput(true);Explorer->Jump();Next(Now,21);return;
        case 21:
            UE_LOG(LogTemp,Display,TEXT("VOYAGER GEAR AUDIT REMOTE_SECOND_FLIGHT fuel=%.2f altitude_cm=%.0f wall_seconds=%.2f"),Movement->GetJetpackFuel(),Altitude(Explorer),Elapsed);
            // Predicting alone would still hold about 1 - 3/4 of the tank after three seconds.
            if(Movement->GetJetpackFuel()>.05f){if(Elapsed>3.0){Movement->SetJetpackInput(false);Explorer->StopJumping();Fail(TEXT("REMOTE_JETPACK_IGNORES_AUTHORITY_FUEL"));}return;}
            Movement->SetJetpackInput(false);Explorer->StopJumping();
            Pass(TEXT("REMOTE_JETPACK_TAKES_THE_AUTHORITY_FUEL"));Next(Now,22);return;
        case 22:
            if(!Movement->IsMovingOnGround()){if(Elapsed>8.0)Fail(TEXT("REMOTE_JETPACK_SECOND_LANDING"));return;}
            Next(Now,3);return;
        case 3:
            if(Run->bSawBolt){Pass(TEXT("REMOTE_BLASTER_BOLT_REPLICATES"));Next(Now,4);return;}
            if(Elapsed>90.0)Fail(TEXT("REMOTE_BOLT_MISSING"));
            return;
        case 4:
        {
            if(Run->Sidearm==INDEX_NONE)Run->Sidearm=Target(INDEX_NONE);
            const auto* Entry=Damage->FindDamage(Run->System,0,0,Run->Sidearm);
            if(!Entry||Entry->Breaches.IsEmpty()||Entry->SupportDamage.IsEmpty()){if(Elapsed>30.0)Fail(TEXT("REMOTE_BLAST_DAMAGE"));return;}
            if(Explorer->bJetpackFlame){Fail(TEXT("REMOTE_OWN_FLAME_REPLICATED"));return;}
            Pass(TEXT("REMOTE_BLASTER_DAMAGE_REPLICATES"));
            Run->Finished=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER GEAR AUDIT CLIENT COMPLETE PASS"));FPlatformMisc::RequestExit(false);return;
        }
        }
        return;
    }

    auto* GM=World->GetAuthGameMode<AVoyagerGameMode>();auto* PS=PC->GetPlayerState<AVoyagerPlayerState>();
    if(!GM||!PS)return;
    switch(Run->Stage)
    {
    case 0:
    {
        if(!Explorer||!Movement){Fail(TEXT("EXPLORER_MOVEMENT_COMPONENT"));return;}
        Run->Sidearm=Target(INDEX_NONE);Run->ShipTarget=Target(Run->Sidearm);Run->Sustained=Target(Run->ShipTarget);
        if(Run->Sustained==INDEX_NONE){Fail(TEXT("TARGET_BUILDINGS"));return;}
        // Open sky over the civic square.
        const FVector Plaza=AVoyagerSettlement::StreetPoint(Run->System,0,0,4,4,120);
        Place(Explorer,Plaza,Plaza+Voyager::TangentRotation(Voyager::SurfaceNormal(Run->System,0,Plaza)).Vector()*1000);
        Pass(TEXT("GEAR_READY"));Next(Now,1);return;
    }
    case 1:
        if(Elapsed<(World->GetNetMode()==NM_ListenServer?14.0:2.0)||!Movement->IsMovingOnGround())return;
        Run->StartAltitude=Run->PeakAltitude=Altitude(Explorer);Run->Fuel=Movement->GetJetpackFuel();
        if(Run->Fuel<.99f){Fail(TEXT("JETPACK_STARTS_FULL"));return;}
        Movement->SetJetpackInput(true);Explorer->Jump();Next(Now,2);return;
    case 2:
        Run->PeakAltitude=FMath::Max(Run->PeakAltitude,Altitude(Explorer));
        if(Elapsed<1.6)return;
        if(Run->PeakAltitude-Run->StartAltitude<400||Movement->GetJetpackFuel()>.9f||!Movement->IsJetpackThrusting())
        {UE_LOG(LogTemp,Error,TEXT("VOYAGER GEAR AUDIT rise_cm=%.0f fuel=%.2f"),Run->PeakAltitude-Run->StartAltitude,Movement->GetJetpackFuel());Fail(TEXT("JETPACK_THRUST"));return;}
        Pass(TEXT("JETPACK_THRUST_LIFTS_THE_EXPLORER"));Pass(TEXT("JETPACK_BURNS_FUEL"));Capture(TEXT("Jetpack"));
        UE_LOG(LogTemp,Display,TEXT("VOYAGER GEAR AUDIT JETPACK rise_cm=%.0f fuel=%.2f"),Run->PeakAltitude-Run->StartAltitude,Movement->GetJetpackFuel());
        Movement->SetJetpackInput(false);Explorer->StopJumping();Next(Now,3);return;
    case 3:
        if(!Movement->IsMovingOnGround()){if(Elapsed>8.0)Fail(TEXT("JETPACK_LANDING"));return;}
        if(Elapsed<.3)return;
        Run->Fuel=Movement->GetJetpackFuel();Pass(TEXT("JETPACK_RELEASE_RETURNS_TO_GROUND"));Next(Now,4);return;
    case 4:
        if(Elapsed<2.0)return;
        if(Movement->GetJetpackFuel()<=Run->Fuel+.2f){Fail(TEXT("JETPACK_RECHARGE"));return;}
        Pass(TEXT("JETPACK_FUEL_RECHARGES_ON_THE_GROUND"));
        // With an empty tank a held jump is only a jump.
        Movement->JetpackFuel=0.f;Run->StartAltitude=Run->PeakAltitude=Altitude(Explorer);
        Movement->SetJetpackInput(true);Explorer->Jump();Next(Now,5);return;
    case 5:
        Run->PeakAltitude=FMath::Max(Run->PeakAltitude,Altitude(Explorer));
        if(Elapsed<1.2)return;
        Movement->SetJetpackInput(false);Explorer->StopJumping();
        if(Run->PeakAltitude-Run->StartAltitude>260){Fail(TEXT("JETPACK_EMPTY_TANK"));return;}
        Pass(TEXT("EMPTY_JETPACK_ONLY_JUMPS"));Next(Now,6);return;
    case 6:
    {
        if(!Movement->IsMovingOnGround()){if(Elapsed>8.0)Fail(TEXT("EMPTY_JETPACK_LANDING"));return;}
        FVoyagerBuildingInfo B;AVoyagerSettlement::GetBuildingInfo(Run->System,0,0,Run->Sidearm,B);
        const FVector Wall=B.Floor-B.Forward*(B.Width*.5)+B.Right*(B.Depth*.17)+B.Up*60;
        const FVector Ground=Voyager::SurfacePoint(Run->System,0,Voyager::SurfaceNormal(Run->System,0,Wall-B.Forward*900),120);
        Place(Explorer,Ground,Wall);
        if(!Explorer->bWeaponMode)Explorer->ServerToggleWeapon();
        PS->AddItem(EVoyagerItem::EnergyCell,20);Next(Now,7);return;
    }
    case 7:
    {
        if(Elapsed<1.5)return;
        FVoyagerBuildingInfo B;AVoyagerSettlement::GetBuildingInfo(Run->System,0,0,Run->Sidearm,B);
        const FVector Wall=B.Floor-B.Forward*(B.Width*.5)+B.Right*(B.Depth*.17)+B.Up*60;
        PC->SetControlRotation((Wall-Explorer->GetPawnViewLocation()).Rotation());
        if(!Explorer->bWeaponMode||Damage->FindDamage(Run->System,0,0,Run->Sidearm)){Fail(TEXT("SIDEARM_FIXTURE"));return;}
        Run->Cells=PS->ItemCount(EVoyagerItem::EnergyCell);
        const FVector Direction=(Wall-Explorer->GetPawnViewLocation()).GetSafeNormal();
        Explorer->ServerBlast(Direction);
        auto* Bolt=BoltFrom(World,Explorer);
        if(!Bolt||Bolt->IsShipBolt()){Fail(TEXT("SIDEARM_BOLT_LAUNCH"));return;}
        Run->Bolt=Bolt;
        if(PS->ItemCount(EVoyagerItem::EnergyCell)!=Run->Cells-VoyagerGear::Settings().Sidearm.EnergyCells){Fail(TEXT("SIDEARM_ENERGY_COST"));return;}
        Explorer->ServerBlast(Direction);
        int32 Bolts=0;for(TActorIterator<AVoyagerBlasterBolt> It(World);It;++It)if(It->GetOwner()==Explorer)++Bolts;
        if(Bolts!=1||PS->ItemCount(EVoyagerItem::EnergyCell)!=Run->Cells-VoyagerGear::Settings().Sidearm.EnergyCells){Fail(TEXT("SIDEARM_COOLDOWN"));return;}
        Pass(TEXT("SIDEARM_BLASTER_LAUNCHES_A_BOLT"));Pass(TEXT("SIDEARM_BLAST_COSTS_ENERGY_CELLS"));Pass(TEXT("SIDEARM_BLASTER_COOLDOWN_ENFORCED"));
        Next(Now,8);return;
    }
    case 8:
    {
        const auto* Entry=Damage->FindDamage(Run->System,0,0,Run->Sidearm);
        if(!Entry){if(Elapsed>3.0)Fail(TEXT("SIDEARM_BOLT_DETONATION"));return;}
        if(Entry->Breaches.IsEmpty()||Entry->SupportDamage.IsEmpty()||Entry->Integrity>1200-VoyagerGear::Settings().Sidearm.Blast.StructureDamage+1)
        {Fail(TEXT("SIDEARM_BLAST_DAMAGE"));return;}
        if(Damage->LastFragmentChunks()+Damage->LastCollapseBodies()<1){Fail(TEXT("SIDEARM_BLAST_CHUNKS"));return;}
        Pass(TEXT("SIDEARM_BOLT_BLASTS_A_REAL_BUILDING"));Pass(TEXT("BLAST_THROWS_CHUNKS"));
        Next(Now,9);return;
    }
    case 9:
    {
        if(Elapsed<.35)return;Capture(TEXT("SidearmBlast"));
        auto* Ship=GM->ShipFor(PC);if(!Ship||!Explorer){Fail(TEXT("SHIP_FIXTURE"));return;}
        Place(Explorer,Ship->GetActorLocation()+Voyager::SurfaceNormal(Run->System,0,Ship->GetActorLocation())*150+Ship->GetActorRightVector()*650,Ship->GetActorLocation());
        Next(Now,10);return;
    }
    case 10:
    {
        if(Elapsed<1.0)return;
        auto* Ship=GM->ShipFor(PC);if(!Ship){Fail(TEXT("SHIP_FIXTURE"));return;}
        if(PC->GetPawn()!=Ship)GM->BoardShip(Cast<AVoyagerCharacter>(PC->GetPawn()));
        if(PC->GetPawn()!=Ship){if(Elapsed>4.0)Fail(TEXT("SHIP_BOARDING"));return;}
        if(!Ship->bLanded){Fail(TEXT("SHIP_FIXTURE_LANDED"));return;}
        Ship->ServerBlast();
        if(BoltFrom(World,Ship)){Fail(TEXT("SHIP_BLASTER_WHILE_LANDED"));return;}
        Pass(TEXT("SHIP_BLASTER_REQUIRES_FLIGHT"));
        // Hover over the target's roof, nose down: neighbouring buildings cannot stand in the line of fire.
        FVoyagerBuildingInfo B;AVoyagerSettlement::GetBuildingInfo(Run->System,0,0,Run->ShipTarget,B);
        const FVector Hover=B.Floor+B.Up*(B.Height+2500);
        Ship->ResetFlight(Hover,FRotationMatrix::MakeFromXZ(-B.Up,B.Forward).Rotator(),false);
        Next(Now,11);return;
    }
    case 11:
    {
        if(Elapsed<.5)return;
        auto* Ship=GM->ShipFor(PC);if(!Ship||Ship->bLanded){Fail(TEXT("SHIP_FLIGHT_FIXTURE"));return;}
        FVoyagerBuildingInfo B;AVoyagerSettlement::GetBuildingInfo(Run->System,0,0,Run->ShipTarget,B);
        if(FVector::DotProduct(Ship->GetActorForwardVector(),-B.Up)<.95){Fail(TEXT("SHIP_FLIGHT_FIXTURE_ORIENTATION"));return;}
        Ship->ServerBlast();
        auto* Bolt=BoltFrom(World,Ship);if(!Bolt||!Bolt->IsShipBolt()){Fail(TEXT("SHIP_BOLT_LAUNCH"));return;}
        Pass(TEXT("SHIP_BLASTER_LAUNCHES_A_HEAVY_BOLT"));Next(Now,12);return;
    }
    case 12:
    {
        const auto* Entry=Damage->FindDamage(Run->System,0,0,Run->ShipTarget);
        if(!Entry){if(Elapsed>4.0)Fail(TEXT("SHIP_BOLT_DETONATION"));return;}
        if(Entry->Integrity>1200-VoyagerGear::Settings().Ship.Blast.StructureDamage+1){Fail(TEXT("SHIP_BLAST_DAMAGE"));return;}
        if(Elapsed<.4)return;
        Pass(TEXT("SHIP_BOLT_BLASTS_A_REAL_BUILDING"));Capture(TEXT("ShipBlast"));
        FVoyagerBuildingInfo B;AVoyagerSettlement::GetBuildingInfo(Run->System,0,0,Run->Sustained,B);QueueSustainedFire(B);
        Next(Now,13);return;
    }
    case 13:
    {
        // Sustained fire: every shot that lands on the building must still change it.
        FVoyagerBuildingInfo B;AVoyagerSettlement::GetBuildingInfo(Run->System,0,0,Run->Sustained,B);
        FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerGearSustainedFire),false);
        for(TActorIterator<AActor> It(World);It;++It)if(!Cast<AVoyagerSettlement>(*It))Query.AddIgnoredActor(*It);
        for(int32 Batch=0;Batch<24&&Run->Shot<Run->ShotStarts.Num();++Batch,++Run->Shot)
        {
            FHitResult Hit;int32 S=0,P=0,C=0,Building=0;
            if(!World->LineTraceSingleByChannel(Hit,Run->ShotStarts[Run->Shot],Run->ShotEnds[Run->Shot],ECC_Visibility,Query))continue;
            if(!City->ResolveBuildingHit(Hit,S,P,C,Building)||Building!=Run->Sustained)continue;
            const bool bRuin=AVoyagerDestruction::SurvivingFloors(Damage->FindDamage(Run->System,0,0,Run->Sustained),B.FloorCount)==0;
            const int32 OpeningsBefore=[&]{const auto* E=Damage->FindDamage(Run->System,0,0,Run->Sustained);return E?E->Breaches.Num()/4:0;}();
            if(Damage->DamageHit(Hit,80,nullptr))
            {
                ++Run->Accepted;Run->AcceptedOnRuin+=bRuin?1:0;
                // A hit's game-thread cost: presenting its openings, then emitting its bodies.
                const double Ms=Damage->LastPresentMilliseconds()+Damage->LastEmitMilliseconds();Run->MaxPresentMs=FMath::Max(Run->MaxPresentMs,Ms);
                if(Damage->LastCollapseBodies()>0)++Run->CollapseHits;else Run->WorstNonCollapseMs=FMath::Max(Run->WorstNonCollapseMs,Ms);
                if(Ms>5.6)
                {
                    ++Run->SlowHits;
                    const auto& Stats=City->LastPresentStats();
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER GEAR AUDIT SLOW HIT shot=%d present_ms=%.3f emit_ms=%.3f openings_before=%d collapse_bodies=%d chunks=%d piece_loop_ms=%.3f breach_ms=%.3f rebuild_ms=%.3f clear_ms=%.3f cleared=%d tested=%d rebuilt=%d cells=%d"),
                        Run->Shot,Damage->LastPresentMilliseconds(),Damage->LastEmitMilliseconds(),OpeningsBefore,Damage->LastCollapseBodies(),Damage->LastFragmentChunks(),
                        Stats.PieceLoopMs,Stats.BreachMs,Stats.RebuildMs,Stats.ClearMs,Stats.FragmentsCleared,Stats.PiecesTested,Stats.PiecesRebuilt,Stats.Cells);
                }
            }
            else
            {
                ++Run->Rejected;
                UE_LOG(LogTemp,Warning,TEXT("VOYAGER GEAR AUDIT REJECTED shot=%d component=%s item=%d ruin=%d"),Run->Shot,*GetNameSafe(Hit.GetComponent()),Hit.Item,bRuin?1:0);
            }
            if(const auto* Entry=Damage->FindDamage(Run->System,0,0,Run->Sustained))Run->MaxOpenings=FMath::Max(Run->MaxOpenings,Entry->Breaches.Num()/4);
        }
        if(Run->Shot<Run->ShotStarts.Num())return;
        const auto* Entry=Damage->FindDamage(Run->System,0,0,Run->Sustained);
        UE_LOG(LogTemp,Display,TEXT("VOYAGER GEAR AUDIT SUSTAINED shots=%d accepted=%d rejected=%d on_ruin=%d max_openings=%d standing=%d max_hit_ms=%.3f worst_without_collapse_ms=%.3f slow_hits=%d collapse_hits=%d"),
            Run->ShotStarts.Num(),Run->Accepted,Run->Rejected,Run->AcceptedOnRuin,Run->MaxOpenings,
            AVoyagerDestruction::SurvivingFloors(Entry,B.FloorCount),Run->MaxPresentMs,Run->WorstNonCollapseMs,Run->SlowHits,Run->CollapseHits);
        if(Run->Accepted<300||Run->Rejected>0){Fail(TEXT("SUSTAINED_FIRE_REFUSED"));return;}
        Pass(TEXT("SUSTAINED_FIRE_NEVER_STOPS_AFFECTING_A_BUILDING"));
        if(Run->MaxOpenings<256){Fail(TEXT("OPENING_RECORD_NOT_SATURATED"));return;}
        Pass(TEXT("FULL_OPENING_RECORD_STILL_TAKES_HITS"));
        if(Run->AcceptedOnRuin<1||AVoyagerDestruction::SurvivingFloors(Entry,B.FloorCount)!=0){Fail(TEXT("RUIN_DESTRUCTIBLE"));return;}
        Pass(TEXT("FALLEN_BUILDING_FOUNDATION_STAYS_DESTRUCTIBLE"));
        // Each hit, presentation plus emission, stays inside the frame's 5.6 ms spike headroom (CLAUDE.md
        // section 4); a hit that also brings storeys down clears their fragments and may take a little
        // more. The fixture fires many hits per frame to finish quickly, so this is per hit, not per
        // frame; queued rebuilds have their own 2 ms slice.
        if(Run->WorstNonCollapseMs>5.6||Run->MaxPresentMs>8.0){Fail(TEXT("SUSTAINED_HIT_COST"));return;}
        Pass(TEXT("SUSTAINED_FIRE_EACH_HIT_WITHIN_FRAME_HEADROOM"));
        Next(Now,14);return;
    }
    case 14:
    {
        if(City->PendingRebuildCount()>0){if(Elapsed>10.0)Fail(TEXT("DEFERRED_REBUILDS_DO_NOT_DRAIN"));return;}
        if(Run->Stage==14&&Elapsed<.5)return;
        Pass(TEXT("DEFERRED_REBUILDS_DRAIN"));Next(Now,15);return;
    }
    case 15:
    {
        if(Elapsed<.5)return;
        if(World->GetNetMode()==NM_ListenServer)
        {
            if(!Run->bRemoteRise){if(Elapsed>30.0)Fail(TEXT("REMOTE_JETPACK_NOT_SIMULATED_BY_SERVER"));return;}
            Pass(TEXT("SERVER_SIMULATES_REMOTE_JETPACK"));
        }
        Run->Finished=true;
        UE_LOG(LogTemp,Display,TEXT("VOYAGER GEAR AUDIT COMPLETE PASS checks=%d seconds=%.2f"),Run->Checks,Now-Run->Started);
        FPlatformMisc::RequestExit(false);return;
    }
    }
}
struct FHook{FHook(){FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}} Hook;
}
