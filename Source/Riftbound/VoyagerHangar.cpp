#include "VoyagerHangar.h"
#include "VoyagerHollowSite.h"
#include "VoyagerGameMode.h"
#include "VoyagerShip.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerLanding.h"
#include "VoyagerLaw.h"
#include "VoyagerCityfall.h"
#include "VoyagerLifts.h"
#include "VoyagerSettlement.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/PointLightComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Net/UnrealNetwork.h"
#include "RiftVisual.h"

namespace
{
    constexpr double RoofZ=1355.;
    constexpr float Seconds=3.6f;
    // Index is the saved, replicated model ID. The 21.7 m minimum pitch
    // leaves a walkable 6.1 m between adjacent 15.6 m wingspans.
    struct FBerth
    {
        double Y;
        const TCHAR* Name;
        const TCHAR* Role;
    };
    constexpr FBerth Berths[]={
        {-3260.,TEXT("KESTREL"),TEXT("SURVEY")},
        {-1090.,TEXT("ODYSSEY"),TEXT("LIVEABOARD")},
        { 1090.,TEXT("SWIFT"),TEXT("COURIER")},
        { 3260.,TEXT("PEREGRINE"),TEXT("INTERCEPTOR")}
    };
    static_assert(UE_ARRAY_COUNT(Berths)==AVoyagerShip::ModelCount);
    AVoyagerShip* MakeShip(UWorld* W,AController* Pilot,int32 Kind,const FTransform& At)
    {
        auto* Ship=W->SpawnActorDeferred<AVoyagerShip>(AVoyagerShip::StaticClass(),At,Pilot,nullptr,ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
        if(Ship)
        {
            Ship->Model=Kind;
            Ship->FinishSpawning(At);
            Ship->ResetFlight(At.GetLocation(),At.Rotator(),true);
        }
        return Ship;
    }
}
AVoyagerHangar::AVoyagerHangar()
{
    bReplicates=true;
    bAlwaysRelevant=true;
    SetReplicateMovement(false);
    SetNetUpdateFrequency(4);
    PrimaryActorTick.bCanEverTick=true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Hangar")));
    for(int I=0;I<2;++I)
    {
        Leaves[I]=CreateDefaultSubobject<USceneComponent>(I?TEXT("ForwardShutter"):TEXT("AftShutter"));
        Leaves[I]->SetupAttachment(GetRootComponent());
    }
}

FTransform AVoyagerHangar::Datum()
{
    const double R=Voyager::PlanetRadius(Voyager::HomeSystem,0);
    const FVector Up=FVector(Voyager::PortX,Voyager::PortY,R).GetSafeNormal();
    return FTransform(Voyager::TangentRotation(Up),Voyager::PlanetCenter(Voyager::HomeSystem,0)+Up*(R+Voyager::PortFloor));
}
FVector AVoyagerHangar::Bay(int32 I)
{
    const auto& Slot=Berths[FMath::Clamp(I,0,int32(AVoyagerShip::ModelCount)-1)];
    return Datum().TransformPosition({I==1?440.:120.,Slot.Y,160});
}
bool AVoyagerHangar::OverPad(FVector P)
{
    const FVector L=Datum().InverseTransformPosition(P);
    return FMath::Abs(L.X)<3320&&FMath::Abs(L.Y)<4680&&L.Z>-100&&L.Z<RoofZ+850;
}
bool AVoyagerHangar::Inside(FVector P)
{
    return OverPad(P)&&Datum().InverseTransformPosition(P).Z<RoofZ-20;
}
int32 AVoyagerHangar::Berth(const AVoyagerShip* Ship)
{
    if(Ship&&Ship->bLanded&&Inside(Ship->GetActorLocation()))return Ship->Model;
    return INDEX_NONE;
}
AVoyagerHangar* AVoyagerHangar::Find(const UWorld* W)
{
    if(W)for(TActorIterator<AVoyagerHangar> It(W);It;++It)return *It;
    return nullptr;
}
double AVoyagerShip::BoardingDistance(const FVector& Point)const
{
    FVector L=GetActorTransform().InverseTransformPosition(Point);
    L.X-=FMath::Clamp(L.X,HullShift()*2,0.);
    return L.Size();
}
FString AVoyagerShip::ShipName()const
{
    const auto& Slot=Berths[Model<ModelCount?Model:0];
    return FString::Printf(TEXT("%s  /  %s"),Slot.Name,Slot.Role);
}
AVoyagerShip* AVoyagerHangar::Closest(const APawn* Walker)
{
    if(!Walker)return nullptr;
    AVoyagerShip* Best=nullptr;
    double Range=DBL_MAX;
    for(TActorIterator<AVoyagerShip> It(Walker->GetWorld());It;++It)
    {
        auto* S=*It;
        if(!S->bLanded||S->GetController()||S->Hull<=0)continue;
        const bool Stock=Berth(S)!=INDEX_NONE;
        if(!Walker->GetController()||(S->GetOwner()!=Walker->GetController()&&(!Stock||S->GetOwner())))continue;
        if(Stock!=Inside(Walker->GetActorLocation()))continue;
        const double D=S->BoardingDistance(Walker->GetActorLocation());
        if(D<S->Reach()&&D<Range){Range=D;Best=S;}
    }
    return Best;
}
void AVoyagerHangar::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps)const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AVoyagerHangar,bOpening);
    DOREPLIFETIME(AVoyagerHangar,Started);
    DOREPLIFETIME(AVoyagerHangar,Initial);
}
void AVoyagerHangar::BeginPlay()
{
    Super::BeginPlay();
    SetActorTransform(Datum());
    Build();
}
bool AVoyagerHangar::Toggle(bool Open)
{
    if(!HasAuthority())return false;
    if(Open==bOpening)return true;
    for(TActorIterator<APawn> It(GetWorld());It;++It)
    {
        if(Open&&It->IsA<AVoyagerShip>())continue;
        const FVector L=Datum().InverseTransformPosition(It->GetActorLocation());
        if(FMath::Abs(L.X)<4670&&FMath::Abs(L.Y)<5260&&FMath::Abs(L.Z-RoofZ)<600)return false;
    }
    bOpening=Open;
    Initial=Slide;
    Started=GetWorld()->GetTimeSeconds();
    ForceNetUpdate();
    return true;
}
void AVoyagerHangar::Tick(float Delta)
{
    Super::Tick(Delta);
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State)return;
    const float Progress=FMath::Max(0.,State->GetServerWorldTimeSeconds()-Started)/Seconds;
    const float New=FMath::Clamp(Initial+(bOpening?Progress:-Progress),0.f,1.f);
    if(Slide==New)return;
    Slide=New;
    for(int32 I=0;I<2;++I)
        Leaves[I]->SetRelativeLocation({(I?1.:-1.)*3260*FMath::SmoothStep(0.f,1.f,Slide),0,0});
}
void AVoyagerHangar::Stock(int32 Active)
{
    if(!HasAuthority())return;
    for(int32 I=0;I<AVoyagerShip::ModelCount;++I)
    {
        if(I==Active)continue;
        bool Exists=false;
        for(TActorIterator<AVoyagerShip> It(GetWorld());It;++It)
            if(It->Model==I){Exists=true;break;}
        if(!Exists)MakeShip(GetWorld(),nullptr,I,FTransform(Datum().GetRotation(),Bay(I)));
    }
}
void AVoyagerHangar::Shutdown()
{
    for(TActorIterator<AVoyagerShip> It(GetWorld());It;++It)
        if(!It->GetController()&&!It->GetOwner()&&Berth(*It)!=INDEX_NONE)It->Destroy();
    Destroy();
}
bool AVoyagerHangar::Dock(AVoyagerShip* Ship)
{
    if(!HasAuthority()||!Ship||Ship->Model>=AVoyagerShip::ModelCount)return false;
    const FVector At=Bay(Ship->Model);
    for(TActorIterator<AVoyagerShip> It(GetWorld());It;++It)
        if(*It!=Ship&&FVector::Dist(It->GetActorLocation(),At)<1850)return false;
    for(TActorIterator<AVoyagerCharacter> It(GetWorld());It;++It)
    {
        const FVector Offset=Datum().GetRotation().UnrotateVector(It->GetActorLocation()-At);
        if(FMath::Abs(Offset.X-Ship->HullShift())<Ship->HalfLength()+50&&FMath::Abs(Offset.Y)<850&&FMath::Abs(Offset.Z)<400)return false;
    }
    Ship->ResetFlight(At,Datum().Rotator(),true);
    Stock(Ship->Model);
    return true;
}

