#include "VoyagerCosmos.h"
#include "VoyagerData.h"
#include "Camera/CameraTypes.h"
#include "VoyagerGameMode.h"
#include "livingcity/world/Wormhole.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "EngineUtils.h"

namespace VoyagerCosmos
{
    FVector AnomalyCenter(int32 System)
    {
        const uint32 Seed=Voyager::Hash(uint32(System)*8191u+713u);
        const double Side=(Seed&1)?1.0:-1.0;
        return FVector(Side*(12400.0+Seed%1800),9800.0+(Seed>>8)%2200,4200.0+(Seed>>16)%1700)*Voyager::CentimetersPerKm;
    }
    double MouthRadius(int32 System)
    {
        return (70.0+Voyager::Hash(uint32(System)+171u)%41)*Voyager::CentimetersPerKm;
    }
    FVector SurveyPoint(int32 System)
    {
        const FVector Center=AnomalyCenter(System);
        return Center-Center.GetSafeNormal()*MouthRadius(System)*2.9;
    }
    int32 Destination(int32 System){return lc::WormholeDestination(System);}
    bool CrewView(UWorld* World,FMinimalViewInfo& Out)
    {
        const auto* State=World->GetGameState<AVoyagerState>();
        if(!State||!State->bWormholeTransit||!State->bTransitioning)return false;
        const FVector Center=AnomalyCenter(State->SystemSeed);
        const double Radius=MouthRadius(State->SystemSeed);
        if(FVector::DistSquared(Out.Location,Center)<FMath::Square(Radius*1.6))return false;
        // Distant crew see the same lens as the pilot. No pawn is moved
        // to the mouth, and the host still owns every actual crossing.
        const double T=FMath::Clamp(1.-State->TransitionTime/TransitSeconds,0.,1.);
        const FVector Direction=Center.GetSafeNormal();
        Out.Location=Center-Direction*Radius*(1.28-.46*T);
        Out.Rotation=Direction.Rotation();
        Out.FOV=89.f+float(12.*T);
        return true;
    }
    bool Crosses(int32 System,const FVector& Start,const FVector& End)
    {
        const FVector Center=AnomalyCenter(System);
        if(FVector::DistSquared(Start,Center)>FMath::Square(140.*Voyager::CentimetersPerKm))return false;
        auto Metres=[](FVector P)->lc::MouthPoint{
            return {FMath::RoundToInt64(P.X*.01),FMath::RoundToInt64(P.Y*.01),FMath::RoundToInt64(P.Z*.01)};
        };
        return lc::EntersWormhole(Metres(Start-Center),Metres(End-Center),FMath::RoundToInt64(MouthRadius(System)*.01));
    }
}

AVoyagerCosmos::AVoyagerCosmos()
{
    bReplicates=false;
    PrimaryActorTick.bCanEverTick=true;
    PrimaryActorTick.TickInterval=.04f;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("CosmosRoot")));
}
AVoyagerCosmos* AVoyagerCosmos::Find(UWorld* World)
{
    if(World)for(TActorIterator<AVoyagerCosmos> It(World);It;++It)return *It;
    return nullptr;
}
void AVoyagerCosmos::Build(int32 System)
{
    BuiltSystem=System;
    SetActorLocation(VoyagerCosmos::AnomalyCenter(System));
    if(GetNetMode()==NM_DedicatedServer)return;
    if(!Shell)
    {
        auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Cosmos/M_CosmosWormhole.M_CosmosWormhole"));
        auto* Sphere=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Sphere.Sphere"));
        if(!Base||!Sphere){UE_LOG(LogTemp,Error,TEXT("VOYAGER COSMOS MISSING LENS"));return;}
        Lens=UMaterialInstanceDynamic::Create(Base,this);
        Shell=NewObject<UStaticMeshComponent>(this,TEXT("Wormhole"));
        AddInstanceComponent(Shell);
        Shell->SetupAttachment(GetRootComponent());
        Shell->SetStaticMesh(Sphere);
        Shell->SetMaterial(0,Lens);
        // Render only the far intersection, including when inside the halo.
        Shell->SetReverseCulling(true);
        Shell->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Shell->SetCanEverAffectNavigation(false);
        Shell->SetCastShadow(false);
        Shell->bVisibleInRealTimeSkyCaptures=false;
        Shell->RegisterComponent();
    }
    const double Radius=VoyagerCosmos::MouthRadius(System);
    const int32 To=VoyagerCosmos::Destination(System);
    Shell->SetRelativeScale3D(FVector(1.58*Radius/50.));
    Lens->SetScalarParameterValue(TEXT("RadiusCm"),float(Radius));
    Lens->SetScalarParameterValue(TEXT("Seed"),float(Voyager::Hash(To)%32767)*.001f);
    Lens->SetVectorParameterValue(TEXT("Tint"),Voyager::BiomeColor(Voyager::Biome(To,0)));
    const FVector Axis=GetActorLocation().GetSafeNormal();
    Lens->SetVectorParameterValue(TEXT("Reference"),FLinearColor(Axis.X,Axis.Y,Axis.Z));
    UE_LOG(LogTemp,Display,TEXT("VOYAGER COSMOS READY system=%d destination=%d radius_km=%.1f"),System,To,Radius/Voyager::CentimetersPerKm);
}
void AVoyagerCosmos::Tick(float Delta)
{
    Super::Tick(Delta);
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State)return;
    if(BuiltSystem!=State->SystemSeed)Build(State->SystemSeed);
    if(!Lens)return;
    const bool Active=State->bTransitioning&&State->bWormholeTransit;
    const float Next=Active?FMath::Clamp(1.f-State->TransitionTime/VoyagerCosmos::TransitSeconds,0.f,1.f):0.f;
    if(Next!=Phase)
    {
        if((Phase==0)!=(Next==0))SetActorTickInterval(Active?0.f:.04f);
        Phase=Next;
        Lens->SetScalarParameterValue(TEXT("Transit"),Phase);
    }
}
