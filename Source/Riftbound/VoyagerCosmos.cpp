#include "VoyagerCosmos.h"
#include "VoyagerData.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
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
    int32 Source(int32 System){return lc::WormholeSource(System);}
    FVector ArrivalPoint(int32 System)
    {
        return Voyager::SurfacePoint(System,0,FVector::UpVector,Voyager::AtmosphereHeight*1.5);
    }
    FVector ExitAxis(int32 System,bool bReverse)
    {
        return bReverse?-AnomalyCenter(System).GetSafeNormal():FRotator(-22,28,0).Vector();
    }
    double ReturnRadius(int32 System){return MouthRadius(Source(System));}
    FVector ReturnCenter(int32 System)
    {
        return ArrivalPoint(System)-ExitAxis(System,false)*(2.2*ReturnRadius(System));
    }
    FVector ReturnSurveyPoint(int32 System)
    {
        return ReturnCenter(System)+ExitAxis(System,false)*(2.9*ReturnRadius(System));
    }
    bool CrewView(UWorld* World,FMinimalViewInfo& Out)
    {
        const auto* State=World->GetGameState<AVoyagerState>();
        if(!State||!State->bWormholeTransit||!State->bTransitioning)return false;
        const bool Reverse=State->bReturnTransit;
        const FVector Center=Reverse?ReturnCenter(State->SystemSeed):AnomalyCenter(State->SystemSeed);
        const double Radius=Reverse?ReturnRadius(State->SystemSeed):MouthRadius(State->SystemSeed);
        if(FVector::DistSquared(Out.Location,Center)<FMath::Square(Radius*1.6))return false;
        // Distant crew see the same lens as the pilot. No pawn is moved
        // to the mouth, and the host still owns every actual crossing.
        const double T=FMath::Clamp(1.-State->TransitionTime/TransitSeconds,0.,1.);
        const FVector Direction=Reverse?-ExitAxis(State->SystemSeed,false):Center.GetSafeNormal();
        Out.Location=Center-Direction*Radius*(1.28-.46*T);
        Out.Rotation=Direction.Rotation();
        Out.FOV=89.f+float(12.*T);
        return true;
    }
    bool Crosses(int32 System,const FVector& Start,const FVector& End,bool bReverse)
    {
        const FVector Center=bReverse?ReturnCenter(System):AnomalyCenter(System);
        if(FVector::DistSquared(Start,Center)>FMath::Square(140.*Voyager::CentimetersPerKm))return false;
        auto Metres=[](FVector P)->lc::MouthPoint{
            return {FMath::RoundToInt64(P.X*.01),FMath::RoundToInt64(P.Y*.01),FMath::RoundToInt64(P.Z*.01)};
        };
        return lc::EntersWormhole(Metres(Start-Center),Metres(End-Center),FMath::RoundToInt64((bReverse?ReturnRadius(System):MouthRadius(System))*.01));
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
    const bool Resolve=BuiltSystem!=INDEX_NONE&&Phase>0.f&&Lens&&ReturnLens;
    const bool ReverseArrival=Resolve&&System==VoyagerCosmos::Source(BuiltSystem);
    BuiltSystem=System;
    if(GetNetMode()==NM_DedicatedServer)return;
    auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Cosmos/M_CosmosWormhole.M_CosmosWormhole"));
    auto* Sphere=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    if(!Base||!Sphere){UE_LOG(LogTemp,Error,TEXT("VOYAGER COSMOS MISSING LENS"));return;}
    if(Resolve)
    {
        // Retain the final projected view for a fraction of a second. The
        // new system renders underneath, so landmarks resolve into terrain
        // without a flash, a blank frame or another scene capture.
        if(!ExitSurface)
        {
            ExitSurface=NewObject<UStaticMeshComponent>(this,TEXT("ExitProjection"));
            AddInstanceComponent(ExitSurface);
            ExitSurface->SetupAttachment(GetRootComponent());
            ExitSurface->SetStaticMesh(Sphere);
            ExitSurface->SetReverseCulling(true);
            ExitSurface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            ExitSurface->SetCanEverAffectNavigation(false);
            ExitSurface->SetCastShadow(false);
            ExitSurface->bVisibleInRealTimeSkyCaptures=false;
            ExitSurface->SetTranslucentSortPriority(6);
            ExitSurface->SetRelativeScale3D(FVector(4000.));
            ExitSurface->RegisterComponent();
        }
        auto& Departing=ReverseArrival?ReturnLens:Lens;
        auto& ActiveShell=ReverseArrival?ReturnShell:Shell;
        if(!ExitLens)ExitLens=UMaterialInstanceDynamic::Create(Base,this);
        Swap(ExitLens,Departing);
        ActiveShell->SetMaterial(0,Departing);
        ExitLens->SetScalarParameterValue(TEXT("Transit"),1.f);
        ExitLens->SetScalarParameterValue(TEXT("Resolve"),1.f);
        ExitSurface->SetMaterial(0,ExitLens);
        ExitSurface->SetVisibility(true);
        ResolveTime=.48f;
    }
    const auto Vector=[](FVector V){return FLinearColor(float(V.X),float(V.Y),float(V.Z));};
    for(bool Reverse:{false,true})
    {
        auto& Surface=Reverse?ReturnShell:Shell;
        auto& Optics=Reverse?ReturnLens:Lens;
        if(!Surface)
        {
            Optics=UMaterialInstanceDynamic::Create(Base,this);
            Surface=NewObject<UStaticMeshComponent>(this,Reverse?TEXT("ReturnMouth"):TEXT("OutboundMouth"));
            AddInstanceComponent(Surface);
            Surface->SetupAttachment(GetRootComponent());
            Surface->SetStaticMesh(Sphere);
            Surface->SetMaterial(0,Optics);
            Surface->SetReverseCulling(true);
            Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Surface->SetCanEverAffectNavigation(false);
            Surface->SetCastShadow(false);
            Surface->bVisibleInRealTimeSkyCaptures=false;
            Surface->SetTranslucentSortPriority(5);
            Surface->RegisterComponent();
        }
        const double Radius=Reverse?VoyagerCosmos::ReturnRadius(System):VoyagerCosmos::MouthRadius(System);
        const FVector Center=Reverse?VoyagerCosmos::ReturnCenter(System):VoyagerCosmos::AnomalyCenter(System);
        const int32 To=Reverse?VoyagerCosmos::Source(System):VoyagerCosmos::Destination(System);
        const FVector Other=Reverse?VoyagerCosmos::AnomalyCenter(To):VoyagerCosmos::ReturnCenter(To);
        const FVector Entry=-VoyagerCosmos::ExitAxis(System,!Reverse);
        const FVector Axis=VoyagerCosmos::ExitAxis(To,Reverse);
        Surface->SetWorldTransform(FTransform(FQuat::Identity,Center,FVector(1.88*Radius/50.)));
        Optics->SetScalarParameterValue(TEXT("RadiusCm"),float(Radius));
        Optics->SetScalarParameterValue(TEXT("LocalSeed"),float(Voyager::Hash(System)%32767)*.001f);
        Optics->SetScalarParameterValue(TEXT("Seed"),float(Voyager::Hash(To)%32767)*.001f);
        Optics->SetScalarParameterValue(TEXT("Transit"),0.f);
        Optics->SetScalarParameterValue(TEXT("Resolve"),0.f);
        Optics->SetScalarParameterValue(TEXT("ExitDistance"),Reverse?2.9f:2.2f);
        Optics->SetVectorParameterValue(TEXT("EntryAxis"),Vector(Entry));
        Optics->SetVectorParameterValue(TEXT("ExitAxis"),Vector(Axis));
        // Centres and sizes in throat radii. Five bodies
        // share the same seeds, positions and palettes as real flight.
        for(int32 P=0;P<Voyager::PlanetCount;++P)
        {
            const double Size=Voyager::PlanetRadius(To,P);
            Optics->SetVectorParameterValue(*FString::Printf(TEXT("World%d"),P),
                Vector((Voyager::PlanetCenter(To,P)-Other)/Radius));
            const uint32 Seed=uint32(Voyager::PlanetSeed(To,P));
            Optics->SetVectorParameterValue(*FString::Printf(TEXT("Prop%d"),P),
                FLinearColor(float(Size/Radius),float(Voyager::Biome(To,P)),float(Seed%997)*.117f));
        }
    }
    Phase=0.f;
    SetActorTickInterval(Resolve?0.f:.04f);
    UE_LOG(LogTemp,Display,TEXT("VOYAGER COSMOS READY system=%d destination=%d source=%d radius_km=%.1f"),
        System,VoyagerCosmos::Destination(System),VoyagerCosmos::Source(System),VoyagerCosmos::MouthRadius(System)/Voyager::CentimetersPerKm);
}
void AVoyagerCosmos::Tick(float Delta)
{
    Super::Tick(Delta);
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    if(!State)return;
    if(BuiltSystem!=State->SystemSeed)Build(State->SystemSeed);
    if(!Lens||!ReturnLens)return;
    if(ResolveTime>0.f&&ExitSurface)
    {
        if(auto* PC=GetWorld()->GetFirstPlayerController())
        {
            FVector Eye;FRotator Rotation;
            PC->GetPlayerViewPoint(Eye,Rotation);
            if(PC->GetPawn())Eye=PC->GetPawn()->GetActorLocation();
            ExitSurface->SetWorldLocation(Eye);
        }
        ResolveTime=FMath::Max(0.f,ResolveTime-Delta);
        if(ResolveTime>0.f)ExitLens->SetScalarParameterValue(TEXT("Resolve"),FMath::SmoothStep(0.f,.42f,ResolveTime));
        else{ExitSurface->SetVisibility(false);SetActorTickInterval(.04f);}
    }
    const bool Active=State->bTransitioning&&State->bWormholeTransit;
    float Next=Active?FMath::Clamp(1.f-State->TransitionTime/VoyagerCosmos::TransitSeconds,0.f,1.f):0.f;
    // Interpolate between replicated countdown samples without advancing the
    // authoritative crossing or running more than 140 ms ahead of the host.
    if(Active&&GetNetMode()==NM_Client)
        Next=FMath::Clamp(Phase+Delta/VoyagerCosmos::TransitSeconds,Next,FMath::Min(1.f,Next+.05f));
    if(Next!=Phase)
    {
        if((Phase==0)!=(Next==0))SetActorTickInterval(Active?0.f:.04f);
        Phase=Next;
        Lens->SetScalarParameterValue(TEXT("Transit"),State->bReturnTransit?0.f:Phase);
        ReturnLens->SetScalarParameterValue(TEXT("Transit"),State->bReturnTransit?Phase:0.f);
    }
}
