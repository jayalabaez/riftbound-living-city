#include "VoyagerWildlife.h"
#include "VoyagerExcavation.h"
#include "VoyagerWorld.h"
#include "VoyagerData.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "VoyagerFauna.h"
#include "Components/CapsuleComponent.h"
#include "Components/SphereComponent.h"
#include "VoyagerCharacter.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

namespace
{
    bool LandHabitat(int32 System,int32 Planet,const FVector& Up,double Padding)
    {
        // Keep a body-length buffer around the 400 m geothermal exclusion
        // already used by vegetation. Test the same limit for spawn and motion.
        if(Voyager::Biome(System,Planet)==3&&
           FVector::DistSquared(Up,Voyager::SummitDirection(System,Planet))<
               FMath::Square((40000.+Padding)/Voyager::PlanetRadius(System,Planet)))return false;
        if(AVoyagerSettlement::IsWithinSite(System,Planet,Up,Padding))return false;
        return !Voyager::HasOcean(System,Planet)||Voyager::TerrainHeight(System,Planet,Up)>Voyager::SeaLevel+65.;
    }

}

AVoyagerAnimal::AVoyagerAnimal()
{
    PrimaryActorTick.bCanEverTick=true;bReplicates=true;bAlwaysRelevant=false;
    SetReplicateMovement(false);SetNetUpdateFrequency(12.f);SetMinNetUpdateFrequency(8.f);
    SetNetCullDistanceSquared(FMath::Square(85000.f));
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("AnimalRoot")));
    VisualRoot=CreateDefaultSubobject<USceneComponent>(TEXT("AnimalVisuals"));VisualRoot->SetupAttachment(GetRootComponent());
    // The render hierarchy interpolates in world space while the authoritative
    // actor follows its precise double-coordinate path at20Hz.
    VisualRoot->SetAbsolute(true,true,false);
    HitCapsule=CreateDefaultSubobject<UCapsuleComponent>(TEXT("AnimalHitBody"));
    HitCapsule->SetupAttachment(GetRootComponent());HitCapsule->InitCapsuleSize(70.f,145.f);
    HitCapsule->SetRelativeLocation(FVector(0,0,130));
    HitCapsule->SetRelativeRotation(FRotator(90,0,0));
    HitCapsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    HitCapsule->SetCollisionObjectType(ECC_Pawn);HitCapsule->SetCollisionResponseToAllChannels(ECR_Ignore);
    HitCapsule->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
    HitCapsule->SetGenerateOverlapEvents(false);HitCapsule->SetCanEverAffectNavigation(false);
    HitHead=CreateDefaultSubobject<USphereComponent>(TEXT("AnimalHead"));
    HitHead->SetupAttachment(GetRootComponent());
    HitHead->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    HitHead->SetCollisionObjectType(ECC_Pawn);
    HitHead->SetCollisionResponseToAllChannels(ECR_Ignore);
    HitHead->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
    HitHead->SetGenerateOverlapEvents(false);
    HitHead->SetCanEverAffectNavigation(false);
    Tags.Add(TEXT("VoyagerWildlife"));
}

void AVoyagerAnimal::InitializeAnimal(int32 System,int32 Planet,int32 Species,int32 Seed)
{
    if(!HasAuthority())return;
    Identity.System=System;Identity.Planet=FMath::Clamp(Planet,0,Voyager::PlanetCount-1);
    Identity.Species=FMath::Clamp(Species,0,VoyagerFauna::SpeciesCount-1);Identity.Seed=Seed;
    FRandomStream Appearance(Seed);Identity.Scale=Appearance.FRandRange(.82f,1.15f);Identity.bInitialized=true;
    Health=VoyagerFauna::Species(Identity.Species).Health;bHarvested=false;DeathTime=0.f;
    ConfigureHitBody();
    Random.Initialize(Seed);Home=GetActorLocation();Destination=Home;ThinkRemaining=Random.FRandRange(2.f,7.f);
    Pose.Location=Home;Pose.Rotation=GetActorRotation();Pose.Behavior=0;Pose.ServerTime=float(SynchronizedTime());
    if(HasActorBegunPlay())BuildVisuals();ForceNetUpdate();
}

