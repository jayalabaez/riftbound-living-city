#include "VoyagerEcumenopolis.h"
#include "VoyagerUrbanTraffic.h"
#include "VoyagerCityLife.h"
#include "VoyagerCityPlan.h"
#include "VoyagerCitizen.h"
#include "livingcity/sim/PlanetaryCity.h"
#include "Components/SkeletalMeshComponent.h"
#include "VoyagerMetropolis.h"
#include "VoyagerVegetation.h"
#include "VoyagerCharacter.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "VoyagerSettlement.h"
#include "VoyagerResidential.h"
#include "GameFramework/HUD.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Camera/CameraActor.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformMisc.h"

namespace VoyagerHomeAudit
{
int32 Stage=0,Checks=0,BeforeWater=0,BeforeFood=0,ObservedResidents=0;double Start=0,At=0;bool Done=false;
TWeakObjectPtr<AVoyagerCitizen> ObservedNPC;
void Fail(const TCHAR* Name){Done=true;UE_LOG(LogTemp,Error,TEXT("VOYAGER HOME FAIL %s"),Name);FPlatformMisc::RequestExit(false);}
void Pass(const TCHAR* Name){++Checks;UE_LOG(LogTemp,Display,TEXT("VOYAGER HOME PASS %s"),Name);}
void Capture(const TCHAR* Name){if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCapture")))FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("HomeAudit")/(FString(Name)+TEXT(".png")),false,false);}
void Tick(UWorld* W,ELevelTick,float)
{
    if(Done||!FParse::Param(FCommandLine::Get(),TEXT("VoyagerHomeAudit"))||!W||!W->IsGameWorld()||W->GetNetMode()!=NM_Standalone)return;
    if(W->TimeSeconds<12)return;
    const double Now=FPlatformTime::Seconds();if(Start==0)Start=At=Now;if(Now-Start>120){Fail(TEXT("TIMEOUT"));return;}
    auto* PC=Cast<AVoyagerController>(W->GetFirstPlayerController());auto* GM=W->GetAuthGameMode<AVoyagerGameMode>();auto* State=W->GetGameState<AVoyagerState>();if(!PC||!GM||!State||!PC->GetPawn())return;
    if(Stage==0)
    {
        if(!Voyager::IsCityPlanet(State->SystemSeed,State->PlanetIndex)){Fail(TEXT("HOME_DESTINATION"));return;}Pass(TEXT("HOME_DESTINATION"));
        auto* City=AVoyagerEcumenopolis::Find(W);
        AVoyagerSettlement* Settlement=nullptr;
        for(TActorIterator<AVoyagerSettlement> It(W);It;++It){Settlement=*It;break;}
        if(!City||City->ActiveCellCount()!=1||!Settlement||Settlement->ActiveBuildingCount()!=60){Fail(TEXT("CAPITAL_BUDGET"));return;}
        UE_LOG(LogTemp,Display,TEXT("VOYAGER HOME COUNTS districts=%d buildings=%d road_parts=%d"),Settlement->ActiveCityCount(),Settlement->ActiveBuildingCount(),City->InstanceCount());
        Pass(TEXT("CAPITAL_BUDGET"));
        auto* Life=AVoyagerCityLife::Find(W);
        if(!Life||Life->BuildView(PC).SystemPopulation!=54000){Fail(TEXT("CONSOLIDATED_POPULATION"));return;}
        for(int32 Key=0;Key<15;++Key)
        {
            FVoyagerCitizenLifeView Resident;
            if(!Life->GetCitizen(State->SystemSeed,0,Key,0,Resident)||!Resident.bReady){Fail(TEXT("CONSOLIDATED_POPULATION"));return;}
            for(int32 Index=0;Index<60;++Index)
            {FVoyagerBuildingInfo B;if(!AVoyagerSettlement::GetBuildingInfo(State->SystemSeed,0,Key,Index,B)||Voyager::NearestPlanet(State->SystemSeed,B.Floor)!=0){Fail(TEXT("CONSOLIDATED_POPULATION"));return;}}
        }
        Pass(TEXT("CONSOLIDATED_POPULATION"));
        int32 Vehicles=0;for(TActorIterator<AVoyagerUrbanTraffic> It(W);It;++It)Vehicles+=It->VehicleCount();
        if(Vehicles<1||Vehicles>88){Fail(TEXT("BOUNDED_TRANSIT"));return;}Pass(TEXT("BOUNDED_TRANSIT"));
        TArray<UInstancedStaticMeshComponent*> Meshes;Settlement->GetComponents(Meshes);bool HitCity=false;
        for(auto* M:Meshes)if(M->GetCollisionEnabled()!=ECollisionEnabled::NoCollision&&M->GetInstanceCount()>0)
        {FTransform T;M->GetInstanceTransform(0,T,true);FVector Up=Voyager::SurfaceNormal(State->SystemSeed,0,T.GetLocation());FHitResult Hit;
            if(W->LineTraceSingleByChannel(Hit,T.GetLocation()+Up*100000,T.GetLocation(),ECC_Visibility)&&Hit.GetActor()==Settlement){HitCity=true;break;}}
        if(!HitCity){Fail(TEXT("URBAN_COLLISION"));return;}Pass(TEXT("URBAN_COLLISION"));
        GM->ReturnHome(PC);if(State->bTransitioning){Fail(TEXT("ON_FOOT_HOME_GATE"));return;}Pass(TEXT("ON_FOOT_HOME_GATE"));
        PC->ToggleNavigation();if(!PC->bNavigationOpen||!PC->IsMoveInputIgnored()){Fail(TEXT("MAP_INPUT_OWNERSHIP"));return;}Pass(TEXT("MAP_INPUT_OWNERSHIP"));
        Capture(TEXT("SurfaceMap"));Stage=1;At=Now;return;
    }
    if(Stage<=38 && !ObservedResidents)
        for(TActorIterator<AVoyagerCitizen> It(W);It;++It)
            if(It->InHomeAction()){++ObservedResidents;break;}
    if(Stage>=40 && Stage<=48)
    {
        using Fixture=lc::HomeFixture;
        auto* Walker=Cast<AVoyagerCharacter>(PC->GetPawn());
        if(!Walker){Fail(TEXT("NO_HOME_BODY"));return;}
        const auto View=AVoyagerCityLife::Find(W)->BuildView(PC);
        const double Age=Now-At;
        auto CheckPose=[&](Fixture Expected,const TCHAR* Label)
        {
            if(Walker->ActiveHomeFixture()!=uint8(Expected) ||
               (W->GetNetMode()!=NM_DedicatedServer && !Walker->HomeAnimationPlaying()))
            {Fail(Label);return false;}
            Capture(Label);Pass(Label);
            return true;
        };
        if(Stage==40)
        {
            if(Age<1.79)return;
            if(!CheckPose(Fixture::Tap,TEXT("Drinking")))return;
            Stage=38;return;
        }
        if(Stage==41||Stage==44||Stage==47)
        {
            if(Walker->InHomeAction()||Age<.5)return;
            FVoyagerBuildingInfo B;
            if(!AVoyagerSettlement::GetBuildingInfo(State->SystemSeed,0,View.CityKey,View.HomeBuilding,B))
            {Fail(TEXT("HOME_ANCHOR"));return;}
            const auto U=VoyagerResidential::Unit(B.Width,B.Depth,(View.HomeSlot/4)%8);
            const double D=U.MaxY-U.MinY,Sign=U.Index<4?-1.:1.,Wall=(U.MaxX-U.MinX)*.5-10.;
            const double Y=Stage==41?112.:Stage==44?VoyagerResidential::Table(D)-86.:D-130.;
            const FVector Base=B.Floor+B.Forward*U.X()+B.Right*(U.DoorY()+Sign*Y)+B.Up*(View.HomeSlot/32*B.FloorHeight);
            const FVector Target=Base+B.Forward*(Stage==41?-Wall+74.:Stage==44?Wall-69.:-Wall+56.)+
                B.Up*(Stage==41?119.:Stage==44?46.:51.);
            Walker->SetActorLocation(Base+B.Up*96,false,nullptr,ETeleportType::TeleportPhysics);
            PC->SetControlRotation((Target-Base-B.Up*155.).Rotation());
            ++Stage;At=Now;return;
        }
        if(Stage==42||Stage==45||Stage==48)
        {
            if(Age<.7)return;
            const TCHAR* Aim=Stage==42?TEXT("EAT"):Stage==45?TEXT("SIT"):TEXT("SLEEP");
            if(!Walker->HomeUsePrompt().Contains(Aim))
            {
                UE_LOG(LogTemp,Error,TEXT("VOYAGER HOME AIM expected=%s got=%s"),Aim,*Walker->HomeUsePrompt());
                Fail(TEXT("FURNITURE_TRACE"));return;
            }
            if(Stage==42)BeforeFood=View.Goods[0].Owned;
            Walker->ServerInteract();++Stage;At=Now;return;
        }
        if(Stage==43||Stage==46)
        {
            if(Age<(Stage==43?1.54:2.25))return;
            if(Stage==43 && View.Goods[0].Owned!=BeforeFood-1){Fail(TEXT("FOOD_STOCK"));return;}
            if(!CheckPose(Stage==43?Fixture::Fridge:Fixture::Seat,Stage==43?TEXT("Eating"):TEXT("Sitting")))return;
            if(Stage==46)Walker->ServerInteract();
            ++Stage;At=Now;return;
        }
    }
    if(Stage==49||Stage==50)
    {
        auto* Walker=Cast<AVoyagerCharacter>(PC->GetPawn());
        if(!Walker){Fail(TEXT("NO_HOME_BODY"));return;}
        if(Now-At<2.6)return;
        if(Stage==49)
        {
            if(Walker->ActiveHomeFixture()!=uint8(lc::HomeFixture::Bed)||!Walker->HomeAnimationPlaying())
            {Fail(TEXT("Sleeping"));return;}
            Capture(TEXT("Sleeping"));Pass(TEXT("Sleeping"));Walker->ServerInteract();Stage=50;At=Now;return;
        }
        if(Walker->InHomeAction()||Walker->HomeAnimationPlaying()||Walker->GetMesh()->IsVisible())
        {Fail(TEXT("WAKE_AND_RESTORE"));return;}
        Pass(TEXT("WAKE_AND_RESTORE"));
        if(PC->GetHUD())PC->GetHUD()->bShowHUD=false;
        Stage=33;At=Now;return;
    }
    if(Now-At<3)return;
    if(Stage==1)
    {
        PC->CloseNavigation();if(PC->bNavigationOpen||PC->IsMoveInputIgnored()){Fail(TEXT("MAP_INPUT_RELEASE"));return;}Pass(TEXT("MAP_INPUT_RELEASE"));
        Stage=30;At=Now;return;
    }
    if(Stage==30)
    {
        int32 Walking=0,Outdoors=0,Social=0,AtMarkets=0;
        const auto* Life=AVoyagerCityLife::Find(W);
        const FVector Pole=AVoyagerSettlement::SiteDirection(State->SystemSeed,0);
        const FVector Centre=Voyager::SurfacePoint(State->SystemSeed,0,Pole);
        const FQuat Basis=Voyager::TangentRotation(Pole).Quaternion();
        TSet<int32> Paces;
        for(TActorIterator<AVoyagerCitizen> It(W);It;++It)
        {
            if(!It->IsAlive()||It->IsIndoors()||It->SiteIndex()!=0||It->PlanetIndex()!=0)continue;
            ++Outdoors;
            const double Speed=It->GetVelocity().Size();
            if(Speed>65. && Speed<195.){++Walking;Paces.Add(FMath::FloorToInt(Speed/10.));}
            FVoyagerCitizenLifeView Resident;
            if(Life && Life->GetCitizen(State->SystemSeed,0,0,It->OrdinalIndex(),Resident) && Resident.GoalBuilding==INDEX_NONE)
            {
                ++Social;
                const FVector Local=Basis.UnrotateVector(It->GetActorLocation()-Centre);
                for(int32 I=0;I<VoyagerCityPlan::PlazaStalls;++I)
                    if(FVector2D::Distance(FVector2D(Local),VoyagerCityPlan::StallPoint(I,0.,320.))<410.)++AtMarkets;
            }
        }
        UE_LOG(LogTemp,Display,TEXT("VOYAGER HOME STREET outdoors=%d walking=%d speed_bands=%d public_goals=%d at_markets=%d"),Outdoors,Walking,Paces.Num(),Social,AtMarkets);
        if(Walking<5||Paces.Num()<3||Social<1||AtMarkets<1){Fail(TEXT("STREET_ACTIVITY"));return;}
        Pass(TEXT("STREET_ACTIVITY"));
        Capture(TEXT("MarketWalk"));Stage=31;At=Now;return;
    }
    if(Stage==31 && !ObservedNPC.IsValid())
    {
        // Follow an accepted action to the actual resident's flat. The camera never
        // supplies an activity or an inventory change to the citizen.
        for(TActorIterator<AVoyagerCitizen> It(W);It;++It)
        {
            const auto& Motion=It->CurrentHomeMotion();
            if(!Motion.Active() || Motion.End-W->TimeSeconds<3.f)continue;
            ObservedNPC=*It;
            const FTransform View=Motion.View(W->TimeSeconds);
            const FVector Eye=View.GetLocation();
            const FVector Up=Motion.Facing.Quaternion().GetAxisZ();
            const double EyeHeight=FVector::DotProduct(Eye-Motion.Anchor,Up);
            PC->GetPawn()->SetActorLocation(Eye+Up*(96.-EyeHeight),false,nullptr,ETeleportType::TeleportPhysics);
            PC->GetPawn()->SetActorHiddenInGame(true);
            PC->SetViewTarget(W->SpawnActor<ACameraActor>(Eye,View.Rotator()));
            if(PC->GetHUD())PC->GetHUD()->bShowHUD=false;
            Stage=51;At=Now;return;
        }
    }
    if(Stage==51)
    {
        if(ObservedNPC.IsValid() && ObservedNPC->HomeAnimationPlaying())
        {
            Capture(TEXT("Resident"));
            UE_LOG(LogTemp,Display,TEXT("VOYAGER HOME resident rendered ordinal=%d"),ObservedNPC->OrdinalIndex());
        }
        Stage=52;At=Now;return;
    }
    if(Stage==52)
    {
        auto* Camera=Cast<ACameraActor>(PC->GetViewTarget());
        PC->GetPawn()->SetActorHiddenInGame(false);
        PC->SetViewTarget(PC->GetPawn());
        if(Camera)Camera->Destroy();
        Stage=31;
    }
    if(Stage==31)
    {
        FVoyagerBuildingInfo B;
        for(int32 I=0;I<VoyagerCityPlan::PlotCount;++I)
            if(AVoyagerSettlement::GetBuildingInfo(State->SystemSeed,0,0,I,B)&&B.Role==4)break;
        if(B.Role!=4){Fail(TEXT("NO_APARTMENT"));return;}
        const auto U=VoyagerResidential::Unit(B.Width,B.Depth,4);
        const FRotator Look=Voyager::TangentRotation(B.Up,B.Right);
        PC->GetPawn()->SetActorLocationAndRotation(B.Floor+B.Forward*U.X()+B.Right*(U.DoorY()+47)+B.Up*96,Look,false,nullptr,ETeleportType::TeleportPhysics);
        PC->SetControlRotation(Look);
        if(PC->GetHUD())PC->GetHUD()->bShowHUD=false;
        Stage=32;At=Now;return;
    }
    if(Stage==32)
    {
        int32 Plants=0;
        for(TActorIterator<AVoyagerSettlement> It(W);It;++It)
        {
            TArray<UInstancedStaticMeshComponent*> Groups;
            It->GetComponents(Groups);
            for(auto* G:Groups)if(G->GetName().EndsWith(TEXT("HousePlants")))Plants+=G->GetInstanceCount();
        }
        auto* Explorer=Cast<ACharacter>(PC->GetPawn());
        if(!Explorer||!Explorer->GetCharacterMovement()->IsMovingOnGround()||Plants<8){Fail(TEXT("APARTMENT_FLOOR"));return;}
        Pass(TEXT("APARTMENT_FLOOR"));Capture(TEXT("Apartment"));Stage=36;At=Now;return;
    }
    if(Stage==36)
    {
        const auto V=AVoyagerCityLife::Find(W)->BuildView(PC);
        FVoyagerBuildingInfo B;
        if(!V.Goods.IsValidIndex(1)||!AVoyagerSettlement::GetBuildingInfo(State->SystemSeed,0,V.CityKey,V.HomeBuilding,B))
        {Fail(TEXT("NO_HOUSEHOLD"));return;}
        BeforeWater=V.Goods[1].Owned;
        const auto U=VoyagerResidential::Unit(B.Width,B.Depth,(V.HomeSlot/4)%8);
        const double Y=U.DoorY()+(U.Index<4?-231:231);
        const auto Base=B.Floor+B.Right*Y+B.Up*(V.HomeSlot/32*B.FloorHeight);
        const auto AtEye=Base+B.Forward*U.X()+B.Up*160;
        const auto Target=Base+B.Forward*(U.MinX+67)+B.Up*92;
        PC->GetPawn()->SetActorLocation(AtEye-B.Up*64,false,nullptr,ETeleportType::TeleportPhysics);
        PC->SetControlRotation((Target-AtEye).Rotation());
        if(PC->GetHUD())PC->GetHUD()->bShowHUD=true;
        Stage=37;At=Now;return;
    }
    if(Stage==37)
    {
        auto* Walker=Cast<AVoyagerCharacter>(PC->GetPawn());
        if(!Walker||!Walker->HomeUsePrompt().Contains(TEXT("DRINK")))
        {Fail(TEXT("TAP_TARGET"));return;}
        Capture(TEXT("KitchenTap"));Walker->ServerInteract();Stage=40;At=Now;return;
    }
    if(Stage==38)
    {
        auto V=AVoyagerCityLife::Find(W)->BuildView(PC);
        if(!V.Goods.IsValidIndex(1)||V.Goods[1].Owned!=BeforeWater-1||V.Needs[1]>50){Fail(TEXT("TAP_USE"));return;}
        Pass(TEXT("TAP_USE"));
        const int32 Uses=AVoyagerCityLife::Find(W)->ResidentUses();
        UE_LOG(LogTemp,Display,TEXT("VOYAGER HOME resident_fixture_uses=%d"),Uses);
        if(Uses<1||!ObservedResidents){Fail(TEXT("RESIDENT_FIXTURE"));return;}
        Pass(TEXT("RESIDENT_FIXTURE"));
        Stage=41;At=Now;return;
    }
    if(Stage==33)
    {
        auto* Ship=GM->ShipFor(PC);APawn* Old=PC->GetPawn();PC->Possess(Ship);if(Old!=Ship)Old->Destroy();
        const FVector Up=AVoyagerSettlement::SiteDirection(State->SystemSeed,0);Ship->ResetFlight(Voyager::SurfacePoint(State->SystemSeed,0,Up,28500),FRotator(-50,28,0),false);
        const FVector Eye=VoyagerMetropolis::DeckPoint(FVector2D(-36000,-23500),13500);
        const FVector Target=VoyagerMetropolis::DeckPoint(FVector2D(0,0),2600);
        auto* Camera=W->SpawnActor<ACameraActor>(Eye,(Target-Eye).Rotation());
        PC->SetViewTarget(Camera);
        Stage=2;At=Now;return;
    }
    if(Stage==2){Capture(TEXT("CitySkyline"));Stage=34;At=Now;return;}
    if(Stage==34)
    {
        using namespace VoyagerMetropolis;
        for(int32 Branch=0;Branch<4;++Branch)
        {
            const auto P=Connector(Branch,.61);
            const FVector Road=DeckPoint(P,0),Up=Direction(P);
            FHitResult Hit;
            if(!W->LineTraceSingleByChannel(Hit,Road+Up*300,Road-Up*500,ECC_Visibility)||
                Hit.GetActor()!=AVoyagerEcumenopolis::Find(W)){Fail(TEXT("BRIDGE_COLLISION"));return;}
        }
        Pass(TEXT("BRIDGE_COLLISION"));
        const FVector Eye=DeckPoint(FVector2D(-43700,7000),4800);
        const FVector Target=DeckPoint(FVector2D(-28900,-6000),1400);
        if(auto* Camera=Cast<ACameraActor>(PC->GetViewTarget()))
            Camera->SetActorLocationAndRotation(Eye,(Target-Eye).Rotation());
        else {Fail(TEXT("BRIDGE_CAMERA"));return;}
        Stage=35;At=Now;return;
    }
    if(Stage==35){Capture(TEXT("ArchBridge"));Stage=9;At=Now;return;}
    if(Stage==9){
        auto* Camera=Cast<ACameraActor>(PC->GetViewTarget());
        PC->SetViewTarget(PC->GetPawn());
        if(Camera)Camera->Destroy();
        if(PC->GetHUD())PC->GetHUD()->bShowHUD=true;
        const FVector Up=VoyagerMetropolis::Direction(FVector2D(1800000.,-750000.));
        auto* Ship=Cast<AVoyagerShip>(PC->GetPawn());
        Ship->ResetFlight(Voyager::SurfacePoint(State->SystemSeed,0,Up,5500),FRotator(-20,18,0),false);
        At=Now;Stage=10;return;
    }
    if(Stage==10){
        int32 Buildings=0,Plants=0;
        for(TActorIterator<AVoyagerSettlement> It(W);It;++It)Buildings+=It->ActiveBuildingCount();
        for(TActorIterator<AVoyagerVegetation> It(W);It;++It)Plants+=It->ActiveInstanceCount();
        const auto* Roads=AVoyagerEcumenopolis::Find(W);
        int32 Traffic=0;
        for(TActorIterator<AVoyagerUrbanTraffic> It(W);It;++It)Traffic+=It->VehicleCount();
        if(Buildings||!Roads||Roads->InstanceCount()||!Plants||Traffic){
            if(Now-At<12)return;
            Fail(TEXT("WILDERNESS_STREAM"));return;
        }
        UE_LOG(LogTemp,Display,TEXT("VOYAGER HOME WILDERNESS buildings=%d roads=%d nature=%d"),Buildings,Roads->InstanceCount(),Plants);
        Pass(TEXT("WILDERNESS_STREAM"));Capture(TEXT("Wilderness"));Stage=3;At=Now;return;
    }
    if(Stage==3)
    {
        auto* Ship=Cast<AVoyagerShip>(PC->GetPawn());Ship->ResetFlight(Voyager::SurfacePoint(State->SystemSeed,0,FVector::UpVector,9000000),FRotator(-35,20,0),false);
        Stage=4;At=Now;return;
    }
    if(Stage==4){PC->ToggleNavigation();PC->MapNextTarget();const float Yaw=PC->MapYaw;PC->CityPhoneNextPage();if(PC->MapTarget!=1||PC->MapYaw==Yaw){Fail(TEXT("SYSTEM_MAP_CONTROLS"));return;}Pass(TEXT("SYSTEM_MAP_CONTROLS"));Capture(TEXT("SystemMap"));Stage=5;At=Now;return;}
    if(Stage==5){PC->CloseNavigation();Capture(TEXT("UrbanOrbit"));Stage=20;At=Now;return;}
    if(Stage==20)
    {
        auto* Ship=Cast<AVoyagerShip>(PC->GetPawn());if(!Ship){Fail(TEXT("PARK_SHIP"));return;}
        const FVector Up=VoyagerMetropolis::Direction(VoyagerMetropolis::Park(0));
        Ship->ResetFlight(Voyager::SurfacePoint(State->SystemSeed,0,Up,3800),FRotator(-18,40,0),false);
        Stage=21;At=Now;return;
    }
    if(Stage==21){Capture(TEXT("BoulevardPark"));Stage=22;At=Now;return;}
    if(Stage==22)
    {
        PC->ToggleCityPhone();PC->CityPhonePage=5;PC->DirectoryCity=14;PC->CityPhoneAction(3);
        if(PC->DirectoryWaypoint!=14){Fail(TEXT("DIRECTORY_PIN"));return;}Pass(TEXT("DIRECTORY_PIN"));
        Capture(TEXT("CityDirectory"));Stage=23;At=Now;return;
    }
    if(Stage==23)
    {
        PC->ToggleCityPhone();
        auto* Ship=Cast<AVoyagerShip>(PC->GetPawn());
        if(!Ship){Fail(TEXT("DEPART_SHIP"));return;}
        Ship->ResetFlight(Voyager::SurfacePoint(State->SystemSeed,0,FVector::UpVector,9000000),FRotator(-35,20,0),false);
        Stage=6;At=Now;return;
    }
    if(Stage==6){GM->NextSystem(PC);if(!State->bTransitioning){Fail(TEXT("DEPART_HOME"));return;}Stage=7;At=Now;return;}
    if(Stage==7){if(State->bTransitioning)return;if(State->SystemSeed!=Voyager::HomeSystem+1){Fail(TEXT("DEPART_ARRIVAL"));return;}Pass(TEXT("DEPART_HOME"));GM->ReturnHome(PC);Stage=8;At=Now;return;}
    if(Stage==8)
    {
        if(State->bTransitioning)return;if(State->SystemSeed!=Voyager::HomeSystem||State->PlanetIndex!=0){Fail(TEXT("RETURN_HOME"));return;}Pass(TEXT("RETURN_HOME"));
        GM->SaveExpedition(true);auto* Save=Cast<UVoyagerSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Voyager-Automation-Home"),0));
        if(!Save||Save->SystemSeed!=Voyager::HomeSystem||Save->PlanetIndex!=0){Fail(TEXT("HOME_SAVE_ROUND_TRIP"));return;}Pass(TEXT("HOME_SAVE_ROUND_TRIP"));
        Done=true;UE_LOG(LogTemp,Display,TEXT("VOYAGER HOME COMPLETE checks=%d seconds=%.2f"),Checks,Now-Start);FPlatformMisc::RequestExit(false);
    }
}
struct FRegistration{FDelegateHandle Handle;FRegistration(){Handle=FWorldDelegates::OnWorldPostActorTick.AddStatic(&Tick);}~FRegistration(){FWorldDelegates::OnWorldPostActorTick.Remove(Handle);}} Registration;
}
