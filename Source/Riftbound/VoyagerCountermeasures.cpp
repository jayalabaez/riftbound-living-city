#include "VoyagerMissileRack.h"
#include "VoyagerShip.h"
#include "VoyagerAerobatics.h"
#include "VoyagerGear.h"
#include "VoyagerGameMode.h"
#include "VoyagerCharacter.h"
#include "VoyagerData.h"
#include "RiftVisual.h"
#include "Components/AudioComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundWaveProcedural.h"

namespace
{
    double ServerTime(const UWorld* World)
    {
        const auto* State=World->GetGameState();
        return State?State->GetServerWorldTimeSeconds():World->GetTimeSeconds();
    }
    bool Rolling(const AVoyagerShip& Ship)
    {
        return Ship.ManeuverKind()==VoyagerAerobatics::Left||Ship.ManeuverKind()==VoyagerAerobatics::Right;
    }

    // A soft ascending chirp on acquisition and a pair of higher, short pulses
    // on approach. Queue finite PCM and stop explicitly on procedural underflow.
    void WarningChirp(UWorld* World,bool Inbound)
    {
        if(!World->GetAudioDeviceRaw())return;
        constexpr int32 Rate=24000;
        constexpr int32 Samples=Rate*12/100;
        TArray<int16> PCM;
        PCM.SetNumUninitialized(Samples);
        for(int32 I=0;I<Samples;++I)
        {
            const double T=double(I)/Rate;
            const double Phase=Inbound?FMath::Fmod(T,.06)/.06:T/.12;
            const double Window=FMath::Square(FMath::Sin(UE_PI*Phase));
            const double Cycles=Inbound?1160.*T:(610.+870.*T)*T;
            PCM[I]=int16(8800.*Window*FMath::Sin(2.*UE_PI*Cycles));
        }
        auto* Sound=NewObject<USoundWaveProcedural>();
        Sound->SetSampleRate(Rate);
        Sound->NumChannels=1;
        Sound->Duration=.12f;
        Sound->QueueAudio(reinterpret_cast<const uint8*>(PCM.GetData()),PCM.Num()*sizeof(int16));
        if(auto* Audio=UGameplayStatics::SpawnSound2D(World,Sound,.54f))Audio->StopDelayed(.15f);
    }
}

AActor* UVoyagerMissileRack::LockSource() const
{
    return IsValid(Threat.Source)&&Threat.Source->Hull>0?Threat.Source.Get():nullptr;
}

float UVoyagerMissileRack::EnemyLockFraction() const
{
    return LockSource()?Threat.Strength/255.f:0.f;
}

AVoyagerSeeker* UVoyagerMissileRack::Incoming() const
{
    return IsValid(Threat.Missile)&&!Threat.Missile->LostTrack()?Threat.Missile.Get():nullptr;
}

float UVoyagerMissileRack::FlareReadyIn() const
{
    return FMath::Max(0.f,float(Threat.ReloadAt-ServerTime(GetWorld())));
}

bool UVoyagerMissileRack::FlaresActive() const
{
    return Threat.FlaresUntil>ServerTime(GetWorld());
}

void UVoyagerMissileRack::EndPaint()
{
    Paint=0;
    Threat.Source=nullptr;
    Threat.Strength=0;
}

void UVoyagerMissileRack::UpdateAlarm()
{
    const auto* Inbound=Incoming();
    const uint8 Alert=Inbound?2:EnemyLockFraction()>0?1:0;
    const double Now=GetWorld()->GetTimeSeconds();
    if(Alert&&(Tone!=Alert||Now>=NextTone))
    {
        const double Range=Inbound?FVector::Dist(Inbound->GetActorLocation(),GetOwner()->GetActorLocation()):0;
        NextTone=Now+(Inbound?FMath::Clamp(Range/50000.,.18,.38):.52);
        WarningChirp(GetWorld(),Inbound!=nullptr);
    }
    Tone=Alert;
}

void UVoyagerMissileRack::UpdateDefense(AVoyagerShip& Ship,float Delta)
{
    if(FlareAge>=0)AnimateFlares(Delta);
    if(Ship.HasAuthority())
    {
        const auto* State=GetWorld()->GetGameState<AVoyagerState>();
        if(!Ship.GetController()||Ship.bLanded||Ship.bCruising||Ship.Hull<=0||!State||State->bTransitioning||
           DefenseEpoch!=Ship.GetFlightEpoch()||Defender.Get()!=Ship.GetController())
        {
            EndPaint();
            Threat.Missile=nullptr;
            Threat.FlaresUntil=0;
            DefenseEpoch=Ship.GetFlightEpoch();
            Defender=Ship.GetController();
        }
        if(Threat.Source&&(Rolling(Ship)||!LockSource()||GetWorld()->GetTimeSeconds()-LastPaint>.2))EndPaint();
        if(Threat.Missile&&!Incoming())Threat.Missile=nullptr;
    }
    if(Ship.IsLocallyControlled()&&GetNetMode()!=NM_DedicatedServer)UpdateAlarm();
}