void AVoyagerAnimal::BeginPlay()
{
    Super::BeginPlay();VisualRoot->SetWorldLocationAndRotation(GetActorLocation(),GetActorQuat());
    if(Identity.bInitialized)BuildVisuals();
}

void AVoyagerAnimal::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);DOREPLIFETIME(AVoyagerAnimal,Identity);DOREPLIFETIME(AVoyagerAnimal,Pose);
    DOREPLIFETIME(AVoyagerAnimal,Health);DOREPLIFETIME(AVoyagerAnimal,bHarvested);DOREPLIFETIME(AVoyagerAnimal,DeathTime);DOREPLIFETIME(AVoyagerAnimal,FallSide);
}

void AVoyagerAnimal::OnRep_Identity()
{
    ConfigureHitBody();
    if(HasActorBegunPlay()&&Identity.bInitialized)BuildVisuals();
}

void AVoyagerAnimal::ConfigureHitBody()
{
    const auto& Shape=VoyagerFauna::Anatomy(Identity.Species);
    const float Radius=FMath::Max(Shape.Width,Shape.Depth)+9.f;
    const float Height=IsAlive()?Shape.Hip+15.f:Shape.Width;
    HitCapsule->SetRelativeLocation(FVector(0,0,Height*Identity.Scale));
    HitCapsule->SetCapsuleSize(Radius*Identity.Scale,(Shape.Length+27.f)*Identity.Scale);
    HitCapsule->SetCollisionEnabled(bHarvested?ECollisionEnabled::NoCollision:ECollisionEnabled::QueryOnly);
    HitHead->SetCollisionEnabled(IsAlive()?ECollisionEnabled::QueryOnly:ECollisionEnabled::NoCollision);
    HitHead->SetSphereRadius(Shape.Face*.52f*Identity.Scale);
    TrackHead(0.f);
}

void AVoyagerAnimal::TrackHead(float D)
{
    if(!IsAlive())return;
    const auto& A=VoyagerFauna::Anatomy(Identity.Species);
    // Follow the browse pose even without a renderer. Cosmetic movement of
    // the ears, jaw and muzzle does not change where the server accepts hits.
    AnimatedNeck=FMath::FInterpTo(AnimatedNeck,Pose.Behavior==0?-40.f:Pose.Behavior==2?9.f:0.f,D,3.f);
    const FVector Base(.68*A.Length,0,A.Hip+20.);
    const FVector Offset=FRotator(AnimatedNeck,0,0).RotateVector(FVector(A.Reach,0,A.NeckRise));
    HitHead->SetRelativeLocation((Base+Offset+FVector(A.Face*.26,0.,-4.))*Identity.Scale);
}

void AVoyagerAnimal::OnRep_Health()
{
    if(Identity.bInitialized)ConfigureHitBody();
}

float AVoyagerAnimal::TakeDamage(float Damage,const FDamageEvent& Event,AController* DamageInstigator,AActor* Causer)
{
    if(!HasAuthority()||!Identity.bInitialized||!IsAlive()||!FMath::IsFinite(Damage)||Damage<=0.f)return 0.f;
    const auto State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State||State->bTransitioning||State->SystemSeed!=Identity.System)return 0.f;
    const float Applied=FMath::Min(Health,Damage);Health-=Applied;
    DamageThreat=Causer?Causer->GetActorLocation():GetActorLocation()-GetActorForwardVector()*500.f;
    DamageFleeUntil=float(SynchronizedTime())+12.f;Pose.Behavior=2;
    if(!IsAlive())
    {
        const double Lateral=FVector::DotProduct(GetActorLocation()-DamageThreat,GetActorRightVector());
        FallSide=FMath::Abs(Lateral)>10.?(Lateral>0.?1:-1):((Identity.Seed&1)?1:-1);
        DeathTime=FMath::Max(.001f,float(SynchronizedTime()));Pose.Behavior=3;
        Pose.ImpactSpeed=float(Pose.Velocity.Size());
        Pose.Velocity=FVector::ZeroVector;CurrentSpeed=0.f;Pose.ServerTime=DeathTime;
        OnRep_Health();SetLifeSpan(180.f);
    }
    ForceNetUpdate();return Applied;
}

