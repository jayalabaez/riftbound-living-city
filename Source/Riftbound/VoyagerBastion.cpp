#include "VoyagerBastion.h"
#include "VoyagerGarrison.h"
#include "VoyagerRedoubt.h"
#include "VoyagerEosSites.h"
#include "Components/SkeletalMeshComponent.h"
#include "VoyagerBleed.h"
#include "VoyagerGameMode.h"
#include "VoyagerCharacter.h"
#include "VoyagerShip.h"
#include "VoyagerData.h"
#include "RiftCharacter.h"
#include "RiftVisual.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "Components/CapsuleComponent.h"
#include "Components/SphereComponent.h"
#include "Components/BoxComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Serialization/JsonSerializer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
    namespace Bastion=lc::bastion;
    struct FDefense
    {
        Bastion::Rules Tower,Guard;
        EosDefense::FSpec Wing;
        int32 InterceptMin=0,InterceptMax=0,Perimeter=0;
        int32 Sight=0,Approach=0,Boost=0,Descent=0,Strafe=0;
        FVector Pads[3]{};
        bool Ready=false;
        bool Read()
        {
            FString Text;
            TSharedPtr<FJsonObject> Json;
            if(!FFileHelper::LoadFileToString(Text,*(FPaths::ProjectContentDir()/TEXT("CityData/ember_bastion.json")))||
                !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)||!Json)return false;
            const auto ReadClass=[&](const TCHAR* Key,Bastion::Rules& R)
            {
                const TSharedPtr<FJsonObject>* Row=nullptr;
                return Json->TryGetObjectField(Key,Row)&&(*Row)->TryGetNumberField(TEXT("hp"),R.hp)&&
                    (*Row)->TryGetNumberField(TEXT("damage"),R.damage)&&(*Row)->TryGetNumberField(TEXT("range_cm"),R.range_cm)&&
                    (*Row)->TryGetNumberField(TEXT("charge_ticks"),R.charge_ticks)&&(*Row)->TryGetNumberField(TEXT("cooldown_ticks"),R.cooldown_ticks)&&
                    (*Row)->TryGetNumberField(TEXT("reward"),R.reward)&&(*Row)->TryGetNumberField(TEXT("patrol_cm_s"),R.patrol_cm_s)&&
                    (*Row)->TryGetNumberField(TEXT("memory_ticks"),R.memory_ticks)&&Bastion::valid(R);
            };
            const TArray<TSharedPtr<FJsonValue>>* Rows=nullptr;
            if(!ReadClass(TEXT("fighter"),Wing.Fighter)||!ReadClass(TEXT("hunter"),Wing.Hunter)||
                !Json->TryGetNumberField(TEXT("boarding_ticks"),Wing.Climb)||Wing.Climb<5||Wing.Climb>100||
                !Json->TryGetNumberField(TEXT("flight_cm_s"),Wing.Flight)||Wing.Flight<2000||Wing.Flight>40000||
                !Json->TryGetNumberField(TEXT("radar_cm"),Wing.Radar)||Wing.Radar<50000||Wing.Radar>165000||
                !Json->TryGetNumberField(TEXT("fort_radar_cm"),Wing.Polar)||Wing.Polar<25000||Wing.Polar>85000||
                !Json->TryGetNumberField(TEXT("ground_radar_cm"),Wing.Ground)||Wing.Ground<14000||Wing.Ground>90000)return false;
            if(!ReadClass(TEXT("tower"),Tower)||!ReadClass(TEXT("guard"),Guard)||
                !Json->TryGetNumberField(TEXT("guard_sight_cm"),Sight)||Sight<Guard.range_cm||Sight>16000||
                !Json->TryGetNumberField(TEXT("intercept_floor_cm"),InterceptMin)||InterceptMin<6000||InterceptMin>100000||
                !Json->TryGetNumberField(TEXT("intercept_ceiling_cm"),InterceptMax)||InterceptMax<=InterceptMin||InterceptMax>600000||
                !Json->TryGetNumberField(TEXT("intercept_perimeter_cm"),Perimeter)||Perimeter<260000||Perimeter>1000000||
                !Json->TryGetNumberField(TEXT("approach_speed_cm_s"),Approach)||Approach<6000||Approach>30000||
                !Json->TryGetNumberField(TEXT("boost_speed_cm_s"),Boost)||Boost<Approach||Boost>60000||
                !Json->TryGetNumberField(TEXT("descent_cm_s"),Descent)||Descent<2000||Descent>25000||
                !Json->TryGetNumberField(TEXT("strafe_cm_s"),Strafe)||Strafe<2000||Strafe>20000||
                Tower.range_cm>100000||!Json->TryGetArrayField(TEXT("tower_positions_cm"),Rows)||Rows->Num()!=3)return false;
            for(int32 I=0;I<3;++I)
            {
                const TArray<TSharedPtr<FJsonValue>>* XY=nullptr;
                if(!(*Rows)[I]->TryGetArray(XY)||XY->Num()!=2||!(*XY)[0]->TryGetNumber(Pads[I].X)||
                   !(*XY)[1]->TryGetNumber(Pads[I].Y)||Pads[I].ContainsNaN()||Pads[I].Size()<21000.||Pads[I].Size()>50000.)return false;
                for(int32 J=0;J<I;++J)if((Pads[I]-Pads[J]).SizeSquared()<FMath::Square(20000.))return false;
            }
            return true;
        }
    };

    const FDefense& Defense()
    {
        static const FDefense Data=[]()
        {
            FDefense D;
            D.Ready=D.Read();
            if(!D.Ready)UE_LOG(LogTemp,Error,TEXT("Ember Bastion disabled: invalid CityData/ember_bastion.json"));
            return D;
        }();
        return Data;
    }

    FVector Surface(const FVector& P)
    {
        return Voyager::SurfacePoint(Voyager::HomeSystem,Voyager::BastionPlanet,
            Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,P));
    }

    FVector Patrol(int32 Slot,int32 Index)
    {
        const double Angle=(Slot%2?0.:UE_PI)+.35+UE_PI*.25*(Index%8);
        return Surface(AVoyagerBastion::Site((Slot-3)/2)+FVector(FMath::Cos(Angle),FMath::Sin(Angle),0.)*(Slot%2?2510.:3370.));
    }

    void Solid(UPrimitiveComponent* C,bool Structure)
    {
        C->SetCollisionEnabled(Structure?ECollisionEnabled::QueryAndPhysics:ECollisionEnabled::QueryOnly);
        C->SetCollisionObjectType(Structure?ECC_WorldStatic:ECC_Pawn);
        C->SetCollisionResponseToAllChannels(ECR_Ignore);
        C->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
        C->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
        if(Structure)C->SetCollisionResponseToChannel(ECC_PhysicsBody,ECR_Block);
        C->SetGenerateOverlapEvents(false);
    }
}

