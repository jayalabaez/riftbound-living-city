#include "VoyagerShip.h"
#include "VoyagerAerobatics.h"
#include "VoyagerLaw.h"
#include "VoyagerLanding.h"
#include "VoyagerHangar.h"
#include "VoyagerHollow.h"
#include "VoyagerHollowSite.h"
#include "VoyagerCosmos.h"
#include "VoyagerDestruction.h"
#include "VoyagerCharacter.h"
#include "VoyagerRush.h"
#include "VoyagerBastion.h"
#include "VoyagerGarrison.h"
#include "VoyagerBodyTrace.h"
#include "VoyagerGameMode.h"
#include "VoyagerWorld.h"
#include "VoyagerSettlement.h"
#include "VoyagerEcumenopolis.h"
#include "VoyagerCitizen.h"
#include "VoyagerData.h"
#include "VoyagerGear.h"
#include "VoyagerMissileRack.h"
#include "RiftCharacter.h"
#include "RiftVisual.h"
#include "Camera/CameraComponent.h"
#include "Components/SphereComponent.h"
#include "Components/BoxComponent.h"
#include "Components/InputComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "GameFramework/DamageType.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Sound/SoundBase.h"
#include "Net/UnrealNetwork.h"
#include "Misc/CommandLine.h"

namespace
{
    void SetBeam(UStaticMeshComponent* Beam,const FVector& Start,const FVector& End,float Width)
    {
        if(!Beam)return;
        const FVector Delta=End-Start;
        Beam->SetWorldLocation((Start+End)*.5f);
        Beam->SetWorldRotation(FRotationMatrix::MakeFromZ(Delta.GetSafeNormal()).Rotator());
        Beam->SetWorldScale3D(FVector(Width,Width,FMath::Max(1.f,Delta.Size())/100.f));
        Beam->SetVisibility(true);
    }
    void SpawnBurst(AActor* Owner,const FVector& At,float Size,const FLinearColor& Color)
    {
        if(!Owner||Owner->GetNetMode()==NM_DedicatedServer)return;
        auto FX=Owner->GetWorld()->SpawnActorDeferred<ARiftBurst>(ARiftBurst::StaticClass(),FTransform(FRotator::ZeroRotator,At));
        if(FX){FX->Size=Size;FX->Color=Color;UGameplayStatics::FinishSpawningActor(FX,FX->GetActorTransform());}
    }

    FVector FlightFloor(int32 System,int32 Planet,FVector Position,double Clearance)
    {
        return Position+Voyager::SurfaceNormal(System,Planet,Position)*(Clearance-Voyager::FlightAltitude(System,Planet,Position));
    }

    // All broad-phase geometry stays in double precision. The shared terrain
    // field is then used to resolve the actual surface instead of a planet shell.
    FVector ConstrainFlightSegment(int32 System,const FVector& Start,const FVector& Desired,bool& bContact,double Clearance=160.)
    {
        bContact=false;
        const FVector Delta=Desired-Start;
        const double LengthSquared=Delta.SizeSquared();
        double FirstContact=1.0;
        int32 ContactPlanet=INDEX_NONE;
        for(int32 Planet=0;Planet<Voyager::PlanetCount;++Planet)
        {
            const FVector Center=Voyager::PlanetCenter(System,Planet);
            const double Radius=Voyager::PlanetRadius(System,Planet);
            const FVector Relative=Start-Center;
            const double ClosestT=LengthSquared>1e-8?FMath::Clamp(-FVector::DotProduct(Relative,Delta)/LengthSquared,0.0,1.0):0.0;
            if((Relative+Delta*ClosestT).SizeSquared()>FMath::Square(Radius+240000.0))continue;
            double EndT=FirstContact;
            // This inner sphere is below the mathematical minimum of the terrain
            // field. Its analytic intersection catches even an entire-planet jump.
            const double InnerRadius=Radius-225000.0;
            const double B=FVector::DotProduct(Relative,Delta);
            const double Discriminant=B*B-LengthSquared*(Relative.SizeSquared()-InnerRadius*InnerRadius);
            if(LengthSquared>1e-8&&Discriminant>=0.0)
            {
                const double Entry=(-B-FMath::Sqrt(Discriminant))/LengthSquared;
                if(Entry>=0.0&&Entry<EndT)EndT=FMath::Min(1.0,Entry+.000001);
            }
            const double StartAltitude=Voyager::FlightAltitude(System,Planet,Start);
            if(StartAltitude<Clearance-1.)
            {
                bContact=true;
                return FlightFloor(System,Planet,Start,Clearance);
            }
            double ClearT=0.0;
            constexpr int32 Samples=12;
            for(int32 Sample=1;Sample<=Samples;++Sample)
            {
                const double T=EndT*double(Sample)/Samples;
                if(Voyager::FlightAltitude(System,Planet,Start+Delta*T)>Clearance){ClearT=T;continue;}
                double HitT=T;
                for(int32 Refine=0;Refine<16;++Refine)
                {
                    const double Mid=(ClearT+HitT)*.5;
                    if(Voyager::FlightAltitude(System,Planet,Start+Delta*Mid)>Clearance)ClearT=Mid;else HitT=Mid;
                }
                if(HitT<=FirstContact){FirstContact=HitT;ContactPlanet=Planet;}
                break;
            }
        }
        if(ContactPlanet!=INDEX_NONE)
        {
            bContact=true;
            const FVector At=Start+Delta*FirstContact;
            return FlightFloor(System,ContactPlanet,At,Clearance);
        }
        return Desired;
    }

    FVector ConstrainSettlementSegment(UWorld* World,const AVoyagerShip* Ship,const FVector& Start,
        const FVector& Desired,bool& bContact,FVector& ContactNormal,bool bAerobatic)
    {
        bContact=false;ContactNormal=FVector::ZeroVector;
        const FVector Delta=Desired-Start;
        const double Distance=Delta.Size();
        if(!World||Distance<.001)return Desired;
        // The flight simulation may step several times per frame. In open
        // country do not enumerate every actor to construct an unused sweep.
        bool bHasCity=false;
        for(TActorIterator<AVoyagerSettlement> It(World);It&&!bHasCity;++It)
            bHasCity=It->ActiveCityCount()>0;
        if(!bHasCity)
            if(const auto* Urban=AVoyagerEcumenopolis::Find(World))bHasCity=Urban->ActiveCellCount()>0;
        if(!bHasCity)return Desired;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerCityFlight),false,Ship);
        // The terrain already has an analytic swept constraint. Excluding other
        // actors also prevents an unrelated crystal/terrain hit from hiding the
        // later city hit in Unreal's first-blocking-result sweep.
        for(TActorIterator<AActor> It(World);It;++It)
            if(!It->IsA<AVoyagerSettlement>()&&!It->IsA<AVoyagerEcumenopolis>())Query.AddIgnoredActor(*It);
        FCollisionObjectQueryParams Objects;Objects.AddObjectTypesToQuery(ECC_WorldStatic);
        FHitResult Hit;
        const FVector Offset=bAerobatic?FVector::ZeroVector:Ship->GetActorUpVector()*49.+Ship->GetActorForwardVector()*Ship->HullShift();
        const FCollisionShape Envelope=bAerobatic?FCollisionShape::MakeSphere(1100.f):FCollisionShape::MakeBox(FVector(790-Ship->HullShift(),470,155));
        if(!World->SweepSingleByObjectType(Hit,Start+Offset,Desired+Offset,Ship->GetActorQuat(),Objects,
            Envelope,Query)||(!Cast<AVoyagerSettlement>(Hit.GetActor())&&!Cast<AVoyagerEcumenopolis>(Hit.GetActor())))return Desired;
        const FVector Normal=Hit.Normal.GetSafeNormal();
        // A ship inside newly streamed geometry can still move outward; do not
        // teleport it to a recovery location or pin it by an initial overlap.
        if(!bAerobatic&&Hit.bStartPenetrating&&FVector::DotProduct(Delta,Normal)>=-.001)return Desired;
        bContact=true;ContactNormal=Normal;
        if(Hit.bStartPenetrating)return Start;
        return Start+Delta*FMath::Clamp(double(Hit.Time)-2.0/Distance,0.0,1.0);
    }

    FVector ConstrainHollow(const AVoyagerShip* Ship,FVector Start,FVector End,bool& Contact,FVector& Normal,bool Roll=false)
    {
        const double Length=(End-Start).Size();
        if(Length<.001||FVector::DistSquared(Start,VoyagerHollow::Origin)>FMath::Square(VoyagerHollow::HullRadius+Length))return End;
        FHitResult Hit;
        const FVector Offset=Roll?FVector::ZeroVector:Ship->GetActorUpVector()*49.+Ship->GetActorForwardVector()*Ship->HullShift();
        const auto Hull=Roll?FCollisionShape::MakeSphere(1170.f):FCollisionShape::MakeBox(FVector(Ship->HalfLength(),790.,155.));
        FCollisionQueryParams Query(SCENE_QUERY_STAT(VesperCorridor),false,Ship);
        if(!Ship->GetWorld()->SweepSingleByChannel(Hit,Start+Offset,End+Offset,Ship->GetActorQuat(),ECC_Pawn,Hull,Query))return End;
        Normal=Hit.Normal.GetSafeNormal();
        if(Hit.bStartPenetrating&&!Roll&&(End-Start).Dot(Normal)>=-.001)return End;
        Contact=true;
        return Start+(End-Start)*FMath::Max(0.,Hit.Time-3./Length);
    }

    // Ordinary cruises and observation approaches avoid both mouths. Only
    // the explicit final crossing and manual flight can enter a portal.
    bool CruiseSegmentBlocked(int32 System,const FVector& Start,const FVector& End,FVector& Detour)
    {
        const FVector Delta=End-Start;
        const double LengthSquared=Delta.SizeSquared();
        if(LengthSquared<1.0)return false;
        double Earliest=2.;
        auto Check=[&](const FVector& Center,double Radius,bool Portal)
        {
            const double T=FMath::Clamp((Center-Start).Dot(Delta)/LengthSquared,0.,1.);
            if(T>=Earliest)return;
            const FVector Relative=Start+Delta*T-Center;
            if(Relative.SizeSquared()>=FMath::Square(Radius))return;
            if(Portal&&T==0.)return; // Already near a rim and moving away.
            Earliest=T;
            const FVector Direction=Delta.GetSafeNormal();
            FVector Outward=Relative.GetSafeNormal();
            if(Portal)
            {
                // Detour along the sky side of an orbital mouth so the new
                // waypoint never sends the ship below the horizon.
                const FVector Up=Voyager::SurfaceNormal(System,0,Center);
                if(Outward.IsNearlyZero()||Outward.Dot(Up)<0.)
                    Outward=FVector::VectorPlaneProject(Up,Direction).GetSafeNormal();
            }
            if(Outward.IsNearlyZero())Outward=FVector::VectorPlaneProject(FVector::UpVector,Direction).GetSafeNormal();
            if(Outward.IsNearlyZero())Outward=FVector::VectorPlaneProject(FVector::RightVector,Direction).GetSafeNormal();
            Detour=Center+Outward*(Portal?Radius*1.65:Radius*1.08+500000.);
        };
        for(int32 Planet=0;Planet<Voyager::PlanetCount;++Planet)
            Check(Voyager::PlanetCenter(System,Planet),Voyager::PlanetRadius(System,Planet)+Voyager::AtmosphereHeight*1.17,false);
        if(System==Voyager::HomeSystem)
            Check(VoyagerHollow::Origin,VoyagerHollow::HullRadius,false);
        Check(VoyagerCosmos::AnomalyCenter(System),VoyagerCosmos::MouthRadius(System)*1.02,true);
        Check(VoyagerCosmos::ReturnCenter(System),VoyagerCosmos::ReturnRadius(System)*1.02,true);
        return Earliest<2.;
    }

    bool BuildCruiseRoute(int32 System,const FVector& From,int32 Destination,TArray<FVector>& Route,const FVector* Survey=nullptr)
    {
        Route.Empty();
        const int32 Home=Voyager::NearestPlanet(System,From);
        const FVector Up=Voyager::SurfaceNormal(System,Home,From);
        FVector RouteStart=From;
        // Leave the nearest world radially before planning interplanetary legs.
        // This initial segment always increases clearance and needs no teleport.
        if(Voyager::FlightAltitude(System,Home,From)<Voyager::AtmosphereHeight*1.55)
        {
            RouteStart=Voyager::SurfacePoint(System,Home,Up,Voyager::AtmosphereHeight*1.65);
            Route.Add(RouteStart);
        }
        const int32 FirstPlannedLeg=Route.Num();
        Route.Add(Survey?*Survey:Voyager::SurfacePoint(System,Destination,FVector::UpVector,Voyager::AtmosphereHeight*1.5));
        int32 Leg=FirstPlannedLeg;
        while(Leg<Route.Num())
        {
            const FVector A=Leg>0?Route[Leg-1]:From;
            const FVector B=Route[Leg];
            FVector Detour;
            if(!CruiseSegmentBlocked(System,A,B,Detour)){++Leg;continue;}
            if(Route.Num()>=48)return false;
            Route.Insert(Detour,Leg);
            // Recheck both new segments. Multiple insertions form a clear arc
            // around an obstructing planet instead of passing through its body.
        }
        return true;
    }
}

