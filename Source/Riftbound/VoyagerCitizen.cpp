#include "VoyagerCitizen.h"
#include "VoyagerQuestions.h"
#include "VoyagerDestruction.h"
#include "VoyagerVolley.h"
#include "VoyagerBleed.h"
#include "VoyagerCityPlan.h"
#include "VoyagerResidential.h"
#include "livingcity/sim/PlanetaryCity.h"
#include "VoyagerCityfall.h"
#include "VoyagerExcavation.h"
#include "VoyagerCityLife.h"
#include "VoyagerLaw.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"

namespace
{
    enum ECitizenActivity : uint8 { Commute,Work,Eat,Rest,Patrol,Social,Investigate,Shelter,Talk,Shop,Medical };
    // Snapshot values at the Unreal boundary; utility scoring remains in the core.
    enum ECityLifeActivity : int32 { LifeHome,LifeWorking,LifeShopping,LifeResting,LifeSocializing,LifeSeekingCare,LifeDead };
    // Residents walk the settlement's sidewalk graph: corner pads joined along each sidewalk
    // and across each street at a corner, never down the carriageway centreline.
    constexpr int32 StreetNodes=AVoyagerSettlement::SidewalkNodes;
    // Sidewalk in front of the door, street approach, ramp lip, inside doorway, room centre.
    constexpr int32 NodesPerBuilding=5;
    enum EBuildingNode : int32 { FrontSidewalk=0,Approach=1,RampLip=2,Doorway=3,Room=4 };
    int32 BuildingNode(int32 Building,int32 Offset=Room) { return StreetNodes+Building*NodesPerBuilding+Offset; }
    int32 StallNode(int32 Index){return StreetNodes+AVoyagerSettlement::BuildingCount()*NodesPerBuilding+Index;}
    // Rotate the four shift cohorts through all four counters.
    int32 RegularStall(int32 Ordinal){return (Ordinal+Ordinal/4)%VoyagerCityPlan::PlazaStalls;}
    int32 BaseNodes(){return StallNode(VoyagerCityPlan::PlazaStalls);}
    bool AtStall(int32 Node){return Node>=StallNode(0)&&Node<BaseNodes();}
    bool IsStreetNode(int32 Node) { return AtStall(Node)||(Node<StallNode(0)&&(Node<StreetNodes||(Node-StreetNodes)%NodesPerBuilding<=Approach)); }
    bool IsIndoorNode(int32 Node) { return Node>=BaseNodes()||(Node<StallNode(0)&&Node>=StreetNodes&&(Node-StreetNodes)%NodesPerBuilding>=Doorway); }
    int32 RoleForWorkplace(int32 System,int32 Planet,int32 Site,int32 Workplace,int32 Ordinal)
    {
        FVoyagerBuildingInfo Info;
        if(!AVoyagerSettlement::GetBuildingInfo(System,Planet,Site,Workplace,Info))return 0;
        switch(Info.Role)
        {
            case 1:return 3; // Clinic.
            case 2:return Ordinal%2==0?2:5; // Market counter or deliveries.
            case 3:return 1; // Workshop.
            case 5:return 4; // Civic security.
            default:return 0;
        }
    }
    FString CreditsText(int64 Minor)
    {
        return FString::Printf(TEXT("%lld.%02lld credits"),Minor/100,FMath::Abs(Minor%100));
    }
    FString NeedSummary(const TArray<int32>& Needs)
    {
        static const TCHAR* Concerns[]={TEXT("I could use something to eat."),TEXT("I need a drink of water."),TEXT("I could use a wash."),TEXT("I need some sleep."),TEXT("I'm not feeling well; I need to visit the clinic."),TEXT("I'm running low on energy."),TEXT("I could use some company."),TEXT("I don't feel safe out here."),TEXT("I need somewhere comfortable to rest.")};
        int32 Highest=INDEX_NONE;
        for(int32 I=0;I<FMath::Min(Needs.Num(),9);++I)if(Highest==INDEX_NONE||Needs[I]>Needs[Highest])Highest=I;
        if(Highest==INDEX_NONE)return TEXT("I'm taking things as they come.");
        if(Needs[Highest]<250)return TEXT("I'm doing all right today.");
        return Concerns[Highest];
    }
}

AVoyagerCitizen::AVoyagerCitizen()
{
    PrimaryActorTick.bCanEverTick=true;bReplicates=true;SetReplicateMovement(false);
    SetNetUpdateFrequency(10.f);SetMinNetUpdateFrequency(4.f);SetNetCullDistanceSquared(FMath::Square(85000.f));
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("CitizenRoot")));
    VisualRoot=CreateDefaultSubobject<USceneComponent>(TEXT("CitizenVisuals"));VisualRoot->SetupAttachment(GetRootComponent());
    VisualRoot->SetAbsolute(true,true,false);
    InteractionCapsule=CreateDefaultSubobject<UCapsuleComponent>(TEXT("CitizenInteraction"));
    InteractionCapsule->SetupAttachment(GetRootComponent());InteractionCapsule->InitCapsuleSize(28.f,90.f);
    InteractionCapsule->SetRelativeLocation(FVector(0,0,90));InteractionCapsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    InteractionCapsule->SetCollisionObjectType(ECC_Pawn);InteractionCapsule->SetCollisionResponseToAllChannels(ECR_Ignore);
    InteractionCapsule->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);InteractionCapsule->SetGenerateOverlapEvents(false);
    Tags.Add(TEXT("VoyagerCitizen"));
}

void AVoyagerCitizen::InitializeCitizen(int32 System,int32 Planet,int32 Site,int32 Ordinal,int32 StartNode)
{
    if(!HasAuthority())return;
    Identity.System=System;Identity.Planet=Planet;Identity.Site=Site;Identity.Ordinal=Ordinal;Identity.Role=Ordinal%6;
    Identity.Seed=int32(Voyager::Hash(uint32(Voyager::PlanetSeed(System,Voyager::CitySourcePlanet(System,Planet,Site)))^uint32(Voyager::CitySourceSite(System,Planet,Site)*7717+Ordinal*104729+5371))&0x7fffffff);
    Random.Initialize(Identity.Seed);Identity.Scale=Random.FRandRange(.94f,1.06f);
    Identity.Home=BuildingForRole(4,Ordinal);const int32 WorkplaceRoles[]={0,3,2,1,5,2};
    Identity.Workplace=BuildingForRole(WorkplaceRoles[Identity.Role],Ordinal/6);
    CityLife=AVoyagerCityLife::Find(GetWorld());
    FVoyagerCitizenLifeView Life;
    if(CityLife.IsValid()&&CityLife->GetCitizen(System,Planet,Site,Ordinal,Life)&&Life.bReady)
    {
        Identity.Home=Life.Home;Identity.HomeSlot=Life.HomeSlot;Identity.Workplace=Life.Workplace;Identity.Role=RoleForWorkplace(System,Planet,Site,Life.Workplace,Ordinal);Health=Life.bAlive?float(Life.Health):0.f;
        bCityLifeBound=true;CityLife->SetEmbodied(System,Planet,Site,Ordinal,true);
    }
    Identity.bInitialized=true;BuildNavigation();CurrentNode=FMath::Clamp(StartNode,0,Navigation.Num()-1);
    // Residents who are already spending free time outside can be mid-visit
    // when their district streams in. Never override an indoor appointment.
    if(bCityLifeBound && Life.Activity==LifeSocializing && Life.GoalBuilding==INDEX_NONE)
    {
        CurrentNode=StallNode(RegularStall(Ordinal));
        CoreActivity=Life.Activity;
        CoreGoalBuilding=Life.GoalBuilding;
    }
    // A resident already at home when promoted starts inside the correct
    // apartment. This also avoids a commute across town to use their own sink.
    if(bCityLifeBound && Voyager::IsCityPlanet(System,Planet) && Life.GoalBuilding==Life.Home &&
        Life.bAtHome && Life.Home>=0 && Life.Home<AVoyagerSettlement::BuildingCount())
        CurrentNode=BuildingNode(Life.Home);
    PathPosition=Navigation[CurrentNode].Position;SetActorLocation(PathPosition);
    if(AtStall(CurrentNode))
    {
        const auto Pole=AVoyagerSettlement::SiteDirection(System,Planet,Site);
        const FVector Facing=Voyager::TangentRotation(Pole).Quaternion().GetAxisY()*(RegularStall(Ordinal)&2?-1.:1.);
        SetActorRotation(Voyager::TangentRotation(Voyager::SurfaceNormal(System,Planet,PathPosition),Facing));
    }
    if(CurrentNode<StreetNodes&&!Navigation[CurrentNode].Links.IsEmpty())
    {
        const int32 First=Navigation[CurrentNode].Links[Identity.Seed%Navigation[CurrentNode].Links.Num()];
        SetActorRotation(Voyager::TangentRotation(Voyager::SurfaceNormal(System,Planet,PathPosition),Navigation[First].Position-PathPosition));
    }
    Pose.Location=PathPosition;Pose.Rotation=GetActorRotation();Pose.ServerTime=float(SynchronizedTime());
    ThinkRemaining=Random.FRandRange(.2f,2.f);IdleRemaining=Ordinal<6?Random.FRandRange(3.f,9.f):0.f;
    ArrivalActivity=Pose.Activity=Ordinal%6==4?Patrol:Social;
    if(AtStall(CurrentNode))
    {
        ArrivalActivity=Pose.Activity=Social;
        IdleRemaining=Random.FRandRange(10.f,36.f);
    }
    if(IsIndoorNode(CurrentNode))
    {
        Pose.Building=Navigation[CurrentNode].Building;
        ArrivalActivity=Pose.Activity=Work;IdleRemaining=Random.FRandRange(18.f,30.f);
    }
    if(bCityLifeBound)
    {
        ReportedBuilding=Pose.Building;
        CityLife->ReportPresence(System,Planet,Site,Ordinal,Pose.Building);
    }
    if(HasActorBegunPlay())BuildVisuals();ForceNetUpdate();
}

