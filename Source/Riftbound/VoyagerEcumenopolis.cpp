#include "VoyagerEcumenopolis.h"
#include "VoyagerUrbanLayout.h"
#include "VoyagerMetropolis.h"
#include "VoyagerGameMode.h"
#include "RiftVisual.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"

AVoyagerEcumenopolis::AVoyagerEcumenopolis()
{
    PrimaryActorTick.bCanEverTick=true;PrimaryActorTick.TickInterval=.15f;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("UrbanRoot")));
    GetRootComponent()->SetMobility(EComponentMobility::Static);
}
void AVoyagerEcumenopolis::Remove(uint64 K)
{
    if(auto* Cell=Cells.Find(K))for(UInstancedStaticMeshComponent* Mesh:Cell->Meshes)if(Mesh){RemoveInstanceComponent(Mesh);Mesh->DestroyComponent();}
    Cells.Remove(K);
}
void AVoyagerEcumenopolis::EndPlay(const EEndPlayReason::Type Reason)
{TArray<uint64> Keys;Cells.GetKeys(Keys);for(uint64 K:Keys)Remove(K);Super::EndPlay(Reason);}
AVoyagerEcumenopolis* AVoyagerEcumenopolis::Find(const UWorld* World)
{if(World)for(TActorIterator<AVoyagerEcumenopolis> It(World);It;++It)return *It;return nullptr;}
int32 AVoyagerEcumenopolis::InstanceCount() const
{int32 N=0;for(const auto& C:Cells)for(UInstancedStaticMeshComponent* M:C.Value.Meshes)if(M)N+=M->GetInstanceCount();return N;}
void AVoyagerEcumenopolis::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);const auto* State=GetWorld()->GetGameState<AVoyagerState>();if(!State)return;
    if(BuiltSystem!=State->SystemSeed){TArray<uint64> Keys;Cells.GetKeys(Keys);for(uint64 K:Keys)Remove(K);BuiltSystem=State->SystemSeed;}
    if(BuiltSystem!=Voyager::HomeSystem)return;
    // Only the fixed road network and parks remain. No viewer-relative skyline
    // cells, horizon proxies or promotion of decorative towers into interiors.
    bool NearCapital=false;
    const FVector Centre=Voyager::SurfacePoint(BuiltSystem,0,VoyagerMetropolis::Direction(FVector2D::ZeroVector));
    const double Range=Cells.IsEmpty()?600000.:670000.;
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
        if(auto* PC=It->Get())if(const APawn* Pawn=PC->GetPawn())
        {
            const FVector Delta=Pawn->GetActorLocation()-Centre;
            if(Delta.SizeSquared()<Range*Range){NearCapital=true;break;}
            // The boulevard already has a 2.9 km render cutoff. Reuse its
            // static bodies while over the capital, never load them from orbit.
            if(!Cells.IsEmpty())
            {
                const FVector Up=Voyager::SurfaceNormal(BuiltSystem,0,Centre);
                const double Height=FVector::DotProduct(Delta,Up);
                if(Height>0. && Height<=2.5*Voyager::AtmosphereHeight &&
                   FVector::VectorPlaneProject(Delta,Up).SizeSquared()<Range*Range)
                {NearCapital=true;break;}
            }
        }
    constexpr uint64 CapitalKey=0;
    if(!NearCapital){Remove(CapitalKey);return;}
    if(Cells.Contains(CapitalKey))return;
    auto& Network=Cells.Add(CapitalKey);
    Network.Origin=Centre;
    BuildBoulevard(Network);
    for(UInstancedStaticMeshComponent* Mesh:Network.Meshes)Mesh->RegisterComponent();
}