AVoyagerShip::AVoyagerShip()
{
    PrimaryActorTick.bCanEverTick=true;
    bReplicates=true;bAlwaysRelevant=true;
    // Replicate the explicit double-precision state to every peer. Default pawn
    // movement quantization is unsuitable for these planetary coordinates.
    SetReplicateMovement(false);SetNetUpdateFrequency(20);SetMinNetUpdateFrequency(15);
    Missiles=CreateDefaultSubobject<UVoyagerMissileRack>(TEXT("Missiles"));
    Collision=CreateDefaultSubobject<USphereComponent>(TEXT("ShipCollision"));
    SetRootComponent(Collision);Collision->InitSphereRadius(140);
    Collision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Collision->SetCollisionObjectType(ECC_Pawn);
    Collision->SetCollisionResponseToAllChannels(ECR_Ignore);
    Collision->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
    Collision->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
    Collision->SetGenerateOverlapEvents(false);
    auto HullBox=[&](const TCHAR* Name,FVector Centre,FVector Extent)
    {
        auto* Box=CreateDefaultSubobject<UBoxComponent>(FName(Name));
        Box->SetupAttachment(Collision);
        Box->SetRelativeLocation(Centre);
        Box->InitBoxExtent(Extent);
        Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Box->SetCollisionObjectType(ECC_Pawn);
        Box->SetCollisionResponseToAllChannels(ECR_Ignore);
        Box->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
        Box->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
        Box->SetGenerateOverlapEvents(false);
        Box->SetCanEverAffectNavigation(false);
    };
    HullBox(TEXT("CrewHull"),{0,0,45},{643,240,152});
    HullBox(TEXT("DriveHull"),{-470,0,0},{337,475,102});
    HullBox(TEXT("WingHull"),{-360,0,-44},{205,745,34});
    VisualRoot=CreateDefaultSubobject<USceneComponent>(TEXT("FlightVisuals"));VisualRoot->SetupAttachment(Collision);
    SpringArm=CreateDefaultSubobject<USpringArmComponent>(TEXT("ChaseArm"));SpringArm->SetupAttachment(Collision);
    SpringArm->TargetArmLength=2120;SpringArm->SocketOffset=FVector(0,0,495);
    SpringArm->bDoCollisionTest=false;SpringArm->bEnableCameraLag=false;
    SpringArm->bUsePawnControlRotation=false;
    Camera=CreateDefaultSubobject<UCameraComponent>(TEXT("FlightCamera"));Camera->SetupAttachment(SpringArm,USpringArmComponent::SocketName);
    Camera->FieldOfView=88;Camera->bUsePawnControlRotation=false;
    Tags.Add(TEXT("VoyagerShip"));
}

void AVoyagerShip::BeginPlay()
{
    Super::BeginPlay();
    Deck.Long=LongShip();
    Deck.Interceptor=IsInterceptor();
    if(IsInterceptor())
    {
        // The interceptor has a narrow pressure shell, swept wings and two
        // nacelles. Keep the hatch service lane clear of the drive proxy.
        TInlineComponentArray<UBoxComponent*> Boxes(this);
        for(auto* Box:Boxes)
        {
            if(Box->GetFName()==TEXT("CrewHull"))
            {
                Box->SetRelativeLocation({72,0,39});
                Box->SetBoxExtent({668,148,143});
            }
            if(Box->GetFName()==TEXT("DriveHull"))
            {
                Box->SetRelativeLocation({-252,0,-9});
                Box->SetBoxExtent({527,354,96});
            }
            if(Box->GetFName()==TEXT("WingHull"))
            {
                Box->SetRelativeLocation({-443,0,33});
                Box->SetBoxExtent({201,727,42});
            }
        }
        SpringArm->TargetArmLength=2280;
        SpringArm->SocketOffset.Z=479;
    }
    if(LongShip())
    {
        auto* HullBox=NewObject<UBoxComponent>(this);
        HullBox->SetupAttachment(Collision);
        HullBox->SetRelativeLocation({-984,0,48});
        HullBox->InitBoxExtent({344,237,151});
        HullBox->SetCollisionProfileName(TEXT("Pawn"));
        HullBox->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        HullBox->SetGenerateOverlapEvents(false);
        HullBox->SetCanEverAffectNavigation(false);
        HullBox->RegisterComponent();
        SpringArm->TargetArmLength=2960;SpringArm->SocketOffset.Z=627;
    }
    BuildVisuals();LastInputPacketTime=GetWorld()->GetTimeSeconds();
    if(HasAuthority())PublishFlightState();
}

void AVoyagerShip::BuildVisuals()
{
    Deck.Build(this,VisualRoot);
    if(GetNetMode()==NM_DedicatedServer)return;
    const FLinearColor Cyan(.025f,.83f,1.f);
    for(int32 Side=-1;Side<=1;Side+=2)
    {
        auto Beam=RiftVisual::Mesh(this,VisualRoot,FName(*FString::Printf(TEXT("ShipLaser%d"),Side)),TEXT("Cylinder"),FVector::ZeroVector,FVector(.035f),Cyan,true);
        Beam->SetVisibility(false);LaserBeams.Add(Beam);
    }
    Impact=RiftVisual::Mesh(this,VisualRoot,TEXT("LaserImpact"),TEXT("Sphere"),FVector::ZeroVector,FVector(.35f),Cyan,true);Impact->SetVisibility(false);
}

void AVoyagerShip::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(AVoyagerShip,Model,COND_InitialOnly);
    DOREPLIFETIME(AVoyagerShip,Hull);DOREPLIFETIME(AVoyagerShip,Shield);DOREPLIFETIME(AVoyagerShip,TargetPlanet);
    DOREPLIFETIME_CONDITION(AVoyagerShip,Speed,COND_SkipOwner);
    DOREPLIFETIME_CONDITION(AVoyagerShip,bLanded,COND_SkipOwner);
    DOREPLIFETIME_CONDITION(AVoyagerShip,bCruising,COND_SkipOwner);
    DOREPLIFETIME(AVoyagerShip,FlightState);
}

void AVoyagerShip::SetupPlayerInputComponent(UInputComponent* Input)
{
    Super::SetupPlayerInputComponent(Input);
    Input->BindKey(EKeys::V,IE_Pressed,this,&AVoyagerShip::ToggleView);
    Input->BindKey(EKeys::T,IE_Pressed,this,&AVoyagerShip::PlotHollow);
    if(IsInterceptor())
    {
        Input->BindKey(EKeys::Z,IE_Pressed,this,&AVoyagerShip::RollLeft);
        Input->BindKey(EKeys::X,IE_Pressed,this,&AVoyagerShip::RollRight);
        Input->BindKey(EKeys::C,IE_Pressed,this,&AVoyagerShip::LoopUp);
        Input->BindKey(EKeys::F,IE_Pressed,Missiles.Get(),&UVoyagerMissileRack::Flares);
    }
    Input->BindKey(EKeys::G,IE_Pressed,this,&AVoyagerShip::ToggleDeck);
    Input->BindKey(EKeys::LeftAlt,IE_Pressed,this,&AVoyagerShip::FreeLook);
    Input->BindKey(EKeys::LeftAlt,IE_Released,this,&AVoyagerShip::CentreView);
    Input->BindAxis(TEXT("MoveForward"),this,&AVoyagerShip::Forward);
    Input->BindAxis(TEXT("MoveRight"),this,&AVoyagerShip::Right);
    Input->BindAxis(TEXT("FlightUp"),this,&AVoyagerShip::Lift);
    Input->BindAxis(TEXT("Turn"),this,&AVoyagerShip::Turn);
    Input->BindAxis(TEXT("LookUp"),this,&AVoyagerShip::Look);
    Input->BindAction(TEXT("Boost"),IE_Pressed,this,&AVoyagerShip::Boost);
    Input->BindAction(TEXT("Boost"),IE_Released,this,&AVoyagerShip::StopBoost);
    Input->BindAction(TEXT("Fire"),IE_Pressed,this,&AVoyagerShip::StartFire);
    Input->BindAction(TEXT("Fire"),IE_Released,this,&AVoyagerShip::StopFire);
    Input->BindKey(EKeys::RightMouseButton,IE_Pressed,this,&AVoyagerShip::FireBlaster);
    if(IsInterceptor())Input->BindKey(EKeys::Q,IE_Pressed,Missiles.Get(),&UVoyagerMissileRack::Fire);
    Input->BindAction(TEXT("Interact"),IE_Pressed,this,&AVoyagerShip::Interact);
    Input->BindAction(TEXT("Target"),IE_Pressed,this,&AVoyagerShip::SelectTarget);
    Input->BindAction(TEXT("Warp"),IE_Pressed,this,&AVoyagerShip::Warp);
    Input->BindAction(TEXT("NextSystem"),IE_Pressed,this,&AVoyagerShip::NextSystem);
}

void AVoyagerShip::RollLeft(){RequestManeuver(VoyagerAerobatics::Left);}
void AVoyagerShip::RollRight(){RequestManeuver(VoyagerAerobatics::Right);}
void AVoyagerShip::LoopUp(){RequestManeuver(VoyagerAerobatics::Loop);}