const EosDefense::FSpec& EosDefense::Spec(){return Defense().Wing;}
bool EosDefense::Valid(){return Defense().Ready;}

FVector AVoyagerBastion::Center()
{
    return Voyager::SurfacePoint(Voyager::HomeSystem,Voyager::BastionPlanet,FVector::UpVector);
}

// A stationary pilot staging a slalom over the pole must be above the gun
// envelope, including the 27 m pivot height. Entering it mid-race is dangerous.
double AVoyagerBastion::RushClearanceCm()
{
    return Defense().Tower.range_cm+2700.+10000.;
}

FVector AVoyagerBastion::Site(int32 Index)
{
    return Surface(Center()+Defense().Pads[FMath::Clamp(Index,0,2)]);
}

// Smoothly ease out of travel speeds over the defended approach. Do
// not increase the thrust already allowed by the low-altitude envelope.
void AVoyagerBastion::ApproachLimits(double DistanceCm,bool Boost,float& Speed,float& Lift,float& Strafe)
{
    const auto& T=Defense();
    if(!T.Ready)return;
    const float Blend=float(FMath::SmoothStep(130000.,260000.,DistanceCm));
    const auto Limit=[Blend](float Normal,int32 Cap)
    {
        return FMath::Lerp(FMath::Min(Normal,float(Cap)),Normal,Blend*Blend);
    };
    Speed=Limit(Speed,Boost?T.Boost:T.Approach);
    Lift=Limit(Lift,Boost?T.Descent*2:T.Descent);
    Strafe=Limit(Strafe,T.Strafe);
}

bool AVoyagerBastion::InPatrolZone(const AVoyagerShip* Ship)
{
    if(!Ship||!Ship->GetController()||Ship->bLanded||Ship->bCruising||Ship->Hull<=0)return false;
    const auto* State=Ship->GetWorld()->GetGameState<AVoyagerState>();
    if(!State||State->bTransitioning||
       !Voyager::IsHostilePlanet(State->SystemSeed,Ship->NearestPlanetIndex()))return false;
    const auto& T=Defense();
    const double Alt=Ship->SurfaceAltitude();
    const FVector Over=Surface(Ship->GetActorLocation());
    return T.Ready&&Alt>=T.InterceptMin&&Alt<=T.InterceptMax&&
        FVector::DistSquared(Over,Center())>=FMath::Square(double(T.Perimeter));
}

