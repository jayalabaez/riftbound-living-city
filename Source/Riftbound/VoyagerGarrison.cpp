#include "VoyagerGarrison.h"
#include "VoyagerBastion.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerRedoubt.h"
#include "VoyagerShip.h"
#include "RiftVisual.h"
#include "RiftCharacter.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Sound/SoundBase.h"

namespace EosFlight
{
    constexpr int32 System=Voyager::HomeSystem,Planet=Voyager::BastionPlanet;
    FVector Up(FVector P){return Voyager::SurfaceNormal(System,Planet,P);}
    FVector Ground(FVector P,double Lift){return Voyager::SurfacePoint(System,Planet,Up(P),Lift);}
    const lc::bastion::Rules& Profile(bool Ship)
    {
        const auto& T=EosDefense::Spec();
        return Ship?T.Fighter:T.Hunter;
    }
}

AVoyagerGarrison::AVoyagerGarrison()
{
    PrimaryActorTick.bCanEverTick=true;
    bReplicates=true;
    SetReplicateMovement(false);
    SetNetUpdateFrequency(16.f);
    SetNetCullDistanceSquared(240000.f*240000.f);
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Frame")));
    Hull=CreateDefaultSubobject<UBoxComponent>(TEXT("Armour"));
    Hull->SetupAttachment(GetRootComponent());
    Hull->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Hull->SetCollisionObjectType(ECC_WorldDynamic);
    Hull->SetCollisionResponseToAllChannels(ECR_Ignore);
    Hull->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
    Hull->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
    Hull->SetGenerateOverlapEvents(false);
}

void AVoyagerGarrison::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps)const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AVoyagerGarrison,bShip);
    DOREPLIFETIME(AVoyagerGarrison,Post);
    DOREPLIFETIME(AVoyagerGarrison,Health);
    DOREPLIFETIME(AVoyagerGarrison,MaxHealth);
    DOREPLIFETIME(AVoyagerGarrison,Position);
    DOREPLIFETIME(AVoyagerGarrison,Facing);
    DOREPLIFETIME(AVoyagerGarrison,bBoarding);
    DOREPLIFETIME(AVoyagerGarrison,bAirborne);
    DOREPLIFETIME(AVoyagerGarrison,Aim);
    DOREPLIFETIME(AVoyagerGarrison,Locked);
}

void AVoyagerGarrison::BeginPlay()
{
    Super::BeginPlay();
    if(HasAuthority())
    {
        Combat=lc::bastion::spawn(EosFlight::Profile(bShip));
        Health=MaxHealth=Combat.hp;
        Position=Home=GetActorLocation();
        Basis=GetActorQuat();
        Facing=GetActorRotation();
        LastSeen=Home;
    }
    else SetActorLocationAndRotation(Position,Facing);
    Hull->SetBoxExtent(bShip?FVector(452,158,111):FVector(93,93,70));
    if(bShip)
    {
        // Keep the exposed ladder at +150 clear of the swept wing root.
        auto* Wing=NewObject<UBoxComponent>(this,TEXT("WingSpar"));
        Wing->SetupAttachment(GetRootComponent());
        Wing->SetRelativeLocation({-222,0,20});
        Wing->SetBoxExtent({159,366,34});
        Wing->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Wing->SetCollisionObjectType(ECC_WorldDynamic);
        Wing->SetCollisionResponseToAllChannels(ECR_Ignore);
        Wing->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
        Wing->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
        Wing->SetGenerateOverlapEvents(false);
        AddInstanceComponent(Wing);
        Wing->RegisterComponent();
    }
    if(GetNetMode()!=NM_DedicatedServer)
    {
        Visuals.Build(this,bShip);
        Beam=RiftVisual::Mesh(this,GetRootComponent(),TEXT("Capacitor"),TEXT("Cylinder"),FVector::ZeroVector,
            FVector(.01),FLinearColor(1.f,.08f,.015f),true);
        Beam->SetVisibility(false);
    }
}

void AVoyagerGarrison::Link(AVoyagerBastion* Pilot)
{
    if(!Crewman.IsValid()&&Pilot&&Pilot->Post==Post)Crewman=Pilot;
}