void AVoyagerShip::RequestManeuver(uint8 Kind)
{
    if(!IsInterceptor()||!CanAct()||WalkingDeck()||Deck.bFreeLook||bLanded||bCruising||Maneuver.ReadyIn>0||RequestedManeuver)return;
    auto* PC=Cast<AVoyagerController>(GetController());
    if(PC&&(PC->bNavigationOpen||PC->bCityPhoneVisible))return;
    const float Height=VoyagerAerobatics::Settings().EntryHeight;
    if(SurfaceAltitude()<Height)
    {
        if(PC)PC->Notify(FString::Printf(TEXT("Climb above %.0f m to maneuver."),Height*.01f));
        return;
    }
    RequestedManeuver=Kind;
}

bool AVoyagerShip::CanAct() const
{
    if(Hull<=0||!GetController())return false;
    if(auto State=GetWorld()->GetGameState<AVoyagerState>())if(State->bTransitioning)return false;
    if(auto PC=Cast<AVoyagerController>(GetController()))if(PC->bMenuVisible)return false;
    return true;
}

double AVoyagerShip::SurfaceAltitude() const
{
    const auto State=GetWorld()->GetGameState<AVoyagerState>();
    return State?Voyager::FlightAltitude(State->SystemSeed,NearestPlanetIndex(),GetActorLocation()):0.0;
}

int32 AVoyagerShip::NearestPlanetIndex() const
{
    const auto State=GetWorld()->GetGameState<AVoyagerState>();
    return State?Voyager::NearestPlanet(State->SystemSeed,GetActorLocation()):0;
}

float AVoyagerShip::AtmosphericDensity() const
{
    return Voyager::AtmosphereDensity(SurfaceAltitude());
}

void AVoyagerShip::SetParked(bool bParked)
{
    FRotator Facing=GetActorRotation();
    if(bParked)if(const auto State=GetWorld()->GetGameState<AVoyagerState>())
        Facing=Voyager::TangentRotation(Voyager::SurfaceNormal(State->SystemSeed,NearestPlanetIndex(),GetActorLocation()),GetActorForwardVector());
    ResetFlight(GetActorLocation(),Facing,bParked);
}

void AVoyagerShip::ResetFlight(FVector Location,FRotator Rotation,bool bParked)
{
    if(WalkingDeck())SetView(VoyagerDeck::EMode::Cockpit);
    SetActorLocationAndRotation(Location,Rotation,false,nullptr,ETeleportType::TeleportPhysics);
    bLanded=bParked;Speed=0;FlightVelocity=FVector::ZeroVector;bFiring=false;MouseYaw=0;MousePitch=0;bRecovering=false;
    bCruising=false;CruiseWaypoints.Empty();CruiseLeg=0;
    PendingMoves.Empty();LastProcessedSequence=0;LocalSequence=0;SimulationCredit=.2f;
    RequestedManeuver=0;Maneuver=FVoyagerManeuver{};
    SimulationAccumulator=0;PendingYaw=0;PendingPitch=0;
    if(HasAuthority()){++FlightEpoch;PublishFlightState();ForceNetUpdate();}
}

void AVoyagerShip::PublishFlightState()
{
    FlightState.Location=GetActorLocation();FlightState.Rotation=GetActorRotation();
    FlightState.Maneuver=Maneuver;
    FlightState.Speed=Speed;FlightState.bLanded=bLanded;FlightState.Acknowledged=LastProcessedSequence;FlightState.Epoch=FlightEpoch;
    FlightState.Velocity=FlightVelocity;FlightState.bCruising=bCruising;FlightState.CruiseWaypoints=CruiseWaypoints;FlightState.CruiseLeg=CruiseLeg;
}

void AVoyagerShip::OnRep_FlightState()
{
    if(HasAuthority())return;
    const bool bNewEpoch=FlightEpoch!=FlightState.Epoch;
    if(bNewEpoch)RequestedManeuver=0;
    Maneuver=FlightState.Maneuver;
    if(bNewEpoch){if(WalkingDeck()&&FlightEpoch!=0)SetView(VoyagerDeck::EMode::Cockpit);FlightEpoch=FlightState.Epoch;PendingMoves.Empty();LocalSequence=0;MouseYaw=0;MousePitch=0;SimulationAccumulator=0;PendingYaw=0;PendingPitch=0;}
    PendingMoves.RemoveAll([this](const FVoyagerFlightMove& Move){return Move.Epoch!=FlightEpoch||Move.Sequence<=FlightState.Acknowledged;});
    SetActorLocationAndRotation(FlightState.Location,FlightState.Rotation,false,nullptr,ETeleportType::TeleportPhysics);
    Speed=FlightState.Speed;bLanded=FlightState.bLanded;FlightVelocity=FlightState.Velocity;
    bCruising=FlightState.bCruising;CruiseWaypoints=FlightState.CruiseWaypoints;CruiseLeg=FlightState.CruiseLeg;
    if(IsLocallyControlled())for(const FVoyagerFlightMove& Move:PendingMoves)SimulateMove(Move,false);
}

void AVoyagerShip::SimulateMove(const FVoyagerFlightMove& Move,bool bPermitTravel)
{
    const auto State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State||State->bTransitioning||Move.bPaused||Hull<=0){FlightVelocity=FVector::ZeroVector;return;}
    const float D=FMath::Clamp(Move.Seconds,.000001f,.06f);
    SimulatedFlightSeconds+=double(D);
    Maneuver.ReadyIn=FMath::Max(0.f,Maneuver.ReadyIn-D);
    if(State->SystemSeed==Voyager::HomeSystem&&AVoyagerHangar::OverPad(GetActorLocation()))
    {
        auto* Port=AVoyagerHangar::Find(GetWorld());
        if(Port)
        {
            const auto Frame=AVoyagerHangar::Datum();
            FVector L=Frame.InverseTransformPosition(GetActorLocation());
            // Keep free-flight clearance distinct from the release height.
            // A round trip through the radial frame can shift Z by a fraction of a cm.
            if(bLanded||(Port->Clear()&&L.Z<1560.))
            {
                // Hold heading on the launch rails until the entire hull has cleared the doors.
                if(Move.Lift>0&&HasAuthority()&&!Port->Opening()&&SimulatedFlightSeconds-LastRoofRequest>.4)
                {
                    LastRoofRequest=SimulatedFlightSeconds;
                    if(!Port->Toggle(true))
                        if(auto* PC=Cast<AVoyagerController>(GetController()))PC->Notify(TEXT("Clear the roof before launching."));
                }
                Speed=0;FlightVelocity=FVector::ZeroVector;
                if(!Port->Clear()||(bLanded&&Move.Lift<=0))return;
                const double Was=L.Z;
                L.Z=FMath::Max(160.,Was+Move.Lift*950.*D);
                bLanded=L.Z<=160.;
                FlightVelocity=Frame.GetUnitAxis(EAxis::Z)*((L.Z-Was)/D);
                SetActorLocation(Frame.TransformPosition(L),false);
                return;
            }
        }
    }
    const bool bManual=FMath::Abs(Move.Throttle)>.1f||FMath::Abs(Move.Strafe)>.1f||FMath::Abs(Move.Lift)>.1f||FMath::Abs(Move.Yaw)>.015f||FMath::Abs(Move.Pitch)>.015f;
    // Old lift/throttle packets can arrive just after the reliable cruise request.
    // Only inputs sampled after observing cruise may cancel it.
    if(bCruising&&bManual&&Move.bCruiseObserved){bCruising=false;CruiseWaypoints.Empty();CruiseLeg=0;}
    const FVector Start=GetActorLocation();
    if(bCruising)
    {
        const bool Crossing=EnteringMouth(State->SystemSeed);
        SimulateCruise(D,bPermitTravel);
        if(Crossing&&bPermitTravel&&HasAuthority())if(auto* GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())
            GM->CrossWormhole(this,Start);
        return;
    }
    const int32 Planet=Voyager::NearestPlanet(State->SystemSeed,Start);
    const bool PortFlight=VoyagerHollow::Near(State->SystemSeed,Start);
    const FVector Up=PortFlight?FVector::UpVector:Voyager::SurfaceNormal(State->SystemSeed,Planet,Start);
    const double Altitude=FMath::Max(0.0,Voyager::FlightAltitude(State->SystemSeed,Planet,Start));
    if(bLanded)
    {
        Speed=0;FlightVelocity=FVector::ZeroVector;
        if(Move.Lift<=.1f)return;
        bLanded=false;
    }
    const bool CombatGear=Move.bCombatGear&&IsInterceptor()&&!Move.bBoost&&Altitude>Voyager::AtmosphereHeight;
    if(!Maneuver.Kind&&Maneuver.ReadyIn<=0&&Move.Maneuver>=VoyagerAerobatics::Left&&Move.Maneuver<=VoyagerAerobatics::Loop&&
       IsInterceptor()&&!bCrewDeck&&!WalkingDeck()&&CanAct()&&Altitude>=VoyagerAerobatics::Settings().EntryHeight)
    {
        const auto& Tune=VoyagerAerobatics::Settings();
        Maneuver.Kind=Move.Maneuver;
        Maneuver.Elapsed=0;
        Maneuver.Basis=GetActorQuat();
        Maneuver.ReadyIn=Tune.Duration(Maneuver.Kind)+Tune.Recovery;
        if(CombatGear)Speed=FMath::Min(Speed,Tune.CombatSpeed);
    }
    const bool bAerobatic=Maneuver.Kind!=0;
    FVector Velocity;
    if(bAerobatic)
    {
        FQuat Attitude;
        Velocity=VoyagerAerobatics::Advance(Maneuver,D,Speed,Attitude)/D;
        SetActorRotation(Attitude);
    }
    else
    {
        // Steer in the pilot's frame in both views. Yaw about the planet
        // normal reverses when inverted and loses authority at the poles.
        // Gravity and vertical thrust still use the local radial vector.
        FQuat Orientation=GetActorQuat();
        // Apply the model response after clamping the shared input packet on
        // both the predicting client and the authority.
        const double TurnGain=IsInterceptor()?1.24:1.;
        const double Yaw=TurnGain*FMath::DegreesToRadians(double(FMath::Clamp(Move.Yaw,-150.f*D,150.f*D)));
        const double Pitch=TurnGain*FMath::DegreesToRadians(double(FMath::Clamp(Move.Pitch,-100.f*D,100.f*D)));
        Orientation=(Orientation*FQuat(FVector::UpVector,Yaw)*FQuat(FVector::RightVector,-Pitch)).GetNormalized();
        const FVector Forward=Orientation.GetForwardVector();
        // Release the horizon assist before entering orbit. Changing which
        // planet is nearest must never roll a free-flight camera.
        const double HorizonStrength=PortFlight?1.:1.-FMath::SmoothStep(Voyager::AtmosphereHeight*.2,Voyager::AtmosphereHeight,Altitude);
        if(HorizonStrength>0&&FMath::Abs(FVector::DotProduct(Forward,Up))<.995)
        {
            const FQuat Level=FRotationMatrix::MakeFromXZ(Forward,Up).ToQuat();
            Orientation=FQuat::Slerp(Orientation,Level,1.0-FMath::Exp(-D*2.5*HorizonStrength)).GetNormalized();
        }
        SetActorRotation(Orientation);
        const float Blend=float(1.0-FMath::Exp(-Altitude/500000.0));
        float Maximum=PortFlight?(Move.bBoost?21500.f:9700.f):CombatGear?VoyagerAerobatics::Settings().CombatSpeed:
            Move.bBoost?FMath::Lerp(20000.f,2000000.f,Blend):FMath::Lerp(6000.f,800000.f,Blend);
        float LiftMaximum=PortFlight?(Move.bBoost?6500.f:2650.f):CombatGear?VoyagerAerobatics::Settings().CombatLateral:
            Move.bBoost?FMath::Lerp(4000.f,800000.f,Blend):FMath::Lerp(1800.f,120000.f,Blend);
        float StrafeMaximum=PortFlight?3050.f:CombatGear?VoyagerAerobatics::Settings().CombatLateral:FMath::Lerp(2500.f,90000.f,Blend)*(IsInterceptor()?1.4f:1.f);
        if(Voyager::IsHostilePlanet(State->SystemSeed,Planet)&&State->BastionMask!=AVoyagerBastion::All&&Altitude<300000.)
        {
            const double Distance=FVector::Distance(Start,AVoyagerBastion::Center());
            if(Distance<260000.)AVoyagerBastion::ApproachLimits(Distance,Move.bBoost,Maximum,LiftMaximum,StrafeMaximum);
        }
        // Meter thrust on a live course. Normal altitude scaling can otherwise
        // carry a ship across several rings in less than a second above a valley.
        // Use the same envelope for local prediction and authoritative moves.
        if(const auto* Pilot=Cast<AVoyagerController>(GetController()))
            if(Pilot->Rush)Maximum=Pilot->Rush->ThrottleLimit(Maximum,Move.bBoost);
        const float Acceleration=(Maximum*.65f+10000.f)*(IsInterceptor()?1.18f:Model==2?1.32f:LongShip()?.88f:1.f);
        if(CombatGear&&Speed>Maximum)
        {
            // Decelerate from maximum orbital boost within a fraction of a second
            // so crossing the encounter radius does not skip past the entire fight.
            Speed=FMath::Max(Maximum,Speed-D*2000000.f/VoyagerAerobatics::Settings().BrakeTime);
        }
        else
        {
            if(Move.Throttle>.02f)Speed+=Move.Throttle*Acceleration*D;
            else if(Move.Throttle<-.02f)Speed+=Move.Throttle*Acceleration*1.4f*D;
            else if(PortFlight)Speed=FMath::Max(0.f,Speed-16500.f*D);
            else Speed=FMath::Max(0.f,Speed-(35.f+Voyager::AtmosphereDensity(Altitude)*350.f)*D);
            Speed=FMath::Clamp(Speed,0.f,Maximum);
        }
        Velocity=Orientation.GetForwardVector()*Speed+Orientation.GetRightVector()*Move.Strafe*StrafeMaximum+Up*Move.Lift*LiftMaximum;
        // Automatic reentry braking is an altitude envelope, not a collision trigger
        // or scene switch. It limits the radial descent to50m/s near the surface.
        const double MaximumDescent=FMath::Sqrt(5000.0*5000.0+2.0*80000.0*FMath::Max(0.0,Altitude-160.0));
        const double RadialSpeed=FVector::DotProduct(Velocity,Up);
        if(RadialSpeed<-MaximumDescent)Velocity+=Up*(-MaximumDescent-RadialSpeed);
    }
    bool bContact=false;
    FVector Position=ConstrainFlightSegment(State->SystemSeed,Start,Start+Velocity*D,bContact,bAerobatic?1200.:160.);
    // Manual descent stops above the sliding doors. Only docking can allocate
    // a bay and put a ship back on the vertical launch rails.
    if(State->SystemSeed==Voyager::HomeSystem&&AVoyagerHangar::OverPad(Position))
    {
        const FTransform Frame=AVoyagerHangar::Datum();
        FVector L=Frame.InverseTransformPosition(Position);
        if(L.Z<1570.)
        {
            L.Z=1570.;
            Position=Frame.TransformPosition(L);
            bContact=true;
        }
    }
    bool bCityContact=false;FVector CityNormal;
    if(PortFlight)
        Position=ConstrainHollow(this,Start,Position,bCityContact,CityNormal,bAerobatic);
    else if(Altitude<60000.0||Voyager::FlightAltitude(State->SystemSeed,Planet,Position)<60000.0)
        Position=ConstrainSettlementSegment(GetWorld(),this,Start,Position,bCityContact,CityNormal,bAerobatic);
    if(Voyager::IsHostilePlanet(State->SystemSeed,Planet)&&Altitude<6000.+FVector::Distance(Start,Position))
        Position=AVoyagerBastion::StopAtTower(this,Start,Position,bCityContact,CityNormal,bAerobatic);
    if(bAerobatic&&(bCityContact||bContact))
    {
        Maneuver.Kind=0;
        Speed=0;
        SetActorRotation(Maneuver.Basis);
    }
    FlightVelocity=(Position-Start)/D;
    SetActorLocation(Position,false);
    if(bPermitTravel&&HasAuthority()&&Altitude>Voyager::AtmosphereHeight)
        if(auto* GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->CrossWormhole(this,Start);
    if(bCityContact)
    {
        Speed=0;
        const double IntoWall=FVector::DotProduct(FlightVelocity,CityNormal);
        if(IntoWall<0)FlightVelocity-=CityNormal*IntoWall;
    }
    if(bContact)
    {
        Speed=FMath::Min(Speed,5000.f);
        const FVector GroundUp=Voyager::SurfaceNormal(State->SystemSeed,Planet,Position);
        if(FVector::DotProduct(GetActorForwardVector(),GroundUp)<-.05)
            SetActorRotation(Voyager::TangentRotation(GroundUp,GetActorForwardVector()));
    }
}