bool AVoyagerBastion::Reserved(FVector Direction,double Padding)
{
    const FVector Local=(Direction-FVector::UpVector)*Voyager::PlanetRadius(Voyager::HomeSystem,Voyager::BastionPlanet);
    if((Local-FVector(15400,0,0)).SizeSquared()<FMath::Square(1900.+Padding)||
       (Local-FVector(17400,-8100,0)).SizeSquared()<FMath::Square(2100.+Padding))return true;
    if(Local.SizeSquared()>FMath::Square(FMath::Max(0.,119000.-Padding))&&VoyagerEosSites::Reserved(Direction,Padding))return true;
    for(const FVector& Offset:Defense().Pads)
        if((Local-Offset).SizeSquared()<FMath::Square(4900.+Padding))return true;
    return false;
}

// Sweep only nearby defenses so a terrain hit cannot mask an impact.
FVector AVoyagerBastion::StopAtTower(const AVoyagerShip* Ship,const FVector& Start,const FVector& End,bool& Contact,FVector& Normal,bool Roll)
{
    const FVector Delta=End-Start;
    if(Delta.IsNearlyZero())return End;
    const FVector Offset=Roll?FVector::ZeroVector:Ship->GetActorUpVector()*49.+Ship->GetActorForwardVector()*Ship->HullShift();
    const auto Hull=Roll?FCollisionShape::MakeSphere(1100.f):FCollisionShape::MakeBox(FVector(790.-Ship->HullShift(),470,155));
    float First=1.f;
    const double Limit=FMath::Square(6000.+Delta.Size());
    auto Sweep=[&](AActor* Object)
    {
        if(FVector::DistSquared(Start,Object->GetActorLocation())>Limit)return;
        TInlineComponentArray<UPrimitiveComponent*> Shapes(Object);
        for(auto* Part:Shapes)
        {
            if(!Part->IsQueryCollisionEnabled())continue;
            FHitResult Hit;
            if(!Part->SweepComponent(Hit,Start+Offset,End+Offset,Ship->GetActorQuat(),Hull,false)||Hit.Time>=First)continue;
            if(Hit.bStartPenetrating&&Delta.Dot(Hit.Normal)>=-.001)continue;
            First=Hit.Time;
            Normal=Hit.Normal;
            Contact=true;
        }
    };
    for(TActorIterator<AVoyagerBastion> It(Ship->GetWorld());It;++It)if(It->IsTower())Sweep(*It);
    for(TActorIterator<AVoyagerRedoubt> It(Ship->GetWorld());It;++It)Sweep(*It);
    for(TActorIterator<AVoyagerGarrison> It(Ship->GetWorld());It;++It)
        if(It->bShip&&It->Health>0&&!It->Flying())Sweep(*It);
    return First<1.f?Start+Delta*FMath::Max(0.,double(First)-2./Delta.Size()):End;
}

void AVoyagerGameMode::StreamBastion(float D)
{
    BastionCheck-=D;
    if(BastionCheck>0.f)return;
    BastionCheck=.25f;
    StreamPosts();
    const auto* State=GetGameState<AVoyagerState>();
    bool Nearby=false;
    if(State&&State->SystemSeed==Voyager::HomeSystem)
    {
        const FVector Pole=AVoyagerBastion::Center();
        for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
        {
            const auto* PC=It->Get();
            const APawn* Pawn=PC?PC->GetPawn():nullptr;
            if(Pawn&&FVector::DistSquared(Pawn->GetActorLocation(),Pole)<FMath::Square(Defenders[0].IsValid()?320000.:260000.))
            {Nearby=true;break;}
        }
    }
    for(int32 I=0;I<UE_ARRAY_COUNT(Defenders);++I)
    {
        if(!Nearby)
        {
            // Finish a short, attributed wound before releasing a remote guard.
            // System transitions still discard all temporary encounters.
            if(State&&State->SystemSeed==Voyager::HomeSystem&&!State->bTransitioning&&
                Defenders[I].IsValid()&&Defenders[I]->FindComponentByClass<UVoyagerBleed>())continue;
            if(Defenders[I].IsValid())Defenders[I]->Destroy();
            Defenders[I].Reset();
            continue;
        }
        if(Defenders[I].IsValid()||(I>=3&&(State->BastionMask&(1<<I)))||!Defense().Ready)continue;
        const FVector Spot=I<3?AVoyagerBastion::Site(I):Patrol(I,0);
        const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,Spot);
        const FTransform At(Voyager::TangentRotation(Up,Spot-AVoyagerBastion::Center()),Spot);
        auto* Unit=GetWorld()->SpawnActorDeferred<AVoyagerBastion>(AVoyagerBastion::StaticClass(),At,nullptr,nullptr,ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
        if(!Unit)continue;
        Unit->Slot=uint8(I);
        Unit->FinishSpawning(At);
        Defenders[I]=Unit;
    }
}