bool AVoyagerAnimal::Harvest(AController* Harvester)
{
    if(!HasAuthority()||!CanHarvest()||!IsValid(Harvester)||Harvester->GetWorld()!=GetWorld())return false;
    auto Pawn=Cast<AVoyagerCharacter>(Harvester->GetPawn());
    auto Progress=Harvester->GetPlayerState<AVoyagerPlayerState>();
    auto State=GetWorld()->GetGameState<AVoyagerState>();
    if(!Pawn||Pawn->Health<=0||!Progress||!State||State->bTransitioning||State->SystemSeed!=Identity.System)return false;
    if(FVector::DistSquared(Pawn->GetActorLocation(),GetActorLocation())>FMath::Square(450.f))return false;
    const FVector Up=Voyager::SurfaceNormal(Identity.System,Identity.Planet,GetActorLocation());
    FCollisionQueryParams Query(SCENE_QUERY_STAT(VoyagerHarvestCarcass),false,Pawn);Query.AddIgnoredActor(this);
    FHitResult Hit;
    if(GetWorld()->LineTraceSingleByChannel(Hit,Pawn->GetPawnViewLocation(),GetActorLocation()+Up*55.f,ECC_Visibility,Query))return false;
    const auto& Species=VoyagerFauna::Species(Identity.Species);
    if(!Progress->GrantHuntLoot(Species.Meat,Species.Hide,Species.Bone))return false;
    // The server commits one atomic inventory grant before marking the carcass
    // spent. Competing client requests therefore cannot duplicate its contents.
    bHarvested=true;HitCapsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetLifeSpan(12.f);ForceNetUpdate();return true;
}

void AVoyagerAnimal::OnRep_Pose()
{
    if(!HasAuthority())
    {
        SetActorLocationAndRotation(Pose.Location,Pose.Rotation,false);
        if(!bVisualsBuilt)VisualRoot->SetWorldLocationAndRotation(Pose.Location,Pose.Rotation);
    }
}

FString AVoyagerAnimal::SpeciesName() const
{
    return VoyagerFauna::Species(Identity.Species).Name;
}

FString AVoyagerAnimal::BehaviorName() const
{
    if(IsDead())return bHarvested?TEXT("Harvested carcass"):TEXT("Carcass - harvest for meat, hide and bone");
    return Pose.Behavior==2?TEXT("Fleeing"):(Pose.Behavior==1?TEXT("Wandering"):TEXT("Grazing"));
}

double AVoyagerAnimal::SynchronizedTime() const
{
    if(const auto State=GetWorld()->GetGameState<AVoyagerState>())return State->GetServerWorldTimeSeconds();
    return GetWorld()->GetTimeSeconds();
}