void AVoyagerCitizen::BeginPlay()
{
    Super::BeginPlay();VisualRoot->SetWorldLocationAndRotation(GetActorLocation(),GetActorQuat());
    if(Identity.bInitialized)BuildVisuals();
    if(HasAuthority()&&!IsAlive())FinishDeath();
}

void AVoyagerCitizen::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if(HasAuthority()&&bCityLifeBound&&CityLife.IsValid())
        CityLife->SetEmbodied(Identity.System,Identity.Planet,Identity.Site,Identity.Ordinal,false);
    Super::EndPlay(EndPlayReason);
}

void AVoyagerCitizen::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);DOREPLIFETIME(AVoyagerCitizen,Identity);DOREPLIFETIME(AVoyagerCitizen,Pose);DOREPLIFETIME(AVoyagerCitizen,Health);DOREPLIFETIME(AVoyagerCitizen,Trauma);DOREPLIFETIME(AVoyagerCitizen,Tactics);DOREPLIFETIME(AVoyagerCitizen,DeathTime);DOREPLIFETIME(AVoyagerCitizen,HomeMotion);
}

void AVoyagerCitizen::OnRep_Identity() { if(HasActorBegunPlay()&&Identity.bInitialized)BuildVisuals(); }
void AVoyagerCitizen::OnRep_Pose()
{
    if(!HasAuthority())
    {
        SetActorLocationAndRotation(Pose.Location,Pose.Rotation,false);
        if(!bVisualsBuilt)VisualRoot->SetWorldLocationAndRotation(Pose.Location,Pose.Rotation);
    }
}

double AVoyagerCitizen::SynchronizedTime() const
{
    if(const auto State=GetWorld()->GetGameState<AVoyagerState>())return State->GetServerWorldTimeSeconds();
    return GetWorld()->GetTimeSeconds();
}

FString AVoyagerCitizen::DisplayName() const
{
    return ResidentName(Identity.Seed);
}

FString AVoyagerCitizen::ResidentName(int32 NameSeed)
{
    static const TCHAR* First[]={TEXT("Mara"),TEXT("Elias"),TEXT("Nia"),TEXT("Tomas"),TEXT("Sora"),TEXT("Idris"),TEXT("Lena"),TEXT("Arun"),TEXT("Ada"),TEXT("Noah"),TEXT("Aya"),TEXT("Leon"),TEXT("Imani"),TEXT("Kai"),TEXT("Esme"),TEXT("Ravi")};
    static const TCHAR* Last[]={TEXT("Voss"),TEXT("Okafor"),TEXT("Chen"),TEXT("Navarro"),TEXT("Singh"),TEXT("Vale"),TEXT("Moreau"),TEXT("Sato"),TEXT("Reyes"),TEXT("Hale"),TEXT("Patel"),TEXT("Costa"),TEXT("Kim"),TEXT("Mensah"),TEXT("Park"),TEXT("Aziz")};
    return FString::Printf(TEXT("%s %s"),First[uint32(NameSeed)%16],Last[Voyager::Hash(uint32(NameSeed))%16]);
}

FString AVoyagerCitizen::RoleName() const
{
    static const TCHAR* Roles[]={TEXT("Resident"),TEXT("Engineer"),TEXT("Trader"),TEXT("Medic"),TEXT("City guard"),TEXT("Courier")};
    FVoyagerBuildingInfo Workplace;
    if(Identity.Role==0&&AVoyagerSettlement::GetBuildingInfo(Identity.System,Identity.Planet,Identity.Site,Identity.Workplace,Workplace)&&Workplace.Role==0)return TEXT("Cafe worker");
    return Roles[FMath::Clamp(Identity.Role,0,5)];
}

FString AVoyagerCitizen::ActivityName() const
{
    if(!IsAlive())return TEXT("Deceased");
    static const TCHAR* Activities[]={TEXT("Walking to next stop"),TEXT("On shift"),TEXT("Taking a meal break"),TEXT("At home"),TEXT("Patrolling the district"),TEXT("Taking a break"),TEXT("Investigating a disturbance"),TEXT("Seeking shelter"),TEXT("Speaking with you"),TEXT("Buying supplies"),TEXT("Seeking medical care")};
    return Activities[FMath::Clamp(int32(Pose.Activity),0,10)];
}

int32 AVoyagerCitizen::BuildingForRole(int32 DesiredRole,int32 Variation) const
{
    TArray<int32> Matches;
    for(int32 I=0;I<AVoyagerSettlement::BuildingCount();++I)
    {
        FVoyagerBuildingInfo Info;
        if(AVoyagerSettlement::GetBuildingInfo(Identity.System,Identity.Planet,Identity.Site,I,Info)&&Info.Role==DesiredRole)Matches.Add(I);
    }
    return Matches.IsEmpty()?0:Matches[FMath::Abs(Variation)%Matches.Num()];
}

void AVoyagerCitizen::BuildNavigation()
{
    Navigation.Reset();Navigation.SetNum(BaseNodes());
    for(auto& Id:FixtureNodes)Id=INDEX_NONE;
    HomeGoal=0;
    const bool Curved=Voyager::IsCityPlanet(Identity.System,Identity.Planet);
    auto Connect=[this](int32 A,int32 B){Navigation[A].Links.AddUnique(B);Navigation[B].Links.AddUnique(A);};
    // Each waiting spot is a leaf linked to the sidewalk on its own side
    // of the avenue. Nobody takes a shortcut across the landing pad.
    const FVector Pole=AVoyagerSettlement::SiteDirection(Identity.System,Identity.Planet,Identity.Site);
    const FQuat Basis=Voyager::TangentRotation(Pole).Quaternion();
    for(int32 I=0;I<VoyagerCityPlan::PlazaStalls;++I)
    {
        const int32 Slot=Identity.Ordinal/4;
        // Leave a separate pair of rows for people visiting the next stall.
        const bool Visiting=I!=RegularStall(Identity.Ordinal);
        const double Offset=240.+(Slot/9)*76.+(Visiting?152.:0.)+Identity.Seed%15;
        const auto P=VoyagerCityPlan::StallPoint(I,(Slot%9-4)*78.+(Identity.Seed%13-6),Offset);
        const FVector Dir=Pole+Basis.RotateVector(FVector(P,0))/Voyager::PlanetRadius(Identity.System,Identity.Planet);
        Navigation[StallNode(I)].Position=Voyager::SurfacePoint(Identity.System,Identity.Planet,Dir,20.);
        const int32 Axis=(I&1)?4:3;
        const bool East=Slot%9>=4;
        const int32 Corner=AVoyagerSettlement::StreetNodeAt(Axis+int32(East),(I&2)?5:3);
        if(Curved)
        {
            const int32 Nearest=FMath::RoundToInt(FMath::Atan2(P.Y,P.X)/VoyagerTerraces::Step);
            Connect(StallNode(I),VoyagerTerraces::Node(0,Nearest));
        }
        else Connect(StallNode(I),AVoyagerSettlement::SidewalkNodeAt(Corner,(East?0:1)|((I&2)?0:2)));
    }
    // The walking topology comes from the settlement. Each undirected edge is added once,
    // from the higher node.
    for(int32 Node=0;Node<StreetNodes;++Node)
    {
        AVoyagerSettlement::GetSidewalkNode(Identity.System,Identity.Planet,Identity.Site,Node,Navigation[Node].Position);
        TArray<int32,TInlineAllocator<4>> Links;
        if(Curved)VoyagerTerraces::Links(Node,Links);
        else AVoyagerSettlement::GetSidewalkLinks(Node,Links);
        for(int32 Link:Links)if(Link<Node)Connect(Node,Link);
    }
    for(int32 Building=0;Building<AVoyagerSettlement::BuildingCount();++Building)
    {
        FVoyagerBuildingInfo Info;
        int32 CornerA=INDEX_NONE,CornerB=INDEX_NONE;
        const int32 N=BuildingNode(Building,FrontSidewalk);
        if(!AVoyagerSettlement::GetBuildingInfo(Identity.System,Identity.Planet,Identity.Site,Building,Info))continue;
        if(Curved)
        {
            const int32 B=VoyagerTerraces::Band(Building);
            const int32 J=FMath::FloorToInt(VoyagerTerraces::PlotAngle(Building,Identity.Site)/VoyagerTerraces::Step);
            CornerA=VoyagerTerraces::Node(B,J);CornerB=VoyagerTerraces::Node(B,J+1);
        }
        else if(!AVoyagerSettlement::BuildingSidewalkNodes(Building,CornerA,CornerB))continue;
        if(!AVoyagerSettlement::GetBuildingSidewalkPoint(Identity.System,Identity.Planet,Identity.Site,Building,Navigation[N].Position))continue;
        // Along the sidewalk to the point opposite the door, then straight in.
        Navigation[N+Approach].Position=Info.DoorOutside;Navigation[N+RampLip].Position=Info.DoorThreshold;
        Navigation[N+Doorway].Position=Info.DoorInside;
        Navigation[N+Doorway].Building=Navigation[N+Room].Building=Building;
        Navigation[N+Room].Position=Info.InteriorPoint+Info.Forward*double((Identity.Ordinal%5-2)*55)+Info.Right*double(((Identity.Ordinal/5)%5-2)*55);
        Connect(N,CornerA);Connect(N,CornerB);
        for(int32 Step=FrontSidewalk;Step<Doorway;++Step)Connect(N+Step,N+Step+1);
        if(Voyager::IsCityPlanet(Identity.System,Identity.Planet)&&Info.Role==4)
        {
            int32 Previous=N+Doorway;
            auto Node=[&](FVector P){const int32 Index=Navigation.AddDefaulted();Navigation[Index].Position=P;Navigation[Index].Building=Building;Connect(Previous,Index);Previous=Index;};
            auto Local=[&](double X,double Y,int32 Level){return Info.Floor+Info.Forward*X+Info.Right*Y+Info.Up*(Level*Info.FloorHeight+2);};
            const int32 Floor=Building==Identity.Home?Identity.HomeSlot/32:0;
            const double Front=-Info.Depth*.5+270,Spine=VoyagerResidential::Spine(Info.Width);
            Node(Local(0,Front,0));
            if(Floor>0)
            {
                Node(Local(Info.Width*.5-480,Front,0));
                for(int32 Level=0;Level<Floor;++Level)
                {
                    TArray<FVector> Stairs;AVoyagerSettlement::GetStairRoute(Identity.System,Identity.Planet,Identity.Site,Building,Level,Stairs);
                    for(FVector P:Stairs)Node(P);
                    Node(Local(Info.Width*.5-200,Front,Level+1));
                    if(Level+1<Floor)Node(Local(Info.Width*.5-480,Front,Level+1));
                }
            }
            Node(Local(Spine,Front,Floor));Node(Local(Spine,0,Floor));
            if(Building==Identity.Home)
            {
                const auto Unit=VoyagerResidential::Unit(Info.Width,Info.Depth,(Identity.HomeSlot/4)%8);
                Node(Local(Unit.X(),0,Floor));Node(Local(Unit.X(),Unit.DoorY(),Floor));
                const double D=Unit.MaxY-Unit.MinY,Sign=Unit.Index<4?-1.:1.;
                HomeSide=Info.Forward;
                auto At=[&](double Along){return Local(Unit.X(),Unit.DoorY()+Sign*Along,Floor);};
                Navigation[N+Room].Position=At(165.);
                // Chain the aisle so that a change of need never cuts through the bathroom.
                int32 Last=N+Room;
                auto Stop=[&](lc::HomeFixture Kind,double Along)
                {
                    const int32 Id=Navigation.AddDefaulted();Navigation[Id].Building=Building;
                    Navigation[Id].Position=At(Along);Connect(Last,Id);Last=Id;
                    FixtureNodes[uint8(Kind)]=Id;
                };
                Stop(lc::HomeFixture::Fridge,175.);
                Stop(lc::HomeFixture::Tap,231.);
                Stop(lc::HomeFixture::Seat,VoyagerResidential::Table(D)-86.);
                Stop(lc::HomeFixture::Basin,D-452.);
                Stop(lc::HomeFixture::Bed,D-130.);
            }
            else Navigation[N+Room].Position=Local(Spine,0,0);
            Connect(Previous,N+Room);
        }
        else Connect(N+Doorway,N+Room);
    }
}