AVoyagerBastion::AVoyagerBastion()
{
    PrimaryActorTick.bCanEverTick=true;
    bReplicates=true;
    SetReplicateMovement(false);
    SetNetCullDistanceSquared(340000.f*340000.f);
    SetNetUpdateFrequency(15);
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Foundation")));
    Core=CreateDefaultSubobject<UCapsuleComponent>(TEXT("Core"));
    Core->SetupAttachment(GetRootComponent());
    Turret=CreateDefaultSubobject<USphereComponent>(TEXT("TurretHit"));
    Turret->SetupAttachment(GetRootComponent());
    Core->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Turret->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}

void AVoyagerBastion::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps)const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AVoyagerBastion,Slot);
    DOREPLIFETIME(AVoyagerBastion,Post);
    DOREPLIFETIME(AVoyagerBastion,Health);DOREPLIFETIME(AVoyagerBastion,Trauma);DOREPLIFETIME(AVoyagerBastion,Tactics);
    DOREPLIFETIME(AVoyagerBastion,MaxHealth);
    DOREPLIFETIME(AVoyagerBastion,Locked);
    DOREPLIFETIME(AVoyagerBastion,ShotPoint);
    DOREPLIFETIME(AVoyagerBastion,bMoving);
    DOREPLIFETIME(AVoyagerBastion,Ground);
    DOREPLIFETIME(AVoyagerBastion,Heading);
}

void AVoyagerBastion::BeginPlay()
{
    Super::BeginPlay();
    // Large world origins exceed ordinary network spawn compression.
    if(!HasAuthority())
    {
        const FVector At=Slot<3?Site(Slot):Ground;
        SetActorLocationAndRotation(At,Voyager::TangentRotation(Voyager::SurfaceNormal(Voyager::HomeSystem,
            Voyager::BastionPlanet,At),FRotator(0,Heading,0).Vector()));
    }
    if(HasAuthority())
    {
        const auto* State=GetWorld()->GetGameState<AVoyagerState>();
        Combat=Bastion::spawn(IsTower()?Defense().Tower:Defense().Guard);
        MaxHealth=Combat.hp;
        if(Slot<9&&State&&(State->BastionMask&(1<<Slot)))Combat={};
        Combat.cooldown_left=Slot<9?Slot*9:Slot==12?Post%10:12;
        Health=Combat.hp;
        Ground=GetActorLocation();
        Heading=GetActorRotation().Yaw;
        Waypoint=1;
    }
    Core->SetCapsuleSize(IsTower()?350.f:40.f,IsTower()?1390.f:92.f);
    Core->SetRelativeLocation(FVector(0,0,IsTower()?1390.:92.));
    Solid(Core,IsTower());
    if(IsTower())
    {
        Turret->SetSphereRadius(522.f);
        Turret->SetRelativeLocation(FVector(0,0,2700));
        Solid(Turret,true);
        Cover();
    }
    if(GetNetMode()!=NM_DedicatedServer)
    {
        Visuals.Build(this,IsTower(),Slot);
        Beam=RiftVisual::Mesh(this,GetRootComponent(),TEXT("Pulse"),TEXT("Cylinder"),FVector::ZeroVector,
            FVector(.01),FLinearColor(1.f,.046f,.012f),true);
        Beam->SetVisibility(false);
    }
    OnRep_Health();
}

void AVoyagerBastion::OnRep_Health()
{
    if(Health>0)return;
    Core->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Turret->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    if(Beam)Beam->SetVisibility(false);
    if(GetNetMode()!=NM_DedicatedServer)Visuals.Present(0.f,true,false,false,FVector::ZeroVector);
    SetActorTickEnabled(!IsTower()&&Trauma.Active()&&GetNetMode()!=NM_DedicatedServer&&
        !FindComponentByTag(USkeletalMeshComponent::StaticClass(),TEXT("VoyagerRagdoll")));
}

