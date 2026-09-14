#include "VoyagerEcumenopolis.h"
#include "VoyagerUrbanLayout.h"
#include "VoyagerGameMode.h"
#include "VoyagerSettlement.h"
#include "RiftVisual.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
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
int32 AVoyagerEcumenopolis::InstanceCount() const
{int32 N=0;for(const auto& C:Cells)for(UInstancedStaticMeshComponent* M:C.Value.Meshes)if(M)N+=M->GetInstanceCount();return N;}
void AVoyagerEcumenopolis::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);const auto* State=GetWorld()->GetGameState<AVoyagerState>();if(!State)return;
    if(BuiltSystem!=State->SystemSeed){TArray<uint64> Keys;Cells.GetKeys(Keys);for(uint64 K:Keys)Remove(K);BuiltSystem=State->SystemSeed;}
    if(BuiltSystem!=Voyager::HomeSystem)return;
    TMap<uint64,double> Fine,Coarse;TArray<FVector> Views;
    for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
        if(auto* PC=It->Get())if(APawn* Pawn=PC->GetPawn())if(Views.Num()<4&&Voyager::NearestPlanet(BuiltSystem,Pawn->GetActorLocation())==Voyager::HomePlanet)Views.Add(Pawn->GetActorLocation());
    for(FVector View:Views)
    {
        const double Altitude=Voyager::SurfaceAltitude(BuiltSystem,0,View);if(Altitude>3000000)continue;
        const FVector Up=Voyager::SurfaceNormal(BuiltSystem,0,View);
        for(int32 Level:{VoyagerUrban::FineLevel,VoyagerUrban::CoarseLevel})
        {
            if(Level==VoyagerUrban::FineLevel&&Altitude>180000)continue;
            int32 Face;double U,V;VoyagerUrban::Address(Up,Face,U,V);
            const int32 Count=1<<Level,CX=FMath::FloorToInt((U+1)*.5f*Count),CY=FMath::FloorToInt((V+1)*.5f*Count);
            auto& Candidates=Level==VoyagerUrban::FineLevel?Fine:Coarse;
            for(int32 Y=-2;Y<=2;++Y)for(int32 X=-2;X<=2;++X)
            {
                // Reproject over the cube edge, retaining one canonical address.
                const FVector D=VoyagerUrban::Direction(Face,-1+(CX+X+.5f)*2.0f/Count,-1+(CY+Y+.5f)*2.0f/Count);
                int32 F;double A,B;VoyagerUrban::Address(D,F,A,B);
                const uint64 K=VoyagerUrban::Key(F,Level,FMath::Clamp(FMath::FloorToInt((A+1)*.5f*Count),0,Count-1),FMath::Clamp(FMath::FloorToInt((B+1)*.5f*Count),0,Count-1));
                const double Distance=FVector::DistSquared(View,Voyager::SurfacePoint(BuiltSystem,0,VoyagerUrban::CellDirection(K)));
                if(auto* Existing=Candidates.Find(K))*Existing=FMath::Min(*Existing,Distance);else Candidates.Add(K,Distance);
            }
        }
    }
    TArray<uint64> Wanted;
    auto Append=[&](const TMap<uint64,double>& Candidates,int32 Limit)
    {TArray<uint64> Order;Candidates.GetKeys(Order);Order.Sort([&](uint64 A,uint64 B){return Candidates[A]==Candidates[B]?A<B:Candidates[A]<Candidates[B];});if(Order.Num()>Limit)Order.SetNum(Limit);Wanted.Append(Order);};
    Append(Fine,VoyagerUrban::MaxFineCells);Append(Coarse,VoyagerUrban::MaxCoarseCells);
    TArray<uint64> Existing;Cells.GetKeys(Existing);for(uint64 K:Existing)if(!Wanted.Contains(K))Remove(K);
    int32 Built=0;for(uint64 K:Wanted)if(!Cells.Contains(K)){Build(K);if(++Built>=2)break;}
}
void AVoyagerEcumenopolis::Build(uint64 K)
{
    const bool Fine=VoyagerUrban::Level(K)==VoyagerUrban::FineLevel;
    FVoyagerUrbanCell Cell;Cell.Origin=Voyager::SurfacePoint(BuiltSystem,0,VoyagerUrban::CellDirection(K));
    static const TCHAR* Shapes[]={TEXT("Cube"),TEXT("Cylinder"),TEXT("Cone"),TEXT("Sphere")};
    for(int32 I=0;I<4;++I)
    {
        auto* M=NewObject<UInstancedStaticMeshComponent>(this);AddInstanceComponent(M);M->SetupAttachment(GetRootComponent());M->SetRelativeLocation(Cell.Origin);
        M->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,*FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"),Shapes[I],Shapes[I])));
        auto* Base=LoadObject<UMaterialInterface>(nullptr,Fine?TEXT("/Game/Materials/M_VoyagerArchitecture.M_VoyagerArchitecture"):TEXT("/Game/Urban/M_UrbanSkyline.M_UrbanSkyline"));
        auto* Mat=Base?UMaterialInstanceDynamic::Create(Base,this):RiftVisual::Material(this,FLinearColor(.28f,.32f,.36f));
        Mat->SetVectorParameterValue(TEXT("Tint"),I==1?FLinearColor(.19f,.27f,.30f):FLinearColor(.28f,.29f,.28f));Mat->SetScalarParameterValue(TEXT("WindowGlow"),.12f);
        const FVector Center=Voyager::PlanetCenter(BuiltSystem,0);Mat->SetVectorParameterValue(TEXT("PlanetCenter"),FLinearColor(float(Center.X),float(Center.Y),float(Center.Z)));Mat->SetScalarParameterValue(TEXT("PlanetRadius"),float(Voyager::PlanetRadius(BuiltSystem,0)));M->SetMaterial(0,Mat);
        M->SetMobility(EComponentMobility::Static);M->SetCollisionProfileName(TEXT("BlockAll"));M->SetCollisionObjectType(ECC_WorldStatic);
        M->SetCollisionEnabled(Fine?ECollisionEnabled::QueryAndPhysics:ECollisionEnabled::NoCollision);M->SetGenerateOverlapEvents(false);M->SetCanEverAffectNavigation(false);
        M->SetCullDistances(Fine?220000:700000,Fine?290000:2400000);M->SetCastShadow(Fine);Cell.Meshes.Add(M);
    }
    const double Span=Voyager::PlanetRadius(BuiltSystem,0)*2.0f/(1<<VoyagerUrban::Level(K))/VoyagerUrban::Blocks;
    for(int32 Y=0;Y<8;++Y)for(int32 X=0;X<8;++X)
    {
        const FVector Up=VoyagerUrban::CellDirection(K,(X+.5f)/8.,(Y+.5f)/8.);
        // Existing detailed cities, their approaches, and the original north-pole pad
        // have precedence over skyline geometry. Never bury an entrance or ship.
        if(AVoyagerSettlement::IsWithinSite(BuiltSystem,0,Up,18000)||FVector::Dist(Up,FVector::UpVector)*Voyager::PlanetRadius(BuiltSystem,0)<15000)continue;
        const FVector Floor=Voyager::SurfacePoint(BuiltSystem,0,Up);
        // Coarse districts are horizon impostors, kept away from the close ring by
        // per-instance fade. They never supply collision or authoritative buildings.
        const uint32 Seed=VoyagerUrban::BuildingSeed(K,X,Y);const int32 Style=Seed%6;
        const double Width=Span*(Fine?.53f:.42f),Height=6000.+(Seed%36000);
        const FQuat Q=Voyager::TangentRotation(Up).Quaternion();
        auto Part=[&](int32 Shape,FVector Offset,FVector Size)
        {Cell.Meshes[Shape]->AddInstance(FTransform(Q,Floor+Q.RotateVector(Offset)-Cell.Origin,Size/100.));};
        if(Style==0){Part(0,FVector(0,0,Height*.32f),FVector(Width,Width,Height*.64f));Part(0,FVector(0,0,Height*.82f),FVector(Width*.58f,Width*.58f,Height*.36f));}
        else if(Style==1){Part(1,FVector(0,0,Height*.5f),FVector(Width,Width,Height));Part(2,FVector(0,0,Height+Width*.15f),FVector(Width,Width,Width*.3f));}
        else if(Style==2){for(int32 Side:{-1,1})Part(0,FVector(Side*Width*.3f,0,Height*.5f),FVector(Width*.37f,Width*.65f,Height));Part(0,FVector(0,0,Height*.72f),FVector(Width,Width*.3f,Width*.14f));}
        else if(Style==3){for(int32 Tier=0;Tier<4;++Tier)Part(0,FVector(0,0,Height*(Tier+.5f)/4),FVector(Width*(1-Tier*.17f),Width*(1-Tier*.17f),Height/4));}
        else if(Style==4){Part(0,FVector(0,0,Height*.18f),FVector(Width,Width,Height*.36f));Part(3,FVector(0,0,Height*.36f),FVector(Width*.85f,Width*.85f,Width*.6f));}
        else{Part(0,FVector(0,0,Height*.45f),FVector(Width*.65f,Width,Height*.9f));Part(2,FVector(0,0,Height),FVector(Width*.7f,Width*.7f,Height*.2f));}
    }
    for(UInstancedStaticMeshComponent* M:Cell.Meshes)M->RegisterComponent();Cells.Add(K,MoveTemp(Cell));
}