void AVoyagerAnimal::SimulateBehavior(float D)
{
    if(!Identity.bInitialized||!IsAlive())return;
    const auto State=GetWorld()->GetGameState<AVoyagerState>();if(!State||State->SystemSeed!=Identity.System||State->bTransitioning)return;
    const FVector Position=GetActorLocation();const FVector Up=Voyager::SurfaceNormal(Identity.System,Identity.Planet,Position);
    // Slow tuskbeasts stand their ground longer than skittish sailrunners.
    const auto& Species=VoyagerFauna::Species(Identity.Species);
    APawn* Threat=nullptr;
    double ClosestThreat=FMath::Square(Species.Alert*(Pose.Behavior==2?2.:1.));
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
    {
        const auto Controller=It->Get();APawn* Pawn=Controller?Controller->GetPawn():nullptr;if(!Pawn)continue;
        const double Distance=FVector::DistSquared(Position,Pawn->GetActorLocation());
        if(Distance<ClosestThreat){ClosestThreat=Distance;Threat=Pawn;}
    }
    FVector Direction=FVector::ZeroVector;float DesiredSpeed=0.f;
    ThinkRemaining-=D;
    if(Threat||float(SynchronizedTime())<DamageFleeUntil)
    {
        Pose.Behavior=2;ThinkRemaining=Random.FRandRange(2.f,4.f);
        Direction=FVector::VectorPlaneProject(Position-(Threat?Threat->GetActorLocation():DamageThreat),Up).GetSafeNormal();
        if(Direction.IsNearlyZero())Direction=GetActorForwardVector();
        DesiredSpeed=Species.Run;
        Destination=Position+Direction*2500;
    }
    else
    {
        if(Pose.Behavior==2){Pose.Behavior=1;ThinkRemaining=3.f;}
        if(ThinkRemaining<=0)
        {
            Pose.Behavior=Random.FRand()<Species.Graze?0:1;
            ThinkRemaining=Random.FRandRange(4.f,12.f);
            const FVector Forward=Voyager::TangentRotation(Up).Vector();
            const FVector Right=FVector::CrossProduct(Up,Forward);
            const float Angle=Random.FRandRange(0.f,2.f*PI);
            Destination=Position+(Forward*FMath::Cos(Angle)+Right*FMath::Sin(Angle))*Random.FRandRange(500.f,2300.f);
            if(FVector::DistSquared(Position,Home)>FMath::Square(6000.f)){Destination=Home;Pose.Behavior=1;}
        }
        if(Pose.Behavior==1)
        {
            Direction=FVector::VectorPlaneProject(Destination-Position,Up).GetSafeNormal();
            DesiredSpeed=Species.Walk;
            if(FVector::VectorPlaneProject(Destination-Position,Up).SizeSquared()<FMath::Square(100.f))
            {Pose.Behavior=0;ThinkRemaining=Random.FRandRange(3.f,8.f);DesiredSpeed=0.f;}
        }
    }
    CurrentSpeed=FMath::FInterpTo(CurrentSpeed,DesiredSpeed,D,Pose.Behavior==2?4.f:2.f);
    if(Direction.IsNearlyZero())Direction=GetActorForwardVector();
    const FQuat Facing=Voyager::TangentRotation(Up,Direction).Quaternion();
    FQuat Rotation=FQuat::Slerp(GetActorQuat(),Facing,1.f-FMath::Exp(-D*(Pose.Behavior==2?4.f:1.6f))).GetNormalized();
    FVector Candidate=Position+Rotation.GetForwardVector()*CurrentSpeed*D;
    if(!LandHabitat(Identity.System,Identity.Planet,Voyager::SurfaceNormal(Identity.System,Identity.Planet,Candidate),350.0))
    {
        // Turn along a shoreline, vent or settlement boundary when startled.
        bool bClearPath=false;
        static const float Turns[]={75.f,-75.f,130.f,-130.f,180.f};
        for(float Turn:Turns)
        {
            const FVector Avoid=FQuat(Up,FMath::DegreesToRadians(Turn)).RotateVector(Rotation.GetForwardVector());
            const FVector LookAhead=Position+Avoid*FMath::Max(CurrentSpeed*D,250.f);
            if(!LandHabitat(Identity.System,Identity.Planet,Voyager::SurfaceNormal(Identity.System,Identity.Planet,LookAhead),350.0))continue;
            const FVector Step=Position+Avoid*CurrentSpeed*D;
            if(!LandHabitat(Identity.System,Identity.Planet,Voyager::SurfaceNormal(Identity.System,Identity.Planet,Step),350.0))continue;
            Rotation=Voyager::TangentRotation(Up,Avoid).Quaternion();
            Candidate=Step;Destination=Position+Avoid*1400.f;ThinkRemaining=4.f;bClearPath=true;break;
        }
        if(!bClearPath){Candidate=Position;CurrentSpeed=0;ThinkRemaining=0;}
    }
    // D-048 A1 S6: the presented ground, so rims are cliffs and crater floors are walkable.
    FVector Ground;
    {
        AVoyagerWorld* Terrain=AVoyagerWorld::Find(GetWorld());FVector Below;
        if(Terrain&&Terrain->ExcavationGroundBelow(Identity.Planet,Candidate+Up*45,0,1200,Below))Ground=Below+Up*3;
        else Ground=Voyager::SurfacePoint(Identity.System,Identity.Planet,Voyager::SurfaceNormal(Identity.System,Identity.Planet,Candidate),3.f);
    }
    const double Rise=FMath::Abs(FVector::DotProduct(Ground-Position,Up));
    FVector Next=Ground;
    if(CurrentSpeed>1.f&&Rise>FMath::Max(30.0,double(CurrentSpeed)*D*.9))
    {
        Next=Position;CurrentSpeed=0;ThinkRemaining=0; //Choose another path at cliffs.
    }
    // Share the sampled grade with hit shapes and remote viewers via the
    // existing pose. Sample once per metre, never per foot or render frame.
    if(FVector::DistSquared(SlopeSample,Next)>10000.)
    {
        SlopeSample=Next;
        const auto Footprint=[&](FVector Axis)
        {
            const auto Height=[&](FVector Point)
            {
                return Voyager::TerrainHeight(Identity.System,Identity.Planet,
                    Voyager::SurfaceNormal(Identity.System,Identity.Planet,Point));
            };
            return FMath::Clamp((Height(Next+Axis*90.)-Height(Next-Axis*90.))/180.,-.62,.62);
        };
        const FVector X=Facing.GetForwardVector(),Y=Facing.GetRightVector();
        GroundUp=(Up-X*Footprint(X)-Y*Footprint(Y)).GetSafeNormal();
    }
    Rotation=Voyager::TangentRotation(GroundUp,Rotation.GetForwardVector()).Quaternion();
    SetActorLocationAndRotation(Next,Rotation,false);
    Pose.Location=Next;Pose.Rotation=Rotation.Rotator();Pose.Velocity=(Next-Position)/FMath::Max(D,.001f);
    Pose.GaitDistance=FMath::Fmod(Pose.GaitDistance+float(FVector::VectorPlaneProject(Next-Position,Up).Size()),
        128.f*VoyagerFauna::Stride(Identity.Species)*Identity.Scale);
    Pose.ServerTime=float(SynchronizedTime());
}