FVector AVoyagerBastion::AimPoint()const{return GetActorLocation()+GetActorUpVector()*(IsTower()?2700.:Trauma.AimHeight()+5.);}
FVector AVoyagerBastion::Muzzle()const{return GetActorLocation()+GetActorUpVector()*(IsTower()?2700.:142.);}

double AVoyagerBastion::BlastDistance(const FVector& Point)const
{
    if(!IsTower())return FVector::Distance(Point,AimPoint());
    const double Head=FVector::Distance(Point,AimPoint())-522.;
    const double Body=FMath::PointDistToSegment(Point,GetActorLocation(),AimPoint())-350.;
    return FMath::Max(0.,FMath::Min(Head,Body));
}

void AVoyagerBastion::Cover()
{
    // Waist-high blast baffles alternate with tall panels. Gaps remain wide
    // enough to walk through on both sides of a destroyed gun.
    const auto Block=[this](FVector At,FVector Extent,FRotator R)
    {
        auto* Box=NewObject<UBoxComponent>(this);
        Box->SetupAttachment(GetRootComponent());
        Box->SetRelativeLocationAndRotation(At,R);
        Box->SetBoxExtent(Extent);
        Solid(Box,true);
        Box->RegisterComponent();
        AddInstanceComponent(Box);
    };
    Block(FVector(0,0,180),FVector(438,438,180),FRotator::ZeroRotator);
    if(Slot==12)return;
    for(int32 I=0;I<BarrierCount;++I)
    {
        const FRotator R=BarrierFacing(I);
        const double H=BarrierHeight(I);
        const FVector At=R.RotateVector(FVector(BarrierDistance(I),0,H*.5));
        Block(At,FVector(57,246,H*.5),R);
    }
}

bool AVoyagerBastion::FitToFly()const
{
    return Slot==11&&Health>0&&!Trauma.Responding()&&!Trauma.Suppressed(this)&&!FindComponentByClass<UVoyagerBleed>();
}

void AVoyagerBastion::LeaveStandby()
{
    if(!bOnDuty)return;
    bOnDuty=false;
    bMoving=false;
    if(Health<=0)return;
    const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,Ground);
    Ground=Voyager::SurfacePoint(Voyager::HomeSystem,Voyager::BastionPlanet,Up,2.);
    SetActorLocation(Ground);
    ForceNetUpdate();
}

void AVoyagerBastion::ToCockpit(FVector Feet,FVector Forward,bool Moving)
{
    if(!HasAuthority()||!FitToFly())return;
    bOnDuty=true;
    bMoving=Moving;
    Ground=Feet;
    const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,Ground);
    const FRotator R=Voyager::TangentRotation(Up,Forward);
    Heading=R.Yaw;
    Tactics.Stop();
    Combat.charge_left=0;
    Locked=nullptr;
    SetActorLocationAndRotation(Ground,R);
}