bool AVoyagerShip::HollowCourse()const
{
    return bCruising&&!CruiseWaypoints.IsEmpty()&&
        (CruiseWaypoints.Last().Equals(VoyagerHollow::Approach,1.)||HollowDocking());
}

bool AVoyagerShip::HollowDocking()const
{
    return bCruising&&!CruiseWaypoints.IsEmpty()&&CruiseWaypoints.Last().Equals(VoyagerHollow::Berth,1.);
}

void AVoyagerShip::PlotHollow()
{
    if(CanAct()&&!WalkingDeck())ServerHollow();
}

void AVoyagerShip::ServerHollow_Implementation()
{
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    auto* PC=Cast<AVoyagerController>(GetController());
    if(!State||!PC||!CanAct()||Maneuver.Kind||bCrewDeck)return;
    if(State->SystemSeed!=Voyager::HomeSystem)
    {PC->Notify(TEXT("Vesper Hollow orbits Asterion Prime. Press HOME in orbit to return."));return;}
    if(bCruising){CancelCruise();return;}
    if(bLanded||SurfaceAltitude()<Voyager::AtmosphereHeight)
    {PC->Notify(TEXT("Lift off and climb above 60 km to plot Vesper Hollow."));return;}
    const FVector P=GetActorLocation();
    const FVector Local=P-VoyagerHollow::Origin;
    if(VoyagerHollow::Near(State->SystemSeed,P)&&Local.X<-28500.&&VoyagerHollow::InLane(P))
    {
        CruiseWaypoints.Reset();
        if(Local.X<-62500.)CruiseWaypoints.Add(VoyagerHollow::Origin+FVector(-62500.,0,13500.));
        CruiseWaypoints.Add(VoyagerHollow::Origin+FVector(-23500.,0,13500.));
        CruiseWaypoints.Add(VoyagerHollow::Berth);
        PC->Notify(TEXT("Lumen Reach   /   inbound guidance engaged. T cancels."));
    }
    else
    {
        if(Local.SizeSquared()<FMath::Square(VoyagerHollow::HullRadius))
        {PC->Notify(TEXT("Follow the blue lamps to either exit. Land at the circular pad."));return;}
        if(!BuildCruiseRoute(State->SystemSeed,P,0,CruiseWaypoints,&VoyagerHollow::Approach))
        {PC->Notify(TEXT("Vesper approach obstructed. Move into open space."));return;}
        PC->Notify(TEXT("Course set for Vesper Hollow   /   T to cancel"));
    }
    Speed=0;FlightVelocity=FVector::ZeroVector;
    bCruising=true;CruiseLeg=0;PublishFlightState();ForceNetUpdate();
}

void AVoyagerShip::SimulateDocking(float D,bool bAuthorityEffects)
{
    const bool Lower=CruiseLeg==CruiseWaypoints.Num()-1;
    const FVector P=GetActorLocation();
    const FVector To=CruiseWaypoints[CruiseLeg]-P;
    const double Distance=To.Size();
    const bool Stop=Lower||CruiseLeg==CruiseWaypoints.Num()-2;
    const double Accel=Lower?2200.:9600.;
    const double Limit=Lower?3350.:P.X<VoyagerHollow::Origin.X-130000.?21200.:9750.;
    const double Desired=Stop?FMath::Min(Limit,FMath::Sqrt(2.*Accel*Distance)):Limit;
    Speed=float(FMath::FInterpConstantTo(double(Speed),Desired,double(D),Accel));
    SetActorRotation(FQuat::Slerp(GetActorQuat(),FQuat::Identity,1.-FMath::Exp(-5.*D)));
    bool Blocked=false;
    FVector Normal;
    const FVector Next=P+To.GetSafeNormal()*FMath::Min(Distance,Speed*double(D));
    const FVector End=ConstrainHollow(this,P,Next,Blocked,Normal);
    SetActorLocation(End,false);
    FlightVelocity=(End-P)/D;
    if(!Blocked&&(End-CruiseWaypoints[CruiseLeg]).SizeSquared()>1.)return;
    if(!Blocked&&CruiseLeg+1<CruiseWaypoints.Num())
    {
        ++CruiseLeg;
        if(Stop)Speed=0;
        return;
    }
    Speed=0;FlightVelocity=FVector::ZeroVector;
    // Client prediction can finish the descent one input window ahead of
    // the host. Keep the last waypoint and guidance prompt until the server
    // confirms arrival. Otherwise E can be offered while the host rejects it.
    if(!bAuthorityEffects)return;
    bCruising=false;CruiseWaypoints.Reset();CruiseLeg=0;
    PublishFlightState();ForceNetUpdate();
    if(auto* PC=Cast<AVoyagerController>(GetController()))
        PC->Notify(Blocked?TEXT("Approach blocked. Manual control."):TEXT("Pad in reach   /   E land and disembark"));
}