void AVoyagerGarrison::BeginSortie(bool Alert)
{
    namespace B=lc::bastion;
    auto* Pilot=Crewman.Get();
    if(!Pilot)return;
    const auto& T=EosDefense::Spec();
    const FVector Step=EosFlight::Ground(Home+Basis.RotateVector({150,-235,0}),2.);
    const FVector At=Pilot->GetActorLocation();
    const FVector To=Step-At;
    const auto Mode=B::dispatch(Crew,Health>0,Pilot->Health>0,Pilot->FitToFly(),Alert,
        To.SizeSquared()<FMath::Square(25.)||bBoarding,T.Fighter.memory_ticks,T.Climb);
    const bool Previous=bBoarding;
    bBoarding=Mode==B::Dispatch::boarding;
    if(Previous!=bBoarding)ForceNetUpdate();
    if(Mode==B::Dispatch::flying)
    {
        // Replace the exposed soldier with the seated mesh in the same
        // simulation step. No death, loot drop or second target on boarding.
        Pilot->Destroy();
        Crewman.Reset();
        bAirborne=true;
        Launch=0;
        Combat.memory_left=Crew.memory;
        ForceNetUpdate();
        return;
    }
    if(bBoarding)
    {
        const double Fraction=double(Crew.climb)/T.Climb;
        const FVector Seat=Home+Basis.RotateVector({150,-28,-65});
        const FVector Feet=FMath::Lerp(Step,Seat,FMath::SmoothStep(.28,1.,Fraction));
        Pilot->ToCockpit(Feet,Basis.GetAxisY(),false);
    }
    else if(Mode==B::Dispatch::running)
    {
        const FVector Try=EosFlight::Ground(At+To.GetClampedToMaxSize(T.Fighter.patrol_cm_s*.05),2.);
        const FVector Head=Basis.GetAxisZ()*89.;
        FCollisionQueryParams Q(SCENE_QUERY_STAT(PilotBoard),false,Pilot);
        const bool Clear=!GetWorld()->SweepTestByChannel(At+Head,Try+Head,Basis,ECC_Visibility,
            FCollisionShape::MakeCapsule(32,78),Q);
        Pilot->ToCockpit(Clear?Try:At,To,Clear);
    }
    else Pilot->LeaveStandby();
}

void AVoyagerGarrison::MoveUnit(FVector Destination,FVector LookAt)
{
    const auto& T=EosDefense::Spec();
    const double Speed=bShip?T.Flight:T.Hunter.patrol_cm_s;
    const FVector Goal=((Destination-Position)*(bShip?1.12:1.9)).GetClampedToMaxSize(Speed);
    Velocity=FMath::VInterpTo(Velocity,Goal,.05f,bShip?2.4f:5.f);
    FVector Next=Position+Velocity*.05;
    const FVector Axis=EosFlight::Up(Next);
    const double Clearance=bShip?FMath::Min(5100.,180.+FMath::Square(double(Launch))*4.):370.;
    const double Raise=(EosFlight::Ground(Next,Clearance)-Next).Dot(Axis);
    if(Raise>0.)Next+=Axis*Raise;
    // A swept hull steps over cover and towers. An obstacle can break
    // contact, and neither a trajectory nor a hit goes through it.
    FCollisionQueryParams Q(SCENE_QUERY_STAT(HunterPath),false,this);
    const FCollisionShape Body=bShip?FCollisionShape::MakeBox(FVector(460,305,118)):FCollisionShape::MakeSphere(100.f);
    FHitResult Obstacle;
    if(GetWorld()->SweepSingleByChannel(Obstacle,Position,Next,GetActorQuat(),ECC_Visibility,Body,Q))
    {
        Next=Position+Axis*(bShip?310.:68.);
        Velocity=Axis*(bShip?4500.:950.);
        // A sloped apron can touch a wing during spool-up. Permit only
        // outward depenetration, never a step through a roof or another ship.
        if(GetWorld()->SweepSingleByChannel(Obstacle,Position,Next,GetActorQuat(),ECC_Visibility,Body,Q)&&
           !(Obstacle.bStartPenetrating&&Obstacle.Normal.Dot(Axis)>.3&&
             !GetWorld()->OverlapBlockingTestByChannel(Next,GetActorQuat(),ECC_Visibility,Body,Q)))
            Next=Position;
    }
    const FVector To=LookAt-Next;
    FQuat Orientation=GetActorQuat();
    if(To.SizeSquared()>1.&&(!bShip||Launch>=13))
    {
        const FVector Dir=FVector::VectorPlaneProject(To,Axis).GetSafeNormal(UE_SMALL_NUMBER,Basis.GetAxisX());
        const FVector Nose=Dir+Axis*FMath::Clamp(To.GetSafeNormal().Dot(Axis),-.62,.62);
        Orientation=FQuat::Slerp(Orientation,FRotationMatrix::MakeFromXZ(Nose,Axis).ToQuat(),bShip?.19:.32).GetNormalized();
    }
    Position=Next;
    Facing=Orientation.Rotator();
    SetActorLocationAndRotation(Position,Facing);
}