void AVoyagerBastion::Walk(Bastion::Move Move,APawn* Target)
{
    const FVector Up=GetActorUpVector();
    // Pilot stays close to the parked craft. The two vault lanes connect
    // the sleeping berths with the armory without crossing solid furniture.
    if(Slot>=9)
    {
        bMoving=false;
        if(Target)RestTicks=0;
        else if(InVault()&&Move==Bastion::Move::patrol)
        {
            if(RestTicks>0){--RestTicks;return;}
            const FVector Next=AVoyagerRedoubt::Station(Slot-9,Waypoint%2);
            const FVector To=Next-Ground;
            if(To.SizeSquared()<FMath::Square(14.))
            {
                RestTicks=Slot==9?88:132;
                ++Waypoint;
                Heading=Slot==9?-90.f:90.f;
                SetActorRotation(FRotator(0,Heading,0));
                return;
            }
            const FVector Try=Ground+To.GetClampedToMaxSize(Defense().Guard.patrol_cm_s*.032);
            const FVector Offset(0,0,92);
            FCollisionQueryParams Check(SCENE_QUERY_STAT(VaultWalk),false,this);
            if(GetWorld()->SweepTestByChannel(Ground+Offset,Try+Offset,FQuat::Identity,ECC_Visibility,FCollisionShape::MakeCapsule(35,80),Check))return;
            Ground=Try;
            bMoving=true;
        }
        if(Target||bMoving)
        {
            const FVector To=(Target?LastSeen:AVoyagerRedoubt::Station(Slot-9,Waypoint%2))-Ground;
            const FRotator R=Voyager::TangentRotation(Up,To);
            Heading=R.Yaw;
            SetActorLocationAndRotation(Ground,R);
        }
        return;
    }
    const FVector Goal=Move==Bastion::Move::patrol?Patrol(Slot,Waypoint):LastSeen;
    const FVector Dir=FVector::VectorPlaneProject(Goal-Ground,Up);
    const bool PatrolRoute=Move==Bastion::Move::patrol;
    if(PatrolRoute&&Dir.SizeSquared()<FMath::Square(85.))++Waypoint;
    bMoving=false;
    if(Move!=Bastion::Move::hold&&Dir.SizeSquared()>FMath::Square(55.))
    {
        const auto& Rules=Defense().Guard;
        const double StepSize=Rules.patrol_cm_s*.05*(PatrolRoute?1.:2.)*Trauma.GaitScale(this);
        const FVector Anchor=Site((Slot-3)/2);
        FCollisionQueryParams Q(SCENE_QUERY_STAT(BastionWalk),false,this);
        for(double Offset:{0.,60.,-60.,100.,-100.})
        {
            const FVector Try=Surface(Ground+Dir.GetSafeNormal().RotateAngleAxis(Offset,Up)*StepSize);
            if(FVector::DistSquared(Try,Anchor)>FMath::Square(15500.)||
                FVector::DistSquared(Try,Center())<FMath::Square(9000.))continue;
            FHitResult Hit;
            if(GetWorld()->SweepSingleByChannel(Hit,Ground+Up*81.,Try+Up*81.,FQuat::Identity,ECC_Visibility,FCollisionShape::MakeSphere(40),Q))continue;
            Ground=Try;
            bMoving=true;
            break;
        }
        if(!bMoving&&PatrolRoute)++Waypoint;
    }
    if(!Dir.IsNearlyZero()&&(Target||bMoving))Heading=Dir.Rotation().Yaw;
    SetActorLocationAndRotation(Ground,Voyager::TangentRotation(Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,Ground),FRotator(0,Heading,0).Vector()));
}