void AVoyagerAnimal::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if(HasAuthority()&&IsAlive())
    {
        MovementAccumulator+=DeltaSeconds;
        if(MovementAccumulator>=.05f){const float D=FMath::Min(MovementAccumulator,.15f);MovementAccumulator=0;SimulateBehavior(D);}
    }
    TrackHead(DeltaSeconds);
    if(GetNetMode()!=NM_DedicatedServer)Animate(DeltaSeconds);
}

AVoyagerWildlifeManager::AVoyagerWildlifeManager()
{
    PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickInterval=.5f;
    bReplicates=true;bAlwaysRelevant=true;SetReplicateMovement(false);SetNetUpdateFrequency(2.f);
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("WildlifeManagerRoot")));
    PlanetPopulations.Init(0,Voyager::PlanetCount);
}

void AVoyagerWildlifeManager::BeginPlay()
{
    Super::BeginPlay();
    if(!HasAuthority())SetActorTickEnabled(false);
    if(GetNetMode()!=NM_DedicatedServer)StartAmbient();
}

void AVoyagerWildlifeManager::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);DOREPLIFETIME(AVoyagerWildlifeManager,Population);
    DOREPLIFETIME(AVoyagerWildlifeManager,PlanetPopulations);DOREPLIFETIME(AVoyagerWildlifeManager,SpeciesPresent);
}

