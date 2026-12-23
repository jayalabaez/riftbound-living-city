#include "VoyagerGear.h"
#include "VoyagerCitizen.h"
#include "RiftVisual.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/UnrealNetwork.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Sound/SoundBase.h"

namespace VoyagerGear
{
const FSettings& Settings()
{
    static const FSettings Value=[]
    {
        FSettings S;
        S.Sidearm.Blast.Radius=700.f;S.Sidearm.Blast.StructureDamage=280.f;S.Sidearm.Blast.PawnDamage=45.f;S.Sidearm.Blast.BreachRadius=160.f;S.Sidearm.Blast.CraterRadius=140.f;
        S.Ship.Speed=26000.f;S.Ship.Seconds=4.f;S.Ship.SweepRadius=40.f;S.Ship.Cooldown=1.1f;S.Ship.EnergyCells=0;S.Ship.Scale=2.2f;
        S.Ship.Blast.Radius=1500.f;S.Ship.Blast.StructureDamage=650.f;S.Ship.Blast.PawnDamage=80.f;S.Ship.Blast.BreachRadius=300.f;S.Ship.Blast.CraterRadius=300.f;
        FString Text;TSharedPtr<FJsonObject> Json;
        if(!FFileHelper::LoadFileToString(Text,*(FPaths::ProjectContentDir()/TEXT("CityData/explorer_gear.json")))||
            !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)||!Json.IsValid())
        {
            UE_LOG(LogTemp,Warning,TEXT("VOYAGER GEAR using bounded defaults: explorer_gear.json unavailable"));
            return S;
        }
        auto Read=[&](const FString& Key,float& V,float Low,float High,float Scale=1.f)
        {double N;if(Json->TryGetNumberField(Key,N)&&FMath::IsFinite(N))V=float(FMath::Clamp(N,double(Low),double(High)))*Scale;};
        auto Bolt=[&](const FString& Prefix,FBolt& B)
        {
            Read(Prefix+TEXT("_speed_m_s"),B.Speed,20.f,600.f,100.f);
            Read(Prefix+TEXT("_flight_seconds"),B.Seconds,.5f,10.f);
            Read(Prefix+TEXT("_cooldown_seconds"),B.Cooldown,.15f,10.f);
            float Cells=float(B.EnergyCells);Read(Prefix+TEXT("_energy_cells"),Cells,0.f,30.f);B.EnergyCells=FMath::RoundToInt(Cells);
            Read(Prefix+TEXT("_blast_radius_m"),B.Blast.Radius,1.f,60.f,100.f);
            Read(Prefix+TEXT("_blast_structure_damage"),B.Blast.StructureDamage,1.f,1200.f);
            Read(Prefix+TEXT("_blast_pawn_damage"),B.Blast.PawnDamage,0.f,500.f);
            Read(Prefix+TEXT("_blast_opening_cm"),B.Blast.BreachRadius,20.f,1000.f);
            Read(Prefix+TEXT("_crater_radius_cm"),B.Blast.CraterRadius,0.f,2000.f);
        };
        Bolt(TEXT("sidearm_blaster"),S.Sidearm);Bolt(TEXT("ship_blaster"),S.Ship);
        Read(TEXT("carbine_damage"),S.CarbineDamage,1.f,120.f);
        Read(TEXT("carbine_interval_seconds"),S.CarbineInterval,.1f,.5f);
        Read(TEXT("seeker_range_m"),S.Seeker.Range,200.0f,2500.0f,100.0f);
        Read(TEXT("seeker_minimum_m"),S.Seeker.MinRange,15.0f,100.0f,100.0f);
        Read(TEXT("seeker_capture_degrees"),S.Seeker.Cone,3.0f,25.0f);
        Read(TEXT("seeker_track_degrees"),S.Seeker.RetainCone,5.0f,50.0f);
        Read(TEXT("seeker_lock_seconds"),S.Seeker.LockSeconds,0.25f,3.0f);
        Read(TEXT("seeker_reload_seconds"),S.Seeker.ReloadSeconds,2.0f,20.0f);
        Read(TEXT("seeker_speed_m_s"),S.Seeker.Speed,300.0f,1500.0f,100.0f);
        Read(TEXT("seeker_turn_degrees_s"),S.Seeker.TurnDegrees,30.0f,360.0f);
        Read(TEXT("seeker_flight_seconds"),S.Seeker.Lifetime,1.0f,7.0f);
        Read(TEXT("seeker_damage"),S.Seeker.Damage,1.0f,300.0f);
        S.Seeker.RetainCone=FMath::Max(S.Seeker.Cone,S.Seeker.RetainCone);
        Read(TEXT("corsair_lock_seconds"),S.Corsair.LockSeconds,0.7f,4.0f);
        Read(TEXT("corsair_minimum_m"),S.Corsair.MinRange,60.0f,200.0f,100.0f);
        Read(TEXT("corsair_range_m"),S.Corsair.Range,250.0f,1200.0f,100.0f);
        Read(TEXT("corsair_speed_m_s"),S.Corsair.Speed,75.0f,350.0f,100.0f);
        Read(TEXT("corsair_pursuit_m_s"),S.Corsair.PursuitSpeed,160.0f,600.0f,100.0f);
        Read(TEXT("corsair_turn_degrees_s"),S.Corsair.TurnDegrees,35.0f,200.0f);
        Read(TEXT("corsair_lifetime_s"),S.Corsair.Lifetime,2.0f,9.0f);
        Read(TEXT("corsair_damage"),S.Corsair.Damage,1.0f,80.0f);
        Read(TEXT("corsair_reload_s"),S.Corsair.Reload,5.0f,30.0f);
        Read(TEXT("corsair_salvo_interval_s"),S.Corsair.SalvoInterval,3.0f,15.0f);
        Read(TEXT("corsair_flare_duration_s"),S.Corsair.FlareSeconds,1.0f,3.0f);
        Read(TEXT("corsair_flare_reload_s"),S.Corsair.FlareReload,4.0f,20.0f);
        S.Corsair.PursuitSpeed=FMath::Max(S.Corsair.Speed,S.Corsair.PursuitSpeed);
        Read(TEXT("jetpack_acceleration_m_s2"),S.Jetpack.Acceleration,10.f,60.f,100.f);
        Read(TEXT("jetpack_max_rise_m_s"),S.Jetpack.MaxRise,2.f,40.f,100.f);
        Read(TEXT("jetpack_thrust_seconds"),S.Jetpack.Seconds,.5f,30.f);
        Read(TEXT("jetpack_recharge_seconds"),S.Jetpack.RechargeSeconds,.5f,60.f);
        Read(TEXT("jetpack_air_control"),S.Jetpack.AirControl,0.f,1.f);
        return S;
    }();
    return Value;
}
}