void AVoyagerEcumenopolis::BuildBoulevard(FVoyagerUrbanCell& Cell)
{
    using namespace VoyagerMetropolis;
    UInstancedStaticMeshComponent *Road=nullptr,*Walk=nullptr,*Soil=nullptr,*Trees=nullptr;
    auto Mesh=[&](UInstancedStaticMeshComponent*& Out,const TCHAR* Asset,FLinearColor Tint,bool Solid)
    {
        if(Out)return;
        Out=NewObject<UInstancedStaticMeshComponent>(this);AddInstanceComponent(Out);Out->SetupAttachment(GetRootComponent());Out->SetRelativeLocation(Cell.Origin);
        Out->ComponentTags.Add(TEXT("UrbanInfrastructure"));
        Out->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,Asset));
        if(Out->GetStaticMesh()&&Tint.A>0)Out->SetMaterial(0,RiftVisual::Material(this,Tint));
        Out->SetMobility(EComponentMobility::Static);Out->SetCollisionProfileName(TEXT("BlockAll"));
        Out->SetCollisionEnabled(Solid?ECollisionEnabled::QueryAndPhysics:ECollisionEnabled::NoCollision);
        Out->SetCanEverAffectNavigation(false);Out->SetGenerateOverlapEvents(false);Out->SetCullDistances(220000,290000);
        Cell.Meshes.Add(Out);
    };
    auto Add=[&](UInstancedStaticMeshComponent* M,FVector At,FQuat Q,FVector Size)
    {M->AddInstance(FTransform(Q,At-Cell.Origin,Size/100.));};
    for(int32 I=0;I<RingSegments;++I)
    {
        const double A=I*UE_TWO_PI/RingSegments,B=(I+1)*UE_TWO_PI/RingSegments,Mid=(A+B)*.5;
        const FVector Up=Direction(Ring(Mid));
        Mesh(Road,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.055f,.064f,.073f),true);
        Mesh(Walk,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.38f,.39f,.37f),true);
        auto Strip=[&](double Offset,double Width,double Height,UInstancedStaticMeshComponent* M)
        {
            const FVector Start=Voyager::SurfacePoint(BuiltSystem,0,Direction(Ring(A,Offset)),Height);
            const FVector End=Voyager::SurfacePoint(BuiltSystem,0,Direction(Ring(B,Offset)),Height);
            Add(M,(Start+End)*.5,FRotationMatrix::MakeFromXZ(End-Start,Up).ToQuat(),FVector(FVector::Dist(Start,End)+8,Width,12));
        };
        Strip(0,RoadHalfWidth*2,10,Road);
        for(int32 Side:{-1,1})Strip(Side*(RoadHalfWidth+Pavement*.5),Pavement,20,Walk);
        Strip(0,12,17,Walk);
    }
    // Four tied arches. Cross roads share the same deck elevation. All
    // fixtures sit outside the travel lanes and clear the metro portals.
    UInstancedStaticMeshComponent *Arch=nullptr,*Steel=nullptr,*Ice=nullptr,*Glow=nullptr;
    Mesh(Arch,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.74f,.27f,.076f),true);
    Mesh(Steel,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.09f,.15f,.19f),true);
    Mesh(Ice,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.039f,.125f,.155f),true);
    Mesh(Glow,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.85f,.48f,.17f),false);
    Glow->SetMaterial(0,RiftVisual::Material(this,FLinearColor(1.f,.53f,.20f),true));
    // Keep the ice bed out of the underground railway. Sink the ends into
    // both banks. The small overlaps cover the chord joints on the bends.
    for(int32 I=0;I<RingSegments;++I)
    {
        const double A=I*UE_TWO_PI/RingSegments;
        const auto P=Ring(A,-12900.);
        const auto Q=Voyager::TangentRotation(Direction(P),FVector(-FMath::Sin(A),FMath::Cos(A),0)).Quaternion();
        Add(Ice,DeckPoint(P,-2460.),Q,FVector(1640,15900,90));
    }
    auto Beam=[&](UInstancedStaticMeshComponent* M,FVector A,FVector B,double W,double H)
    {
        const FVector Up=Voyager::SurfaceNormal(BuiltSystem,0,(A+B)*.5);
        Add(M,(A+B)*.5,FRotationMatrix::MakeFromXZ(B-A,Up).ToQuat(),FVector((B-A).Size()+4,W,H));
    };
    for(int32 Branch=0;Branch<4;++Branch)for(int32 Segment=0;Segment<40;++Segment)
    {
        const FVector2D A=Connector(Branch,Segment/40.),B=Connector(Branch,(Segment+1)/40.);
        const FVector Up=Direction((A+B)*.5);
        Mesh(Road,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.055f,.064f,.073f),true);
        Mesh(Walk,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.38f,.39f,.37f),true);
        auto Approach=[](FVector2D P){return DeckPoint(P,10+VoyagerTerraces::Height(P.X,P.Y,P.Size()));};
        const FVector Start=Approach(A),End=Approach(B);
        const FQuat Q=FRotationMatrix::MakeFromXZ(End-Start,Up).ToQuat();const FVector Centre=(Start+End)*.5;
        const double Length=FVector::Dist(Start,End)+24;
        Add(Road,Centre,Q,FVector(Length,RoadHalfWidth*2,12));
        for(int32 Side:{-1,1})Add(Walk,Centre+Q.GetAxisY()*(Side*(RoadHalfWidth+Pavement*.5))+Up*10,Q,FVector(Length,Pavement,12));
        Add(Walk,Centre+Up*7,Q,FVector(Length,12,2));
        if(Segment>=12 && Segment<37)
        {
            Add(Steel,Centre-Up*80,Q,FVector(Length,1940,145));
            auto Edge=[Branch](int32 Step,int32 Side,double Rise)
            {
                const double T=Step/40.;
                const FVector2D XY=Connector(Branch,T);
                const auto Tangent=(Connector(Branch,T+.001)-Connector(Branch,T-.001)).GetSafeNormal();
                return DeckPoint(XY+FVector2D(-Tangent.Y,Tangent.X)*(Side*930.),Rise);
            };
            auto ArchHeight=[](int32 Step){return 90.+3420.*(1.-FMath::Square((Step-24.5)/12.5));};
            for(int32 Side:{-1,1})
            {
                const double H=ArchHeight(Segment);
                const FVector Foot=Edge(Segment,Side,30.);
                Beam(Arch,Edge(Segment,Side,H),Edge(Segment+1,Side,ArchHeight(Segment+1)),102,122);
                Beam(Steel,Edge(Segment,Side,82),Edge(Segment+1,Side,82),40,132);
                Beam(Glow,Edge(Segment,Side,153),Edge(Segment+1,Side,153),44,9);
                if(Segment%2==0 && H>250.)
                    Beam(Steel,Foot,Edge(Segment,Side,H),22,22);
            }
        }
    }
    for(int32 LinkIndex=0;LinkIndex<LinkCount;++LinkIndex)for(int32 Segment=0;Segment<LinkSegments;++Segment)
    {
        const FVector2D A=LinkPoint(LinkIndex,double(Segment)/LinkSegments),B=LinkPoint(LinkIndex,double(Segment+1)/LinkSegments);
        const FVector Up=Direction((A+B)*.5);
        Mesh(Road,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.055f,.064f,.073f),true);
        Mesh(Walk,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.38f,.39f,.37f),true);
        const FVector Start=DeckPoint(A,10),End=DeckPoint(B,10);
        const FQuat Q=FRotationMatrix::MakeFromXZ(End-Start,Up).ToQuat();const FVector Centre=(Start+End)*.5;
        const double Length=FVector::Dist(Start,End)+12;
        Add(Road,Centre,Q,FVector(Length,RoadHalfWidth*2,12));
        for(int32 Side:{-1,1})Add(Walk,Centre+Q.GetAxisY()*(Side*(RoadHalfWidth+Pavement*.5))+Up*8,Q,FVector(Length,Pavement,12));
        Add(Walk,Centre+Up*7,Q,FVector(Length*.6,12,2));
    }
    // Groups of evergreens follow the banks. Exclude the road network,
    // existing gardens, station entrances and every occupied city block.
    UInstancedStaticMeshComponent* Pines=nullptr;
    Mesh(Pines,TEXT("/Game/Nature/Meshes/SM_Conifer.SM_Conifer"),FLinearColor(0,0,0,0),false);
    UInstancedStaticMeshComponent* Rocks=nullptr;
    Mesh(Rocks,TEXT("/Game/Nature/Meshes/SM_Boulder.SM_Boulder"),FLinearColor(0,0,0,0),false);
    FRandomStream Bank(518901);
    for(int32 Group=0;Group<108;++Group)
    {
        const auto Root=Ring(Bank.FRand()*UE_TWO_PI,Group%2?-16600.:-8150.);
        for(int32 Piece=0;Piece<7;++Piece)
        {
            const auto P=Root+FVector2D(Bank.FRandRange(-1700,1700),Bank.FRandRange(-1700,1700));
            const auto Up=Direction(P);
            if(Reserved(Up,550.))continue;
            const double Scale=Bank.FRandRange(1.1f,4.1f);
            const auto Q=Voyager::TangentRotation(Up).Quaternion()*FQuat(FVector::UpVector,Bank.FRand()*UE_TWO_PI);
            Add(Rocks,Voyager::SurfacePoint(BuiltSystem,0,Up,-Scale*35.),Q,FVector(120,100,77)*Scale);
        }
    }
    FRandomStream Grove(311229);
    for(int32 Cluster=0;Cluster<170;++Cluster)
    {
        const double Angle=Grove.FRand()*UE_TWO_PI;
        const auto Root=Ring(Angle,Grove.FRandRange(-29800.f,24000.f));
        for(int32 J=0;J<11;++J)
        {
            const auto P=Root+FVector2D(Grove.FRandRange(-3050.f,3050.f),Grove.FRandRange(-3050.f,3050.f));
            const double R=P.Size();
            if((R>35900 && R<50600) || R<26100 ||
               (FMath::Abs(P.Y)<28500 && FMath::Abs(P.X)<8200))continue;
            const FVector Up=Direction(P);
            if(Reserved(Up,500.))continue;
            const double Scale=Grove.FRandRange(.89f,2.1f);
            Add(Pines,Voyager::SurfacePoint(BuiltSystem,0,Up,-35.),
                Voyager::TangentRotation(Up).Quaternion()*FQuat(FVector::UpVector,Grove.FRand()*UE_TWO_PI),FVector(Scale*100.));
        }
    }
    for(int32 I=0;I<ParkCount;++I)
    {
        const FVector2D P=Park(I);const FVector Up=Direction(P);
        Mesh(Soil,TEXT("/Engine/BasicShapes/Cylinder.Cylinder"),FLinearColor(.10f,.17f,.075f),true);
        Mesh(Walk,TEXT("/Engine/BasicShapes/Cube.Cube"),FLinearColor(.38f,.39f,.37f),true);
        Mesh(Trees,TEXT("/Game/Nature/Meshes/SM_Broadleaf.SM_Broadleaf"),FLinearColor(0,0,0,0),false);
        const FVector Ground=Voyager::SurfacePoint(BuiltSystem,0,Up,5);const FQuat Q=Voyager::TangentRotation(Up).Quaternion();
        Add(Soil,Ground,Q,FVector(ParkRadius*2,ParkRadius*2,10));
        Add(Walk,Ground+Up*9,Q,FVector(ParkRadius*2,320,12));
        Add(Walk,Ground+Up*9,Q,FVector(320,ParkRadius*2,12));
        // Deterministic tree clusters leave the two walking paths and park entrance clear.
        for(int32 J=0;J<24;++J)
        {
            const uint32 Seed=Voyager::Hash(uint32(I*101+J)*7717u);
            const double A=(J+.5)*UE_TWO_PI/24.,Radius=ParkRadius*(.48+(Seed%33)*.01);
            const FVector Offset(FMath::Cos(A)*Radius,FMath::Sin(A)*Radius,0);
            if(FMath::Abs(Offset.X)<420||FMath::Abs(Offset.Y)<420)continue;
            const double Scale=.7+(Seed%40)*.01;
            Add(Trees,Ground+Q.RotateVector(Offset),Q*FQuat(FVector::UpVector,A),FVector(100*Scale));
        }
        for(int32 Side:{-1,1})for(int32 J=0;J<3;++J)
        {
            const FVector At=Ground+Q.RotateVector(FVector((J-1)*1100,Side*700,50));
            Add(Walk,At,Q,FVector(240,70,20));
            for(int32 Leg:{-1,1})Add(Walk,At+Q.RotateVector(FVector(Leg*85,0,-25)),Q,FVector(20,50,40));
        }
    }
}