void AVoyagerShip::StartCruise(int32 Planet)
{
    if(!HasAuthority()||!CanAct()||Maneuver.Kind||Planet<0||Planet>=Voyager::PlanetCount)return;
    if(bCruising){CancelCruise();return;}
    auto PC=Cast<AVoyagerController>(GetController());
    if(bLanded||SurfaceAltitude()<Voyager::AtmosphereHeight)
    {
        if(PC)PC->Notify(TEXT("Climb above 60 km to engage interplanetary cruise. SPACE + SHIFT ascends."));return;
    }
    const auto State=GetWorld()->GetGameState<AVoyagerState>();if(!State)return;
    if(VoyagerHollow::Near(State->SystemSeed,GetActorLocation(),VoyagerHollow::HullRadius))
    {if(PC)PC->Notify(TEXT("Fly past the illuminated gate before engaging cruise."));return;}
    if(!BuildCruiseRoute(State->SystemSeed,GetActorLocation(),Planet,CruiseWaypoints))
    {if(PC)PC->Notify(TEXT("Cruise route obstructed. Fly farther from this world and try again."));return;}
    TargetPlanet=Planet;bCruising=true;CruiseLeg=0;PublishFlightState();ForceNetUpdate();
    if(PC)PC->Notify(TEXT("Cruise engaged. Flying to a 90 km orbit. Steer or press J to cancel."));
    UE_LOG(LogTemp,Display,TEXT("VOYAGER CRUISE START planet=%d waypoints=%d epoch=%d"),Planet,CruiseWaypoints.Num(),FlightEpoch);
}

void AVoyagerShip::CancelCruise()
{
    bCruising=false;CruiseWaypoints.Empty();CruiseLeg=0;
    // The atmospheric speed envelope handles the remaining momentum smoothly on
    // the next manual step; no coordinate or scene reset occurs here.
    if(HasAuthority()){PublishFlightState();ForceNetUpdate();}
}

void AVoyagerShip::SimulateCruise(float D,bool bAuthorityEffects)
{
    const auto State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State||!CruiseWaypoints.IsValidIndex(CruiseLeg)){CancelCruise();return;}
    const FVector Start=GetActorLocation();
    const FVector Delta=CruiseWaypoints[CruiseLeg]-Start;
    const double Distance=Delta.Size();
    const FVector Direction=Delta.GetSafeNormal();
    if(HollowDocking()){SimulateDocking(D,bAuthorityEffects);return;}
    const bool Vesper=HollowCourse();
    const bool Inbound=EnteringMouth(State->SystemSeed);
    const bool Approach=Vesper||(!Inbound&&WormholeCourse(State->SystemSeed));
    const bool FinalApproach=Approach&&CruiseLeg==CruiseWaypoints.Num()-1;
    const bool BackingOut=FinalApproach&&ReturnCourse(State->SystemSeed);
    // Accelerate on long legs, but reserve the final 1,400 km for a
    // conventional 250 km/s approach. Brake *before* changing envelopes.
    const double Km=Voyager::CentimetersPerKm;
    const double ArrivalSpeed=CruiseLeg==CruiseWaypoints.Num()-1?0.:30.*Km;
    const double Radius=Inbound?(ReturnCourse(State->SystemSeed)?VoyagerCosmos::ReturnRadius(State->SystemSeed):
        VoyagerCosmos::MouthRadius(State->SystemSeed)):0.;
    double Acceleration=Inbound?Radius*.15:25.*Km;
    double DesiredSpeed=FMath::Min(Inbound?Radius*.36:250.*Km,
        FMath::Sqrt(ArrivalSpeed*ArrivalSpeed+2.*Acceleration*Distance));
    if(Approach&&Distance>1400.*Km)
    {
        Acceleration=80.*Km;
        DesiredSpeed=FMath::Min(700.*Km,FMath::Sqrt(FMath::Square(250.*Km)+2.*Acceleration*(Distance-1400.*Km)));
    }
    if(Vesper&&FinalApproach)
    {
        // Reserve the final few kilometres for a gradual reveal of the cavern.
        DesiredSpeed=FMath::Min(DesiredSpeed,1.8*Distance+52000.);
        Speed=float(FMath::Min(double(Speed),DesiredSpeed));
    }
    Speed=float(FMath::FInterpConstantTo(double(Speed),DesiredSpeed,double(D),Acceleration));
    const double Travel=FMath::Min(Distance,double(Speed)*D);
    bool bContact=false;
    const FVector Position=ConstrainFlightSegment(State->SystemSeed,Start,Start+Direction*Travel,bContact);
    FlightVelocity=(Position-Start)/D;SetActorLocation(Position,false);
    if(!Direction.IsNearlyZero())
    {
        // The optical basis is fixed to the star system, even if the nearest
        // planet changes during the approach.
        const FVector Up=(FinalApproach||Inbound)?FVector::UpVector:
            Voyager::SurfaceNormal(State->SystemSeed,NearestPlanetIndex(),Position);
        // Back away from the return aperture while turning to observe it.
        // This avoids snapping the camera around 180 degrees at the stop.
        const FVector Facing=BackingOut?(VoyagerCosmos::ReturnCenter(State->SystemSeed)-Position).GetSafeNormal():Direction;
        FVector CameraUp=FVector::VectorPlaneProject(Up,Facing).GetSafeNormal();
        if(CameraUp.IsNearlyZero())CameraUp=GetActorUpVector();
        FQuat Aim=FRotationMatrix::MakeFromXZ(Facing,CameraUp).ToQuat();
        if(Vesper&&FinalApproach)
            Aim=FQuat::Slerp(Aim,FQuat::Identity,1.-FMath::SmoothStep(1.*Km,10.*Km,Distance));
        SetActorRotation(FQuat::Slerp(GetActorQuat(),Aim,1.0-FMath::Exp(-D*3.0)).GetNormalized());
    }
    if(bContact){CancelCruise();Speed=0;return;}
    if(Distance-Travel<1.0)
    {
        // Keep T in cancel mode until the server has also reached the gate.
        // Otherwise a pilot asking to dock can cancel the preceding cruise.
        if(Vesper&&FinalApproach&&!bAuthorityEffects)
        {
            Speed=0;
            FlightVelocity=FVector::ZeroVector;
            SetActorRotation(FQuat::Identity);
            return;
        }
        ++CruiseLeg;
        if(CruiseLeg>=CruiseWaypoints.Num())
        {
            bCruising=false;CruiseWaypoints.Empty();CruiseLeg=0;Speed=0;FlightVelocity=FVector::ZeroVector;
            // Level with the destination's radial horizon; CTRL then descends
            // directly into its atmosphere without an entry action or loading cut.
            const int32 Planet=NearestPlanetIndex();
            const FVector Up=Voyager::SurfaceNormal(State->SystemSeed,Planet,GetActorLocation());
            SetActorRotation(Voyager::TangentRotation(Up,GetActorForwardVector()));
            const bool Return=GetActorLocation().Equals(VoyagerCosmos::ReturnSurveyPoint(State->SystemSeed),1.);
            const bool Survey=Return||GetActorLocation().Equals(VoyagerCosmos::SurveyPoint(State->SystemSeed),1.);
            if(Survey)
            {
                const FVector Center=Return?VoyagerCosmos::ReturnCenter(State->SystemSeed):VoyagerCosmos::AnomalyCenter(State->SystemSeed);
                SetActorRotation(FRotationMatrix::MakeFromXZ((Center-GetActorLocation()).GetSafeNormal(),FVector::UpVector).Rotator());
            }
            if(Vesper)SetActorRotation(FQuat::Identity);
            if(bAuthorityEffects)
            {
                if(auto PC=Cast<AVoyagerController>(GetController()))
                    PC->Notify(Vesper?TEXT("Vesper Hollow   /   T guide to port or fly through the blue ring."):
                        Return?TEXT("Return mouth in sight. Press Y to cross or fly into the sphere."):
                        Survey?TEXT("Outbound mouth in sight. Press B to cross or fly into the sphere."):
                        TEXT("Cruise complete: 90 km orbit. Hold CTRL to descend toward the surface."));
                UE_LOG(LogTemp,Display,TEXT("VOYAGER CRUISE COMPLETE planet=%d altitude=%.2f epoch=%d"),Planet,SurfaceAltitude(),FlightEpoch);
            }
        }
    }
}

void AVoyagerShip::ServerFlightInputs_Implementation(const TArray<FVoyagerFlightMove>& Moves)
{
    if(!GetController()||Moves.Num()>90)return;
    const double Now=GetWorld()->GetTimeSeconds();
    SimulationCredit=FMath::Min(.45f,SimulationCredit+float(Now-LastInputPacketTime));LastInputPacketTime=Now;
    for(FVoyagerFlightMove Move:Moves)
    {
        if(Move.Epoch!=FlightEpoch||Move.Sequence<=LastProcessedSequence)continue;
        if(!FMath::IsFinite(Move.Seconds)||!FMath::IsFinite(Move.Throttle)||!FMath::IsFinite(Move.Strafe)||!FMath::IsFinite(Move.Lift)||!FMath::IsFinite(Move.Yaw)||!FMath::IsFinite(Move.Pitch))continue;
        Move.Seconds=FMath::Clamp(Move.Seconds,.000001f,.06f);
        if(Move.Seconds>SimulationCredit)break;
        SimulationCredit=FMath::Max(0.f,SimulationCredit-Move.Seconds);
        Move.Throttle=FMath::Clamp(Move.Throttle,-1.f,1.f);Move.Strafe=FMath::Clamp(Move.Strafe,-1.f,1.f);Move.Lift=FMath::Clamp(Move.Lift,-1.f,1.f);
        Move.bCombatGear=IsInterceptor()&&InDogfight();
        LastProcessedSequence=Move.Sequence;SimulateMove(Move,true);
        if(FlightEpoch!=Move.Epoch)break;
    }
    PublishFlightState();ForceNetUpdate();
}

