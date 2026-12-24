#include "VoyagerMissileRack.h"
#include "VoyagerShip.h"
#include "VoyagerBastion.h"
#include "VoyagerGarrison.h"
#include "VoyagerAerobatics.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerGear.h"
#include "VoyagerLaw.h"
#include "RiftCharacter.h"
#include "RiftVisual.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/DamageType.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Sound/SoundBase.h"

namespace
{
    FVector SeekerAim(const AActor* Contact)
    {
        if(const auto* Unit=Cast<AVoyagerBastion>(Contact))return Unit->AimPoint();
        return Contact->GetActorLocation();
    }

    bool HostileContact(const AActor* Contact,const AController* Pilot)
    {
        if(!IsValid(Contact)||!Pilot)return false;
        if(const auto* Unit=Cast<AVoyagerBastion>(Contact))return Unit->IsTower()&&Unit->Health>0;
        if(const auto* Vehicle=Cast<AVoyagerGarrison>(Contact))return Vehicle->Health>0;
        if(const auto* Raider=Cast<AVoyagerPirate>(Contact))return Raider->Hull>0;
        if(const auto* Patrol=Cast<AVoyagerPatrolShip>(Contact))
            return Patrol->Hull>0&&!Patrol->bSearching&&Patrol->TargetController()==Pilot;
        return false;
    }
}

bool AVoyagerShip::InDogfight() const
{
    return IsInterceptor()&&Missiles->InRange();
}

UVoyagerMissileRack::UVoyagerMissileRack()
{
    PrimaryComponentTick.bCanEverTick=false;
    SetIsReplicatedByDefault(true);
}

void UVoyagerMissileRack::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME_CONDITION(UVoyagerMissileRack,Track,COND_OwnerOnly);
    DOREPLIFETIME_CONDITION(UVoyagerMissileRack,Threat,COND_OwnerOnly);
}

float UVoyagerMissileRack::ReadyIn() const
{
    const auto* State=GetWorld()->GetGameState();
    const double Now=State?State->GetServerWorldTimeSeconds():GetWorld()->GetTimeSeconds();
    return FMath::Max(0.f,float(Track.ReadyAt-Now));
}

bool UVoyagerMissileRack::Armed(const AVoyagerShip& Ship) const
{
    return Ship.IsInterceptor()&&Ship.CanAct()&&!Ship.bLanded&&!Ship.bCruising&&
        !Ship.bCrewDeck&&!Ship.ManeuverKind()&&ReadyIn()<=0;
}

void UVoyagerMissileRack::ClearTrack()
{
    Track.Contact=nullptr;
    Track.Strength=0;
    Tracking=0;
}

bool UVoyagerMissileRack::Visible(const AVoyagerShip& Ship,AActor* Contact,bool Retain,double& Alignment) const
{
    if(!HostileContact(Contact,Ship.GetController()))return false;
    const auto& T=VoyagerGear::Settings().Seeker;
    const FVector Origin=Ship.GetActorLocation(),Offset=SeekerAim(Contact)-Origin;
    const double Squared=Offset.SizeSquared();
    if(Squared>FMath::Square(T.Range)||Squared<FMath::Square(T.MinRange))return false;
    Alignment=Ship.GetActorForwardVector().Dot(Offset.GetSafeNormal());
    if(Alignment<FMath::Cos(FMath::DegreesToRadians(Retain?T.RetainCone:T.Cone)))return false;
    FHitResult Hit;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerLock),false,&Ship);
    return GetWorld()->LineTraceSingleByChannel(Hit,Origin,SeekerAim(Contact),ECC_Visibility,Query)
        &&Hit.GetActor()==Contact;
}