void AVoyagerGarrison::Step()
{
    namespace B=lc::bastion;
    const auto& T=EosDefense::Spec();
    const auto& R=EosFlight::Profile(bShip);
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State||State->bTransitioning||State->SystemSeed!=Voyager::HomeSystem||!Health)return;
    ++Steps;
    if(bShip&&!bAirborne&&(!Crewman.IsValid()||Crewman->Health<=0))
    {
        if(bBoarding){bBoarding=false;ForceNetUpdate();}
        return;
    }
    // A parked patrol scans at 5 Hz. Close pursuit and gun locks run at
    // the same fixed 20 Hz as the existing infantry and batteries.
    if(bShip&&!bAirborne&&Crew.phase==B::Dispatch::waiting&&Steps%4)return;
    const FVector Axis=EosFlight::Up(Position);
    const FVector Eye=bShip&&!bAirborne?Crewman->GetActorLocation()+Axis*155.:Position;
    APawn* Target=nullptr;
    FCollisionQueryParams Q(SCENE_QUERY_STAT(GarrisonEyes),false,this);
    if(Crewman.IsValid())Q.AddIgnoredActor(Crewman.Get());
    int32 Id=-1;
    double Best=DBL_MAX;
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
    {
        const auto* PC=It->Get();
        APawn* Pawn=PC?PC->GetPawn():nullptr;
        if(!Pawn||!PC->PlayerState)continue;
        const auto* Ship=Cast<AVoyagerShip>(Pawn);
        const auto* Walker=Cast<AVoyagerCharacter>(Pawn);
        if(Ship?(Ship->Hull<=0||Ship->bLanded||Ship->bCruising):(!Walker||Walker->Health<=0))continue;
        const FVector Point=Pawn->GetActorLocation();
        const double D=FVector::DistSquared(Point,Eye);
        const int32 Candidate=PC->PlayerState->GetPlayerId();
        const double Range=Post==0?(Ship?T.Polar:T.Ground):(bShip?T.Radar:Ship?T.Ground:T.Radar);
        if(D>Best||D>FMath::Square(Range)||(D==Best&&Candidate>=Id))continue;
        if(AVoyagerRedoubt::Inside(Point)||(Walker&&FVector::DistSquared(Point,AVoyagerBastion::Center())<FMath::Square(9000.)))continue;
        FHitResult Hit;
        if(!GetWorld()->LineTraceSingleByChannel(Hit,Eye,Point,ECC_Visibility,Q)||Hit.GetActor()!=Pawn)continue;
        Target=Pawn;Best=D;Id=Candidate;
    }
    if(Target)LastSeen=Target->GetActorLocation();
    if(bShip&&!bAirborne)
    {
        BeginSortie(Target!=nullptr);
        return;
    }
    if(bShip&&Launch<39)
    {
        ++Launch;
        MoveUnit(Home+Basis.GetAxisZ()*5900.,LastSeen);
        return;
    }
    // The forward guns must line up on a strafing pass. A target
    // underneath the departing craft can be tracked but cannot be hit.
    if(bShip&&Target&&!Locked)
    {
        const FVector To=LastSeen-Position;
        if(To.GetSafeNormal().Dot(GetActorForwardVector())<.82||
            FVector::VectorPlaneProject(To,Axis).SizeSquared()<FMath::Square(5200.))
            Combat.cooldown_left=FMath::Max(2,Combat.cooldown_left);
    }
    const auto Decision=B::step(Combat,R,false,Id,Target?FMath::RoundToInt(FMath::Sqrt(Best)):0);
    if(Decision.begin)
    {
        Aim=LastSeen;
        Locked=Target;
        Velocity=FVector::ZeroVector;
        ForceNetUpdate();
    }
    if(Decision.fire&&Target&&Target==Locked)
    {
        FHitResult Hit;
        const bool Blocked=GetWorld()->LineTraceSingleByChannel(Hit,Position,Aim,ECC_Visibility,Q);
        Flash(Blocked?Hit.ImpactPoint:Aim,false);
        ++Shots;
        if(Blocked&&Hit.GetActor()==Target&&
            UGameplayStatics::ApplyPointDamage(Target,R.damage,(Aim-Position).GetSafeNormal(),Hit,nullptr,this,nullptr)>0.f)
            ++Hits;
    }
    if(Combat.charge_left==0&&Locked){Locked=nullptr;ForceNetUpdate();}
    if(Locked)return;
    const bool Searching=Target||Combat.memory_left>0;
    const FVector Around=Searching?LastSeen:Home;
    const double Radius=Searching?(bShip?12900.:2760.):(bShip?9600.:2110.);
    const double Phase=Steps*(bShip?.023:.016)+Post%13;
    const FVector Offset=Basis.RotateVector({FMath::Cos(Phase)*Radius,FMath::Sin(Phase)*Radius,0});
    const FVector Destination=Around+Offset+Axis*(bShip?6700.:Searching?530.:50.);
    MoveUnit(Destination,Searching?LastSeen:Destination);
}