// One shared warning slot per pilot stops three AI ships from releasing an
// unavoidable simultaneous salvo. Only the server can supply lock time.
bool UVoyagerMissileRack::TrackCorsair(AVoyagerPirate& Corsair,AVoyagerShip& Ship,float Delta)
{
    if(!Ship.HasAuthority()||GetOwner()!=&Ship||!Ship.GetController()||Ship.bCruising||Ship.bLanded||
       Ship.Hull<=0||Ship.GetFlightEpoch()!=DefenseEpoch||Defender.Get()!=Ship.GetController()||
       Corsair.Hull<=0||Incoming()||FlaresActive()||Rolling(Ship))return false;
    const double Now=GetWorld()->GetTimeSeconds();
    if(Now<NextSalvo||(LockSource()&&Threat.Source!=&Corsair))return false;
    const auto& T=VoyagerGear::Settings().Corsair;
    const FVector From=Corsair.GetActorLocation(),To=Ship.GetActorLocation(),Offset=To-From;
    FHitResult Sight;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(CorsairTrack),false,&Corsair);
    if(Offset.SizeSquared()<FMath::Square(T.MinRange)||Offset.SizeSquared()>FMath::Square(T.Range)||
       Corsair.GetActorForwardVector().Dot(Offset.GetSafeNormal())<.78||
       !GetWorld()->LineTraceSingleByChannel(Sight,From,To,ECC_Visibility,Query)||Sight.GetActor()!=&Ship)
    {
        if(Threat.Source==&Corsair)EndPaint();
        return false;
    }
    if(Threat.Source!=&Corsair||Now-LastPaint>.2)Paint=0;
    LastPaint=Now;
    Threat.Source=&Corsair;
    Paint+=FMath::Min(Delta,.075f);
    Threat.Strength=uint8(FMath::Clamp(FMath::FloorToInt(255.f*Paint/T.LockSeconds),1,255));
    if(Paint<T.LockSeconds)return false;
    EndPaint();
    Threat.Missile=AVoyagerSeeker::LaunchHostile(Corsair,Ship);
    if(!Threat.Missile)return false;
    NextSalvo=Now+T.SalvoInterval;
    Ship.ForceNetUpdate();
    return true;
}

void UVoyagerMissileRack::Flares()
{
    auto* Ship=Cast<AVoyagerShip>(GetOwner());
    if(!Ship||!Ship->IsLocallyControlled()||!Ship->IsInterceptor()||!Ship->CanAct()||
       Ship->WalkingDeck()||Ship->bLanded||Ship->bCruising||FlareReadyIn()>0)return;
    ServerFlares();
}

void UVoyagerMissileRack::ServerFlares_Implementation()
{
    auto* Ship=Cast<AVoyagerShip>(GetOwner());
    if(!Ship||!Ship->IsInterceptor()||!Ship->CanAct()||Ship->bCrewDeck||Ship->bLanded||
       Ship->bCruising||FlareReadyIn()>0)return;
    const auto& T=VoyagerGear::Settings().Corsair;
    const double Now=GetWorld()->GetTimeSeconds();
    Threat.FlaresUntil=Now+T.FlareSeconds;
    Threat.ReloadAt=Now+T.FlareReload;
    EndPaint();
    const FVector Origin=Ship->GetActorLocation();
    const FQuat Basis=Ship->GetActorQuat();
    const FVector Velocity=Ship->GetVelocity();
    if(auto* Inbound=Incoming())
    {
        // Select the outboard decoy away from the attacking side. The
        // warhead still sweeps for real impacts along the diverted path.
        const double Side=(Inbound->GetActorLocation()-Origin).Dot(Basis.GetRightVector())>0?-1.:1.;
        Inbound->Divert(Origin+Basis.RotateVector({-350.,Side*555.,81.}),
            Velocity+Basis.RotateVector({-2350.,Side*4600.,1250.}));
        Threat.Missile=nullptr;
    }
    FlareBurst(Origin,Basis,Velocity);
    Ship->ForceNetUpdate();
}

