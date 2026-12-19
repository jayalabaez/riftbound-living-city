#include "VoyagerCharacter.h"
#include "VoyagerCitizen.h"
#include "VoyagerUrbanTraffic.h"
#include "VoyagerSettlement.h"
#include "VoyagerGameMode.h"
#include "VoyagerData.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Misc/CommandLine.h"

// Explicit automation fixtures relocate the camera between test cases. Normal
// travel and the doorway traversal below use the ordinary movement component.
void AVoyagerController::RunCityAudit(float DeltaSeconds)
{
    if(!HasAuthority()||TestStage>=90||TestTime<5)return;
    auto* Explorer=Cast<AVoyagerCharacter>(GetPawn());
    auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!Explorer||!State)return;
    if(TestStage==0){int32 FirstCase=0;if(FParse::Value(FCommandLine::Get(),TEXT("VoyagerCityAuditCase="),FirstCase)&&FirstCase>0&&FirstCase<=6){TestStage=FirstCase*4;StageStarted=TestTime;}}
    const int32 RemotePlanet=Voyager::CityPlanet(State->SystemSeed,4),RemoteSite=Voyager::CitySite(State->SystemSeed,4);
    if(TestStage==24)bCityAuditSawIndoor=false;
    if(TestStage>=25&&TestStage<=29)
        for(TActorIterator<AVoyagerCitizen> It(GetWorld());It;++It)
            if(It->PlanetIndex()==RemotePlanet&&It->SiteIndex()==RemoteSite&&It->IsIndoors())bCityAuditSawIndoor=true;
    const double Elapsed=TestTime-StageStarted;
    auto Advance=[this](){++TestStage;StageStarted=TestTime;};
    auto Fail=[this](const TCHAR* Why)
    {UE_LOG(LogTemp,Error,TEXT("VOYAGER CITY AUDIT FAIL %s stage=%d"),Why,TestStage);TestStage=99;};
    auto Capture=[this]()
    {if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))ConsoleCommand(TEXT("HighResShot 1"));};
    auto Place=[&](FVector Location,FVector Up,FVector Forward,bool bWalking)
    {
        Explorer->SetBase(static_cast<FMovementBaseInterfaceData*>(nullptr));
        Explorer->GetCharacterMovement()->StopMovementImmediately();
        const FRotator Facing=Voyager::TangentRotation(Up,Forward);
        Explorer->SetActorLocationAndRotation(Location,Facing,false,nullptr,ETeleportType::TeleportPhysics);
        Explorer->GetCharacterMovement()->SetGravityDirection(-Up);
        Explorer->GetCharacterMovement()->SetMovementMode(bWalking?MOVE_Falling:MOVE_Flying);
        SetControlRotation(Facing);
    };
    auto Walk=[&](FVector Target,FVector Up,double StopDistance=65)
    {
        const FVector Offset=FVector::VectorPlaneProject(Target-Explorer->GetActorLocation(),Up);
        if(Offset.Size()>StopDistance)Explorer->AddMovementInput(Offset.GetSafeNormal(),1);
        return Offset.Size();
    };

    // Six different rooms at the arrival settlement, then a remote spherical site.
    if(TestStage<28)
    {
        const int32 Case=TestStage/4,Phase=TestStage%4;
        auto CaseBuilding=[&](int32 Which,int32& OutPlanet,int32& OutSite)
        {
            OutPlanet=Which==6?RemotePlanet:0;OutSite=Which==6?RemoteSite:0;
            for(int32 I=0;I<AVoyagerSettlement::BuildingCount();++I){FVoyagerBuildingInfo Candidate;if(AVoyagerSettlement::GetBuildingInfo(State->SystemSeed,OutPlanet,OutSite,I,Candidate)&&Candidate.Role==(Which==6?4:Which))return I;}
            return int32(INDEX_NONE);
        };
        auto DoorOpenness=[&](int32 DoorPlanet,int32 DoorSite,int32 Building)
        {
            for(TActorIterator<AVoyagerSettlement> It(GetWorld());It;++It)return It->DoorOpenness(DoorPlanet,DoorSite,Building);
            return -1.f;
        };
        int32 Planet=0,Site=0;
        const int32 Index=CaseBuilding(Case,Planet,Site);
        FVoyagerBuildingInfo B;
        if(!AVoyagerSettlement::GetBuildingInfo(State->SystemSeed,Planet,Site,Index,B))
        {Fail(TEXT("BUILDING_DESCRIPTION"));return;}
        if(Phase==0)
        {
            CityAuditStep=0;
            Place(B.DoorOutside+B.Up*150,B.Up,B.Right,true);
            TestStart=B.DoorOutside;
            Advance();return;
        }
        if(Phase==1)
        {
            if(Elapsed<4)return;
            if(Case>0&&CityAuditStep==0)
            {
                // The last building's entrance was left at least four seconds ago.
                int32 PreviousPlanet=0,PreviousSite=0;
                const int32 Previous=CaseBuilding(Case-1,PreviousPlanet,PreviousSite);
                const float Left=DoorOpenness(PreviousPlanet,PreviousSite,Previous);
                if(Left>0)
                {
                    // A live resident has the same automatic-door access as the player.
                    // Do not demand that the leaves close on an occupied doorway.
                    FVoyagerBuildingInfo PreviousInfo;
                    AVoyagerSettlement::GetBuildingInfo(State->SystemSeed,PreviousPlanet,PreviousSite,Previous,PreviousInfo);
                    const FVector Centre=PreviousInfo.Floor-PreviousInfo.Right*(PreviousInfo.Depth*.5)+PreviousInfo.Up*120.;
                    int32 Walkers=0;
                    for(TActorIterator<AVoyagerCitizen> It(GetWorld());It;++It)if(It->IsAlive())
                    {
                        const FVector D=It->GetActorLocation()-Centre;const double Z=FVector::DotProduct(D,PreviousInfo.Up);
                        if(FMath::Abs(Z)<260.&&(D-PreviousInfo.Up*Z).SizeSquared()<FMath::Square(420.))++Walkers;
                    }
                    if(Walkers==0&&Elapsed<8)return; // allow a departed walker's hold/closing animation
                    if(Walkers==0){UE_LOG(LogTemp,Error,TEXT("VOYAGER CITY AUDIT DOOR building=%d openness=%.3f walkers=0"),Previous,Left);Fail(TEXT("DOOR_DID_NOT_CLOSE"));return;}
                    UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY AUDIT PASS DOOR_HELD_FOR_CITIZEN case=%d building=%d walkers=%d openness=%.3f"),Case-1,Previous,Walkers,Left);
                }
                else UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY AUDIT PASS DOOR_CLOSED case=%d building=%d openness=%.3f"),Case-1,Previous,Left);
            }
            if(CityAuditStep==0)
            {
                // Facade and closed entrance, seen from the approach, before walking in.
                if(Case<=4)Capture();
                CityAuditStep=-1;
            }
            const double Distance=Walk(B.DoorInside+B.Up*90,B.Up);
            if(Elapsed>18)
            {
                UE_LOG(LogTemp,Error,TEXT("VOYAGER CITY AUDIT POSITION player=%s target=%s remaining=%.1f ground=%d"),*Explorer->GetActorLocation().ToString(),*B.DoorInside.ToString(),Distance,Explorer->GetCharacterMovement()->IsMovingOnGround());
                Fail(TEXT("WALK_THROUGH_DOOR"));return;
            }
            if(Distance<85)
            {
                if(!Explorer->GetCharacterMovement()->IsMovingOnGround())return;
                // The automatic entrance must have opened for the player walking through it.
                const float Open=DoorOpenness(Planet,Site,Index);
                if(Open<.95f){UE_LOG(LogTemp,Error,TEXT("VOYAGER CITY AUDIT DOOR building=%d openness=%.3f"),Index,Open);Fail(TEXT("DOOR_DID_NOT_OPEN"));return;}
                UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY AUDIT PASS DOOR_OPENED case=%d building=%d openness=%.3f"),Case,Index,Open);
                UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY AUDIT PASS DOOR_ENTRY case=%d role=%d planet=%d site=%d walked_cm=%.1f"),Case,B.Role,Planet,Site,FVector::Dist(TestStart,Explorer->GetActorLocation()));
                Advance();
            }
            return;
        }
        if(Phase==2)
        {
            if(Case==4&&CityAuditStep>0)
            {
                TArray<FVector> Stairs;
                if(!AVoyagerSettlement::GetStairRoute(State->SystemSeed,Planet,Site,Index,0,Stairs)||Stairs.Num()!=4){Fail(TEXT("STAIR_ROUTE_MISSING"));return;}
                // Cross behind the open door leaves, then approach the stair mouth
                // along its own lane. Cutting laterally at Y+140 hits an open leaf.
                const FVector Front=B.Floor+B.Right*(-B.Depth*.5+270);
                const FVector Approach=Front+B.Forward*(B.Width*.5-480);
                const TArray<FVector> Route{Front,Approach,Stairs[0],Stairs[1],Stairs[2],Stairs[3],Stairs[2],Stairs[1],Stairs[0],Approach,Front,B.InteriorPoint};
                const FVector Goal=Route[CityAuditStep-1];
                const double Remaining=Walk(Goal+B.Up*90,B.Up,15);
                if(Elapsed>12){FHitResult Block;FCollisionQueryParams Q;Q.AddIgnoredActor(Explorer);
                    GetWorld()->SweepSingleByChannel(Block,Explorer->GetActorLocation(),Goal+B.Up*90,Explorer->GetActorQuat(),ECC_Pawn,FCollisionShape::MakeCapsule(34,88),Q);
                    UE_LOG(LogTemp,Error,TEXT("VOYAGER CITY STAIR step=%d player=%s goal=%s obstruction=%s base=%s"),CityAuditStep,*Explorer->GetActorLocation().ToString(),*Goal.ToString(),*GetNameSafe(Block.GetComponent()),*GetNameSafe(Explorer->GetCharacterMovement()->CurrentFloor.HitResult.GetComponent()));Fail(TEXT("CONNECTED_STAIRS_BLOCKED"));return;}
                if(Remaining<25)
                {
                    if(CityAuditStep==6)
                    {
                        const double Height=FVector::DotProduct(Explorer->GetActorLocation()-B.Floor,B.Up);
                        if(Height<B.FloorHeight+60||!Explorer->GetCharacterMovement()->IsMovingOnGround())
                        {Fail(TEXT("UPPER_FLOOR_NOT_REACHED"));return;}
                        UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY AUDIT PASS CONNECTED_STAIRS capsule_height_cm=%.1f"),Height);
                        SetControlRotation(FRotationMatrix::MakeFromXZ((-B.Forward-B.Right*.45-B.Up*.25).GetSafeNormal(),B.Up).Rotator());
                        Capture();
                    }
                    Explorer->GetCharacterMovement()->StopMovementImmediately();
                    ++CityAuditStep;StageStarted=TestTime;
                    if(CityAuditStep>Route.Num())Advance();
                }
                return;
            }
            const double Distance=Walk(B.InteriorPoint+B.Up*90,B.Up);
            if(Elapsed>10){Fail(TEXT("INTERIOR_CORRIDOR_BLOCKED"));return;}
            if(Distance<90)
            {
                Explorer->GetCharacterMovement()->StopMovementImmediately();
                if(AVoyagerSettlement::FindBuildingAt(State->SystemSeed,Planet,Site,Explorer->GetActorLocation())!=Index)
                {Fail(TEXT("INTERIOR_VOLUME"));return;}
                SetControlRotation(Voyager::TangentRotation(B.Up,B.Forward+B.Right*.35));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY AUDIT PASS WALKABLE_ROOM case=%d name=%s"),Case,*B.Name);
                Capture();
                if(Case==4){CityAuditStep=1;StageStarted=TestTime;}else Advance();
            }
            return;
        }
        if(Phase==3)
        {
            if(Elapsed<1.0)return;
            const double Distance=Walk(B.DoorOutside+B.Up*90,B.Up);
            if(Elapsed>12){
                FHitResult Hit;FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerExitAudit),false,Explorer);
                GetWorld()->SweepSingleByChannel(Hit,Explorer->GetActorLocation()+B.Up*5,B.DoorOutside+B.Up*115,Explorer->GetActorQuat(),ECC_Pawn,
                    FCollisionShape::MakeCapsule(34,88),Query);
                UE_LOG(LogTemp,Error,TEXT("VOYAGER CITY EXIT player=%s target=%s building=%d actor=%s component=%s item=%d impact=%s"),*Explorer->GetActorLocation().ToString(),*B.DoorOutside.ToString(),Index,*GetNameSafe(Hit.GetActor()),*GetNameSafe(Hit.GetComponent()),Hit.Item,*Hit.ImpactPoint.ToString());
                UE_LOG(LogTemp,Error,TEXT("VOYAGER CITY EXIT local=%s width=%.2f depth=%.2f normal=%s penetration=%d"),*B.Rotation.UnrotateVector(Explorer->GetActorLocation()-B.Floor).ToString(),B.Width,B.Depth,*Hit.Normal.ToString(),Hit.bStartPenetrating);
                Capture();Fail(TEXT("EXIT_CORRIDOR_BLOCKED"));return;}
            if(Distance<100)
            {
                if(AVoyagerSettlement::FindBuildingAt(State->SystemSeed,Planet,Site,Explorer->GetActorLocation())==Index)
                {Fail(TEXT("DID_NOT_EXIT_ROOM"));return;}
                UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY AUDIT PASS DOOR_EXIT case=%d grounded=%d"),Case,Explorer->GetCharacterMovement()->IsMovingOnGround());
                Explorer->GetCharacterMovement()->StopMovementImmediately();
                if(Case==0)
                {
                    // Look back at the entrance while its leaves are still held open.
                    SetControlRotation(Voyager::TangentRotation(B.Up,B.Right).Quaternion().Rotator());
                    Capture();
                }
                Advance();
            }
            return;
        }
    }
    if(TestStage==28)
    {
        if(Elapsed<2)return;
        LifeAuditPositions.Empty();
        for(TActorIterator<AVoyagerCitizen> It(GetWorld());It;++It)LifeAuditPositions.Add(*It,It->GetActorLocation());
        if(LifeAuditPositions.Num()<12||LifeAuditPositions.Num()>AVoyagerCitizenManager::MaximumPopulation){Fail(TEXT("BOUNDED_POPULATION"));return;}
        Advance();return;
    }
    if(TestStage==29&&Elapsed>7)
    {
        int32 Vehicles=0;
        for(TActorIterator<AVoyagerUrbanTraffic> It(GetWorld());It;++It)Vehicles+=It->VehicleCount();
        if(GetNetMode()!=NM_DedicatedServer&&(Vehicles<=0||Vehicles>88)){Fail(TEXT("LOCAL_TRAFFIC"));return;}
        UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY AUDIT PASS LOCAL_TRAFFIC planet=%d site=%d vehicles=%d"),RemotePlanet,RemoteSite,Vehicles);
        int32 Moving=0,Indoors=0,Outdoors=0,OnSidewalk=0;TSet<FString> Roles;
        for(const auto& Pair:LifeAuditPositions)
            if(auto* Citizen=Cast<AVoyagerCitizen>(Pair.Key.Get()))
            {
                if(FVector::Dist(Pair.Value,Citizen->GetActorLocation())>70)++Moving;
                if(Citizen->IsIndoors())++Indoors;
                else if(Citizen->PlanetIndex()==RemotePlanet&&Citizen->SiteIndex()==RemoteSite)
                {
                    // Raised sidewalks stand above the 20 cm carriageway and ground clearance.
                    ++Outdoors;
                    OnSidewalk+=AVoyagerSettlement::WalkingClearance(State->SystemSeed,RemotePlanet,RemoteSite,Citizen->GetActorLocation())>25.0;
                }
                Roles.Add(Citizen->RoleName());
            }
        // Residents cross at corners and walk up to doors, but mostly they walk the sidewalks.
        if(Outdoors>=4&&OnSidewalk*2<Outdoors)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER CITY AUDIT SIDEWALK outdoors=%d on_sidewalk=%d"),Outdoors,OnSidewalk);
            Fail(TEXT("RESIDENTS_OFF_SIDEWALKS"));return;
        }
        UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY AUDIT PASS RESIDENTS_ON_SIDEWALKS outdoors=%d on_sidewalk=%d"),Outdoors,OnSidewalk);
        // Observe indoor occupancy throughout the remote visit. A single snapshot
        // can catch all residents commuting across the expanded streets.
        if(Moving<4||Roles.Num()<4||!bCityAuditSawIndoor)
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER CITY AUDIT POPULATION moving=%d roles=%d indoors=%d"),Moving,Roles.Num(),Indoors);
            Fail(TEXT("CITIZEN_ROUTINES"));return;
        }
        UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY AUDIT PASS CITIZEN_ROUTINES citizens=%d moving=%d indoors=%d roles=%d observed_indoor=%d"),LifeAuditPositions.Num(),Moving,Indoors,Roles.Num(),bCityAuditSawIndoor);
        LifeAuditPositions.Empty();Advance();return;
    }
    if(TestStage==30)
    {
        AVoyagerCitizen* Subject=nullptr;
        for(TActorIterator<AVoyagerCitizen> It(GetWorld());It;++It)
            if(It->PlanetIndex()==RemotePlanet&&It->SiteIndex()==RemoteSite&&!It->IsIndoors()){Subject=*It;break;}
        if(!Subject){Fail(TEXT("CITIZEN_TO_TALK_TO"));return;}
        CityAuditCitizen=Subject;
        const FVector Up=Subject->GetActorUpVector();
        Place(Subject->GetActorLocation()+Subject->GetActorForwardVector()*240+Up*90,Up,-Subject->GetActorForwardVector(),false);
        Subject->TalkTo(Explorer,0);
        Advance();return;
    }
    if(TestStage==31&&Elapsed>1)
    {
        Explorer->ServerInteract();Advance();return;
    }
    if(TestStage==32&&Elapsed>1)
    {
        if(ConversationTime<=0||!ConversationTarget.IsValid()||ConversationSpeech.IsEmpty())
        {Fail(TEXT("CONTEXTUAL_CONVERSATION"));return;}
        UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY AUDIT PASS CONVERSATION name=%s reply=%s"),*ConversationTarget->DisplayName(),*ConversationSpeech);
        Capture();Explorer->ServerTalk(1);Advance();return;
    }
    if(TestStage==33&&Elapsed>1)
    {
        auto* Subject=CityAuditCitizen.Get();
        if(!Subject){Fail(TEXT("CITIZEN_DISAPPEARED"));return;}
        if(!Subject->TalkTo(Explorer,99).IsEmpty()){Fail(TEXT("INVALID_TOPIC_ACCEPTED"));return;}
        const FVector Original=Explorer->GetActorLocation();
        Explorer->SetActorLocation(Original+Subject->GetActorForwardVector()*2000);
        if(!Subject->TalkTo(Explorer,0).IsEmpty()){Fail(TEXT("REMOTE_TALK_ACCEPTED"));return;}
        Explorer->SetActorLocation(Original);CloseConversation();
        for(TActorIterator<AVoyagerCitizenManager> It(GetWorld());It;++It)It->ReportDisturbance(Subject->GetActorLocation());
        UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY AUDIT PASS INTERACTION_VALIDATION"));
        Advance();return;
    }
    if(TestStage==34&&Elapsed>2)
    {
        int32 Alarmed=0;
        for(TActorIterator<AVoyagerCitizen> It(GetWorld());It;++It)if(It->IsAlarmed())++Alarmed;
        if(Alarmed<1){Fail(TEXT("NO_DANGER_REACTION"));return;}
        UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY AUDIT PASS DANGER_REACTION alerted=%d"),Alarmed);
        Capture();Advance();return;
    }
    if(TestStage==35&&Elapsed>1)
    {
        UE_LOG(LogTemp,Display,TEXT("VOYAGER CITY AUDIT COMPLETE PASS"));TestStage=90;
    }
}
