#include "VoyagerHollow.h"
#include "VoyagerHollowLayout.h"
#include "VoyagerCharacter.h"
#include "VoyagerLifts.h"
#include "VoyagerResidential.h"
#include "Components/TextRenderComponent.h"
#include "VoyagerGameMode.h"
#include "RiftVisual.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

// One disposable component batch per occupied storey. Components are held
// by the owning actor until eviction. Shared lobby shells never enter this set.
struct FHollowInterior
{
    TMap<FName,TObjectPtr<UInstancedStaticMeshComponent>> Groups;
    TArray<TWeakObjectPtr<UActorComponent>> Extras;
    void Evict()
    {
        for(auto& Pair:Groups)if(IsValid(Pair.Value))Pair.Value->DestroyComponent();
        for(auto& Item:Extras)if(Item.IsValid())Item->DestroyComponent();
    }
};

namespace
{
    FLinearColor FinishColor(FName Id)
    {
        if(Id=="Walnut"||Id=="Wood")return {.34f,.145f,.059f};
        if(Id=="Linen")return {.62f,.56f,.44f};
        if(Id=="Clay")return {.53f,.157f,.064f};
        if(Id=="Leather")return {.12f,.21f,.196f};
        if(Id=="Rug")return {.052f,.14f,.185f};
        if(Id=="Porcelain")return {.79f,.76f,.65f};
        if(Id=="Ink")return {.035f,.047f,.065f};
        if(Id=="Brass")return {.55f,.315f,.112f};
        if(Id=="Leaf")return {.053f,.23f,.075f};
        if(Id=="Glass")return {.012f,.066f,.094f};
        if(Id=="Pearl")return {.64f,.62f,.52f};
        if(Id=="Gold")return {.48f,.201f,.067f};
        if(Id=="Paving")return {.185f,.204f,.228f};
        if(Id=="Alloy")return {.32f,.385f,.416f};
        if(Id=="Basalt")return {.061f,.049f,.077f};
        if(Id=="Jade")return {.028f,.25f,.14f};
        if(Id=="Amber")return {1.f,.35f,.066f};
        if(Id=="Cyan")return {.036f,.66f,.79f};
        if(Id=="White")return {.84f,.78f,.58f};
        if(Id=="Violet")return {.42f,.16f,.96f};
        return {.043f,.063f,.086f};
    }
}

AVoyagerHollow::AVoyagerHollow()
{
    PrimaryActorTick.bCanEverTick=true;
    PrimaryActorTick.bStartWithTickEnabled=false;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("HollowOrigin")));
    GetRootComponent()->SetMobility(EComponentMobility::Static);
}