void AVoyagerShip::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);Age+=DeltaSeconds;
    HitFeedback=FMath::Max(0.f,HitFeedback-DeltaSeconds);DamageFeedback=FMath::Max(0.f,DamageFeedback-DeltaSeconds);
    if(IsLocallyControlled())
    {
        // A fixed simulation cadence makes flight independent of rendering FPS.
        // In particular, uncapped/headless clients must not inflate tiny frame
        // deltas or overflow an input packet with thousands of moves per second.
        constexpr float Step=1.f/120.f;
        SimulationAccumulator=FMath::Min(.25f,SimulationAccumulator+DeltaSeconds);
        const auto* PC=Cast<AVoyagerController>(GetController());
        const bool UI=PC&&(PC->bMenuVisible||PC->bNavigationOpen||PC->bCityPhoneVisible);
        if(Deck.bWaitForNeutral&&FMath::Abs(ThrottleInput)+FMath::Abs(StrafeInput)+FMath::Abs(LiftInput)<.08f)
            Deck.bWaitForNeutral=false;
        if((WalkingDeck()||Deck.bFreeLook)&&!UI)
        {
            Deck.Look.Yaw=FRotator::NormalizeAxis(Deck.Look.Yaw+MouseYaw*1.45);
            Deck.Look.Pitch=FMath::Clamp(Deck.Look.Pitch+MousePitch*1.25,-82.,82.);
            if(WalkingDeck()&&!Deck.Using)Deck.Move(ThrottleInput,StrafeInput,DeltaSeconds,bBoostInput);
        }
        else if(!UI){PendingYaw+=MouseYaw*1.15f;PendingPitch+=MousePitch*1.05f;}
        const int32 Steps=FMath::FloorToInt(SimulationAccumulator/Step);
        const float StepYaw=Steps>0?PendingYaw/Steps:0.f;
        const float StepPitch=Steps>0?PendingPitch/Steps:0.f;
        if(Steps>0){PendingYaw=0;PendingPitch=0;}
        for(int32 Index=0;Index<Steps;++Index)
        {
            SimulationAccumulator=FMath::Max(0.f,SimulationAccumulator-Step);
            FVoyagerFlightMove Move;Move.Sequence=++LocalSequence;Move.Epoch=FlightEpoch;Move.Seconds=Step;
            Move.Throttle=bTestInput?TestThrottle:ThrottleInput;Move.Strafe=StrafeInput;Move.Lift=bTestInput?TestLift:LiftInput;
            Move.Yaw=FMath::Clamp(StepYaw,-150.f*Step,150.f*Step);
            Move.Pitch=FMath::Clamp(StepPitch,-100.f*Step,100.f*Step);
            Move.bBoost=bTestInput?bTestBoost:bBoostInput;Move.bPaused=!CanAct();
            if(WalkingDeck()||UI||Deck.bWaitForNeutral){Move.Throttle=Move.Strafe=Move.Lift=0;Move.bBoost=false;}
            Move.bCruiseObserved=bCruising;
            Move.bCombatGear=IsInterceptor()&&InDogfight();
            if(!WalkingDeck()&&!UI&&!Deck.bFreeLook&&!Deck.bWaitForNeutral)Move.Maneuver=RequestedManeuver;
            RequestedManeuver=0;
            if(HasAuthority()){LastProcessedSequence=Move.Sequence;SimulateMove(Move,true);}
            else {PendingMoves.Add(Move);SimulateMove(Move,false);}
        }
        if(!HasAuthority())
        {
            InputSendTime+=DeltaSeconds;
            // Bound memory during disconnect; travel/acknowledgement clears the queue normally.
            if(PendingMoves.Num()>90)PendingMoves.RemoveAt(0,PendingMoves.Num()-90);
            if(InputSendTime>=.05f){InputSendTime=0;ServerFlightInputs(PendingMoves);}
        }
        if(bFiring&&CanAct()&&Age>=NextShot){NextShot=Age+.16f;ServerShoot();}
    }
    MouseYaw=0;MousePitch=0;
    NetDiagnosticTime+=DeltaSeconds;
    if(NetDiagnosticTime>=5.f&&GetController()&&FParse::Param(FCommandLine::Get(),TEXT("VoyagerNetTest")))
    {
        NetDiagnosticTime=0;
        UE_LOG(LogTemp,Display,TEXT("VOYAGER FLIGHT net=%d authority=%d local=%d epoch=%d ack=%u sequence=%u pending=%d landed=%d z=%.2f"),
            int32(GetNetMode()),HasAuthority()?1:0,IsLocallyControlled()?1:0,FlightEpoch,
            HasAuthority()?LastProcessedSequence:FlightState.Acknowledged,LocalSequence,PendingMoves.Num(),bLanded?1:0,GetActorLocation().Z);
    }
    if(HasAuthority())
    {
        StateSendTime+=DeltaSeconds;
        if(StateSendTime>=.05f){StateSendTime=0;PublishFlightState();}
        if(Hull>0&&GetWorld()->GetTimeSeconds()-LastDamage>6.f)Shield=FMath::Min(100.f,Shield+DeltaSeconds*9.f);
    }
    // Let the airframe roll against a stable chase horizon. The cockpit
    // camera stays attached directly to the pilot's fully rotating frame.
    if(IsInterceptor())
    {
        const bool Rolling=Maneuver.Kind==VoyagerAerobatics::Left||Maneuver.Kind==VoyagerAerobatics::Right;
        const double Bank=Rolling?VoyagerAerobatics::Bank(Maneuver.Kind,Maneuver.Elapsed/VoyagerAerobatics::Settings().RollTime):0.;
        SpringArm->SetRelativeRotation(FQuat(FVector::ForwardVector,-Bank));
    }
    const float DesiredBank=IsLocallyControlled()&&!bLanded&&!Inside()&&!Maneuver.Kind&&!Deck.bWaitForNeutral?FMath::Clamp(-StrafeInput*20.f-ThrottleInput*2.f,-27.f,27.f):0.f;
    VisualBank=FMath::FInterpTo(VisualBank,DesiredBank,DeltaSeconds,4.f);
    VisualRoot->SetRelativeRotation(FRotator(0,0,VisualBank));
    VisualRoot->SetRelativeLocation(FVector::ZeroVector);
    if(Deck.Using&&Age>=Deck.Until)Deck.Using=0;
    Missiles->UpdateDefense(*this,DeltaSeconds);
    if(IsInterceptor())Missiles->Update(*this,DeltaSeconds);
    Deck.Update(this,DeltaSeconds,Age);
    Camera->SetFieldOfView(FMath::FInterpTo(Camera->FieldOfView,88.f+FMath::Clamp(float(FlightVelocity.Size())/2000000.f,0.f,1.f)*13.f,DeltaSeconds,3.f));
    if(EffectsRemaining>0)
    {
        EffectsRemaining-=DeltaSeconds;
        if(EffectsRemaining<=0){for(auto Beam:LaserBeams)if(Beam)Beam->SetVisibility(false);if(Impact)Impact->SetVisibility(false);}
    }
}

void AVoyagerShip::Forward(float Value){ThrottleInput=FMath::Clamp(Value,-1.f,1.f);}
void AVoyagerShip::Right(float Value){StrafeInput=FMath::Clamp(Value,-1.f,1.f);}
void AVoyagerShip::Lift(float Value){LiftInput=FMath::Clamp(Value,-1.f,1.f);}
void AVoyagerShip::Turn(float Value){MouseYaw+=Value;}
// LookUp maps MouseY at -1. Ship and deck cameras bypass the controller's
// legacy negative pitch multiplier, so convert to positive-up once here.
void AVoyagerShip::Look(float Value){MousePitch-=Value;}
void AVoyagerShip::Boost(){bBoostInput=true;}
void AVoyagerShip::StopBoost(){bBoostInput=false;}
void AVoyagerShip::StartFire(){if(CanAct()&&!WalkingDeck()){if(Deck.bFreeLook)UseConsole();else bFiring=true;}}
void AVoyagerShip::StopFire(){bFiring=false;}
float AVoyagerShip::BlasterReadyIn() const{return FMath::Max(0.f,NextBlast-GetWorld()->GetTimeSeconds());}
void AVoyagerShip::FireBlaster()
{
    if(!CanAct()||WalkingDeck()||Deck.bFreeLook||GetWorld()->GetTimeSeconds()<NextBlast)return;
    NextBlast=GetWorld()->GetTimeSeconds()+VoyagerGear::Settings().Ship.Cooldown;
    ServerBlast();
}
void AVoyagerShip::ServerBlast_Implementation()
{
    const VoyagerGear::FBolt& Bolt=VoyagerGear::Settings().Ship;
    if(!CanAct())return;
    if(bLanded){if(auto* PC=Cast<AVoyagerController>(GetController()))PC->Notify(TEXT("Lift off before firing the ship blaster."));return;}
    const float Now=GetWorld()->GetTimeSeconds();if(Now-LastServerBlast<Bolt.Cooldown*.85f)return;LastServerBlast=Now;
    // Aim where the camera looks, from the nose, so a bolt lands on the reticle target.
    const FVector Sight=WeaponSight(),Forward=GetActorForwardVector();
    FVector Aim=Sight+Forward*(Bolt.Speed*Bolt.Seconds);
    FHitResult SightHit;FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerShipBlasterAim),false,this);
    if(GetWorld()->LineTraceSingleByChannel(SightHit,Sight,Aim,ECC_Visibility,Query))Aim=SightHit.ImpactPoint;
    const FVector Start=GetActorLocation()+Forward*845.f;
    FVector Direction=(Aim-Start).GetSafeNormal();
    if(FVector::DotProduct(Direction,Forward)<.5)Direction=Forward;
    AVoyagerBlasterBolt::Launch(GetWorld(),Start,Direction,true,GetController(),this);
    for(TActorIterator<AVoyagerCitizenManager> It(GetWorld());It;++It)It->ReportDisturbance(Start);
}
void AVoyagerShip::Interact()
{
    if(!CanAct())return;
    if(WalkingDeck())
    {
        if(Deck.Using){Deck.Using=0;return;}
        if(const int32 Use=Deck.Fixture())
        {
            ServerCabinService(uint8(Use));
            if(Use==1)Deck.Look=FRotator(22,10,0);
            if(Use!=2){Deck.Using=Use;Deck.Until=Age+(Use==1?6.f:3.f);}
            return;
        }
        if(Deck.AtSeat())SetView(VoyagerDeck::EMode::Cockpit);
        else if(Deck.AtHatch()&&bLanded)ServerInteract();
        return;
    }
    if(Deck.bFreeLook){UseConsole();return;}
    ServerInteract();
}
void AVoyagerShip::SelectTarget(){if(CanAct())ServerSelectTarget();}
void AVoyagerShip::Warp(){if(CanAct())ServerWarp();}
void AVoyagerShip::NextSystem(){if(CanAct())ServerNextSystem();}
void AVoyagerShip::SetFlightTestInput(float Throttle,float LiftValue,bool bBoost){bTestInput=true;TestThrottle=FMath::Clamp(Throttle,-1.f,1.f);TestLift=FMath::Clamp(LiftValue,-1.f,1.f);bTestBoost=bBoost;}
void AVoyagerShip::ClearFlightTestInput(){bTestInput=false;TestThrottle=0;TestLift=0;bTestBoost=false;}

void AVoyagerShip::ServerInteract_Implementation()
{
    if(!CanAct())return;
    auto State=GetWorld()->GetGameState<AVoyagerState>();auto GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>();if(!State||!GM)return;
    if(bCruising)return;
    if(bLanded){GM->LeaveShip(this);return;}
    if(State->SystemSeed==Voyager::HomeSystem&&AVoyagerHangar::OverPad(GetActorLocation()))
    {if(auto* PC=Cast<AVoyagerController>(GetController()))PC->ServerFleet(1);return;}
    {
        FVector Position,Exit;FRotator Facing;FString Reason;
        if(!VoyagerLanding::FindLanding(this,Position,Facing,Reason))
        {UE_LOG(LogTemp,Display,TEXT("VOYAGER LANDING REFUSED speed_cm_s=%.2f altitude_cm=%.2f reason=%s"),GetVelocity().Size(),SurfaceAltitude(),*Reason);if(auto PC=Cast<AVoyagerController>(GetController()))PC->Notify(Reason);return;}
        if(!VoyagerLanding::FindExit(this,Position,Facing,Exit))
        {UE_LOG(LogTemp,Display,TEXT("VOYAGER LANDING REFUSED no safe exit or collision not yet streamed"));if(auto PC=Cast<AVoyagerController>(GetController()))PC->Notify(TEXT("No safe exit beside the ship. Wait for terrain or find a clear landing area."));return;}
        ResetFlight(Position,Facing,true);GM->LeaveShip(this);
    }
}