void AVoyagerBastion::Step()
{
    auto R=IsTower()?Defense().Tower:Defense().Guard;
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State||State->bTransitioning||State->SystemSeed!=Voyager::HomeSystem)return;
    if(Slot==11&&bOnDuty&&FitToFly())return;
    if(!IsTower()&&Trauma.Suppressed(this))Tactics.Stop();
    if(!IsTower()&&Trauma.Responding())
    {
        const FVector Before=Ground;
        Trauma.Respond(this,.05f);
        Ground=GetActorLocation();
        Heading=GetActorRotation().Yaw;
        bMoving=FVector::DistSquared(Ground,Before)>.25;
        return;
    }
    if(!IsTower()&&Trauma.Suppressed(this))
    {
        if(Combat.charge_left){Combat.charge_left=0;Locked=nullptr;ForceNetUpdate();}
        bMoving=false;return;
    }
    const int32 Now=FMath::FloorToInt((GetWorld()->GetTimeSeconds()-Debt)*20.);
    if(!IsTower())
    {
        const auto& P=VoyagerArsenal::Profile(VoyagerArsenal::Weapon(this));
        R.damage=P.npc_damage;
        R.range_cm=P.npc_range_cm;
        R.charge_ticks=P.charge_ticks;
        R.cooldown_ticks=P.cooldown_ticks;
        // Finish the return from cover before starting a new aim lock.
        if(Tactics.Moving()||!Tactics.Mag.can_fire(Now))
            Combat.cooldown_left=FMath::Max(Combat.cooldown_left,2);
    }
    const FVector Start=Muzzle();
    APawn* Target=nullptr;
    int32 TargetId=-1;
    const int32 Sight=IsTower()?R.range_cm:Defense().Sight;
    double Nearest=FMath::Square(double(Sight));
    FCollisionQueryParams Q(SCENE_QUERY_STAT(BastionSight),false,this);
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
    {
        const auto* PC=It->Get();
        if(!PC||!PC->PlayerState)continue;
        APawn* Pawn=PC->GetPawn();
        if(IsTower())
        {
            const auto* Ship=Cast<AVoyagerShip>(Pawn);
            if(!Ship||Ship->bLanded||Ship->bCruising||Ship->Hull<=0)continue;
        }
        else
        {
            const auto* Walker=Cast<AVoyagerCharacter>(Pawn);
            if(!Walker||Walker->Health<=0||FVector::DistSquared(Pawn->GetActorLocation(),Center())<FMath::Square(9000.))continue;
        }
        if(InVault()!=AVoyagerRedoubt::Inside(Pawn->GetActorLocation()))continue;
        const int32 Id=PC->PlayerState->GetPlayerId();
        const FVector Point=Pawn->GetActorLocation();
        const double Dist2=FVector::DistSquared(Point,Start);
        if(Dist2>Nearest||(Dist2==Nearest&&Target&&Id>=TargetId))continue;
        FHitResult Hit;
        if(!GetWorld()->LineTraceSingleByChannel(Hit,Start,Point,ECC_Visibility,Q)||Hit.GetActor()!=Pawn)continue;
        Target=Pawn;
        Nearest=Dist2;
        TargetId=Id;
    }
    if(Target)LastSeen=Target->GetActorLocation();
    const auto Decision=Bastion::step(Combat,R,IsTower(),TargetId,FMath::RoundToInt(FMath::Sqrt(Nearest)));
    if(!IsTower())
    {
        Tactics.bReady=Target||Combat.memory_left>0||Tactics.Moving()||Tactics.Mag.reloading(Now);
        if(Target)Tactics.Threat=Target->GetPawnViewLocation();
        if(Tactics.Travel(this,Now,.05f,1.65*R.patrol_cm_s*Trauma.GaitScale(this)))
        {
            Ground=GetActorLocation();
            Heading=GetActorRotation().Yaw;
            bMoving=Tactics.bStrafing;
            // Publish each new 20 Hz strafe sample, including its final
            // position. Keep idle and distant patrol traffic unchanged.
            if(bMoving&&GetNetMode()!=NM_Standalone)ForceNetUpdate();
        }
        else Walk(Decision.move,Target);
    }
    if(Decision.begin)
    {
        Locked=Target;
        ShotPoint=LastSeen;
        ForceNetUpdate();
    }
    if(Decision.fire&&Target&&Target==Locked&&!IsTower())
    {
        const auto& P=VoyagerArsenal::Profile(VoyagerArsenal::Weapon(this));
        if(Tactics.Mag.fire(P,Now))
        {
            FVector End;
            VoyagerArsenal::Fire(this,Target,Start,ShotPoint,End);
            Flash(End,false);
            if(IsValid(Target))Tactics.Reposition(this,Target,Slot,Now);
        }
    }
    else if(Decision.fire&&Target&&Target==Locked&&IsTower())
    {
        FHitResult Hit;
        const bool Blocked=GetWorld()->LineTraceSingleByChannel(Hit,Start,ShotPoint,ECC_Visibility,Q);
        const bool Connected=Blocked&&Hit.GetActor()==Target;
        Flash(Blocked?Hit.ImpactPoint:ShotPoint,false);
        if(Connected)UGameplayStatics::ApplyPointDamage(Target,float(R.damage),(ShotPoint-Start).GetSafeNormal(),Hit,nullptr,this,nullptr);
    }
    if(Combat.charge_left==0&&Locked)
    {
        Locked=nullptr;
        ForceNetUpdate();
    }
}

void AVoyagerBastion::Tick(float D)
{
    Super::Tick(D);
    if(Health<=0)
    {
        if(Trauma.Active())Trauma.Present(this);
        return;
    }
    if(HasAuthority())
    {
        Debt=FMath::Min(.25f,Debt+D);
        while(Debt>=.05f){Debt-=.05f;Step();}
    }
    else if(!IsTower())
    {
        const FVector Up=Voyager::SurfaceNormal(Voyager::HomeSystem,Voyager::BastionPlanet,Ground);
        const FRotator R=Voyager::TangentRotation(Up,FRotator(0,Heading,0).Vector());
        const float Blend=Tactics.bStrafing?36.f:18.f;
        SetActorLocationAndRotation(FMath::VInterpTo(GetActorLocation(),Ground,D,Blend),
            FMath::RInterpTo(GetActorRotation(),R,D,Tactics.bReady?27.f:14.f));
    }
    if(GetNetMode()==NM_DedicatedServer)return;
    Visuals.Present(D,false,bMoving,IsCharging(),ShotPoint);
    if(Trauma.Active())Trauma.Present(this);
    FlashLeft=FMath::Max(0.f,FlashLeft-D);
    if(FlashLeft<=0.f&&Beam)
    {
        if(IsCharging()&&IsTower())DrawBeam(ShotPoint,.055f);
        else if(Beam->IsVisible())Beam->SetVisibility(false);
    }
}