void AVoyagerGarrison::Tick(float Dt)
{
    Super::Tick(Dt);
    if(HasAuthority()&&Health>0)
    {
        Debt=FMath::Min(.25f,Debt+Dt);
        while(Debt>=.05f){Debt-=.05f;Step();}
    }
    if(GetNetMode()==NM_DedicatedServer)return;
    if(!HasAuthority())
    {
        if(!Health&&GetActorEnableCollision())SetActorEnableCollision(false);
        SetActorLocationAndRotation(FMath::VInterpTo(GetActorLocation(),Position,Dt,21.f),
            FMath::RInterpTo(GetActorRotation(),Facing,Dt,16.f));
    }
    Visuals.Present(Dt,bAirborne,bBoarding,Locked!=nullptr,!Health,Aim);
    FlashLeft=FMath::Max(0.f,FlashLeft-Dt);
    if(Beam&&FlashLeft<=0)
    {
        if(Locked)DrawBeam(Aim,.016f);
        else if(Beam->IsVisible())Beam->SetVisibility(false);
    }
}

void AVoyagerGarrison::DrawBeam(const FVector& End,float Size)
{
    const FVector Start=Visuals.Muzzle(GetActorLocation());
    const FVector Delta=End-Start;
    const FVector Direction=Delta.GetSafeNormal();
    double Length=Delta.Size();
    // Clip the local presentation at the eye. The server still resolves
    // the complete ray and other players see the impact on the target.
    if(auto* Camera=UGameplayStatics::GetPlayerCameraManager(this,0))
    {
        const FVector Eye=Camera->GetCameraLocation()-Start;
        const double Along=Eye.Dot(Direction);
        if(Along>0.&&(Eye-Direction*Along).SizeSquared()<FMath::Square(160.))
            Length=FMath::Min(Length,Along-155.);
    }
    if(Length<1.){Beam->SetVisibility(false);return;}
    Beam->SetWorldLocationAndRotation(Start+Direction*Length*.5,FRotationMatrix::MakeFromZ(Direction).Rotator());
    Beam->SetWorldScale3D({Size,Size,Length*.01});
    Beam->SetVisibility(true);
}

void AVoyagerGarrison::Flash_Implementation(FVector End,bool Destroyed)
{
    if(GetNetMode()==NM_DedicatedServer)return;
    if(!Destroyed&&Beam){DrawBeam(End,.063f);FlashLeft=.14f;}
    if(auto* FX=GetWorld()->SpawnActorDeferred<ARiftBurst>(ARiftBurst::StaticClass(),FTransform(End)))
    {
        FX->Color=FLinearColor(1.f,.18f,.04f);
        FX->Size=Destroyed?(bShip?8.f:2.8f):.45f;
        FX->FinishSpawning(FTransform(End));
    }
    if(auto* S=LoadObject<USoundBase>(nullptr,Destroyed?TEXT("/Game/Audio/S_Explosion.S_Explosion"):TEXT("/Game/Audio/S_Gun.S_Gun")))
        UGameplayStatics::PlaySoundAtLocation(this,S,GetActorLocation(),Destroyed?.5f:.24f,bShip?.77f:1.23f);
}

float AVoyagerGarrison::TakeDamage(float Amount,const FDamageEvent&,AController* From,AActor*)
{
    if(!HasAuthority()||Health<=0||Amount<.5f||!FMath::IsFinite(Amount))return 0;
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State||State->bTransitioning||State->SystemSeed!=Voyager::HomeSystem)return 0;
    const auto Hit=lc::bastion::hit(Combat,EosFlight::Profile(bShip),FMath::RoundToInt(FMath::Min(Amount,100000.f)));
    Health=Combat.hp;
    if(Hit.killed)
    {
        if(auto* GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())
            GM->EosLost(Post,bShip?lc::bastion::fighter:lc::bastion::hunter,bAirborne);
        if(Crewman.IsValid())Crewman->LeaveStandby();
        bAirborne=bBoarding=false;
        Locked=nullptr;
        SetActorEnableCollision(false);
        Flash(Position,true);
        Position=EosFlight::Ground(Position,bShip?180.:85.);
        Facing=Voyager::TangentRotation(EosFlight::Up(Position),GetActorForwardVector());
        SetActorLocationAndRotation(Position,Facing);
        SetLifeSpan(10.f);
        if(auto* PS=From?From->GetPlayerState<AVoyagerPlayerState>():nullptr)PS->AddMinerals(Hit.reward);
        else if(auto* GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->SaveExpedition();
    }
    ForceNetUpdate();
    return float(Hit.applied);
}