int32 AVoyagerCitizen::NearestStreetNode(const FVector& Position) const
{
    int32 Best=0;double Distance=TNumericLimits<double>::Max();
    for(int32 I=0;I<StreetNodes;++I)
    {
        const double D=FVector::DistSquared(Position,Navigation[I].Position);
        if(D<Distance){Distance=D;Best=I;}
    }
    return Best;
}

void AVoyagerCitizen::RouteTo(int32 DestinationNode,uint8 FinalActivity)
{
    if(!Navigation.IsValidIndex(DestinationNode))return;
    // A new decision may happen midway through an edge. Return to either end of
    // that same edge before searching again; never shortcut through a building.
    int32 Start=CurrentNode;
    if(Route.IsValidIndex(RouteCursor))
    {
        const int32 Next=Route[RouteCursor];
        if(FVector::DistSquared(PathPosition,Navigation[Next].Position)<FVector::DistSquared(PathPosition,Navigation[Start].Position))Start=Next;
    }
    TArray<int32> Parent;Parent.Init(INDEX_NONE,Navigation.Num());TArray<int32> Queue;Queue.Add(Start);Parent[Start]=Start;
    for(int32 Cursor=0;Cursor<Queue.Num()&&Parent[DestinationNode]==INDEX_NONE;++Cursor)
    {
        const int32 Node=Queue[Cursor];
        for(int32 Link:Navigation[Node].Links)if(Parent[Link]==INDEX_NONE){Parent[Link]=Node;Queue.Add(Link);}
    }
    if(Parent[DestinationNode]==INDEX_NONE)return;
    TArray<int32> Reverse;for(int32 N=DestinationNode;N!=Start;N=Parent[N])Reverse.Add(N);
    Route.Reset();RouteCursor=0;
    if(FVector::DistSquared(PathPosition,Navigation[Start].Position)>FMath::Square(6.f))Route.Add(Start);
    else CurrentNode=Start;
    for(int32 I=Reverse.Num()-1;I>=0;--I)Route.Add(Reverse[I]);
    ArrivalActivity=FinalActivity;Pose.Activity=Pose.bAlarmed?(Identity.Role==4?Investigate:Shelter):(Identity.Role==4?Patrol:Commute);
    IdleRemaining=0.f;
    if(Route.IsEmpty())
    {
        Pose.Activity=ArrivalActivity;IdleRemaining=Random.FRandRange(12.f,28.f);
        if(!Pose.bAlarmed && HomeGoal>0 && HomeGoal<UE_ARRAY_COUNT(FixtureNodes) &&
            CurrentNode==FixtureNodes[HomeGoal] && CityLife.IsValid() && !HomeMotion.Active())
            CityLife->ResidentArrived(this,Identity.Site,Identity.Ordinal,Identity.Home,Identity.HomeSlot/4,HomeGoal);
    }
}

void AVoyagerCitizen::ChooseActivity()
{
    if(bCityLifeBound&&CityLife.IsValid())
    {
        FVoyagerCitizenLifeView Life;
        if(!CityLife->GetCitizen(Identity.System,Identity.Planet,Identity.Site,Identity.Ordinal,Life)||!Life.bReady)return;
        if(!Life.bAlive)return;
        CoreGoalBuilding=Life.GoalBuilding;CoreActivity=Life.Activity;
        HomeGoal=Voyager::IsCityPlanet(Identity.System,Identity.Planet)?Life.HomeGoal:0;
        if(HomeGoal>0&&HomeGoal<UE_ARRAY_COUNT(FixtureNodes)&&FixtureNodes[HomeGoal]!=INDEX_NONE)
        {
            const auto Goal=lc::HomeFixture(HomeGoal);
            RouteTo(FixtureNodes[HomeGoal],Goal==lc::HomeFixture::Fridge||Goal==lc::HomeFixture::Tap?Eat:
                Goal==lc::HomeFixture::Seat?Social:Rest);
            return;
        }
        uint8 NextActivity=Rest;
        switch(Life.Activity)
        {
            case LifeWorking:NextActivity=Work;break;
            case LifeShopping:NextActivity=Shop;break;
            case LifeSocializing:NextActivity=Social;break;
            case LifeSeekingCare:NextActivity=Medical;break;
            default:break;
        }
        if(Life.GoalBuilding>=0&&Life.GoalBuilding<AVoyagerSettlement::BuildingCount())
            RouteTo(BuildingNode(Life.GoalBuilding),NextActivity);
        else if(Life.Activity==LifeSocializing)
        {
            // Each resident has a unique spot at their local counter. On a
            // longer break continue to the opposite counter along the walk.
            int32 Stall=RegularStall(Identity.Ordinal);
            if(CurrentNode==StallNode(Stall))Stall^=1;
            RouteTo(StallNode(Stall),Social);
        }
        else if(Identity.Home>=0&&Identity.Home<AVoyagerSettlement::BuildingCount())
            RouteTo(BuildingNode(Identity.Home),Rest);
        return;
    }
    auto PatrolCorner=[this](){
        const int32 Junction=Random.RandRange(0,AVoyagerSettlement::StreetNodes-1);
        return AVoyagerSettlement::SidewalkNodeAt(Junction,Identity.Ordinal%4);
    };
    const float Hour=AVoyagerCitizenManager::CityHour(GetWorld());
    if(Hour>=22.f||Hour<6.f)
    {
        if(Identity.Role==4&&Identity.Ordinal%2==0)RouteTo(PatrolCorner(),Patrol);
        else RouteTo(BuildingNode(Identity.Home),Rest);
        return;
    }
    if((Hour>=12.f&&Hour<14.f)||(Hour>=18.f&&Hour<20.f))
    {RouteTo(BuildingNode(BuildingForRole(0,Identity.Ordinal/3)),Eat);return;}
    if(Identity.Role==4){RouteTo(PatrolCorner(),Patrol);return;}
    if(Identity.Role==5)
    {RouteTo(BuildingNode(BuildingForRole(Random.RandRange(0,3),Random.RandRange(0,9))),Work);return;}
    if(Random.FRand()<.30f)
    {
        // The public square and the streets around it are always reachable on
        // the same graph used for work commutes and building entrances.
        RouteTo(StallNode(Identity.Ordinal%VoyagerCityPlan::PlazaStalls),Social);return;
    }
    if(Identity.Role==0)
    {RouteTo(BuildingNode(BuildingForRole(Random.FRand()<.5f?2:0,Identity.Ordinal)),Random.FRand()<.5f?Social:Eat);return;}
    RouteTo(BuildingNode(Identity.Workplace),Work);
}