void AVoyagerBastion::OnRep_Trauma(){Trauma.Present(this);}
float AVoyagerBastion::TakeDamage(float Damage,const FDamageEvent& Event,AController* InstigatorController,AActor*)
{
    if(!HasAuthority()||!FMath::IsFinite(Damage)||Damage<.5f)return 0;
    auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State||State->bTransitioning||State->SystemSeed!=Voyager::HomeSystem)return 0;
    if(!IsTower())Damage=Trauma.Resolve(this,Damage,Health,Event);
    if(Health<=0||(Slot<9&&(State->BastionMask&(1<<Slot))))return 0;
    const auto Result=Bastion::hit(Combat,IsTower()?Defense().Tower:Defense().Guard,FMath::RoundToInt(FMath::Min(100000.f,Damage)));
    Health=Combat.hp;
    if(!IsTower())UVoyagerBleed::Record(this,Event,InstigatorController,float(Result.applied),float(Health),Trauma.Part);
    if(!IsTower()&&Trauma.Reacting())
    {
        Tactics.Stop();
        Combat.charge_left=0;
        Locked=nullptr;
        bMoving=false;
    }
    if(Result.killed)
    {
        Locked=nullptr;
        bMoving=false;
        if(Slot<9)State->BastionMask|=1<<Slot;
        else if(auto* GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())
            GM->EosLost(Post,IsTower()?Bastion::battery:Slot==9?Bastion::bunk_a:Slot==10?Bastion::bunk_b:Bastion::pilot);
        State->ForceNetUpdate();
        if(!VoyagerBleed::IsPulse(Event))Flash(AimPoint(),true);
        OnRep_Health();
        if(!IsTower())SetLifeSpan(15.f);
        auto* PS=InstigatorController?InstigatorController->GetPlayerState<AVoyagerPlayerState>():nullptr;
        if(PS)PS->AddMinerals(Result.reward);
        else if(auto* GM=GetWorld()->GetAuthGameMode<AVoyagerGameMode>())GM->SaveExpedition();
    }
    ForceNetUpdate();
    return float(Result.applied);
}

void AVoyagerBastion::DrawBeam(FVector End,float Radius)
{
    if(!Beam)return;
    const FVector A=Visuals.Muzzle(Muzzle()),Delta=End-A;
    Beam->SetWorldLocationAndRotation((A+End)*.5,FRotationMatrix::MakeFromZ(Delta.GetSafeNormal()).Rotator());
    Beam->SetWorldScale3D(FVector(Radius,Radius,FMath::Max(1.,Delta.Size())*.01));
    Beam->SetVisibility(true);
}

void AVoyagerBastion::Flash_Implementation(FVector End,bool Destruction)
{
    if(GetNetMode()==NM_DedicatedServer)return;
    if(!Destruction)
    {
        DrawBeam(End,IsTower()?.42f:.04f);
        FlashLeft=.14f;
    }
    if(IsTower()||!Destruction)
    {
        const FTransform At(FRotator::ZeroRotator,End);
        if(auto* FX=GetWorld()->SpawnActorDeferred<ARiftBurst>(ARiftBurst::StaticClass(),At))
        {
            FX->Color=FLinearColor(1.f,.18f,.028f);
            FX->Size=Destruction?14.f:IsTower()?1.4f:.3f;
            FX->FinishSpawning(At);
        }
    }
    const bool Blast=Destruction&&IsTower();
    if(auto* Sound=LoadObject<USoundBase>(nullptr,Blast?TEXT("/Game/Audio/S_Explosion.S_Explosion"):TEXT("/Game/Audio/S_Gun.S_Gun")))
    {
        const auto Weapon=VoyagerArsenal::Weapon(this);
        const float Pitch=IsTower()?.62f:Weapon==EVoyagerItem::Shotgun?.65f:
            Weapon==EVoyagerItem::Sniper?.76f:Weapon==EVoyagerItem::Pistol?1.23f:1.1f;
        UGameplayStatics::PlaySoundAtLocation(this,Sound,IsTower()?End:Muzzle(),IsTower()?.58f:.26f,Pitch);
    }
}