// A volley has one reusable instance batch. Flares do not acquire actors,
// collision, replication or ticks of their own. Work in a stationary local
// frame so the fan opens behind the ship even while the camera banks.
void UVoyagerMissileRack::FlareBurst_Implementation(FVector Origin,FQuat Basis,FVector Velocity)
{
    if(GetNetMode()==NM_DedicatedServer)return;
    auto* OwnerShip=Cast<AVoyagerShip>(GetOwner());
    if(!OwnerShip)return;
    if(!Sparks)
    {
        auto* Mesh=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Sphere.Sphere"));
        if(!Mesh)return;
        Sparks=NewObject<UInstancedStaticMeshComponent>(OwnerShip);
        Sparks->SetupAttachment(OwnerShip->GetRootComponent());
        Sparks->SetAbsolute(true,true,true);
        Sparks->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Sparks->SetGenerateOverlapEvents(false);
        Sparks->SetCastShadow(false);
        Sparks->SetCanEverAffectNavigation(false);
        Sparks->SetStaticMesh(Mesh);
        Sparks->SetMaterial(0,RiftVisual::Material(OwnerShip,FLinearColor(1.f,.21f,.018f),true));
        Sparks->RegisterComponent();
    }
    FlareAge=0;
    FlareBasis=Basis;
    FlareOrigin=Origin;
    FlareDrift=Velocity;
    Sparks->SetVisibility(true);
    AnimateFlares(0);
    if(auto* Sound=LoadObject<USoundBase>(nullptr,TEXT("/Game/Audio/S_Gun.S_Gun")))
        UGameplayStatics::PlaySoundAtLocation(this,Sound,Origin,.32f,1.24f);
}

void UVoyagerMissileRack::AnimateFlares(float Delta)
{
    if(!Sparks)return;
    FlareAge+=Delta;
    const float Duration=VoyagerGear::Settings().Corsair.FlareSeconds;
    if(FlareAge>=Duration)
    {
        Sparks->SetVisibility(false);
        FlareAge=-1;
        return;
    }
    Sparks->SetWorldLocationAndRotation(FlareOrigin+FlareDrift*FlareAge,FlareBasis);
    constexpr int32 Count=12;
    const bool NewBatch=Sparks->GetInstanceCount()==0;
    for(int32 I=0;I<Count;++I)
    {
        const double Side=I%2?1.:-1.;
        const int32 Pair=I/2;
        const double T=FMath::Max(0.,double(FlareAge)-Pair*.036);
        const double Intensity=FMath::Clamp((Duration-FlareAge)*2.8,0.,1.);
        const FVector Velocity(-2350.+Pair*278,Side*(4600.-Pair*385),1250.-Pair*770);
        const FVector Start(-350.,Side*555.,81.);
        const double Width=(T>0?16.:0.)*Intensity*(1.+.09*FMath::Sin(44.*T+I));
        const FVector Size(Width*FMath::Clamp(T*54.,1.,8.),Width,Width);
        const FTransform Local(FRotationMatrix::MakeFromX(Velocity).ToQuat(),Start+Velocity*T,Size/100.);
        if(NewBatch)Sparks->AddInstance(Local);
        else Sparks->UpdateInstanceTransform(I,Local,false,I+1==Count,true);
    }
}

AVoyagerSeeker* AVoyagerSeeker::LaunchHostile(AVoyagerPirate& Raider,AVoyagerShip& Target)
{
    if(!Raider.HasAuthority()||!Target.GetController())return nullptr;
    const FVector Aim=(Target.GetActorLocation()-Raider.GetActorLocation()).GetSafeNormal();
    const FVector Origin=Raider.GetActorLocation()+Aim*430.;
    const FTransform At(Aim.Rotation(),Origin);
    auto* Missile=Raider.GetWorld()->SpawnActorDeferred<AVoyagerSeeker>(StaticClass(),At,&Raider,nullptr,
        ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if(!Missile)return nullptr;
    Missile->Pilot=Target.GetController();
    Missile->Epoch=Target.GetFlightEpoch();
    Missile->Enemy=&Target;
    Missile->Heading=Aim;
    Missile->Pose.Position=Origin;
    Missile->Pose.Direction=Aim;
    Missile->Pose.bHostile=true;
    Missile->Pose.Speed=VoyagerGear::Settings().Corsair.Speed;
    UGameplayStatics::FinishSpawningActor(Missile,At);
    return Missile;
}

void AVoyagerSeeker::Divert(const FVector& Point,const FVector& Velocity)
{
    if(!HasAuthority()||!Pose.bHostile||LostTrack())return;
    Decoy=Point;
    Drift=Velocity;
    Pose.bDiverted=true;
    ForceNetUpdate();
}