void AVoyagerHollow::Part(FName Finish,FVector Local,FVector SizeCm,FRotator Rotation,bool Solid,FName Shape)
{
    if(!Solid&&GetNetMode()==NM_DedicatedServer)return;
    const FName Key(*FString::Printf(TEXT("%s_%s_%d"),*Shape.ToString(),*Finish.ToString(),int32(Solid)));
    auto& Mesh=(Staging?Staging->Groups:Groups).FindOrAdd(Key);
    if(!Mesh)
    {
        const FString Asset=FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"),*Shape.ToString(),*Shape.ToString());
        UStaticMesh* Model=LoadObject<UStaticMesh>(nullptr,*Asset);
        if(!Model)return;
        Mesh=NewObject<UInstancedStaticMeshComponent>(this,Staging?NAME_None:Key);
        Mesh->SetupAttachment(GetRootComponent());
        Mesh->SetMobility(EComponentMobility::Static);
        Mesh->SetStaticMesh(Model);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetGenerateOverlapEvents(false);
        Mesh->SetCollisionProfileName(TEXT("BlockAll"));
        Mesh->SetCollisionObjectType(ECC_WorldStatic);
        Mesh->SetCollisionEnabled(Solid?ECollisionEnabled::QueryOnly:ECollisionEnabled::NoCollision);
        const bool Glow=Finish=="Cyan"||Finish=="Amber"||Finish=="White"||Finish=="Violet";
        Mesh->SetCastShadow(Solid);
        const FLinearColor Tint=FinishColor(Finish);
        UMaterialInstanceDynamic* Mat=nullptr;
        if(Finish=="Barrier")
        {
            Mesh->SetHiddenInGame(true);
            Mesh->SetCastShadow(false);
            Mesh->SetCollisionResponseToChannel(ECC_Visibility,ECR_Ignore);
        }
        if(Staging&&!Glow&&Finish!="Barrier"&&Finish!="Paving"&&Finish!="Pearl"&&Finish!="Basalt")
        {
            const float Type=Finish=="Walnut"||Finish=="Wood"?1.f:Finish=="Brass"||Finish=="Alloy"?2.f:
                Finish=="Linen"||Finish=="Rug"||Finish=="Leather"?3.f:4.f;
            if(auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_VoyagerInterior.M_VoyagerInterior")))
            {
                Mat=UMaterialInstanceDynamic::Create(Base,this);
                Mat->SetVectorParameterValue(TEXT("Tint"),Tint);
                Mat->SetScalarParameterValue(TEXT("SurfaceType"),Type);
                Mat->SetScalarParameterValue(TEXT("BumpStrength"),.07f);
            }
        }
        if(Finish=="Paving"||Finish=="Pearl"||Finish=="Basalt")
            if(auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_AsterionConcrete.M_AsterionConcrete")))
            {
                Mat=UMaterialInstanceDynamic::Create(Base,this);
                Mat->SetVectorParameterValue(TEXT("Tint"),Tint);
            }
        if(Finish=="Glass"||Finish=="Facade")
            if(auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Materials/M_VoyagerArchitecture.M_VoyagerArchitecture")))
            {
                Mat=UMaterialInstanceDynamic::Create(Base,this);
                const bool Cool=Finish=="Glass";
                Mat->SetVectorParameterValue(TEXT("Tint"),Cool?Tint:FinishColor("Alloy"));
                Mat->SetVectorParameterValue(TEXT("WindowTint"),Cool?FLinearColor(.19f,.64f,.82f):FLinearColor(1.f,.56f,.21f));
                Mat->SetScalarParameterValue(TEXT("PanelSize"),Cool?5.f:6.75f);
                Mat->SetScalarParameterValue(TEXT("WindowGlow"),Cool?.34f:.42f);
            }
        if(!Mat)Mat=RiftVisual::Material(this,Tint,Glow);
        if(Mat&&Glow)Mat->SetScalarParameterValue(TEXT("Glow"),Finish=="White"?1.1f:2.f);
        Mesh->SetMaterial(0,Mat);
    }
    Pending.FindOrAdd(Key).Emplace(Rotation,Local,SizeCm*.01);
}

void AVoyagerHollow::Flush()
{
    for(auto& Batch:Pending)
    {
        auto* Mesh=(Staging?Staging->Groups:Groups).FindChecked(Batch.Key).Get();
        Mesh->AddInstances(Batch.Value,false,false,false);
        if(!Mesh->IsRegistered())Mesh->RegisterComponent();
    }
    Pending.Reset();
}

void AVoyagerHollow::Stream(double Distance)
{
    const double Begin=FPlatformTime::Seconds();
    if(!bRock){BuildRock();bRock=true;}
    else if(!bPort&&Distance<4200000.){BuildPort();bPort=true;}
    else if(!bCity&&Distance<2700000.){BuildCity();bCity=true;SetActorTickEnabled(true);}
    else return;
    Flush();
    int32 Count=0;
    for(const auto& Entry:Groups)if(Entry.Value)Count+=Entry.Value->GetInstanceCount();
    UE_LOG(LogTemp,Display,TEXT("VOYAGER VESPER streaming stage=%d instances=%d batches=%d install_ms=%.2f"),
        bCity?3:bPort?2:1,Count,Groups.Num(),(FPlatformTime::Seconds()-Begin)*1000.);
}

void AVoyagerHollow::Tick(float Delta)
{
    Super::Tick(Delta);
    InteriorCooldown-=Delta;
    if(InteriorCooldown<=0)
    {
        UpdateInteriors();
        InteriorCooldown=.15f;
    }
    if(GetNetMode()==NM_DedicatedServer)return;
    FVector Local(1.e8,0.,0.);
    for(auto It=GetWorld()->GetPlayerControllerIterator();It;++It)
        if(const auto* PC=It->Get();PC&&PC->IsLocalController()&&PC->GetPawn())
        {
            Local=PC->GetPawn()->GetActorLocation()-GetActorLocation();
            break;
        }
    const bool Near=Local.SizeSquared()<FMath::Square(150000.);
    if(Near||bPeople)UpdateFolk(Delta,Local);
    bPeople=Near;
}

void AVoyagerHollow::BuildPort()
{
    BuildGrottos();
    const FRotator Flat=FRotator::ZeroRotator;
    Part("Basalt",{0,0,-640},{100000,100000,1280},Flat,true,"Cylinder");
    Part("Slate",{0,0,-1920},{98000,98000,1440},Flat,false,"Cylinder");
    Part("Gold",{0,0,-1030},{100260,100260,170},Flat,false,"Cylinder");
    Part("Cyan",{0,0,-1330},{99960,99960,54},Flat,false,"Cylinder");
    // Reinforced perimeter, anchor buttresses and lights below the floating port.
    for(int32 I=0;I<96;++I)
    {
        if(I==24||I==72)continue;
        const FRotator R(0,I*3.75,0);
        const FVector Out=R.Vector();
        Part("Alloy",Out*49720+FVector(0,0,54),{80,3290,112},R,true);
        Part("Amber",Out*49720+FVector(0,0,115),{85,3090,11},R);
        if(I%4==0)
        {
            Part("Slate",Out*44900-FVector(0,0,34700),{3480,2580,68000},R);
            Part("Gold",Out*44900-FVector(0,0,4200),{3820,3050,3200},R);
        }
    }
    const FVector Pad(-23500,0,0);
    Part("Slate",Pad+FVector(0,0,1),{8800,8800,2},Flat,false,"Cylinder");
    for(int I=0;I<48;++I)
    {
        const FRotator R(0,I*7.5,0);
        Part(I%4==0?"White":"Cyan",Pad+R.Vector()*3970.+FVector(0,0,3),{40,466,3},R);
        Part("Gold",Pad+R.Vector()*4170.+FVector(0,0,3),{135,512,3},R);
    }
    for(double Side:{-1.,1.})
    {
        Part("White",Pad+FVector(0,Side*1340.,3),{2900,38,3});
        for(int I=0;I<17;++I)
            Part("Amber",{-19000.+I*220.,Side*140.,3},{142,13,3},FRotator(0,-Side*32,0));
    }
    // A fan of inlaid approach lanes ties both markets to the pad.
    for(double S:{-1.,1.})
    {
        for(int32 I=0;I<20;++I)
        {
            const FVector Mid(-21600.+I*285.,S*(3920.+I*386.),.8);
            Part("Paving",Mid,{473.,1160.,1.5},FRotator(0,S*53.56,0));
            for(double Edge:{-1.,1.})
                Part(I%5?"Gold":"Amber",Mid+FVector(-S*Edge*440.,Edge*325.,1.3),{438.,20.,1.1},FRotator(0,S*53.56,0));
        }
    }
    // A segmented lighthouse at each lip and matching guide lights inside.
    for(double Gate:{-1.,1.})
    {
        for(int32 I=0;I<36;++I)
        {
            const FRotator R(0,0,I*10.);
            const FVector At=FVector(Gate*171000.,0.,13500.)+R.RotateVector({0,0,18000});
            Part("Slate",At,{540,3210,860},R,true);
            Part("Gold",At+R.RotateVector({0,0,430}),{596,3040,150},R);
            Part(I%9==0?"White":"Cyan",At+R.RotateVector({0,0,-320}),{592,2710,155},R);
            if(!(I%3))Part("Alloy",At-FVector(Gate*19000.,0,0),{38000,364,468},R,true);
        }
        for(int32 I=0;I<10;++I)for(double Side:{-1.,1.})
        {
            const FVector At(Gate*(161000.-I*12200.),Side*9100.,8060.);
            Part("Slate",At,{1440,440,425},Flat,true);
            Part("Cyan",At+FVector(0,0,222),{1180,270,35});
            Part("Amber",At+FVector(Gate*725.,0,0),{42,305,262});
        }
    }
    if(GetNetMode()==NM_DedicatedServer)return;
    auto Lamp=[&](FVector At,FLinearColor Color,float Radius,float Intensity)
    {
        auto* Light=NewObject<UPointLightComponent>(this);
        Light->SetupAttachment(GetRootComponent());
        Light->SetRelativeLocation(At);
        Light->SetMobility(EComponentMobility::Movable);
        Light->SetCastShadows(false);
        Light->bUseInverseSquaredFalloff=false;
        Light->SetAttenuationRadius(Radius);
        Light->SetLightColor(Color);
        Light->SetIntensity(Intensity);
        Light->SetLightFalloffExponent(2.f);
        Light->RegisterComponent();
    };
    for(double Side:{-1.,1.})
    {
        Lamp({Side*117000.,0,14500},{.19f,.63f,1.f},69000,1.05f);
        Lamp({-18000,Side*23200.,24000},{1.f,.63f,.38f},51500,.83f);
    }
    Lamp({7800,0,34400},{.18f,.69f,1.f},92500,1.66f);
    Lamp({-24600,0,5800},{.42f,.72f,1.f},23500,.74f);
}

void AVoyagerHollow::Sign(const TCHAR* Text,FVector Local,FRotator Rotation,float Size)
{
    if(GetNetMode()==NM_DedicatedServer)return;
    auto* Label=NewObject<UTextRenderComponent>(this);
    Label->SetupAttachment(GetRootComponent());
    Label->SetRelativeLocationAndRotation(Local,Rotation);
    Label->SetWorldSize(Size);
    Label->SetHorizontalAlignment(EHTA_Center);
    Label->SetVerticalAlignment(EVRTA_TextCenter);
    Label->SetCastShadow(false);
    Label->SetCullDistance(Staging?6500.f:15000.f);
    Label->SetText(FText::FromString(Text));
    Label->RegisterComponent();
    if(Staging)Staging->Extras.Add(Label);
}

bool AVoyagerHollow::HasRooms(int32 Index,int32 Floor)const
{
    return Interiors.Contains(Index*32+Floor);
}
int32 AVoyagerHollow::ActiveRooms() const{return Interiors.Num();}

void AVoyagerHollow::UpdateInteriors()
{
    using namespace VoyagerHollow;
    UWorld* World=GetWorld();
    if(World->GetNetMode()!=NM_Client)StreamLifts(World);
    TArray<int32,TInlineAllocator<8>> Wanted;
    for(auto It=World->GetPlayerControllerIterator();It;++It)
    {
        const auto* PC=It->Get();
        const auto* Walker=PC?Cast<AVoyagerCharacter>(PC->GetPawn()):nullptr;
        if(!Walker)continue;
        int32 Floor=0;
        const int32 Index=FindTower(Walker->GetActorLocation(),Floor,1000.);
        if(Index==INDEX_NONE)continue;
        if(const auto* Lift=AVoyagerLifts::ForPawn(Walker);Lift&&Lift->City==LiftCity)
            for(const auto& Car:Lift->Cars)if(Car.Riders.Contains(Walker))Floor=Car.To;
        // Keep the lobby active while a passenger is upstairs. Load the
        // destination during travel, without preparing intermediate floors.
        Wanted.AddUnique(Index*32);
        if(Floor>0&&Floor<Tower(Index)->FloorCount)Wanted.AddUnique(Index*32+Floor);
    }
    for(auto It=Interiors.CreateIterator();It;++It)if(!Wanted.Contains(It.Key()))
    {
        It.Value()->Evict();
        It.RemoveCurrent();
    }
    for(int32 Key:Wanted)if(!Interiors.Contains(Key))
    {
        const double Start=FPlatformTime::Seconds();
        const int32 Index=Key/32,Floor=Key%32;
        auto& Batch=Interiors.Add(Key,MakeShared<FHollowInterior>());
        Staging=Batch.Get();
        BuildRooms(Index,Floor);
        Flush();
        Staging=nullptr;
        const auto& B=*Tower(Index);
        if(GetNetMode()!=NM_DedicatedServer)
        {
            auto Light=[&](double X,double Y,double Z,float Radius,float Value,FLinearColor Tint)
            {
                auto* Lamp=NewObject<UPointLightComponent>(this);
                Lamp->SetupAttachment(GetRootComponent());
                Lamp->SetRelativeLocation(B.Floor-Origin+B.Rotation.RotateVector({X,Y,Z+Floor*B.FloorHeight}));
                Lamp->SetMobility(EComponentMobility::Movable);
                Lamp->SetCastShadows(false);
                Lamp->bUseInverseSquaredFalloff=false;
                Lamp->SetLightColor(Tint);
                Lamp->SetIntensity(Value);
                Lamp->SetAttenuationRadius(Radius);
                Lamp->SetMaxDrawDistance(5300);
                Lamp->RegisterComponent();
                Batch->Extras.Add(Lamp);
            };
            const FLinearColor Warm(1.f,.746f,.51f),Cool(.55f,.82f,1.f);
            Light(0,-B.Depth*.5+405,279,1670,2.8f,Cool);
            if(!Floor)
            {
                Light(0,275,433,2210,4.f,Warm);
                for(double S:{-1.,1.})Light(S*B.Width*.31,-344,415,1560,2.4f,Cool);
            }
            else
            {
                Light(0,0,306,2570,2.f,Cool);
                for(int32 N=0;N<8;++N)
                {
                    auto Unit=VoyagerResidential::Unit(B.Width,B.Depth,N);
                    Light(Unit.X(),Unit.Y(),311,1530,2.35f,Warm);
                }
            }
        }
        UE_LOG(LogTemp,Verbose,TEXT("VESPER interior tower=%d floor=%d groups=%d ms=%.3f"),
            Index,Floor,Batch->Groups.Num(),(FPlatformTime::Seconds()-Start)*1000.);
    }
}

void AVoyagerHollow::EndPlay(const EEndPlayReason::Type Reason)
{
    if(GetWorld()&&Reason==EEndPlayReason::Destroyed)VoyagerHollow::ReleaseLifts(GetWorld());
    Interiors.Reset();
    Super::EndPlay(Reason);
}
