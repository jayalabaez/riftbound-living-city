#include "VoyagerUrbanTraffic.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "VoyagerMetropolis.h"
#include "VoyagerTransitLayout.h"
#include "VoyagerTowerPlan.h"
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
    for(auto* Mesh:{Cars.Get(),Ships.Get(),Canopies.Get()})
    {Mesh->SetupAttachment(GetRootComponent());Mesh->SetMobility(EComponentMobility::Movable);Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);Mesh->SetCanEverAffectNavigation(false);Mesh->SetGenerateOverlapEvents(false);Mesh->SetCullDistances(140000,230000);}
}
void AVoyagerUrbanTraffic::BeginPlay()
{
    Super::BeginPlay();
    if(GetNetMode()==NM_DedicatedServer){SetActorTickEnabled(false);return;}
    Cars->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Game/Security/SM_VesperCruiser.SM_VesperCruiser")));
    Ships->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Game/Ships/Meshes/SM_KestrelHull.SM_KestrelHull")));
    Canopies->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Game/Ships/Meshes/SM_KestrelCanopy.SM_KestrelCanopy")));
    FString Text;TSharedPtr<FJsonObject> Json;
    if(FFileHelper::LoadFileToString(Text,*(FPaths::ProjectContentDir()/TEXT("CityData/urban_transit.json")))&&FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Json)&&Json.IsValid())
    {double V;if(Json->TryGetNumberField(TEXT("hovercars"),V))CarBudget=int32(FMath::Clamp(V,0.,64.));if(Json->TryGetNumberField(TEXT("airships"),V))ShipBudget=int32(FMath::Clamp(V,0.,24.));}
    if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerTrafficStress"))){CarBudget=64;ShipBudget=24;}
}
void AVoyagerUrbanTraffic::ResetVehicles()
{Cars->ClearInstances();Ships->ClearInstances();Canopies->ClearInstances();CurrentSite=INDEX_NONE;}
int32 AVoyagerUrbanTraffic::VehicleCount() const{return Cars->GetInstanceCount()+Ships->GetInstanceCount();}
void AVoyagerUrbanTraffic::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const auto* State=GetWorld()->GetGameState<AVoyagerState>();
    auto* PC=GetWorld()->GetFirstPlayerController();APawn* Pawn=PC?PC->GetPawn():nullptr;
    if(!State||!Pawn||State->SystemSeed!=Voyager::HomeSystem||State->bTransitioning||Voyager::NearestPlanet(State->SystemSeed,Pawn->GetActorLocation())!=0||Voyager::SurfaceAltitude(State->SystemSeed,0,Pawn->GetActorLocation())>200000.)
    {if(CurrentSite!=INDEX_NONE)ResetVehicles();return;}
    // Evacuated siege mode has no civilian traffic.
    if(FParse::Param(FCommandLine::Get(),TEXT("VoyagerCityfall"))){if(CurrentSite!=INDEX_NONE)ResetVehicles();return;}
    if(GetWorld()->TimeSeconds>=NextSelection)
    {
        NextSelection=GetWorld()->TimeSeconds+1.;int32 Site=INDEX_NONE;double Best=FMath::Square(220000.);
        for(int32 I=0;I<Voyager::SystemCityCount;++I)
        {const double D=FVector::DistSquared(Pawn->GetActorLocation(),Voyager::SurfacePoint(State->SystemSeed,0,AVoyagerSettlement::SiteDirection(State->SystemSeed,0,I)));if(D<Best){Best=D;Site=I;}}
        if(Site!=CurrentSite){ResetVehicles();CurrentSite=Site;
            if(Site!=INDEX_NONE){
                // Keep GPU instance translations city-relative at planetary coordinates.
                SetActorLocation(Voyager::SurfacePoint(State->SystemSeed,0,AVoyagerSettlement::SiteDirection(State->SystemSeed,0,Site)));
                for(int32 I=0;I<CarBudget;++I)Cars->AddInstance(FTransform::Identity);for(int32 I=0;I<ShipBudget;++I){Ships->AddInstance(FTransform::Identity);Canopies->AddInstance(FTransform::Identity);}}}
    }
    if(CurrentSite==INDEX_NONE)return;
    const FVector Up=AVoyagerSettlement::SiteDirection(State->SystemSeed,0,CurrentSite);
    const FQuat Basis=Voyager::TangentRotation(Up).Quaternion();const double Radius=Voyager::PlanetRadius(State->SystemSeed,0);
    const double Frame=FMath::Max(0.,double(State->GetServerWorldTimeSeconds()))*20.;
    const uint64 Tick=uint64(Frame);
    auto Distance=[&](int32 Id,int32 Count,double Length,double Speed)
    {return double(lc::TransitPhase(Tick,uint32(Id),uint32(Count),uint32(Length*10.),uint32(Speed*.5)))*.1+(Frame-double(Tick))*Speed/20.;};
    auto Transform=[&](double X,double Y,double DX,double DY,double Height,double Scale)
    {
        const FVector D=(Up+Basis.RotateVector(FVector(X,Y,0))/Radius).GetSafeNormal();
        return FTransform(FRotationMatrix::MakeFromXZ(Basis.RotateVector(FVector(DX,DY,0)),D).ToQuat(),Voyager::SurfacePoint(State->SystemSeed,0,D,Height),FVector(Scale));
    };
    for(int32 I=0;I<Cars->GetInstanceCount();++I)
    {
        const int32 Lane=I%4,Count=(CarBudget+3-Lane)/4;const double Half=(Lane<2?26000.:39000.)+(Lane%2?180.:-180.),Corner=500.+(Lane%2?180.:-180.);
        const double Length=8*(Half-Corner)+UE_TWO_PI*Corner;const double D=Distance(I/4,Count,Length,900.);
        auto P=VoyagerTransit::RoundedTransit(Lane%2?Length-D:D,Half,Corner);const double Sign=Lane%2?-1.:1.;
        Cars->UpdateInstanceTransform(I,Transform(P.x,P.y,P.dx*Sign,P.dy*Sign,210.,1.),true,false,true);
    }
    for(int32 I=0;I<Ships->GetInstanceCount();++I)
    {
        // Dedicated air lanes above the tallest streamed towers; opposite lanes use
        // separate radii and heights. A ship never flies through a building facade.
        const int32 Lane=I%3,Count=(ShipBudget+2-Lane)/3;const double R=45000.+Lane*14000.,L=UE_TWO_PI*R;
        const double A=Distance(I/3,Count,L,6500.+Lane*600.)/R,Sign=Lane==1?-1.:1.;
        const double Phase=A*Sign;const FTransform T=Transform(FMath::Cos(Phase)*R,FMath::Sin(Phase)*R,-FMath::Sin(Phase)*Sign,FMath::Cos(Phase)*Sign,VoyagerTower::SkylineHeightCm*1.3+8000.+Lane*14000.,1.);
        Ships->UpdateInstanceTransform(I,T,true,false,true);Canopies->UpdateInstanceTransform(I,T,true,false,true);
    }
    for(auto* Mesh:{Cars.Get(),Ships.Get(),Canopies.Get()})Mesh->MarkRenderStateDirty();
}