void UVoyagerMissileRack::Update(AVoyagerShip& Ship,float Delta)
{
    if(Ship.HasAuthority())
    {
        if(Pilot.Get()!=Ship.GetController()||Epoch!=Ship.GetFlightEpoch()||!Ship.GetController()||
           Ship.bLanded||Ship.bCruising||Ship.Hull<=0)
        {
            ClearTrack();
            Track.bCloseCombat=false;
            Sample=0;
            Epoch=Ship.GetFlightEpoch();
            Pilot=Ship.GetController();
            return;
        }
        const bool Enabled=Armed(Ship);
        if(!Enabled)ClearTrack();
        Sample+=Delta;
        if(Sample>=.05f)
        {
            // Retain the original contact until it leaves the wider tracking
            // cone. Crossing ships cannot inherit each other's lock progress.
            const float Step=FMath::Min(Sample,.1f);
            Sample=0;
            AActor* Best=Target();
            double Score=-1.;
            if(!Visible(Ship,Best,true,Score)){Best=nullptr;Score=-1.;}
            const bool Acquire=Enabled&&!Best;
            auto Consider=[&](AActor* Candidate)
            {
                double Dot=0;
                if(Visible(Ship,Candidate,false,Dot)&&Dot>Score){Best=Candidate;Score=Dot;}
            };
            bool Close=false;
            const double Radius=Track.bCloseCombat?300000.:220000.;
            for(TActorIterator<AVoyagerPirate> It(GetWorld());It;++It)
            {
                if(It->Hull<=0)continue;
                Close|=FVector::DistSquared(It->GetActorLocation(),Ship.GetActorLocation())<Radius*Radius;
                if(Acquire)Consider(*It);
            }
            Track.bCloseCombat=Close&&Ship.SurfaceAltitude()>=Voyager::AtmosphereHeight;
            if(Acquire)for(TActorIterator<AVoyagerPatrolShip> It(GetWorld());It;++It)Consider(*It);
            if(Acquire)for(TActorIterator<AVoyagerBastion> It(GetWorld());It;++It)Consider(*It);
            if(Acquire)for(TActorIterator<AVoyagerGarrison> It(GetWorld());It;++It)Consider(*It);
            if(!Best||Best!=Track.Contact)
            {
                ClearTrack();
                Track.Contact=Best;
            }
            else
            {
                const float Required=VoyagerGear::Settings().Seeker.LockSeconds;
                Tracking=FMath::Min(Required,Tracking+Step);
                Track.Strength=Tracking>=Required?255:FMath::Min(254,FMath::FloorToInt(255.f*Tracking/Required));
            }
        }
    }
    if(!Ship.IsLocallyControlled())return;
    const bool Locked=LockFraction()>=1;
    if(Locked&&!bWasLocked)
        if(auto* Sound=LoadObject<USoundBase>(nullptr,TEXT("/Game/Audio/S_Hit.S_Hit")))
            UGameplayStatics::PlaySound2D(this,Sound,.24f,1.85f);
    bWasLocked=Locked;
}

void UVoyagerMissileRack::Fire()
{
    auto* Ship=Cast<AVoyagerShip>(GetOwner());
    if(!Ship||!Ship->IsLocallyControlled()||Ship->WalkingDeck()||Ship->Deck.bFreeLook||
       !Armed(*Ship)||LockFraction()<1||GetWorld()->GetTimeSeconds()<NextRequest)return;
    NextRequest=GetWorld()->GetTimeSeconds()+.2;
    ServerFire(Target());
}

void UVoyagerMissileRack::ServerFire_Implementation(AActor* Expected)
{
    auto* Ship=Cast<AVoyagerShip>(GetOwner());
    double Alignment=0;
    if(!Ship||!Armed(*Ship)||Ship->GetController()!=Pilot.Get()||Epoch!=Ship->GetFlightEpoch()||
       Track.Strength!=255||!Expected||Expected!=Target()||!Visible(*Ship,Expected,true,Alignment))return;
    if(!AVoyagerSeeker::Launch(*Ship,Expected,bPort))return;
    bPort=!bPort;
    Track.ReadyAt=GetWorld()->GetTimeSeconds()+VoyagerGear::Settings().Seeker.ReloadSeconds;
    ClearTrack();
    Ship->ForceNetUpdate();
}

AVoyagerSeeker::AVoyagerSeeker()
{
    PrimaryActorTick.bCanEverTick=true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Seeker")));
    bReplicates=true;
    SetReplicateMovement(false);
    SetNetUpdateFrequency(25);
    SetMinNetUpdateFrequency(15);
    SetNetCullDistanceSquared(FMath::Square(360000.f));
}