void AVoyagerCitizen::RefreshCityLife()
{
    if(!bCityLifeBound||!CityLife.IsValid()||!IsAlive())return;
    FVoyagerCitizenLifeView Life;
    if(!CityLife->GetCitizen(Identity.System,Identity.Planet,Identity.Site,Identity.Ordinal,Life)||!Life.bReady)return;
    const bool AddressChanged=Identity.Home!=Life.Home||Identity.HomeSlot!=Life.HomeSlot;
    bool Changed=AddressChanged||Identity.Workplace!=Life.Workplace;
    Identity.Home=Life.Home;Identity.HomeSlot=Life.HomeSlot;Identity.Workplace=Life.Workplace;
    if(AddressChanged){HomeMotion={}; BuildNavigation();CurrentNode=NearestStreetNode(PathPosition);Route.Reset();RouteCursor=0;}
    const int32 Occupation=RoleForWorkplace(Identity.System,Identity.Planet,Identity.Site,Life.Workplace,Identity.Ordinal);
    if(Identity.Role!=Occupation){Identity.Role=Occupation;Changed=true;if(HasActorBegunPlay())BuildVisuals();}
    int32 NextHealth=Life.bAlive?FMath::Clamp(Life.Health,0,100):0;
    // A recovered resident can already have more HP than the hit left them
    // with by the next snapshot. Check the command ID to distinguish healing
    // from an old snapshot that predates the hit.
    if(Life.ProcessedInput<PendingDamageId)NextHealth=FMath::Min(NextHealth,FMath::CeilToInt(Health));
    else PendingDamageId=0;
    if(Health!=float(NextHealth)){Health=float(NextHealth);Changed=true;}
    if(!IsAlive())FinishDeath();
    else if(!HomeMotion.Active()&&!Pose.bAlarmed&&!ConversationPartner.IsValid()&&(CoreGoalBuilding!=Life.GoalBuilding||CoreActivity!=Life.Activity||(Voyager::IsCityPlanet(Identity.System,Identity.Planet)&&HomeGoal!=Life.HomeGoal)))
        ChooseActivity();
    if(Changed)ForceNetUpdate();
}

void AVoyagerCitizen::ReportCityPresence()
{
    if(!bCityLifeBound||!CityLife.IsValid()||Pose.Building==ReportedBuilding)return;
    ReportedBuilding=Pose.Building;
    CityLife->ReportPresence(Identity.System,Identity.Planet,Identity.Site,Identity.Ordinal,ReportedBuilding);
}

FString AVoyagerCitizen::TalkTo(APawn* Player,int32 Topic)
{
    if(!IsAlive()||Trauma.Reacting())return FString();
    if(!HasAuthority()||!IsValid(Player)||Player->GetWorld()!=GetWorld()||!Player->IsPlayerControlled()||!Identity.bInitialized)return FString();
    const auto State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State||State->SystemSeed!=Identity.System||State->bTransitioning)return FString();
    const float Time=float(SynchronizedTime());
    if(Topic<0||Topic>=VoyagerQuestions::Count||Time-LastTalkTime<.55f||FVector::DistSquared(Player->GetActorLocation(),GetActorLocation())>FMath::Square(400.f))return FString();
    const FVector Up=Voyager::SurfaceNormal(Identity.System,Identity.Planet,GetActorLocation());
    FCollisionQueryParams Query(SCENE_QUERY_STAT(CitizenConversation),false,Player);Query.AddIgnoredActor(this);
    FHitResult Hit;
    if(GetWorld()->LineTraceSingleByChannel(Hit,Player->GetPawnViewLocation(),GetActorLocation()+Up*155.f,ECC_Visibility,Query))return FString();
    LastTalkTime=Time;ConversationPartner=Player;ConversationUntil=Time+VoyagerQuestions::ConversationSeconds;Pose.Activity=Talk;Pose.Velocity=FVector::ZeroVector;ForceNetUpdate();
    if(Pose.bAlarmed)
        return Identity.Role==4?TEXT("I heard a disturbance. Keep your weapon lowered while I check the street. Everyone else should move inside."):TEXT("That noise put everyone on edge. I'm heading indoors until the street is quiet. Please keep your weapon lowered.");
    namespace Ask = VoyagerQuestions;
    if(Topic==Ask::Market||Topic==Ask::Law||Topic==Ask::Medicine)
    {
        // Use the same door addresses as the citizen's street graph. Only a
        // direct question pays this cost. Collapsed businesses cannot help.
        const int32 ServiceRole=Topic==Ask::Market?2:Topic==Ask::Law?5:1;
        const auto* Damage=AVoyagerDestruction::Find(GetWorld());
        double Nearest=DBL_MAX;
        FString Place;
        for(int32 I=0;I<AVoyagerSettlement::BuildingCount();++I)
        {
            const int32 Node=BuildingNode(I,Approach);
            if(!Navigation.IsValidIndex(Node)||Navigation[Node].Links.IsEmpty())continue;
            const double Dist=FVector::DistSquared(Player->GetActorLocation(),Navigation[Node].Position);
            if(Dist>=Nearest)continue;
            FVoyagerBuildingInfo Info;
            if(!AVoyagerSettlement::GetBuildingInfo(Identity.System,Identity.Planet,Identity.Site,I,Info)||Info.Role!=ServiceRole)continue;
            if(Damage&&!AVoyagerDestruction::SurvivingFloors(
                Damage->FindDamage(Identity.System,Identity.Planet,Identity.Site,I),Info.FloorCount))continue;
            Place=Info.Name;
            Nearest=Dist;
        }
        const FString Tip=Ask::Advice(Topic,Identity.Role,Identity.Seed);
        if(Place.IsEmpty())return Tip;
        return FString::Printf(TEXT("%s is about %.0f meters from here. %s"),*Place,FMath::Sqrt(Nearest)*.01,*Tip);
    }
    if(Topic>=Ask::Market)return Ask::Advice(Topic,Identity.Role,Identity.Seed);
    if(Topic==Ask::Identity)
    {
        const FString JobTitle=RoleName().ToLower();
        return FString::Printf(TEXT("I'm %s. I'm %s %s here."),*DisplayName(),JobTitle==TEXT("engineer")?TEXT("an"):TEXT("a"),*JobTitle);
    }
    FVoyagerCitizenLifeView Life;
    if(bCityLifeBound&&CityLife.IsValid()&&CityLife->GetCitizen(Identity.System,Identity.Planet,Identity.Site,Identity.Ordinal,Life)&&Life.bReady)
    {
        if(Topic==Ask::Greeting)
        {
            static const TCHAR* Greetings[]={
                TEXT("Hi, I'm "),TEXT("Good to meet you. I'm "),
                TEXT("Oh, hey. I'm "),TEXT("We've got a minute. I'm ")
            };
            return FString(Greetings[uint32(Identity.Seed)%4])+DisplayName()+TEXT(". ")+NeedSummary(Life.Needs);
        }
        if(Topic==Ask::Needs)return NeedSummary(Life.Needs);
        if(Topic==Ask::Finance)
        {
            const FString Fine=Life.FineMinor>0?FString::Printf(TEXT(" I still owe %s in fines."),*CreditsText(Life.FineMinor)):TEXT("");
            return FString::Printf(TEXT("I've got %s in the bank.%s"),*CreditsText(Life.MoneyMinor),*Fine);
        }
        if(Topic==Ask::Life||Topic==Ask::Work||Topic==Ask::Home)
        {
            FVoyagerBuildingInfo Home,Workplace;
            const bool HasHome=AVoyagerSettlement::GetBuildingInfo(Identity.System,Identity.Planet,Identity.Site,Life.Home,Home);
            const bool HasWork=AVoyagerSettlement::GetBuildingInfo(Identity.System,Identity.Planet,Identity.Site,Life.Workplace,Workplace);
            if(HasHome&&Voyager::IsCityPlanet(Identity.System,Identity.Planet))Home.Name+=TEXT(" / apartment ")+VoyagerResidential::Address(Life.HomeSlot);
            const FString Housing=HasHome?FString::Printf(TEXT("I live at %s."),*Home.Name):TEXT("I don't have a place of my own yet.");
            if(Topic==Ask::Home)return Housing;
            const FString Employment=HasWork
                ?FString::Printf(TEXT("I work at %s. My shift runs from %02d:00 to %02d:00."),*Workplace.Name,Life.ShiftStart,Life.ShiftEnd)
                :TEXT("I'm between jobs right now.");
            if(Topic==Ask::Work)return Employment;
            return Employment+TEXT(" ")+Housing;
        }
        if(Topic==Ask::Destination&&Life.GoalBuilding<0)
            return FString::Printf(TEXT("I'm in no rush. %s"),*NeedSummary(Life.Needs));
        FVoyagerBuildingInfo Destination;
        const int32 Building=Life.GoalBuilding>=0?Life.GoalBuilding:Life.Home;
        if(AVoyagerSettlement::GetBuildingInfo(Identity.System,Identity.Planet,Identity.Site,Building,Destination))
        {
            const double Distance=FVector::Dist(Player->GetActorLocation(),Destination.DoorOutside)/100.0;
            return FString::Printf(TEXT("My next stop is %s. The entrance is about %.0f meters from here. %s"),*Destination.Name,Distance,*NeedSummary(Life.Needs));
        }
        return FString::Printf(TEXT("I'm taking a break near the square. %s"),*NeedSummary(Life.Needs));
    }
    if(Topic==Ask::Work||Topic==Ask::Home)
    {
        FVoyagerBuildingInfo Place;
        if(AVoyagerSettlement::GetBuildingInfo(Identity.System,Identity.Planet,Identity.Site,Topic==Ask::Home?Identity.Home:Identity.Workplace,Place))
            return (Topic==Ask::Home?FString(TEXT("I live at ")):FString(TEXT("My usual stop is ")))+Place.Name+TEXT(".");
        return TEXT("I'm still finding my feet around here.");
    }
    if(Topic==Ask::Finance||Topic==Ask::Needs||Topic==Ask::Destination)
        return TEXT("I'd rather keep that to myself. Are you looking for directions?");
    if(Topic==0)
    {
        static const TCHAR* Greetings[]={TEXT("Welcome. I live here, just off the square. The cafes and market are open; walk through any marked entrance."),TEXT("Hello, traveler. I keep this district's equipment running. I'm between the workshop and my next maintenance stop."),TEXT("A new face! I work at the market. Come inside and have a look around; the street doors are open."),TEXT("Good to see you on your feet. I'm one of the medics here. The clinic is open if you need a quiet place to rest."),TEXT("Welcome to the district. You're free to explore the buildings. Please keep mining tools and ship fire away from the streets."),TEXT("Hello! I'm making deliveries around the district. These ramps lead straight into the buildings. Mind the people at the doors.")};
        return Greetings[FMath::Clamp(Identity.Role,0,5)];
    }
    if(Topic==1)
    {
        FVoyagerBuildingInfo Home,Workplace;
        AVoyagerSettlement::GetBuildingInfo(Identity.System,Identity.Planet,Identity.Site,Identity.Home,Home);
        AVoyagerSettlement::GetBuildingInfo(Identity.System,Identity.Planet,Identity.Site,Identity.Workplace,Workplace);
        if(Identity.Role==0)return FString::Printf(TEXT("My home is %s. I visit the market in the day, eat at a cafe, and head home after ten."),*Home.Name);
        if(Identity.Role==4)return TEXT("I patrol the streets and check loud disturbances. We stagger the night watch so there's still someone outside when the district sleeps.");
        if(Identity.Role==5)return TEXT("I carry deliveries between the market, clinic, cafes and workshops. I take the streets and ramps; there's no quick route through somebody's walls.");
        return FString::Printf(TEXT("My usual shift is at %s. We break for food around noon and six, then return home after ten."),*Workplace.Name);
    }
    FVoyagerBuildingInfo Destination;
    AVoyagerSettlement::GetBuildingInfo(Identity.System,Identity.Planet,Identity.Site,BuildingForRole(Identity.Role==3?1:0,0),Destination);
    const double Distance=FVector::Dist(Player->GetActorLocation(),Destination.DoorOutside)/100.0;
    return FString::Printf(TEXT("%s is about %.0f meters from here. Follow the street to its sign, then take the ramp through the open door. All ground floors are accessible."),*Destination.Name,Distance);
}