void AVoyagerHangar::Build()
{
    auto* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
    auto Batch=[&](FLinearColor Tint,bool Solid=false,int Type=0,USceneComponent* Parent=nullptr)
    {
        auto* M=NewObject<UInstancedStaticMeshComponent>(this);
        M->SetupAttachment(Parent?Parent:GetRootComponent());
        M->SetStaticMesh(Cube);
        M->SetCollisionProfileName(TEXT("BlockAll"));
        M->SetCollisionObjectType(ECC_WorldStatic);
        M->SetCollisionEnabled(Solid?ECollisionEnabled::QueryAndPhysics:ECollisionEnabled::NoCollision);
        M->SetGenerateOverlapEvents(false);
        M->SetCanEverAffectNavigation(false);
        M->SetCullDistances(135000,180000);
        if(Type<0){M->SetMaterial(0,RiftVisual::Material(this,Tint,true));M->SetCastShadow(false);}
        else if(auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_VoyagerInterior.M_VoyagerInterior")))
        {
            auto* Mat=UMaterialInstanceDynamic::Create(Base,this);
            Mat->SetVectorParameterValue(TEXT("Tint"),Tint);
            Mat->SetScalarParameterValue(TEXT("SurfaceType"),float(Type));
            M->SetMaterial(0,Mat);
        }
        M->RegisterComponent();return M;
    };
    auto Box=[](UInstancedStaticMeshComponent* M,FVector P,FVector Size,FRotator Rot=FRotator::ZeroRotator)
    {M->AddInstance(FTransform(Rot,P,Size/100.));};
    auto* Floor=Batch({.19f,.22f,.25f},true,4);
    auto* Wall=Batch({.35f,.40f,.43f},true);
    auto* Rib=Batch({.042f,.065f,.083f},false,2);
    auto* Paint=Batch({.74f,.78f,.73f});
    auto* Gold=Batch({.97f,.34f,.058f});
    auto* Blue=Batch({.085f,.58f,.69f},false,-1);
    auto* White=Batch({.91f,.91f,.78f},false,-1);
    auto Label=[&](FString Text,FVector P,double Size,FRotator Rot=FRotator(0,180,0))
    {
        auto* L=NewObject<UTextRenderComponent>(this);
        L->SetupAttachment(GetRootComponent());L->SetRelativeLocationAndRotation(P,Rot);
        L->SetWorldSize(Size);L->SetText(FText::FromString(Text));
        L->SetHorizontalAlignment(EHTA_Center);L->SetVerticalAlignment(EVRTA_TextCenter);
        L->SetCastShadow(false);L->SetCullDistance(18000);L->RegisterComponent();
    };
    Box(Floor,{0,0,-48},{6750,9500,96});
    for(int S:{-1,1})
    {
        Box(Wall,{S*3290.,0,670},{115,9370,1340});
        Box(Wall,{0,S*4640.,670},{6650,115,1340});
        Box(Wall,{S*3610.,0,1335},{850,9830,66});
        Box(Wall,{0,S*4860.,1335},{6640,700,66});
        Box(Rib,{0,S*4560.,139},{6460,36,278});
        Box(Gold,{0,S*4535.,283},{6460,22,24});
        Box(Rib,{S*3207.,0,630},{45,9120,815});
        for(int J=-5;J<=5;++J)
        {
            Box(Rib,{S*3175.,J*820.,653},{115,59,1305});
            Box(Blue,{S*3112.,J*820.,339},{8,16,511});
            Box(Rib,{S*2900.,J*820.,1130},{741,75,78},FRotator(35*S,0,0));
        }
        for(int I=-3;I<=3;++I)
        {
            Box(Rib,{I*940.,S*4500.,700},{60,126,1310});
            Box(White,{I*940.,S*4432.,710},{23,12,875});
        }
        auto* Roof=Batch({.14f,.20f,.24f},true,2,Leaves[S>0]);
        auto* Seams=Batch({.025f,.055f,.071f},false,0,Leaves[S>0]);
        auto* Edge=Batch({.97f,.42f,.08f},false,-1,Leaves[S>0]);
        Box(Roof,{S*1620.,0,RoofZ},{3240,9190,53});
        for(int J=-7;J<=7;++J)
        {
            Box(Seams,{S*1620.,J*610.,RoofZ-40},{3230,32,33});
            Box(Seams,{S*1620.,J*610.,RoofZ+28},{3230,12,4});
            Box(Edge,{S*78.,J*610.,RoofZ-34},{38,410,9});
        }
        for(int I=0;I<AVoyagerShip::ModelCount;++I)
        {
            const double Y=Berths[I].Y;
            const bool Fighter=I==3;
            auto* Rail=I==1?Gold:Paint;
            Box(Rib,{S*3110.,Y,709},{95,2065,388});
            Box(Fighter?White:I==1?Gold:Blue,{S*3050.,Y,529},{31,2000,16});
            const FString Sign=FString::Printf(TEXT("%02d    /    %s"),I+1,Berths[I].Name);
            Label(Sign,{S*3050.,Y,769},141,FRotator(0,S>0?180:0,0));
            Label(Berths[I].Role,{S*3050.,Y,615},61,FRotator(0,S>0?180:0,0));
            Box(White,{S*2770.,Y,1220},{55,2040,20});
            Box(Rib,{S*2770.,Y,1250},{125,2080,56});
            Box(Rail,{0,Y+S*925.,2},{I==1?2820.:2180.,18,3});
            Box(Rail,{S*(I==1?1410.:1090.),Y,2},{18,1868,3});
            for(int K=-3;K<=3;++K)
                Box(Fighter?White:Blue,{K*270.,Y+S*983.,3},{99,11,5});
            if(Fighter)
            {
                // Inset chevrons point down the approach lane to the interceptor.
                for(int K=0;K<3;++K)
                    Box(Gold,{-1400.+K*95.,Y+S*88.,2},{187,23,3},FRotator(0,-S*66.,0));
            }
            for(int K=0;K<9;++K)
                Box(Paint,{S*(1540.+K*165),Y,3},{96,15,4});
            if(GetNetMode()==NM_DedicatedServer)continue;
            auto* Light=NewObject<UPointLightComponent>(this);
            Light->SetupAttachment(GetRootComponent());Light->SetRelativeLocation({S*1350.,Y,920});
            Light->SetCastShadows(false);Light->SetAttenuationRadius(2190);
            Light->SetLightColor(Fighter?FLinearColor(.80f,.91f,1):I==1?FLinearColor(1,.81f,.60f):FLinearColor(.61f,.85f,1));
            Light->SetIntensity(33000);Light->SetMaxDrawDistance(17500);Light->RegisterComponent();
        }
    }
}

void AVoyagerGameMode::SyncHangar()
{
    auto* State=GetGameState<AVoyagerState>();
    if(!State||State->SystemSeed!=Voyager::HomeSystem)
    {
        if(IsValid(Hangar)){Hangar->Shutdown();Hangar=nullptr;}
        return;
    }
    if(IsValid(Hangar))return;
    Hangar=GetWorld()->SpawnActor<AVoyagerHangar>(AVoyagerHangar::StaticClass(),AVoyagerHangar::Datum());
    if(Hangar)Hangar->Stock(HostModel);
}

void AVoyagerGameMode::VisitHangar(AController* Pilot)
{
    if(!IsValid(Hangar)||!Pilot||!Pilot->GetPawn())return;
    auto* Ship=ShipFor(Pilot);
    auto* PC=Cast<AVoyagerController>(Pilot);
    if(!PC||!Ship)return;
    APawn* Pawn=Pilot->GetPawn();
    const bool Inside=AVoyagerHangar::Inside(Pawn->GetActorLocation());
    if(Inside&&Pawn!=Ship)
    {
        const FVector Up=AVoyagerSettlement::SiteDirection(Voyager::HomeSystem,0);
        const FVector Plaza=Voyager::SurfacePoint(Voyager::HomeSystem,0,Up,145)+Voyager::TangentRotation(Up).Vector()*1480;
        if(auto* C=Cast<AVoyagerCharacter>(Pawn))C->GetCharacterMovement()->StopMovementImmediately();
        Pawn->SetActorLocation(Plaza,false,nullptr,ETeleportType::TeleportPhysics);
        PC->ClientSetLocation(Plaza,Voyager::TangentRotation(Up));
        PC->Notify(TEXT("Capital plaza   /   L calls your ship   /   K returns to the hangar"));
        return;
    }
    if(Pawn==Ship&&Inside){PC->Notify(TEXT("E disembark   /   O roof   /   SPACE launch"));return;}
    if(!Hangar->Dock(Ship)){PC->Notify(TEXT("Bay occupied. Clear the landing markings before docking."));return;}
    if(Pawn==Ship)
    {
        LeaveShip(Ship);
        return;
    }
    const auto Frame=AVoyagerHangar::Datum();
    const FVector Entry=Frame.TransformPosition({-2940.,0,113});
    if(auto* C=Cast<AVoyagerCharacter>(Pawn))C->GetCharacterMovement()->StopMovementImmediately();
    Pawn->SetActorLocationAndRotation(Entry,Frame.Rotator(),false,nullptr,ETeleportType::TeleportPhysics);
    PC->ClientSetLocation(Entry,Frame.Rotator());
    PC->Notify(TEXT("Hangar   /   Walk to a ship and press G to enter or E to pilot"));
}

void AVoyagerController::RecallShip(){if(bNavigationOpen)CloseNavigation();if(!bMenuVisible&&!bCityPhoneVisible)ServerFleet(0);}
void AVoyagerController::HangarTravel(){if(bNavigationOpen)CloseNavigation();if(!bMenuVisible&&!bCityPhoneVisible)ServerFleet(1);}
void AVoyagerController::RoofSwitch(){if(!bMenuVisible&&!bCityPhoneVisible)ServerFleet(2);}
void AVoyagerController::ServerFleet_Implementation(uint8 Action)
{
    if(AVoyagerCityfall::Find(GetWorld())){Notify(TEXT("Fleet controls are offline during a siege."));return;}
    auto* GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>();
    auto* State=GetWorld()->GetGameState<AVoyagerState>();
    APawn* P=GetPawn();
    const double Now=GetWorld()->GetTimeSeconds();
    if(!GM||!State||State->bTransitioning||!P||Action>2||Now-LastFleetAction<.6)return;
    LastFleetAction=Now;
    auto* PS=GetPlayerState<AVoyagerPlayerState>();
    auto* Walker=Cast<AVoyagerCharacter>(P);
    auto* Ship=Cast<AVoyagerShip>(P);
    if(!PS||(!Walker&&!Ship))return;
    if(Walker)
    {
        if(Walker->Health<=0||Walker->InHomeAction())return;
        if(auto* Lift=AVoyagerLifts::ForPawn(Walker);Lift&&Lift->HasPassenger(Walker)){Notify(TEXT("Exit the elevator first."));return;}
    }
    if(auto* Law=AVoyagerLaw::Find(GetWorld());Law&&Law->IsJailed(this))return;
    const FVector At=P->GetActorLocation();
    const bool Home=Voyager::IsCityPlanet(State->SystemSeed,Voyager::NearestPlanet(State->SystemSeed,At));
    if(Action==2)
    {
        auto* Port=AVoyagerHangar::Find(GetWorld());
        if(!Home||!Port||!AVoyagerHangar::OverPad(At)){Notify(TEXT("Roof control available at the Asterion hangar."));return;}
        if(!Port->Toggle(!Port->Opening()))Notify(TEXT("Roof obstructed. Clear the opening."));
        return;
    }
    if(Action==1)
    {
        if(!Home){Notify(TEXT("Reach orbit and press HOME to return to Asterion Prime."));return;}
        if(PS->WantedStars>0){Notify(TEXT("Hangar transfer unavailable during pursuit."));return;}
        if(Ship&&Ship->bCruising){Notify(TEXT("Cancel cruise with J before docking."));return;}
        GM->VisitHangar(this);return;
    }
    if(!Walker){Notify(TEXT("You are already aboard."));return;}
    if(Home&&AVoyagerHangar::Inside(At)){Notify(TEXT("Choose a ship in the bay, or press K to return to the plaza."));return;}
    auto* Own=GM->ShipFor(this);
    if(!Own||!Own->bLanded||Own->GetController()){Notify(TEXT("Your ship is unavailable for recall."));return;}
    if(VoyagerHollow::Near(State->SystemSeed,At))
    {Notify(TEXT("Your ship is on the west apron. Follow the ship bearing."));return;}
    if(Own->BoardingDistance(At)<Own->Reach()){Notify(TEXT("Ship within reach. E pilot   /   G cabin"));return;}
    FVector Where;FRotator Facing;
    if(!VoyagerLanding::Recall(Own,Walker,Where,Facing))
    {Notify(TEXT("No clear nearby landing. Move outdoors to an open area and press L."));return;}
    Own->ResetFlight(Where,Facing,true);
    Own->SetOwner(this);
    Notify(FString::Printf(TEXT("%s   /   recalled %.0f m away"),*Own->ShipName(),FVector::Dist(Where,At)*.01));
}