bool AVoyagerSeeker::Launch(AVoyagerShip& Ship,AActor* Victim,bool Port)
{
    if(!Ship.HasAuthority()||!HostileContact(Victim,Ship.GetController()))return false;
    const FVector Origin=Ship.GetActorTransform().TransformPosition({183.,Port?-318.:318.,-76.});
    const FVector Aim=(SeekerAim(Victim)-Origin).GetSafeNormal();
    const FTransform At(Aim.Rotation(),Origin);
    auto* Missile=Ship.GetWorld()->SpawnActorDeferred<AVoyagerSeeker>(StaticClass(),At,&Ship,&Ship,
        ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if(!Missile)return false;
    Missile->Pilot=Ship.GetController();
    Missile->Epoch=Ship.GetFlightEpoch();
    Missile->Enemy=Victim;
    Missile->Heading=Aim;
    Missile->Pose.Position=Origin;
    Missile->Pose.Direction=Aim;
    Missile->Pose.Speed=VoyagerGear::Settings().Seeker.Speed;
    UGameplayStatics::FinishSpawningActor(Missile,At);
    return true;
}

void AVoyagerSeeker::BeginPlay()
{
    Super::BeginPlay();
    if(HasAuthority())SetLifeSpan((Pose.bHostile?VoyagerGear::Settings().Corsair.Lifetime:VoyagerGear::Settings().Seeker.Lifetime)+.5f);
    if(GetNetMode()==NM_DedicatedServer)return;
    auto Part=[&](const TCHAR* Name,const TCHAR* Shape,FVector P,FVector Scale,FLinearColor Color,bool Glow=false)
    {
        auto* C=RiftVisual::Mesh(this,GetRootComponent(),Name,Shape,P,Scale,Color,Glow);
        C->SetCastShadow(false);
        C->SetCanEverAffectNavigation(false);
    };
    Part(TEXT("Case"),TEXT("Sphere"),{0,0,0},{3.1,.42,.42},{.63f,.71f,.76f});
    Part(TEXT("Nose"),TEXT("Sphere"),{112,0,0},{.97,.31,.31},{.06f,.09f,.13f});
    Part(TEXT("Fins"),TEXT("Cube"),{-93,0,0},{.72,1.08,.06},{.32f,.43f,.55f});
    Part(TEXT("Tail"),TEXT("Cube"),{-93,0,0},{.72,.06,1.08},{.32f,.43f,.55f});
    Part(TEXT("Flame"),TEXT("Sphere"),{-246,0,0},{2.6,.51,.51},{1,.73f,.24f},true);
    if(Pose.bHostile)
    {
        Part(TEXT("Sensor"),TEXT("Sphere"),{158,0,0},{.85,.85,.85},{1,.055f,.015f},true);
        Part(TEXT("Tracer"),TEXT("Sphere"),{-780,0,0},{12,.36,.36},{1,.08f,.012f},true);
    }
    else Part(TEXT("Trail"),TEXT("Sphere"),{-1020,0,0},{16,.19,.19},{1,.26f,.03f},true);
    if(!Pose.bImpact)
    {
        if(auto* Sound=LoadObject<USoundBase>(nullptr,TEXT("/Game/Audio/S_Gun.S_Gun")))
            UGameplayStatics::PlaySoundAtLocation(this,Sound,GetActorLocation(),.7f,.43f);
    }
    else ShowImpact();
}

void AVoyagerSeeker::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AVoyagerSeeker,Pose);
}

void AVoyagerSeeker::ReceivePose()
{
    ClientElapsed=0;
    SetActorLocationAndRotation(Pose.Position,Pose.Direction.Rotation());
    if(Pose.bImpact&&HasActorBegunPlay())ShowImpact();
}

bool AVoyagerSeeker::ValidFlight(AVoyagerShip*& Ship,AActor*& Victim) const
{
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    Victim=Enemy.Get();
    Ship=Cast<AVoyagerShip>(Pose.bHostile?Victim:GetOwner());
    if(!State||State->bTransitioning||!IsValid(Ship)||!Pilot.IsValid()||Ship->GetFlightEpoch()!=Epoch||
       Ship->GetController()!=Pilot.Get()||Ship->bLanded||Ship->Hull<=0)return false;
    if(Pose.bHostile)return !Ship->bCruising&&Ship->SurfaceAltitude()>=Voyager::AtmosphereHeight;
    return HostileContact(Victim,Pilot.Get());
}