void AVoyagerShip::ServerSelectTarget_Implementation()
{
    // The autopilot flies a fixed set of waypoints. Keep its destination
    // and the course shown by both instruments and HUD in agreement.
    if(!CanAct()||bCruising)return;
    TargetPlanet=(TargetPlanet+1)%Voyager::PlanetCount;
    ForceNetUpdate();
}
void AVoyagerShip::ServerWarp_Implementation(){if(CanAct())if(auto GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->WarpToPlanet(GetController(),TargetPlanet);}
void AVoyagerShip::ServerNextSystem_Implementation(){if(CanAct())if(auto GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->NextSystem(GetController());}
bool AVoyagerShip::EnteringMouth(int32 System)const
{
    if(!bCruising||CruiseWaypoints.IsEmpty())return false;
    const FVector& Goal=CruiseWaypoints.Last();
    return Goal.Equals(VoyagerCosmos::AnomalyCenter(System),1.)||Goal.Equals(VoyagerCosmos::ReturnCenter(System),1.);
}
bool AVoyagerShip::ReturnCourse(int32 System)const
{
    if(!bCruising||CruiseWaypoints.IsEmpty())return false;
    const FVector& Goal=CruiseWaypoints.Last();
    return Goal.Equals(VoyagerCosmos::ReturnSurveyPoint(System),1.)||Goal.Equals(VoyagerCosmos::ReturnCenter(System),1.);
}
bool AVoyagerShip::WormholeCourse(int32 System)const
{
    return bCruising&&!CruiseWaypoints.IsEmpty()&&
        (ReturnCourse(System)||EnteringMouth(System)||CruiseWaypoints.Last().Equals(VoyagerCosmos::SurveyPoint(System),1.));
}
void AVoyagerShip::ServerSurveyAnomaly_Implementation(bool bReturn)
{
    if(!CanAct()||Maneuver.Kind)return;
    if(auto Law=AVoyagerLaw::Find(GetWorld());Law&&Law->IsJailed(GetController()))return;
    auto* PC=Cast<AVoyagerController>(GetController());
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State||!PC)return;
    if(bCruising)
    {
        const bool Entry=EnteringMouth(State->SystemSeed);
        CancelCruise();
        if(Entry){Speed=0;FlightVelocity=FVector::ZeroVector;PublishFlightState();ForceNetUpdate();}
        PC->Notify(TEXT("Cruise canceled. Manual control."));
        return;
    }
    if(bLanded||SurfaceAltitude()<Voyager::AtmosphereHeight)
    {PC->Notify(TEXT("Climb above 60 km to approach the wormhole. Hold SPACE + SHIFT."));return;}
    if(VoyagerHollow::Near(State->SystemSeed,GetActorLocation(),VoyagerHollow::HullRadius))
    {PC->Notify(TEXT("Clear the asteroid before transferring."));return;}
    const int32 Seed=State->SystemSeed;
    const FVector Center=bReturn?VoyagerCosmos::ReturnCenter(Seed):VoyagerCosmos::AnomalyCenter(Seed);
    const double Radius=bReturn?VoyagerCosmos::ReturnRadius(Seed):VoyagerCosmos::MouthRadius(Seed);
    const double Range=FVector::Dist(GetActorLocation(),Center)/Radius;
    const FVector Survey=bReturn?VoyagerCosmos::ReturnSurveyPoint(Seed):VoyagerCosmos::SurveyPoint(Seed);
    // Ships emerge close to the return mouth facing away. First Y deliberately
    // stages at the observation point, even though arrival is inside entry range.
    const bool Enter=bReturn?GetActorLocation().Equals(Survey,100.):Range>1.&&Range<=VoyagerCosmos::EntryRange;
    if(Enter)
    {
        CruiseWaypoints.Reset();
        CruiseWaypoints.Add(Center);
    }
    else
    {
        // The observation point can be below the interplanetary routing
        // clearance. Approach it on the same safe axis as the arrival slot.
        const FVector Stage=bReturn?VoyagerCosmos::ArrivalPoint(Seed):Survey;
        if(bReturn&&FVector::DistSquared(GetActorLocation(),Stage)<FMath::Square(Voyager::CentimetersPerKm))
            CruiseWaypoints.Reset();
        else if(!BuildCruiseRoute(Seed,GetActorLocation(),0,CruiseWaypoints,&Stage))
        {PC->Notify(TEXT("Wormhole route obstructed. Fly farther from this world."));return;}
        if(bReturn)CruiseWaypoints.Add(Survey);
    }
    bCruising=true;CruiseLeg=0;PublishFlightState();ForceNetUpdate();
    if(!Enter)PC->Notify(bReturn?TEXT("Approaching return mouth. Press Y again after stopping."):
        TEXT("Approaching outbound mouth. Press B again after stopping."));
}

void AVoyagerShip::ServerShoot_Implementation()
{
    if(!CanAct()||bLanded)return;
    const float Now=GetWorld()->GetTimeSeconds();if(Now-LastServerShot<.145f)return;LastServerShot=Now;
    const FVector Start=GetActorLocation()+GetActorForwardVector()*845.f;
    const FVector Sight=WeaponSight();const FVector Direction=GetActorForwardVector();
    FVector End=Sight+Direction*100000.f;
    FHitResult SightHit;FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerLaser),false,this);
    if(VoyagerBodyTrace::Trace(GetWorld(),SightHit,Sight,End,Query,false))End=SightHit.ImpactPoint;
    const bool AimedAtPerson=VoyagerTrauma::Find(SightHit.GetActor())!=nullptr;
    // A modest targeting cone keeps fast-moving fighters hittable with mouse flight.
    const bool Direct=AimedAtPerson||Cast<AVoyagerGarrison>(SightHit.GetActor())||Cast<AVoyagerBastion>(SightHit.GetActor());
    AVoyagerPirate* Assisted=nullptr;float BestAlignment=Direct?2.f:.9982f;
    for(TActorIterator<AVoyagerPirate> It(GetWorld());It;++It)
    {
        const FVector To=It->GetActorLocation()-Sight;const float Distance=To.Size();if(Distance>100000.f||Distance<400.f||It->Hull<=0)continue;
        const float Alignment=FVector::DotProduct(To/Distance,Direction);
        if(Alignment>BestAlignment){BestAlignment=Alignment;Assisted=*It;}
    }
    if(Assisted)End=Assisted->GetActorLocation();
    for(TActorIterator<AVoyagerPatrolShip> It(GetWorld());It;++It)
    {
        const FVector To=It->GetActorLocation()-Sight;const float Distance=To.Size();
        if(Distance>100000.f||Distance<400.f||It->Hull<=0)continue;
        const float Alignment=FVector::DotProduct(To/Distance,Direction);
        if(Alignment>BestAlignment){BestAlignment=Alignment;End=It->GetActorLocation();}
    }
    // Give gun heads the same narrow aim assist as ships. A final muzzle
    // trace below still respects cover, the column and intervening targets.
    if(!Direct)
    {
        for(TActorIterator<AVoyagerGarrison> It(GetWorld());It;++It)
        {
            if(It->Health<=0)continue;
            const FVector To=It->GetActorLocation()-Sight;
            const double Distance=To.Size();
            if(Distance>100000.||Distance<400.)continue;
            const float Alignment=float(To.Dot(Direction)/Distance);
            if(Alignment<=BestAlignment)continue;
            FHitResult Contact;
            if(GetWorld()->LineTraceSingleByChannel(Contact,Sight,It->GetActorLocation(),ECC_Visibility,Query)
                &&Contact.GetActor()==*It)
            {
                BestAlignment=Alignment;
                End=It->GetActorLocation();
            }
        }
        for(TActorIterator<AVoyagerBastion> It(GetWorld());It;++It)
        {
            if(!It->IsTower()||It->Health<=0)continue;
            const FVector To=It->AimPoint()-Sight;
            const double Distance=To.Size();
            if(Distance>100000.||Distance<400.)continue;
            const float Alignment=float(To.Dot(Direction)/Distance);
            if(Alignment>BestAlignment){BestAlignment=Alignment;End=It->AimPoint();}
        }
    }
    FHitResult Hit;bool bHit=VoyagerBodyTrace::Trace(GetWorld(),Hit,Start,End+(End-Start).GetSafeNormal()*40.f,Query,false);
    if(bHit)
    {
        End=Hit.ImpactPoint;float Damage=20.f;if(auto PS=GetPlayerState<AVoyagerPlayerState>())Damage+=PS->Upgrades*5.f;
        float Applied=0;
        if(Cast<AVoyagerSettlement>(Hit.GetActor())){if(auto Structure=AVoyagerDestruction::Find(GetWorld()))Applied=Structure->DamageHit(Hit,Damage*3,GetController())?Damage:0;}
        else Applied=UGameplayStatics::ApplyPointDamage(Hit.GetActor(),Damage,(End-Start).GetSafeNormal(),Hit,GetController(),this,nullptr);
        if(Applied>0)ConfirmHit();
    }
    for(TActorIterator<AVoyagerCitizenManager> It(GetWorld());It;++It)
    {
        It->ReportDisturbance(Start);
        if(bHit)It->ReportDisturbance(End);
    }
    LaserEffect(End,bHit);
}

void AVoyagerShip::LaserEffect_Implementation(FVector End,bool bHit)
{
    if(GetNetMode()==NM_DedicatedServer)return;
    for(int32 Index=0;Index<LaserBeams.Num();++Index)
    {
        const FVector Muzzle=IsInterceptor()?FVector(561,Index?245:-245,-19):FVector(596,Index?278:-278,-41);
        const FVector Start=VisualRoot->GetComponentTransform().TransformPosition(Muzzle);
        SetBeam(LaserBeams[Index],Start,End,.035f);
    }
    if(Impact){Impact->SetWorldLocation(End);Impact->SetVisibility(bHit);}EffectsRemaining=.08f;
    if(auto Sound=LoadObject<USoundBase>(nullptr,TEXT("/Game/Audio/S_Gun.S_Gun")))UGameplayStatics::PlaySoundAtLocation(this,Sound,GetActorLocation(),.25f,1.6f);
    if(bHit)SpawnBurst(this,End,.9f,FLinearColor(.025f,.8f,1.f));
}

void AVoyagerShip::ConfirmHit_Implementation(){HitFeedback=.2f;}

float AVoyagerShip::TakeDamage(float Damage,const FDamageEvent& Event,AController* DamageInstigator,AActor* Causer)
{
    if(!HasAuthority()||Hull<=0||bRecovering||Damage<=0||!FMath::IsFinite(Damage)||(!GetController()&&AVoyagerHangar::Berth(this)!=INDEX_NONE))return 0;
    if(auto State=GetWorld()->GetGameState<AVoyagerState>())if(State->bTransitioning)return 0;
    LastDamage=GetWorld()->GetTimeSeconds();const float Absorbed=FMath::Min(Shield,Damage);Shield-=Absorbed;
    Hull=FMath::Max(0.f,Hull-Damage+Absorbed);DamageEffect(Hull<=0);ForceNetUpdate();
    if(Hull<=0)
    {
        bRecovering=true;
        if(auto GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->RecoverShip(this);
    }
    return Damage;
}

void AVoyagerShip::DamageEffect_Implementation(bool bDestroyed)
{
    DamageFeedback=bDestroyed?1.4f:.6f;
    SpawnBurst(this,GetActorLocation(),bDestroyed?7.f:2.f,bDestroyed?FLinearColor(1,.2f,.015f):FLinearColor(.04f,.55f,1.f));
    if(bDestroyed)if(auto Sound=LoadObject<USoundBase>(nullptr,TEXT("/Game/Audio/S_Explosion.S_Explosion")))UGameplayStatics::PlaySoundAtLocation(this,Sound,GetActorLocation(),.65f);
}

AVoyagerPirate::AVoyagerPirate()
{
    PrimaryActorTick.bCanEverTick=true;bReplicates=true;bAlwaysRelevant=true;SetReplicateMovement(false);SetNetUpdateFrequency(20);
    Collision=CreateDefaultSubobject<USphereComponent>(TEXT("PirateCollision"));SetRootComponent(Collision);Collision->InitSphereRadius(370.f);
    Collision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);Collision->SetCollisionObjectType(ECC_Pawn);
    Collision->SetCollisionResponseToAllChannels(ECR_Ignore);Collision->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);Collision->SetGenerateOverlapEvents(false);
    VisualRoot=CreateDefaultSubobject<USceneComponent>(TEXT("RaiderBody"));VisualRoot->SetupAttachment(Collision);
    // The autonomous fighter mesh was authored at half the crewed fleet's
    // span. Match the 15.6 m interceptor and retain a smaller centre hit zone.
    VisualRoot->SetRelativeScale3D(FVector(2));
    Tags.Add(TEXT("VoyagerPirate"));
}