AVoyagerBlasterBolt::AVoyagerBlasterBolt()
{
    bReplicates=true;SetReplicateMovement(false);bAlwaysRelevant=true;SetNetUpdateFrequency(30);
    PrimaryActorTick.bCanEverTick=true;
    Visual=CreateDefaultSubobject<USceneComponent>(TEXT("BoltRoot"));SetRootComponent(Visual);
}
const VoyagerGear::FBolt& AVoyagerBlasterBolt::Tuning() const
{
    return bShipBolt?VoyagerGear::Settings().Ship:VoyagerGear::Settings().Sidearm;
}
AVoyagerBlasterBolt* AVoyagerBlasterBolt::Launch(UWorld* World,const FVector& Origin,const FVector& Direction,bool bShip,AController* InstigatorController,AActor* Shooter)
{
    if(!World||Origin.ContainsNaN()||Direction.ContainsNaN()||!Direction.IsNormalized())return nullptr;
    const FTransform Spawn(Direction.Rotation(),Origin);
    auto* Bolt=World->SpawnActorDeferred<AVoyagerBlasterBolt>(StaticClass(),Spawn,Shooter,Cast<APawn>(Shooter),ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if(!Bolt||!Bolt->HasAuthority()){if(Bolt)Bolt->Destroy();return nullptr;}
    Bolt->Origin=Origin;Bolt->Direction=Direction;Bolt->bShipBolt=bShip;Bolt->InstigatorController=InstigatorController;
    UGameplayStatics::FinishSpawningActor(Bolt,Spawn);
    return Bolt;
}
void AVoyagerBlasterBolt::BeginPlay()
{
    Super::BeginPlay();
    SetLifeSpan(Tuning().Seconds+1.f);
    if(GetNetMode()==NM_DedicatedServer)return;
    const float Scale=Tuning().Scale;
    const FLinearColor Core(1.f,.42f,.08f),Halo(1.f,.16f,.02f);
    // A white-hot core, an orange halo and a streak trailing along the line of flight.
    for(auto* Part:{RiftVisual::Mesh(this,Visual,TEXT("BoltCore"),TEXT("Sphere"),FVector::ZeroVector,FVector(.22f*Scale),Core,true),
        RiftVisual::Mesh(this,Visual,TEXT("BoltHalo"),TEXT("Sphere"),FVector::ZeroVector,FVector(.42f*Scale),Halo,true),
        RiftVisual::Mesh(this,Visual,TEXT("BoltTrail"),TEXT("Cube"),FVector(-90.f*Scale,0,0),FVector(1.8f*Scale,.07f*Scale,.07f*Scale),Halo,true)})
    {
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);Part->SetCastShadow(false);
    }
    if(auto* Sound=LoadObject<USoundBase>(nullptr,TEXT("/Game/Audio/S_Gun.S_Gun")))
        UGameplayStatics::PlaySoundAtLocation(this,Sound,Origin,bShipBolt?.6f:.45f,bShipBolt?.35f:.55f);
}
void AVoyagerBlasterBolt::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if(bDetonated)return;
    const VoyagerGear::FBolt& Bolt=Tuning();
    const FVector Previous=Origin+FVector(Direction)*(Bolt.Speed*Age);
    Age+=DeltaSeconds;
    const FVector Next=Origin+FVector(Direction)*(Bolt.Speed*Age);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerBlasterBolt),false,this);
    if(AActor* Shooter=GetOwner())Query.AddIgnoredActor(Shooter);
    if(APawn* Pawn=GetInstigator())Query.AddIgnoredActor(Pawn);
    for(TActorIterator<AVoyagerBlasterBolt> It(GetWorld());It;++It)Query.AddIgnoredActor(*It);
    FHitResult Hit;
    const bool bHit=HasAuthority()
        ? GetWorld()->SweepSingleByChannel(Hit,Previous,Next,FQuat::Identity,ECC_Visibility,FCollisionShape::MakeSphere(Bolt.SweepRadius),Query)
        : GetWorld()->LineTraceSingleByChannel(Hit,Previous,Next,ECC_Visibility,Query);
    if(!HasAuthority())
    {
        // Clients only stop drawing where the flight meets the world; the blast is the server's.
        SetActorLocation(bHit?Hit.ImpactPoint:Next);
        if(bHit&&Visual)Visual->SetVisibility(false,true);
        return;
    }
    if(bHit){Detonate(Hit.ImpactPoint+Hit.ImpactNormal*10.f,Hit.ImpactNormal);return;}
    SetActorLocation(Next);
    if(Age>=Bolt.Seconds)Destroy();
}
void AVoyagerBlasterBolt::Detonate(const FVector& At,const FVector& Normal)
{
    bDetonated=true;ImpactPoint=At;SetActorLocation(At);ForceNetUpdate();
    if(Visual)Visual->SetVisibility(false,true);
    for(TActorIterator<AVoyagerCitizenManager> It(GetWorld());It;++It)It->ReportDisturbance(At);
    if(auto* Destruction=AVoyagerDestruction::Find(GetWorld()))Destruction->Explode(At,InstigatorController.Get(),Tuning().Blast,Normal);
    SetLifeSpan(.5f);
}
void AVoyagerBlasterBolt::OnRep_Detonated()
{
    if(bDetonated&&Visual)Visual->SetVisibility(false,true);
}
void AVoyagerBlasterBolt::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AVoyagerBlasterBolt,Origin);DOREPLIFETIME(AVoyagerBlasterBolt,Direction);DOREPLIFETIME(AVoyagerBlasterBolt,bShipBolt);
    DOREPLIFETIME(AVoyagerBlasterBolt,bDetonated);DOREPLIFETIME(AVoyagerBlasterBolt,ImpactPoint);
}