void AVoyagerSeeker::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if(Pose.bImpact)return;
    const auto& Gear=VoyagerGear::Settings();
    const float Lifetime=Pose.bHostile?Gear.Corsair.Lifetime:Gear.Seeker.Lifetime;
    const float Turn=Pose.bHostile?Gear.Corsair.TurnDegrees:Gear.Seeker.TurnDegrees;
    if(!HasAuthority())
    {
        // Interpolate short gaps between position samples without client hits.
        ClientElapsed=FMath::Min(.08f,ClientElapsed+DeltaSeconds);
        SetActorLocation(Pose.Position+Pose.Direction*(Pose.Speed*ClientElapsed));
        return;
    }
    AVoyagerShip* Ship=nullptr;
    AActor* Victim=nullptr;
    if(!ValidFlight(Ship,Victim)){Destroy();return;}
    if(Pose.bHostile&&!LostTrack())
    {
        if(Ship->ManeuverKind()==VoyagerAerobatics::Left||Ship->ManeuverKind()==VoyagerAerobatics::Right)
        {
            // The last heading stays dangerous. A late roll can still hit the
            // projectile, and ordinary guns continue to work throughout.
            Pose.bBallistic=true;
            ForceNetUpdate();
        }
        else
        {
            // Preserve a reaction window for a hovering target while keeping
            // pace with a fighter pulling away under combat thrust.
            const FVector To=(Ship->GetActorLocation()-Pose.Position).GetSafeNormal();
            const float Closing=float(Ship->GetVelocity().Dot(To));
            const float Desired=FMath::Clamp(Gear.Corsair.Speed+Closing, Gear.Corsair.Speed,Gear.Corsair.PursuitSpeed);
            Pose.Speed=FMath::FInterpTo(Pose.Speed,Desired,DeltaSeconds,6.f);
        }
    }
    // Sweep each guidance segment. A wall, another ship or any other blocking
    // object consumes the shot. No splash damage or mid-flight retargeting.
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerSeeker),false,this);
    if(auto* Source=GetOwner())Query.AddIgnoredActor(Source);
    float Remaining=FMath::Min(DeltaSeconds,Lifetime-Age);
    while(Remaining>0)
    {
        const float Dt=FMath::Min(Remaining,1.f/60.f);
        Remaining-=Dt;
        if(!Pose.bBallistic)
        {
            if(Pose.bDiverted)Decoy+=Drift*Dt;
            const FVector Offset=(Pose.bDiverted?Decoy:SeekerAim(Victim))-Pose.Position;
            const FVector Velocity=Pose.bDiverted?Drift:Victim->GetVelocity();
            const double Lead=FMath::Min(.7,Offset.Size()/Pose.Speed);
            const FVector Aim=(Offset+Velocity*Lead).GetSafeNormal();
            const FQuat Align=FQuat::FindBetweenNormals(Heading,Aim);
            const double Angle=Align.GetAngle();
            const double Limit=FMath::DegreesToRadians(Turn)*Dt;
            Heading=Angle<=Limit?Aim:FQuat::Slerp(FQuat::Identity,Align,Limit/Angle).RotateVector(Heading);
        }
        const FVector End=Pose.Position+Heading*(Pose.Speed*Dt);
        FHitResult Hit;
        if(GetWorld()->SweepSingleByChannel(Hit,Pose.Position,End,FQuat::Identity,ECC_Visibility,
            FCollisionShape::MakeSphere(34.f),Query))
        {
            Impact(Hit.Location,Hit.GetActor()==Victim);
            return;
        }
        if(Pose.bDiverted&&FVector::DistSquared(End,Decoy)<FMath::Square(330.))
        {
            Impact(End,false);
            return;
        }
        Pose.Position=End;
    }
    Pose.Direction=Heading;
    SetActorLocationAndRotation(Pose.Position,Heading.Rotation());
    Age+=DeltaSeconds;
    if(Age>=Lifetime)Destroy();
}

void AVoyagerSeeker::Impact(const FVector& At,bool DirectHit)
{
    Pose.Position=At;
    Pose.bImpact=true;
    SetActorLocation(At);
    ForceNetUpdate();
    if(DirectHit&&Pose.bHostile)
    {
        UGameplayStatics::ApplyDamage(Enemy.Get(),VoyagerGear::Settings().Corsair.Damage,
            nullptr,this,UDamageType::StaticClass());
    }
    else if(DirectHit&&HostileContact(Enemy.Get(),Pilot.Get()))
    {
        const float Applied=UGameplayStatics::ApplyDamage(Enemy.Get(),VoyagerGear::Settings().Seeker.Damage,
            Pilot.Get(),this,UDamageType::StaticClass());
        if(Applied>0)if(auto* Ship=Cast<AVoyagerShip>(GetOwner()))Ship->ConfirmHit();
    }
    ShowImpact();
    SetLifeSpan(.25f);
}

void AVoyagerSeeker::ShowImpact()
{
    if(bShown||GetNetMode()==NM_DedicatedServer)return;
    bShown=true;
    GetRootComponent()->SetVisibility(false,true);
    const FTransform Here(FRotator::ZeroRotator,Pose.Position);
    if(auto* FX=GetWorld()->SpawnActorDeferred<ARiftBurst>(ARiftBurst::StaticClass(),Here))
    {
        FX->Size=4.6f;
        FX->Color=FLinearColor(1,.52f,.09f);
        UGameplayStatics::FinishSpawningActor(FX,Here);
    }
}