void AVoyagerPirate::AssignLane(int32 Slot,const FQuat& EncounterFrame)
{
    WingSlot=FMath::Clamp(Slot,0,2);
    Formation=EncounterFrame;
    FireTime=2.6f+WingSlot*1.12f;
    MissileTime=4.f+WingSlot*1.75f;
}

void AVoyagerPirate::BeginPlay()
{
    Super::BeginPlay();
    if(HasAuthority()){Pose.Location=GetActorLocation();Pose.Rotation=GetActorRotation();}
    ShipVisuals=VoyagerShipVisuals::Build(this,VisualRoot,VoyagerShipVisuals::ELivery::Raider);
    if(GetNetMode()!=NM_DedicatedServer)
    {
        Beam=RiftVisual::Mesh(this,Collision,TEXT("RaiderBeam"),TEXT("Cylinder"),FVector::ZeroVector,FVector(.035f),FLinearColor(1.f,.065f,.008f),true);Beam->SetVisibility(false);
    }
}

void AVoyagerPirate::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AVoyagerPirate,Hull);
    DOREPLIFETIME(AVoyagerPirate,Pose);
    DOREPLIFETIME(AVoyagerPirate,AttackTarget);
}

void AVoyagerPirate::OnRep_Pose()
{
    if(!HasAuthority())SetActorLocationAndRotation(Pose.Location,Pose.Rotation,false);
}

AVoyagerShip* AVoyagerPirate::FindTarget() const
{
    AVoyagerShip* Best=nullptr;
    const bool Intercept=ActorHasTag(TEXT("BastionWing"));
    double Distance=FMath::Square(250000.);
    for(TActorIterator<AVoyagerShip> It(GetWorld());It;++It)
    {
        if(!It->GetController()||It->Hull<=0||It->bLanded||It->bCruising)continue;
        if(Intercept ? !AVoyagerBastion::InPatrolZone(*It) : It->SurfaceAltitude()<Voyager::AtmosphereHeight)continue;
        if(const auto* State=GetWorld()->GetGameState<AVoyagerState>();State&&VoyagerHollow::Near(State->SystemSeed,It->GetActorLocation()))continue;
        const double Candidate=FVector::DistSquared(It->GetActorLocation(),GetActorLocation());
        if(Candidate>=Distance)continue;
        if(Intercept)
        {
            FHitResult Sight;
            const FCollisionQueryParams Query(SCENE_QUERY_STAT(BastionWingSight),false,this);
            if(!GetWorld()->LineTraceSingleByChannel(Sight,GetActorLocation(),It->GetActorLocation(),ECC_Visibility,Query)||
               Sight.GetActor()!=*It)continue;
        }
        Distance=Candidate;
        Best=*It;
    }
    return Best;
}

void AVoyagerPirate::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);Age+=DeltaSeconds;
    VoyagerShipVisuals::Update(ShipVisuals,DeltaSeconds,Age,.8f,false,AttackTarget!=nullptr);
    if(EffectRemaining>0){EffectRemaining-=DeltaSeconds;if(EffectRemaining<=0&&Beam)Beam->SetVisibility(false);}
    if(!HasAuthority()||Hull<=0)return;
    const auto State=GetWorld()->GetGameState<AVoyagerState>();if(!State||State->bTransitioning)return;
    AVoyagerShip* Target=FindTarget();
    if(!Target)
    {
        if(AttackTarget)ForceNetUpdate();
        AttackTarget=nullptr;
        PursuitVelocity=FVector::ZeroVector;
        LostTime+=DeltaSeconds;
        if(LostTime>8.f)Destroy();
        return;
    }
    LostTime=0;
    const FVector Position=Target->GetActorLocation();
    const FVector Start=GetActorLocation();
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(CorsairLaser),false,this);
    MissileTime-=DeltaSeconds;
    const bool Intercept=ActorHasTag(TEXT("BastionWing"));
    // Do not finish a warning against a pilot who broke contact while a
    // different ship remained in sight. Each attack needs its own lock.
    if(Intercept&&AttackTarget&&AttackTarget.Get()!=Target)
    {
        AttackTarget=nullptr;
        ForceNetUpdate();
    }
    if(!Intercept&&MissileTime<=0&&Target->Missiles->TrackCorsair(*this,*Target,DeltaSeconds))
        MissileTime=VoyagerGear::Settings().Corsair.Reload;
    FireTime-=DeltaSeconds;
    if(AttackTarget)
    {
        // Brace during the charge. Both ends stay fixed, even if the pilot
        // turns, rolls away or switches places with a second player.
        WarningTime-=DeltaSeconds;
        if(WarningTime>0)return;
        auto* Mark=AttackTarget.Get();
        AttackTarget=nullptr;
        ForceNetUpdate();
        FHitResult Hit;
        const bool Blocked=GetWorld()->LineTraceSingleByChannel(Hit,Start,AimPoint,ECC_Visibility,Query);
        BeamEffect(Blocked?Hit.ImpactPoint:AimPoint,false);
        if(Blocked&&IsValid(Mark)&&Hit.GetActor()==Mark&&Mark->GetController()&&!Mark->bLanded&&!Mark->bCruising&&
           (!Intercept||AVoyagerBastion::InPatrolZone(Mark)))
            UGameplayStatics::ApplyDamage(Mark,14.f,nullptr,this,nullptr);
        return;
    }

    // Positions are relative to the original intercept course, not the
    // pilot's changing aim. A damaged fighter peels away to its own flank.
    const auto* Pilot=Target->GetPlayerState<AVoyagerPlayerState>();
    const float Rank=Pilot?FMath::Clamp(Pilot->PirateKills/10.f,0.f,1.f):0.f;
    const double Phase=Age*(.42+.12*Rank)+WingSlot*2.09;
    const double Side=WingSlot==1?-1.:1.;
    const double Break=Hull<32.f?5400.:0.;
    const FVector Station=WingSlot==0?
        FVector(15800.+Break+3100.*FMath::Cos(Phase),5700.*FMath::Sin(Phase),1700.*FMath::Cos(Phase*1.6)):
        FVector(13000.+6400.*FMath::Cos(Phase),Side*(12100.+Break+3800.*FMath::Sin(Phase)),Side*(3000.+4400.*FMath::Cos(Phase)));
    const FVector Desired=Position+Formation.RotateVector(Station);
    const float D=FMath::Min(DeltaSeconds,.06f);
    const FVector Goal=((Desired-Start)*1.55+Target->GetVelocity()).GetClampedToMaxSize(25000.);
    PursuitVelocity=FMath::VInterpTo(PursuitVelocity,Goal,D,4.f);
    bool bContact=false;
    SetActorLocation(ConstrainFlightSegment(State->SystemSeed,Start,Start+PursuitVelocity*D,bContact,Intercept?3500.:160.),false);
    const FRotator Aim=(Position-GetActorLocation()).Rotation();
    SetActorRotation(FMath::RInterpTo(GetActorRotation(),Aim,D,4.f));
    Pose.Location=GetActorLocation();Pose.Rotation=GetActorRotation();
    VisualRoot->SetRelativeRotation(FRotator(0,0,FMath::Sin(Phase)*19.));
    if(FireTime>0)return;
    FireTime=.15f;
    constexpr float Charge=.8f;
    const FVector Muzzle=GetActorLocation();
    const FVector Lead=Position+Target->GetVelocity()*Charge;
    if(FVector::DistSquared(Muzzle,Position)>FMath::Square(35000.)||
       FVector::DistSquared(Muzzle,Lead)>FMath::Square(35000.)||
       FVector::DotProduct((Lead-Muzzle).GetSafeNormal(),GetActorForwardVector())<.65)return;
    FHitResult Sight;
    if(GetWorld()->LineTraceSingleByChannel(Sight,Muzzle,Position,ECC_Visibility,Query)&&Sight.GetActor()!=Target)return;
    AimPoint=Lead+(Lead-Muzzle).GetSafeNormal()*900.;
    if(GetWorld()->LineTraceSingleByChannel(Sight,Muzzle,AimPoint,ECC_Visibility,Query)&&Sight.GetActor()!=Target)return;
    FireTime=3.65f-.75f*Rank;
    WarningTime=Charge;
    AttackTarget=Target;
    PursuitVelocity=FVector::ZeroVector;
    ForceNetUpdate();
    BeamEffect(AimPoint,true);
}

void AVoyagerPirate::BeamEffect_Implementation(FVector End,bool bWarning)
{
    if(GetNetMode()==NM_DedicatedServer)return;
    SetBeam(Beam,GetActorLocation(),End,bWarning?.055f:.12f);
    EffectRemaining=bWarning?.8f:.15f;
    if(!bWarning)if(auto Sound=LoadObject<USoundBase>(nullptr,TEXT("/Game/Audio/S_Gun.S_Gun")))UGameplayStatics::PlaySoundAtLocation(this,Sound,GetActorLocation(),.2f,.7f);
}

float AVoyagerPirate::TakeDamage(float Damage,const FDamageEvent& Event,AController* DamageInstigator,AActor* Causer)
{
    if(!HasAuthority()||Hull<=0||Damage<=0||!FMath::IsFinite(Damage))return 0;
    Hull=FMath::Max(0.f,Hull-Damage);ForceNetUpdate();
    if(Hull<=0)
    {
        if(DamageInstigator)if(auto PS=DamageInstigator->GetPlayerState<AVoyagerPlayerState>()){PS->AddMinerals(25);++PS->PirateKills;PS->ForceNetUpdate();}
        DeathEffect();SetActorEnableCollision(false);SetLifeSpan(.2f);
        if(auto GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->SaveExpedition();
    }
    return Damage;
}

void AVoyagerPirate::DeathEffect_Implementation()
{
    SpawnBurst(this,GetActorLocation(),9.f,FLinearColor(1.f,.19f,.018f));VisualRoot->SetVisibility(false,true);
    if(Beam)Beam->SetVisibility(false);
    if(GetNetMode()!=NM_DedicatedServer)if(auto Sound=LoadObject<USoundBase>(nullptr,TEXT("/Game/Audio/S_Explosion.S_Explosion")))UGameplayStatics::PlaySoundAtLocation(this,Sound,GetActorLocation(),.65f,.8f);
}