void AVoyagerCitizen::EndConversation(APawn* Player)
{
    if(!HasAuthority()||!Player||ConversationPartner.Get()!=Player)return;
    ConversationUntil=0.f;ConversationPartner.Reset();
    Pose.Activity=Route.IsValidIndex(RouteCursor)?(Pose.bAlarmed?(Identity.Role==4?Investigate:Shelter):Commute):ArrivalActivity;
    ForceNetUpdate();
}

void AVoyagerCitizen::NotifyDisturbance(const FVector& Position)
{
    if(!IsAlive())return;
    if(!HasAuthority()||!Identity.bInitialized)return;
    const float Time=float(SynchronizedTime());
    if(Time-LastAlarmTime<1.5f||FVector::DistSquared(GetActorLocation(),Position)>FMath::Square(14000.f))return;
    LastAlarmTime=Time;AlarmPosition=Position;AlarmUntil=Time+Random.FRandRange(12.f,19.f);Pose.bAlarmed=true;
    ConversationUntil=0.f;ConversationPartner.Reset();
    if(Identity.Role==4&&!Trauma.bDisarmed)RouteTo(NearestStreetNode(Position),Investigate);
    else
    {
        int32 Refuge=Identity.Home;double Best=TNumericLimits<double>::Max();
        for(int32 I=0;I<AVoyagerSettlement::BuildingCount();++I)
        {
            const double Distance=FVector::DistSquared(GetActorLocation(),Navigation[BuildingNode(I,Approach)].Position);
            if(Distance<Best){Best=Distance;Refuge=I;}
        }
        RouteTo(BuildingNode(Refuge),Shelter);
    }
    ForceNetUpdate();
}

void AVoyagerCitizen::PlayHomeAction(uint8 Kind,int32 Building,int32 Apartment)
{
    if(!HasAuthority()||!IsAlive()||HomeMotion.Active()||Pose.bAlarmed||ConversationPartner.IsValid()||
       Pose.Building!=Building||Identity.Home!=Building||Identity.HomeSlot/4!=Apartment||
       Kind!=HomeGoal||Kind>=UE_ARRAY_COUNT(FixtureNodes)||CurrentNode!=FixtureNodes[Kind])return;
    FVoyagerBuildingInfo Info;
    if(!AVoyagerSettlement::GetBuildingInfo(Identity.System,Identity.Planet,Identity.Site,Building,Info))return;
    const uint8 Place=lc::HomeFixture(Kind)==lc::HomeFixture::Bed?uint8(Identity.HomeSlot%4):0;
    if(!HomeMotion.Begin(Info,Apartment,Kind,Place,float(SynchronizedTime()),FMath::Max(9.f,IdleRemaining)))return;
    Pose.Velocity=FVector::ZeroVector;
    Pose.Rotation=HomeMotion.Facing;
    if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerHomeAudit")))
        UE_LOG(LogTemp,Display,TEXT("VOYAGER HOME occupant=%d fixture=%d building=%d unit=%d"),Identity.Ordinal,Kind,Building,Apartment);
    ForceNetUpdate();
}