int32 AVoyagerWildlifeManager::PopulationOnPlanet(int32 Planet) const
{
    return PlanetPopulations.IsValidIndex(Planet)?PlanetPopulations[Planet]:0;
}

void AVoyagerWildlifeManager::ClearPopulation()
{
    for(auto Animal:Animals)if(IsValid(Animal))Animal->Destroy();Animals.Empty();SpawnSequence=0;UpdateCounts();
}

void AVoyagerWildlifeManager::UpdateCounts()
{
    Animals.RemoveAll([](const TObjectPtr<AVoyagerAnimal>& Animal){return !IsValid(Animal);});
    PlanetPopulations.Init(0,Voyager::PlanetCount);TSet<int32> Species;
    Population=0;
    for(auto Animal:Animals)if(Animal->IsAlive()){++Population;if(PlanetPopulations.IsValidIndex(Animal->PlanetIndex()))++PlanetPopulations[Animal->PlanetIndex()];Species.Add(Animal->SpeciesIndex());}
    SpeciesPresent=Species.Num();ForceNetUpdate();
}

bool AVoyagerWildlifeManager::SpawnNear(APawn* Explorer,int32 Planet,int32 ExistingNearby)
{
    if(!Explorer||Animals.Num()>=MaximumPopulation)return false;
    const FVector Position=Explorer->GetActorLocation();
    const FVector Up=Voyager::SurfaceNormal(ActiveSystem,Planet,Position);
    const FVector Forward=Voyager::TangentRotation(Up,Explorer->GetActorForwardVector()).Vector();
    const FVector Right=FVector::CrossProduct(Up,Forward);
    const FVector Unit=Voyager::SurfaceNormal(ActiveSystem,Planet,Position);
    const uint32 CellHash=Voyager::Hash(uint32(FMath::FloorToInt(Unit.X*50000.0)))^Voyager::Hash(uint32(FMath::FloorToInt(Unit.Y*50000.0)))^Voyager::Hash(uint32(FMath::FloorToInt(Unit.Z*50000.0)));
    const uint32 Seed=Voyager::Hash(uint32(Voyager::PlanetSeed(ActiveSystem,Planet))^CellHash^(++SpawnSequence*7919u));
    FRandomStream Stream(int32(Seed&0x7fffffff));
    const float Angle=ExistingNearby<3?Stream.FRandRange(-.9f,.9f):Stream.FRandRange(-PI,PI);
    const float Distance=ExistingNearby<3?Stream.FRandRange(2300.f,4900.f):Stream.FRandRange(5000.f,17000.f);
    const FVector Candidate=Position+(Forward*FMath::Cos(Angle)+Right*FMath::Sin(Angle))*Distance;
    const FVector Direction=Voyager::SurfaceNormal(ActiveSystem,Planet,Candidate);
    if(!LandHabitat(ActiveSystem,Planet,Direction,450.0))return false;
    const FVector Ground=Voyager::SurfacePoint(ActiveSystem,Planet,Direction,3.f);
    if(const auto* Store=UVoyagerExcavationSubsystem::Find(GetWorld()))
        if(Store->IsCarvedAuthoritative(ActiveSystem,Planet,Ground-Voyager::PlanetCenter(ActiveSystem,Planet)-Direction*150.0))return false;
    for(auto Animal:Animals)if(IsValid(Animal)&&FVector::DistSquared(Animal->GetActorLocation(),Ground)<FMath::Square(650.f))return false;
    // Reject steep spawn sites using the same radial terrain field as walking.
    const FVector Sample=Voyager::SurfacePoint(ActiveSystem,Planet,Voyager::SurfaceNormal(ActiveSystem,Planet,Ground+Forward*250.f),3.f);
    if(FMath::Abs(FVector::DotProduct(Sample-Ground,Up))>175.f)return false;
    const FVector Heading=FQuat(Up,Stream.FRandRange(-PI,PI)).RotateVector(Forward);
    const FTransform SpawnTransform(Voyager::TangentRotation(Up,Heading),Ground);
    auto Animal=GetWorld()->SpawnActorDeferred<AVoyagerAnimal>(AVoyagerAnimal::StaticClass(),SpawnTransform,nullptr,nullptr,ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if(!Animal)return false;
    Animal->InitializeAnimal(ActiveSystem,Planet,VoyagerFauna::NativeSpecies(ActiveSystem,Planet,Direction,Seed),int32(Seed&0x7fffffff));
    Animal->FinishSpawning(SpawnTransform);Animals.Add(Animal);return true;
}

void AVoyagerWildlifeManager::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);if(!HasAuthority())return;
    const auto State=GetWorld()->GetGameState<AVoyagerState>();if(!State)return;
    if(ActiveSystem!=State->SystemSeed){ClearPopulation();ActiveSystem=State->SystemSeed;}
    if(State->bTransitioning)return;
    TArray<APawn*> Explorers;TArray<int32> Planets;
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
    {
        const auto Controller=It->Get();APawn* Pawn=Controller?Controller->GetPawn():nullptr;if(!Pawn)continue;
        const int32 Planet=Voyager::NearestPlanet(ActiveSystem,Pawn->GetActorLocation());
        if(Voyager::IsCityPlanet(ActiveSystem,Planet)&&AVoyagerSettlement::IsWithinSite(ActiveSystem,Planet,Voyager::SurfaceNormal(ActiveSystem,Planet,Pawn->GetActorLocation()),0.))continue;
        const double Altitude=Voyager::SurfaceAltitude(ActiveSystem,Planet,Pawn->GetActorLocation());
        const auto* Store=UVoyagerExcavationSubsystem::Find(GetWorld());
        const double Lower=Store&&Store->IsCarvedAuthoritative(ActiveSystem,Planet,Pawn->GetActorLocation()-Voyager::PlanetCenter(ActiveSystem,Planet))?-41000.0:-1000.0;
        if(Altitude<25000.0&&Altitude>Lower){Explorers.Add(Pawn);Planets.Add(Planet);}
    }
    for(int32 Index=Animals.Num()-1;Index>=0;--Index)
    {
        auto Animal=Animals[Index];bool bNearby=false;
        if(IsValid(Animal))for(APawn* Explorer:Explorers)
            if(FVector::DistSquared(Animal->GetActorLocation(),Explorer->GetActorLocation())<FMath::Square(65000.f)){bNearby=true;break;}
        if(!bNearby){if(IsValid(Animal))Animal->Destroy();Animals.RemoveAtSwap(Index);}
    }
    if(!Explorers.IsEmpty())
    {
        const int32 DesiredPerExplorer=FMath::Clamp(MaximumPopulation/Explorers.Num(),4,16);
        int32 Spawned=0;
        for(int32 Try=0;Try<Explorers.Num()*2&&Spawned<2&&Animals.Num()<MaximumPopulation;++Try)
        {
            const int32 View=ViewCursor++%Explorers.Num();int32 Nearby=0;
            const FVector Up=Voyager::SurfaceNormal(ActiveSystem,Planets[View],Explorers[View]->GetActorLocation());
            for(auto Animal:Animals)if(IsValid(Animal)&&Animal->IsAlive()&&Animal->PlanetIndex()==Planets[View]&&FVector::VectorPlaneProject(Animal->GetActorLocation()-Explorers[View]->GetActorLocation(),Up).SizeSquared()<FMath::Square(24000.f))++Nearby;
            if(Nearby<DesiredPerExplorer&&SpawnNear(Explorers[View],Planets[View],Nearby))++Spawned;
        }
    }
    UpdateCounts();
}

void AVoyagerWildlifeManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    GetWorldTimerManager().ClearTimer(AmbientTimer);
    Ambient.Reset();
    if(HasAuthority())ClearPopulation();
    Super::EndPlay(EndPlayReason);
}
