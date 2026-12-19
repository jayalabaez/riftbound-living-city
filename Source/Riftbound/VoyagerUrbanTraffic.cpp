#include "VoyagerUrbanTraffic.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "VoyagerCityPlan.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "VoyagerTransitLayout.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "livingcity/world/UrbanTransit.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

AVoyagerUrbanTraffic::AVoyagerUrbanTraffic()
{
    PrimaryActorTick.bCanEverTick=true;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("TrafficRoot")));
    Cars=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("CivilianHovercars"));
    Ships=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("TransitShips"));
    Canopies=CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("TransitCanopies"));
    Fleet.Add(Cars);
    Fleet.Add(CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("SolarCabs")));
    Fleet.Add(CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("PorcelainShuttles")));
    Fleet.Add(CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("OxideCars")));
    for(auto* Mesh:{Cars.Get(),Ships.Get(),Canopies.Get(),Fleet[1].Get(),Fleet[2].Get(),Fleet[3].Get()})
    {Mesh->SetupAttachment(GetRootComponent());Mesh->SetMobility(EComponentMobility::Movable);Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);Mesh->SetCanEverAffectNavigation(false);Mesh->SetGenerateOverlapEvents(false);Mesh->SetCullDistances(140000,230000);}
}
void AVoyagerUrbanTraffic::BeginPlay()
{
    Super::BeginPlay();
    if(GetNetMode()==NM_DedicatedServer){SetActorTickEnabled(false);return;}
    Cars->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Game/Security/SM_VesperCruiser.SM_VesperCruiser")));
    Ships->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Game/Ships/Meshes/SM_KestrelHull.SM_KestrelHull")));
    Canopies->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Game/Ships/Meshes/SM_KestrelCanopy.SM_KestrelCanopy")));
    const FLinearColor Paints[]={{.82f,.34f,.055f},{.72f,.74f,.69f},{.32f,.052f,.035f}};
    for(int32 I=1;I<Fleet.Num();++I)
    {
        auto* Group=Fleet[I].Get();
        Group->SetStaticMesh(Cars->GetStaticMesh());
        if(auto* Paint=Group->CreateDynamicMaterialInstance(0))
            Paint->SetVectorParameterValue(TEXT("Tint"),Paints[I-1]);
    }
    FString Text;TSharedPtr<FJsonObject> Json;
    if(FFileHelper::LoadFileToString(Text,*(FPaths::ProjectContentDir()/TEXT("CityData/urban_transit.json")))&&FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)&&Json.IsValid())
    {double V;if(Json->TryGetNumberField(TEXT("hovercars"),V))CarBudget=int32(FMath::Clamp(V,0.,64.));if(Json->TryGetNumberField(TEXT("airships"),V))ShipBudget=int32(FMath::Clamp(V,0.,24.));}
    if(Json.IsValid())
    {
        double Seconds;
        if(Json->TryGetNumberField(TEXT("inner_quarter_seconds"),Seconds))InnerTicks=FMath::RoundToInt(20.*FMath::Clamp(Seconds,17.,35.));
        if(Json->TryGetNumberField(TEXT("outer_quarter_seconds"),Seconds))OuterTicks=FMath::RoundToInt(20.*FMath::Clamp(Seconds,25.,45.));
    }
    if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerTrafficStress"))){CarBudget=64;ShipBudget=24;}
}
void AVoyagerUrbanTraffic::ResetVehicles()
{
    for(const auto& Group:Fleet)Group->ClearInstances();
    Ships->ClearInstances();Canopies->ClearInstances();CurrentSite=INDEX_NONE;
}
int32 AVoyagerUrbanTraffic::VehicleCount() const
{
    int32 Count=Ships->GetInstanceCount();
    for(const auto& Group:Fleet)Count+=Group->GetInstanceCount();
    return Count;
}
void AVoyagerUrbanTraffic::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    auto* PC=GetWorld()->GetFirstPlayerController();APawn* Pawn=PC?PC->GetPawn():nullptr;
    if(!State||!Pawn||State->bTransitioning||FParse::Param(FCommandLine::Get(),TEXT("VoyagerCityfall")))
    {if(CurrentSite!=INDEX_NONE)ResetVehicles();return;}
    const int32 System=State->SystemSeed,Planet=Voyager::NearestPlanet(System,Pawn->GetActorLocation());
    if(System!=CurrentSystem||Planet!=CurrentPlanet)
    {
        ResetVehicles();CurrentSystem=System;CurrentPlanet=Planet;NextSelection=0.;
    }
    if(GetWorld()->TimeSeconds>=NextSelection)
    {
        NextSelection=GetWorld()->TimeSeconds+.5;
        int32 Site=INDEX_NONE;
        double Best=FMath::Square(Voyager::IsCityPlanet(System,Planet)?95000.:75000.);
        for(int32 I=0;I<Voyager::CitySiteCount(System,Planet);++I)
        {
            const FVector Centre=Voyager::SurfacePoint(System,Planet,AVoyagerSettlement::SiteDirection(System,Planet,I));
            const double D=FVector::DistSquared(Pawn->GetActorLocation(),Centre);
            const double Score=I==CurrentSite?D*.85:D;
            if(Score<Best){Best=Score;Site=I;}
        }
        if(Site!=CurrentSite)
        {
            ResetVehicles();CurrentSite=Site;
            if(Site!=INDEX_NONE)
            {
                SetActorLocation(Voyager::SurfacePoint(System,Planet,AVoyagerSettlement::SiteDirection(System,Planet,Site)));
                for(int32 I=0;I<CarBudget;++I)Fleet[(I+I/4)%Fleet.Num()]->AddInstance(FTransform::Identity);
                for(int32 I=0;I<ShipBudget;++I){Ships->AddInstance(FTransform::Identity);Canopies->AddInstance(FTransform::Identity);}
            }
        }
    }
    if(CurrentSite==INDEX_NONE)return;
    const uint32 Seed=Voyager::CitySeed(System,Planet,CurrentSite);
    const FVector Up=AVoyagerSettlement::SiteDirection(System,Planet,CurrentSite);
    const FQuat Basis=Voyager::TangentRotation(Up).Quaternion();
    const double Radius=Voyager::PlanetRadius(System,Planet);
    const double Frame=FMath::Max(0.,double(State->GetServerWorldTimeSeconds()))*20.;
    const uint64 Tick=uint64(Frame);
    auto Distance=[&](int32 Id,int32 Count,double Length,double Speed)
    {return double(lc::TransitPhase(Tick,uint32(Id),uint32(Count),uint32(Length*10.),uint32(Speed*.5)))*.1+(Frame-double(Tick))*Speed/20.;};
    auto Transform=[&](double X,double Y,double DX,double DY,double Height,double Scale)
    {
        const FVector D=(Up+Basis.RotateVector(FVector(X,Y,0))/Radius).GetSafeNormal();
        return FTransform(FRotationMatrix::MakeFromXZ(Basis.RotateVector(FVector(DX,DY,0)),D).ToQuat(),Voyager::SurfacePoint(System,Planet,D,Height),FVector(Scale));
    };
    int32 Slots[4]={};
    for(int32 I=0;I<CarBudget;++I)
    {
        const int32 Lane=I%4,Count=(CarBudget+3-Lane)/4;
        const double Offset=(Lane%2?1.:-1.)*(Lane<2?190.:140.);
        const double Half=(Lane<2?2.:3.)*VoyagerCityPlan::PlotSpacingCm+Offset,Corner=465.+Offset;
        const double Length=8*(Half-Corner)+UE_TWO_PI*Corner;
        const uint32 LaneSeed=Voyager::Hash(Seed+Lane);
        const uint32 Quarter=(Lane<2?InnerTicks:OuterTicks)+LaneSeed%41-20;
        // Interpolate the two fixed-step samples across the closed route seam.
        const uint32 Mm=FMath::RoundToInt(Length*10.);
        auto Sample=[&](uint64 At){return lc::StreetDistance(At,LaneSeed,I/4,Count,Mm,Quarter);};
        const uint32 A=Sample(Tick),B=Sample(Tick+1);
        const double Arc=(A+((B+Mm-A)%Mm)*(Frame-double(Tick)))*.1;
        const double Sign=Lane%2?-1.:1.;
        const double D=Sign*Arc-Corner*UE_PI*.25;
        const auto P=VoyagerTransit::RoundedTransit(D,Half,Corner);
        const auto Look=VoyagerTransit::RoundedTransit(D+Sign*370.,Half,Corner);
        const double Turn=P.dx*Look.dy-P.dy*Look.dx;
        const double Phase=Frame*.092+double(Voyager::Hash(Seed+I)%100);
        FVector2D XY(P.x,P.y),Heading(P.dx*Sign,P.dy*Sign);
        if(Voyager::IsCityPlanet(System,Planet))
        {
            const double Angle=Sign*Arc*UE_TWO_PI/Length;
            const int32 Contour=Lane<2?0:1;
            XY=VoyagerTerraces::Point(Contour,Angle,Offset,CurrentSite);
            Heading=(VoyagerTerraces::Point(Contour,Angle+.01*Sign,Offset,CurrentSite)-XY).GetSafeNormal();
        }
        FTransform T=Transform(XY.X,XY.Y,Heading.X,Heading.Y,265.+5.*FMath::Sin(Phase),.90+.03*(I%4));
        T.SetRotation(T.GetRotation()*FQuat(FVector::ForwardVector,Voyager::IsCityPlanet(System,Planet)?Sign*.024:Turn*.105));
        const int32 Group=(I+I/4)%Fleet.Num();
        Fleet[Group]->UpdateInstanceTransform(Slots[Group]++,T,true,false,true);
    }
    for(int32 I=0;I<Ships->GetInstanceCount();++I)
    {
        // Dedicated air lanes above the tallest streamed towers; opposite lanes use
        // separate radii and heights. A ship never flies through a building facade.
        const int32 Lane=I%3,Count=(ShipBudget+2-Lane)/3;const double R=45000.+Lane*14000.,L=UE_TWO_PI*R;
        const double A=Distance(I/3,Count,L,4900.+Lane*840.)/R+Lane*1.73+(Seed%317)*.02,Sign=Lane==1?-1.:1.;
        const double Phase=Sign*(A+.09*FMath::Sin(3.*A));
        const double Height=17500.+Lane*9400.+1900.*FMath::Sin(2.*Phase+Lane);
        FTransform T=Transform(FMath::Cos(Phase)*R,FMath::Sin(Phase)*R,-FMath::Sin(Phase)*Sign,FMath::Cos(Phase)*Sign,Height,1.);
        T.SetRotation(T.GetRotation()*FRotator(5.*Sign*FMath::Cos(2.*Phase+Lane),0.,-Sign*11.).Quaternion());
        Ships->UpdateInstanceTransform(I,T,true,false,true);Canopies->UpdateInstanceTransform(I,T,true,false,true);
    }
    for(const auto& Group:Fleet)Group->MarkRenderStateDirty();
    Ships->MarkRenderStateDirty();Canopies->MarkRenderStateDirty();
}