void AVoyagerCitizen::Simulate(float D)
{
    if(!Identity.bInitialized||!IsAlive())return;
    const auto State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State||State->SystemSeed!=Identity.System||State->bTransitioning)return;
    CityLifeRefreshRemaining-=D;
    if(CityLifeRefreshRemaining<=0.f)
    {
        CityLifeRefreshRemaining=.8f+float(Identity.Ordinal%5)*.04f;
        RefreshCityLife();if(!IsAlive())return;
    }
    if(Trauma.Responding())
    {
        HomeMotion={};
        ConversationPartner.Reset();
        Pose.bArmed=false;
        if(Identity.Role==4)if(auto* Law=AVoyagerLaw::Find(GetWorld()))Law->TickGuard(this,D);
        const FVector Before=GetActorLocation();
        Trauma.Respond(this,D);
        Pose.Location=GetActorLocation();
        Pose.Rotation=GetActorRotation();
        Pose.ServerTime=float(SynchronizedTime());
        Pose.Velocity=(Pose.Location-Before)/FMath::Max(D,.001f);
        Pose.GaitDistance+=float(FVector::Distance(Pose.Location,Before));
        // Keep the displacement even if a player takes the rifle between
        // updates while this guard is already running back to it.
        PassingOffset=Pose.Location-PathPosition;
        return;
    }
    const float Time=float(SynchronizedTime());const FVector Position=PathPosition;
    const FVector Up=Voyager::SurfaceNormal(Identity.System,Identity.Planet,Position);
    if(Identity.Role==4)
    {
        if(auto Law=AVoyagerLaw::Find(GetWorld()))
        {
            Law->TickGuard(this,D);
            const bool Armed=Tactics.bReady;
            if(Pose.bArmed!=Armed){Pose.bArmed=Armed;ForceNetUpdate();}
            if(Armed)
            {
                HomeMotion={};
                ConversationPartner.Reset();ConversationUntil=0.f;Pose.Activity=Investigate;
                const FVector Before=Pose.Location;
                Pose.Location=GetActorLocation();
                // Every successive sidestep must preserve a direct return to
                // the pedestrian route. Reject corner cuts at the first step.
                if(Tactics.bStrafing)
                {
                    const FVector Lift=Up*90.;
                    const FCollisionQueryParams Query(SCENE_QUERY_STAT(GuardRoute),false,this);
                    if(FVector::DistSquared(Position,Pose.Location)>FMath::Square(900.)||
                        GetWorld()->SweepTestByObjectType(Position+Lift,Pose.Location+Lift,
                            FQuat::FindBetweenNormals(FVector::UpVector,Up),FCollisionObjectQueryParams(ECC_WorldStatic),
                            FCollisionShape::MakeCapsule(29.f,73.f),Query))
                    {
                        Tactics.Move=lc::arsenal::Move::idle;
                        Tactics.bStrafing=false;
                        SetActorLocation(Before);
                        Pose.Location=Before;
                    }
                }
                PassingOffset=Pose.Location-PathPosition;
                Pose.Velocity=(Pose.Location-Before)/FMath::Max(D,.001f);
                Pose.GaitDistance+=float(FVector::Distance(Before,Pose.Location));
                Pose.ServerTime=Time;
                Pose.Rotation=Voyager::TangentRotation(Up,Tactics.Threat-Pose.Location);
                SetActorRotation(Pose.Rotation);return;
            }
        }
    }
    // Sidewalk lanes use at most 40 cm. Retrace a longer escape before
    // advancing the original route so a corner cannot drag us through a wall.
    if(PassingOffset.SizeSquared()>41.*41.)
    {
        const FVector Before=Pose.Location;
        PassingOffset=FMath::VInterpConstantTo(PassingOffset,FVector::ZeroVector,D,180.f);
        Pose.Location=Position+PassingOffset;
        Pose.Velocity=(Pose.Location-Before)/FMath::Max(D,.001f);
        Pose.GaitDistance+=float(FVector::Distance(Before,Pose.Location));
        Pose.ServerTime=Time;
        const auto Facing=Voyager::TangentRotation(Up,Pose.Velocity).Quaternion();
        Pose.Rotation=FQuat::Slerp(GetActorQuat(),Facing,1.f-FMath::Exp(-D*9.f)).GetNormalized().Rotator();
        SetActorLocationAndRotation(Pose.Location,Pose.Rotation,false);
        return;
    }
    if(HomeMotion.Active())
    {
        if(Time>=HomeMotion.End||Pose.bAlarmed||ConversationPartner.IsValid()||Pose.Building!=Identity.Home||
           Route.IsValidIndex(RouteCursor)||FVector::DistSquared(PathPosition,HomeMotion.Anchor)>FMath::Square(360.))
        {
            HomeMotion={}; IdleRemaining=0.f; CityLifeRefreshRemaining=0.f; ForceNetUpdate();
        }
        else
        {
            Pose.ServerTime=Time; Pose.Velocity=FVector::ZeroVector;
            return;
        }
    }
    if(Pose.bAlarmed&&Time>=AlarmUntil)
    {
        Pose.bAlarmed=false;
        // Finish the doorway or road edge before choosing a normal activity.
        ArrivalActivity=Identity.Role==4?Patrol:Rest;
        if(!Route.IsValidIndex(RouteCursor)){IdleRemaining=2.f;Pose.Activity=ArrivalActivity;}
    }
    APawn* Partner=ConversationPartner.Get();
    if(Partner&&Time<ConversationUntil&&FVector::DistSquared(Position,Partner->GetActorLocation())<FMath::Square(550.f))
    {
        Pose.Activity=Talk;Pose.Velocity=FVector::ZeroVector;
        const FVector Facing=FVector::VectorPlaneProject(Partner->GetActorLocation()-Position,Up).GetSafeNormal();
        if(!Facing.IsNearlyZero())Pose.Rotation=Voyager::TangentRotation(Up,Facing);
        Pose.ServerTime=Time;SetActorRotation(Pose.Rotation);return;
    }
    if(Partner||ConversationUntil>0.f)
    {
        ConversationPartner.Reset();ConversationUntil=0.f;
        Pose.Activity=Route.IsValidIndex(RouteCursor)?(Pose.bAlarmed?(Identity.Role==4?Investigate:Shelter):Commute):ArrivalActivity;
    }
    ThinkRemaining-=D;
    if(ThinkRemaining<=0.f)
    {
        ThinkRemaining=Random.FRandRange(.65f,1.05f);
        if(!Route.IsValidIndex(RouteCursor)&&IdleRemaining<=0.f&&!Pose.bAlarmed)ChooseActivity();
        if(!Pose.bAlarmed&&Time-LastGreetingTime>35.f)
        {
            for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
            {
                APawn* Player=It->Get()?It->Get()->GetPawn():nullptr;if(!Player)continue;
                const double Dist=FVector::DistSquared(Position,Player->GetActorLocation());
                if(Dist>FMath::Square(140.f)&&Dist<FMath::Square(420.f))
                {
                    FCollisionQueryParams Query(SCENE_QUERY_STAT(CitizenGreeting),false,this);Query.AddIgnoredActor(Player);FHitResult Hit;
                    if(!GetWorld()->LineTraceSingleByChannel(Hit,Position+Up*155.f,Player->GetPawnViewLocation(),ECC_Visibility,Query))
                    {
                        LastGreetingTime=Time;ConversationPartner=Player;ConversationUntil=Time+2.5f;Pose.Activity=Talk;break;
                    }
                }
            }
        }
    }
    if(!Route.IsValidIndex(RouteCursor))
    {
        IdleRemaining-=D;Pose.Velocity=FVector::ZeroVector;Pose.ServerTime=Time;
        if(!Pose.bAlarmed && HomeGoal>0 && HomeGoal<UE_ARRAY_COUNT(FixtureNodes) && CurrentNode==FixtureNodes[HomeGoal])
        {
            const auto Goal=lc::HomeFixture(HomeGoal);
            const bool Left=Goal==lc::HomeFixture::Fridge||Goal==lc::HomeFixture::Tap||
                (Goal==lc::HomeFixture::Bed&&Identity.HomeSlot%2==0);
            const FVector Facing=Left?-HomeSide:HomeSide;
            Pose.Rotation=FQuat::Slerp(GetActorQuat(),Voyager::TangentRotation(Up,Facing).Quaternion(),1.-FMath::Exp(-D*6.)).Rotator();
        }
        if(!Pose.bAlarmed && AtStall(CurrentNode))
        {
            const auto Pole=AVoyagerSettlement::SiteDirection(Identity.System,Identity.Planet,Identity.Site);
            const FVector Facing=Voyager::TangentRotation(Pole).Quaternion().GetAxisY()*((CurrentNode-StallNode(0))&2?-1.:1.);
            Pose.Rotation=FQuat::Slerp(GetActorQuat(),Voyager::TangentRotation(Up,Facing).Quaternion(),1.-FMath::Exp(-D*5.)).Rotator();
        }
        if(Pose.bAlarmed&&Identity.Role==4)
        {
            const FVector Facing=FVector::VectorPlaneProject(AlarmPosition-Position,Up).GetSafeNormal();
            if(!Facing.IsNearlyZero())Pose.Rotation=Voyager::TangentRotation(Up,Facing);
        }
        SetActorRotation(Pose.Rotation);return;
    }
    const int32 NextNode=Route[RouteCursor];const FVector Destination=Navigation[NextNode].Position;
    const FVector Delta=Destination-Position;const double Distance=Delta.Size();
    float Speed=Pose.bAlarmed?(Identity.Role==4?320.f:390.f):(Identity.Role==5?170.f:135.f);
    Speed*=Trauma.GaitScale(this);
    // Identity controls cadence. Anticipate corners, but keep a continuous
    // pace through an intermediate waypoint on the same stretch of pavement.
    if(!Pose.bAlarmed)
    {
        const float Pace=.83f+.32f*float(Identity.Seed%101)/100.f;
        Speed*=Pace*(1.f+.035f*FMath::Sin(Time*.84f+float(Identity.Seed%127)));
        if(Distance<155. && Distance>1.)
        {
            const FVector Ahead=Route.IsValidIndex(RouteCursor+1)?
                (Navigation[Route[RouteCursor+1]].Position-Destination).GetSafeNormal():FVector::ZeroVector;
            const double Turn=1.-FMath::Clamp(FVector::DotProduct(Ahead,Delta/Distance),0.,1.);
            Speed*=float(1.-Turn*.54*(1.-Distance/155.));
        }
        Speed=FMath::Min(Speed,180.f);
    }
    if(!IsStreetNode(CurrentNode)||!IsStreetNode(NextNode))Speed=FMath::Min(Speed,190.f);
    const FVector Direction=Delta.GetSafeNormal();
    // Turn at corners before advancing. The previous instantaneous path change
    // translated a still-sideways mesh across the road for several frames.
    const FVector TangentDirection=FVector::VectorPlaneProject(Direction,Up).GetSafeNormal();
    const float FacingAlignment=float(FVector::DotProduct(GetActorForwardVector(),TangentDirection));
    Speed*=FMath::Clamp((FacingAlignment+.15f)/1.15f,.05f,1.f);
    // Personal space is resolved along the existing path, so yielding cannot
    // steer an inhabitant sideways through a wall or off an entrance ramp.
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
    {
        APawn* Player=It->Get()?It->Get()->GetPawn():nullptr;if(!Player)continue;
        if(FMath::Abs(FVector::DotProduct(Player->GetActorLocation()-Position,Up))>220.)continue;
        const FVector ToPlayer=FVector::VectorPlaneProject(Player->GetActorLocation()-Position,Up);
        if(ToPlayer.SizeSquared()<FMath::Square(120.f)&&FVector::DotProduct(Direction,ToPlayer)>10.f)Speed=0.f;
    }
    for(TActorIterator<AVoyagerCitizen> It(GetWorld());It;++It)
    {
        const auto Other=*It;
        if(Other==this||!Other->IsAlive()||Other->Identity.Planet!=Identity.Planet||Other->Identity.Site!=Identity.Site)continue;
        if(FMath::Abs(FVector::DotProduct(Other->GetActorLocation()-GetActorLocation(),Up))>220.)continue;
        const FVector ToOther=FVector::VectorPlaneProject(Other->GetActorLocation()-GetActorLocation(),Up);
        if(ToOther.SizeSquared()>FMath::Square(105.f)||FVector::DotProduct(ToOther,Direction)<15.f)continue;
        const double Alignment=FVector::DotProduct(Direction,Other->GetActorForwardVector());
        // Passing lanes already separate opposing walkers. Brake progressively
        // behind a leader and let an arriving customer walk past a bystander.
        const double Along=FVector::DotProduct(Direction,ToOther);
        if((ToOther-Direction*Along).SizeSquared()>FMath::Square(59.))continue;
        if(Alignment>.35 || Identity.Ordinal>Other->Identity.Ordinal)
        {
            if(Other->Pose.Velocity.IsNearlyZero() && (!Other->Route.IsValidIndex(Other->RouteCursor)||AtStall(NextNode)))continue;
            Speed*=float(FMath::Clamp((Along-57.)/48.,0.,1.));
        }
    }
    const float Step=FMath::Min(float(Distance),Speed*D);FVector NewPosition=Position+Direction*Step;
    // Feet follow what is underneath: up the kerb onto a sidewalk, down to the carriageway
    // at a crossing.
    if(IsStreetNode(CurrentNode)&&IsStreetNode(NextNode))
        NewPosition=Voyager::SurfacePoint(Identity.System,Identity.Planet,Voyager::SurfaceNormal(Identity.System,Identity.Planet,NewPosition),
            AVoyagerSettlement::WalkingClearance(Identity.System,Identity.Planet,Identity.Site,NewPosition));
    if(Distance<=FMath::Max(4.f,Speed*D))
    {
        NewPosition=Destination;CurrentNode=NextNode;++RouteCursor;
        if(IsIndoorNode(CurrentNode))Pose.Building=Navigation[CurrentNode].Building;
        else if(IsStreetNode(CurrentNode))Pose.Building=INDEX_NONE;
        ReportCityPresence();
        if(!Route.IsValidIndex(RouteCursor))
        {
            Pose.Activity=ArrivalActivity;
            if(!Pose.bAlarmed&&HomeGoal>0&&HomeGoal<UE_ARRAY_COUNT(FixtureNodes)&&CurrentNode==FixtureNodes[HomeGoal]&&CityLife.IsValid())
                CityLife->ResidentArrived(this,Identity.Site,Identity.Ordinal,Identity.Home,Identity.HomeSlot/4,HomeGoal);
            IdleRemaining=ArrivalActivity==Rest?Random.FRandRange(35.f,65.f):Random.FRandRange(12.f,28.f);
            if(Identity.Role==5||ArrivalActivity==Patrol)IdleRemaining=Random.FRandRange(2.f,5.f);
        }
    }
    const bool bOnStreet=IsStreetNode(CurrentNode)&&IsStreetNode(NextNode);
    // Opposing pedestrians keep to their own side of a sidewalk. The offset stays inside the
    // narrowest 1.4 m sidewalk and fades out at ramps.
    const bool OnWalk=bOnStreet&&!AtStall(CurrentNode)&&!AtStall(NextNode);
    const double Side=34.+(Identity.Seed%7);
    const FVector DesiredPassing=Step<=0.f?PassingOffset:(OnWalk?FVector::CrossProduct(Up,Direction).GetSafeNormal()*Side:FVector::ZeroVector);
    PassingOffset=FMath::VInterpTo(PassingOffset,DesiredPassing,D,5.f);
    const FVector BodyPosition=NewPosition+PassingOffset;
    Pose.Velocity=(BodyPosition-Pose.Location)/FMath::Max(D,.001f);Pose.GaitDistance+=float((NewPosition-Position).Size());
    if(!TangentDirection.IsNearlyZero())
    {
        const FQuat Target=Voyager::TangentRotation(Voyager::SurfaceNormal(Identity.System,Identity.Planet,NewPosition),Direction).Quaternion();
        Pose.Rotation=FQuat::Slerp(GetActorQuat(),Target,1.f-FMath::Exp(-D*9.f)).GetNormalized().Rotator();
    }
    PathPosition=NewPosition;Pose.Location=BodyPosition;Pose.ServerTime=Time;SetActorLocationAndRotation(BodyPosition,Pose.Rotation,false);
}

void AVoyagerCitizen::UpdateSignificance()
{
    NearestViewerDistance=TNumericLimits<float>::Max();
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
    {
        auto Controller=It->Get();if(!Controller||(!HasAuthority()&&!Controller->IsLocalController()))continue;
        APawn* Player=Controller->GetPawn();if(Player)NearestViewerDistance=FMath::Min(NearestViewerDistance,float(FVector::Dist(GetActorLocation(),Player->GetActorLocation())));
    }
    SetActorTickInterval(CrowdTier==0&&NearestViewerDistance<12000.f?0.f:CrowdTier<2?.0667f:.15f);
    if(CitizenMesh)
    {
        if(!CitizenMesh->ComponentHasTag(TEXT("VoyagerRagdoll")))
            CitizenMesh->SetComponentTickInterval(CrowdTier==0?0.f:CrowdTier==1?.0667f:.15f);
        CitizenMesh->SetCastShadow(CrowdTier==0);
    }
    const bool bShowDetails=NearestViewerDistance<6500.f;
    if(bShowDetails!=bDetailsVisible)
    {
        bDetailsVisible=bShowDetails;for(auto Detail:DetailParts)if(IsValid(Detail))Detail->SetVisibility(bShowDetails);
    }
}

void AVoyagerCitizen::SetCrowdTier(uint8 Tier)
{
    if(CrowdTier==Tier)return;
    CrowdTier=Tier;UpdateSignificance();
}

void AVoyagerCitizen::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);SignificanceRemaining-=DeltaSeconds;
    if(SignificanceRemaining<=0.f){SignificanceRemaining=.5f+float(Identity.Ordinal%5)*.03f;UpdateSignificance();}
    if(HasAuthority())
    {
        MovementAccumulator+=DeltaSeconds;const float Interval=NearestViewerDistance<18000.f?.05f:.10f;
        if(MovementAccumulator>=Interval){const float D=FMath::Min(MovementAccumulator,.2f);MovementAccumulator=0;Simulate(D);}
    }
    if(GetNetMode()!=NM_DedicatedServer)
    {
        if(IsAlive()||!CitizenMesh||!CitizenMesh->ComponentHasTag(TEXT("VoyagerRagdoll")))Animate(DeltaSeconds);
        if(Trauma.Active())Trauma.Present(this);
    }
}

AVoyagerCitizenManager::AVoyagerCitizenManager()
{
    PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickInterval=.5f;bReplicates=true;bAlwaysRelevant=true;
    SetReplicateMovement(false);SetNetUpdateFrequency(2.f);SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("CitizenManagerRoot")));
    CityPopulations.Init(0,Voyager::PlanetCount*AVoyagerSettlement::SitesPerPlanet);
}

void AVoyagerCitizenManager::BeginPlay() { Super::BeginPlay(); } // Peers rank their own visual LOD; only authority spawns/simulates.
void AVoyagerCitizenManager::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);DOREPLIFETIME(AVoyagerCitizenManager,Population);DOREPLIFETIME(AVoyagerCitizenManager,CityPopulations);
}

float AVoyagerCitizenManager::CityHour(const UWorld* World)
{
    if(!World)return 8.f;
    if(const auto Life=AVoyagerCityLife::Find(World))return Life->CityHour();
    const auto State=World->GetGameState<AVoyagerState>();
    const double Time=State?State->GetServerWorldTimeSeconds():World->GetTimeSeconds();
    return float(FMath::Fmod(8.0+Time/60.0,24.0));
}

FString AVoyagerCitizenManager::ClockText(const UWorld* World)
{
    const float Hour=CityHour(World);const int32 Hours=FMath::FloorToInt(Hour);const int32 Minutes=FMath::FloorToInt((Hour-Hours)*60.f);
    return FString::Printf(TEXT("%02d:%02d"),Hours,Minutes);
}

int32 AVoyagerCitizenManager::CitizensInCity(int32 Planet,int32 Site) const
{
    const int32 Index=Planet*AVoyagerSettlement::SitesPerPlanet+Site;return CityPopulations.IsValidIndex(Index)?CityPopulations[Index]:0;
}

void AVoyagerCitizenManager::ClearPopulation()
{
    for(auto Citizen:Citizens)if(IsValid(Citizen))Citizen->Destroy();Citizens.Empty();UpdateCounts();
}

void AVoyagerCitizenManager::UpdateCounts()
{
    Citizens.RemoveAll([](const TObjectPtr<AVoyagerCitizen>& Citizen){return !IsValid(Citizen);});
    CityPopulations.Init(0,Voyager::PlanetCount*AVoyagerSettlement::SitesPerPlanet);
    for(auto Citizen:Citizens)
    {
        const int32 Index=Citizen->PlanetIndex()*AVoyagerSettlement::SitesPerPlanet+Citizen->SiteIndex();
        if(Citizen->IsAlive()&&CityPopulations.IsValidIndex(Index))++CityPopulations[Index];
    }
    Population=0;for(auto Citizen:Citizens)if(Citizen->IsAlive())++Population;ForceNetUpdate();
}

bool AVoyagerCitizenManager::SpawnCitizen(int32 Planet,int32 Site)
{
    if(Citizens.Num()>=MaximumPopulation)return false;
    auto Life=AVoyagerCityLife::Find(GetWorld());
    if(Life&&!Life->IsReady())return false;
    TSet<int32> Ordinals;
    for(auto Citizen:Citizens)if(IsValid(Citizen)&&Citizen->PlanetIndex()==Planet&&Citizen->SiteIndex()==Site)Ordinals.Add(Citizen->OrdinalIndex());
    int32 Ordinal=0;
    while(Ordinal<CitizensPerCity&&(Ordinals.Contains(Ordinal)||DeadCitizens.Contains((Planet*AVoyagerSettlement::SitesPerPlanet+Site)*CitizensPerCity+Ordinal)
        ||(Life&&!Life->IsCitizenAlive(ActiveSystem,Planet,Site,Ordinal))))++Ordinal;
    if(Ordinal>=CitizensPerCity)return false;
    if(Life)
    {
        FVoyagerCitizenLifeView Resident;
        if(!Life->GetCitizen(ActiveSystem,Planet,Site,Ordinal,Resident)||!Resident.bReady)return false;
        if(Resident.Home<0||Resident.Home>=AVoyagerSettlement::BuildingCount())
        {
            UE_LOG(LogTemp,Error,TEXT("VOYAGER CITY LIFE INVALID HOME system=%d planet=%d site=%d citizen=%d home=%d"),ActiveSystem,Planet,Site,Ordinal,Resident.Home);
            return false;
        }
    }
    FRandomStream Seed(int32(Voyager::Hash(uint32(Voyager::PlanetSeed(ActiveSystem,Planet))^uint32(Site*7717+Ordinal*104729+5371))&0x7fffffff));
    const int32 StreetStart=AVoyagerSettlement::StreetNodeAt(Seed.RandRange(1,AVoyagerSettlement::StreetSpan-2),
        Seed.RandRange(1,AVoyagerSettlement::StreetSpan-2));
    int32 StartNode=AVoyagerSettlement::SidewalkNodeAt(StreetStart,Seed.RandRange(0,3));
    FVector Position;
    if(!AVoyagerSettlement::GetSidewalkNode(ActiveSystem,Planet,Site,StartNode,Position))return false;
    // Start the first regulars at actual storefronts instead of hiding everyone
    // deep inside a residence as the city first streams in.
    if(Ordinal<6)
    {
        FVoyagerBuildingInfo Info;
        const int32 Building=8+Ordinal;
        if(AVoyagerSettlement::GetBuildingInfo(ActiveSystem,Planet,Site,Building,Info))
        {StartNode=BuildingNode(Building,Approach);Position=Info.DoorOutside;}
    }
    else if(Ordinal%8==7)
    {
        // Arrivals along the market walk give the square foot traffic while
        // other residents commute from the outer blocks.
        const int32 Corner=(Ordinal/8)%4;
        const int32 X=(Corner&1)?5:3,Y=(Corner&2)?5:3;
        StartNode=Voyager::IsCityPlanet(ActiveSystem,Planet)?
            VoyagerTerraces::Node(0,FMath::RoundToInt(FMath::Atan2(double(Y-4),double(X-4))/VoyagerTerraces::Step)):
            AVoyagerSettlement::SidewalkNodeAt(AVoyagerSettlement::StreetNodeAt(X,Y),Corner^3^((Ordinal/32)%4));
        if(!AVoyagerSettlement::GetSidewalkNode(ActiveSystem,Planet,Site,StartNode,Position))return false;
    }
    else if(Ordinal%6==0)
    {
        FVoyagerBuildingInfo Info;
        const int32 Building=(Ordinal*7)%AVoyagerSettlement::BuildingCount();
        if(AVoyagerSettlement::GetBuildingInfo(ActiveSystem,Planet,Site,Building,Info))
        {StartNode=BuildingNode(Building,Room);Position=Info.InteriorPoint;}
    }
    const FVector Up=Voyager::SurfaceNormal(ActiveSystem,Planet,Position);
    const FTransform Transform(Voyager::TangentRotation(Up),Position);
    auto Citizen=GetWorld()->SpawnActorDeferred<AVoyagerCitizen>(AVoyagerCitizen::StaticClass(),Transform,this,nullptr,ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if(!Citizen)return false;
    Citizen->InitializeCitizen(ActiveSystem,Planet,Site,Ordinal,StartNode);
    // Initialization already moved the root to its navigation pose. Passing
    // that pose as a new spawn transform applies the deferred delta twice.
    Citizen->FinishSpawning(Transform);
    Citizens.Add(Citizen);
    return true;
}

void AVoyagerCitizenManager::ReportDisturbance(const FVector& Position)
{
    if(!HasAuthority())return;const float Time=GetWorld()->GetTimeSeconds();
    if(Time-LastReportTime<.8f&&FVector::DistSquared(Position,LastReportPosition)<FMath::Square(1000.f))return;
    LastReportTime=Time;LastReportPosition=Position;
    for(auto Citizen:Citizens)if(IsValid(Citizen))Citizen->NotifyDisturbance(Position);
}

void AVoyagerCitizenManager::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    // Rank visual cost independently on each peer. The server still owns every identity,
    // schedule and route. Only the closest 24 get full-rate skeletons and shadows.
    TArray<TPair<double,AVoyagerCitizen*>> Ranked;
    for(TActorIterator<AVoyagerCitizen> It(GetWorld());It;++It){double D=DBL_MAX;
        for(FConstPlayerControllerIterator P=GetWorld()->GetPlayerControllerIterator();P;++P)
            if(auto* C=P->Get();C&&C->GetPawn()&&(HasAuthority()||C->IsLocalController()))D=FMath::Min(D,FVector::DistSquared(It->GetActorLocation(),C->GetPawn()->GetActorLocation()));
        Ranked.Emplace(D,*It);}
    Ranked.Sort([](const auto& A,const auto& B){return A.Key!=B.Key?A.Key<B.Key:A.Value->OrdinalIndex()<B.Value->OrdinalIndex();});
    for(int32 I=0;I<Ranked.Num();++I)Ranked[I].Value->SetCrowdTier(I<24?0:I<48?1:2);
    if(!HasAuthority())return;
    const auto State=GetWorld()->GetGameState<AVoyagerState>();if(!State)return;
    if(ActiveSystem!=State->SystemSeed){ClearPopulation();DeadCitizens.Empty();ActiveSystem=State->SystemSeed;}
    if(State->bTransitioning)return;
    // D-051: a city under siege has been evacuated; nobody walks its streets.
    if(AVoyagerCityfall::Find(GetWorld())){if(Citizens.Num())ClearPopulation();return;}
    TSet<int32> WantedCities;TSet<int32> RetainedCities;
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
    {
        APawn* Player=It->Get()?It->Get()->GetPawn():nullptr;if(!Player)continue;
        const FVector Position=Player->GetActorLocation();const int32 Planet=Voyager::NearestPlanet(ActiveSystem,Position);
        const double Altitude=Voyager::SurfaceAltitude(ActiveSystem,Planet,Position);
        const auto* Store=UVoyagerExcavationSubsystem::Find(GetWorld());
        const double Lower=Store&&Store->IsCarvedAuthoritative(ActiveSystem,Planet,Position-Voyager::PlanetCenter(ActiveSystem,Planet))?-41000.0:-1000.0;
        if(Altitude>40000.0||Altitude<Lower)continue;
        for(int32 Site=0;Site<Voyager::CitySiteCount(ActiveSystem,Planet);++Site)
        {
            const FVector Center=Voyager::SurfacePoint(ActiveSystem,Planet,AVoyagerSettlement::SiteDirection(ActiveSystem,Planet,Site));
            const double Distance=FVector::DistSquared(Position,Center);const int32 Key=Planet*AVoyagerSettlement::SitesPerPlanet+Site;
            if(Distance<FMath::Square(95000.f))RetainedCities.Add(Key);
            if(Altitude<30000.f&&Distance<FMath::Square(70000.f))WantedCities.Add(Key);
        }
    }
    const int32 PerCityQuota=WantedCities.IsEmpty()?CitizensPerCity:FMath::Clamp(MaximumPopulation/WantedCities.Num(),1,CitizensPerCity);
    for(int32 I=Citizens.Num()-1;I>=0;--I)
    {
        auto Citizen=Citizens[I];
        const int32 Key=IsValid(Citizen)?Citizen->PlanetIndex()*AVoyagerSettlement::SitesPerPlanet+Citizen->SiteIndex():INDEX_NONE;
        const bool bOverQuota=IsValid(Citizen)&&Citizen->OrdinalIndex()>=PerCityQuota;
        const bool bReservedForActiveCities=!WantedCities.IsEmpty()&&!WantedCities.Contains(Key);
        if(!IsValid(Citizen)||!RetainedCities.Contains(Key)||bOverQuota||bReservedForActiveCities)
        {
            // Keep a wounded resident's identity in its existing slot until
            // the final pulse has reached the city ledger. The cap still holds.
            if(IsValid(Citizen)&&Citizen->IsAlive()&&Citizen->FindComponentByClass<UVoyagerBleed>())continue;
            if(IsValid(Citizen))Citizen->Destroy();
            Citizens.RemoveAtSwap(I);
        }
    }
    TArray<int32> Keys=WantedCities.Array();Keys.Sort();
    for(int32 Attempt=0;Attempt<3&&!Keys.IsEmpty()&&Citizens.Num()<MaximumPopulation;++Attempt)
    {
        const int32 Key=Keys[CityCursor++%Keys.Num()];int32 Existing=0;
        for(auto Citizen:Citizens)if(Citizen->PlanetIndex()*AVoyagerSettlement::SitesPerPlanet+Citizen->SiteIndex()==Key)++Existing;
        if(Existing<PerCityQuota)SpawnCitizen(Voyager::CityPlanet(ActiveSystem,Key),Voyager::CitySite(ActiveSystem,Key));
    }
    UpdateCounts();
}

void AVoyagerCitizenManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if(HasAuthority())ClearPopulation();Super::EndPlay(EndPlayReason);
}

void AVoyagerCitizen::OnRep_Health()
{
    if(!IsAlive())
    {
        InteractionCapsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        if(GuardWeapon&&!GuardWeapon->ComponentHasTag(TEXT("VoyagerDroppedWeapon")))GuardWeapon->SetVisibility(false,true);
    }
}
void AVoyagerCitizen::OnRep_Trauma(){Trauma.Present(this);}
float AVoyagerCitizen::TakeDamage(float Damage,const FDamageEvent& Event,AController* DamageInstigator,AActor* Causer)
{
    if(!HasAuthority()||!FMath::IsFinite(Damage)||Damage<=0)return 0.f;
    if(auto State=GetWorld()->GetGameState<AVoyagerState>())if(State->bTransitioning)return 0.f;
    Damage=Trauma.Resolve(this,Damage,Health,Event);
    if(!IsAlive()||Damage<=0)return 0.f;
    const float Applied=FMath::Min(Health,Damage);Health-=Applied;
    UVoyagerBleed::Record(this,Event,DamageInstigator,Applied,Health,Trauma.Part);
    if(IsAlive()&&Event.GetTypeID()==FVoyagerVolleyHit::Id)return Applied;
    if(bCityLifeBound&&CityLife.IsValid())
    {
        PendingDamageId=CityLife->ApplyCitizenDamage(Identity.System,Identity.Planet,Identity.Site,Identity.Ordinal,
            FMath::Clamp(FMath::CeilToInt(Health),0,100));
    }
    // Do not start a fresh assault report or a panic response on each pulse.
    // A delayed death is still a single homicide under the normal witness rules.
    if(VoyagerBleed::IsPulse(Event)&&IsAlive()){ForceNetUpdate();return Applied;}
    ConversationPartner.Reset();ConversationUntil=0;
    if(auto Law=AVoyagerLaw::Find(GetWorld()))Law->ReportCrime(DamageInstigator,GetActorLocation(),IsAlive()?20:100,IsAlive()?TEXT("assault on resident"):TEXT("resident killed"),this);
    if(IsAlive())NotifyDisturbance(Causer?Causer->GetActorLocation():GetActorLocation());
    else FinishDeath();
    ForceNetUpdate();return Applied;
}

void AVoyagerCitizen::FinishDeath()
{
    if(DeathTime>0.f)return;
    ConversationPartner.Reset();ConversationUntil=0.f;
    HomeMotion={};
    DeathTime=FMath::Max(.001f,float(SynchronizedTime()));Pose.Velocity=FVector::ZeroVector;Pose.bAlarmed=false;Pose.bArmed=false;Route.Empty();Pose.ServerTime=DeathTime;
    OnRep_Health();SetLifeSpan(90.f);
    for(TActorIterator<AVoyagerCitizenManager> It(GetWorld());It;++It){It->RecordDeath(this);It->ReportDisturbance(GetActorLocation());}
}
void AVoyagerCitizenManager::RecordDeath(const AVoyagerCitizen* Citizen)
{
    if(HasAuthority()&&Citizen&&Citizen->SystemIndex()==ActiveSystem)
        DeadCitizens.Add((Citizen->PlanetIndex()*AVoyagerSettlement::SitesPerPlanet+Citizen->SiteIndex())*CitizensPerCity+Citizen->OrdinalIndex());
}
