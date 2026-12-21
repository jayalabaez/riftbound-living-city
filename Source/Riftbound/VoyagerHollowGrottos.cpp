#include "VoyagerHollow.h"
#include "RiftVisual.h"
#include "Components/PointLightComponent.h"
#include "ProceduralMeshComponent.h"

namespace
{
// One batch per mineral finish across both walks. Preserve hard facets on
// prisms and use the same faces for visibility, pawn and hull collision.
struct FGrottoFaces
{
    TArray<FVector> V,N;
    TArray<int32> Tri;
    void Face(FVector A,FVector B,FVector C,FVector Toward)
    {
        FVector Normal=(C-A).Cross(B-A).GetSafeNormal();
        if(Normal.IsNearlyZero())return;
        if(Normal.Dot(Toward)<0){Swap(B,C);Normal=-Normal;}
        const int K=V.Num();
        V.Append({A,B,C});N.Append({Normal,Normal,Normal});
        Tri.Append({K,K+1,K+2});
    }
    void Quad(FVector A,FVector B,FVector C,FVector D,FVector Toward)
    {
        Face(A,B,C,Toward);Face(C,D,A,Toward);
    }
    void Install(AVoyagerHollow* Owner,UMaterialInterface* Surface)
    {
        auto* Mesh=NewObject<UProceduralMeshComponent>(Owner);
        Mesh->SetupAttachment(Owner->GetRootComponent());
        Mesh->SetMobility(EComponentMobility::Static);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetCollisionProfileName(TEXT("BlockAll"));
        Mesh->SetCollisionObjectType(ECC_WorldStatic);
        Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Mesh->SetGenerateOverlapEvents(false);
        Mesh->bUseComplexAsSimpleCollision=true;
        Mesh->bUseAsyncCooking=true;
        Mesh->bVisibleInRealTimeSkyCaptures=false;
        Mesh->SetMaterial(0,Surface);
        Mesh->RegisterComponent();
        Mesh->CreateMeshSection_LinearColor(0,V,Tri,N,{}, {}, {},true);
    }
};
}

void AVoyagerHollow::BuildGrottos()
{
    FGrottoFaces Rock,Ore[2][3];
    for(int Side=0;Side<2;++Side)
    {
        const double S=Side?-1.:1.;
        const FName Hue=Side?TEXT("Violet"):TEXT("Cyan");
        const FRotator Flat=FRotator::ZeroRotator;
        const FVector Along(0,S,0);
        FRandomStream Rand(16787+Side);
        Part("Paving",{0,S*53100,-107},{1890,7420,210},Flat,true);
        for(int I=0;I<3;++I)
        {
            const double Y=S*(57000.+I*4300.);
            Part("Basalt",{0,Y,-28000.},{5700.+I*1770.,5700.,54600.},Flat,true,"Cylinder");
        }
        for(double Edge:{-1.,1.})
        {
            Part("Alloy",{Edge*1280.,S*49720.,54},{772,80,112},Flat,true);
            Part(Hue,{Edge*1280.,S*49720.,115},{753,86,11});
            Part("Slate",{Edge*901,S*53100,55},{75,7420,112},Flat,true);
            Part("Gold",{Edge*901,S*53100,116},{85,7420,12});
            Part(Hue,{Edge*860,S*53100,93},{12,7420,11});
            for(int J=0;J<12;++J)
            {
                Part("Alloy",{Edge*905,S*(49600.+J*630.),-113},{127,72,516});
                Part(Hue,{Edge*905,S*(49600.+J*630.),154},{62,73,32});
            }
        }
        // Each arm has a low, pinched mouth opening into a much taller
        // geode. The rocky lip turns under the deck and back to the vault.
        constexpr int Rows=30,Bays=24;
        FVector Inner[Rows+1][Bays+1],Outer[Rows+1][Bays+1];
        for(int J=0;J<=Rows;++J)
        {
            const double Y=55500.+390.*J;
            const double Expansion=FMath::SmoothStep(55500.,61500.,Y);
            for(int I=0;I<=Bays;++I)
            {
                const double A=UE_DOUBLE_PI*I/Bays;
                const double C=FMath::Cos(A),H=FMath::Sin(A);
                const double Noise=FMath::PerlinNoise2D(FVector2D(J*.24+Side*4.,I*.19));
                const double Radius=1900.+Expansion*2550.+470.*Noise+220.*FMath::Cos(A*5.+J*.44)+Rand.FRandRange(-138.f,138.f);
                const double Warp=Rand.FRandRange(-119.f,119.f);
                Inner[J][I]=FVector(C*Radius,S*(Y+Warp),H*Radius);
                Outer[J][I]=FVector(C*(Radius+1020.),S*(Y+Warp+(J==Rows?910.:0.)),H*(Radius+1280.)-1280.*FMath::Pow(C,8.));
            }
        }
        for(int J=0;J<Rows;++J)for(int I=0;I<Bays;++I)
        {
            const double A=UE_DOUBLE_PI*(I+.5)/Bays;
            const FVector Out(FMath::Cos(A),0,FMath::Sin(A));
            Rock.Quad(Inner[J][I],Inner[J+1][I],Inner[J+1][I+1],Inner[J][I+1],-Out);
            Rock.Quad(Outer[J][I],Outer[J+1][I],Outer[J+1][I+1],Outer[J][I+1],Out);
            if(!J)
            {
                Rock.Quad(Inner[0][I],Inner[0][I+1],Outer[0][I+1],Outer[0][I],-Along);
                Rock.Face(Inner[Rows][I],Inner[Rows][I+1],Along*67500.,-Along);
                Rock.Face(Outer[Rows][I],Outer[Rows][I+1],Along*68400.,Along);
            }
        }
        // The floor is a level survey cut, with a deeper irregular keel
        // anchoring the walk to the surrounding crags.
        for(int J=0;J<Rows;++J)
        {
            Rock.Quad(Inner[J][0],Inner[J][Bays],Inner[J+1][Bays],Inner[J+1][0],FVector::UpVector);
            Rock.Quad(Outer[J][0],Outer[J][Bays],Outer[J+1][Bays],Outer[J+1][0],-FVector::UpVector);
            for(int I:{0,Bays})
                Rock.Quad(Inner[J][I],Outer[J][I],Outer[J+1][I],Inner[J+1][I],FVector(I?-1:1,0,0));
        }
        Rock.Quad(Inner[0][0],Inner[0][Bays],Outer[0][Bays],Outer[0][0],-Along);
        Rock.Quad(Inner[Rows][0],Inner[Rows][Bays],Outer[Rows][Bays],Outer[Rows][0],Along);
        Rock.Face(Inner[Rows][0],Inner[Rows][Bays],Along*67500.,FVector::UpVector);
        Rock.Face(Outer[Rows][0],Outer[Rows][Bays],Along*68400.,-FVector::UpVector);
        auto Gem=[&](FVector Root,double Height,double Radius,FVector Lean)
        {
            const FVector Apex=Root+Lean+FVector(0,0,Height);
            const double Spin=Rand.FRandRange(0.f,1.f);
            auto Facet=[&](int I){const double A=Spin+UE_DOUBLE_PI*I/3.;return FVector(FMath::Cos(A),FMath::Sin(A),0);};
            for(int I=0;I<6;++I)
            {
                const FVector A=Facet(I),B=Facet(I+1),Out=A+B;
                const FVector Foot=Root+Lean*.16+FVector(0,0,Height*.18);
                const FVector Cut=Root+Lean*.68+FVector(0,0,Height*.71);
                const FVector L=Cut+A*Radius*.71,R=Cut+B*Radius*.71;
                Ore[Side][0].Quad(Root+A*Radius*.61,Root+B*Radius*.61,Foot+B*Radius,Foot+A*Radius,Out);
                Ore[Side][I%3==1?1:0].Quad(Foot+A*Radius,Foot+B*Radius,R,L,Out);
                Ore[Side][I%2?1:2].Face(L,R,Apex,Out);
            }
        };
        for(double Edge:{-1.,1.})
        {
            for(int I=0;I<19;++I)
            {
                const double Y=56600.+I*497.;
                const double W=FMath::SmoothStep(55500.,61500.,Y);
                const double X=Edge*(1250.+W*Rand.FRandRange(690.f,1960.f));
                const double H=Rand.FRandRange(340.f,1010.f)*(1.+W*.81);
                Gem({X,Y*S,-90.},H,H*.148,{Edge*Rand.FRandRange(-230.f,380.f),Rand.FRandRange(-220.f,220.f),0});
                Gem({X-Edge*158.,Y*S+150,-90.},H*.46,H*.091,{-Edge*148.,109.,0});
            }
            if(Side)
            {
                // Twin amethyst fans frame an open arch. Tips growing down from
                // the roof stay above the pedestrian clearance envelope.
                for(int I=0;I<5;++I)
                {
                    Gem({Edge*(1220.+I*158.),S*(65180.+I*190.),-100.},2060.+I*164.,262.,
                        {Edge*(-1260.+I*440.),80.,0});
                    Gem({Edge*(178.+I*323.),S*(63900.+I*328.),5450.},-2700.+I*136.,286.,
                        {Edge*(154.+I*49.),-127.,0});
                }
            }
            else
            {
                Gem({Edge*672.,S*65880.,-90.},1170.,218.,{Edge*450.,92.,0});
                Gem({Edge*514.,S*65420.,-90.},860.,218.,{Edge*118.,-170.,0});
            }
        }
        if(!Side)Gem({0,S*65600.,-90.},2690.,684.,{120.,0,0});
        // Finer outcrops break up the rock at eye level, outside the path.
        for(int I=0;I<42;++I)
        {
            const double Edge=I%2?1.:-1.;
            const double Y=Rand.FRandRange(57200.f,65100.f);
            const double X=Edge*Rand.FRandRange(798.f,1330.f);
            const double H=Rand.FRandRange(82.f,413.f);
            Gem({X,S*Y,-22.},H,H*.21,{-Edge*H*.38,67.,0});
        }
        // Edge strips end at the foot of the high crystal.
        for(double Edge:{-1.,1.})
            for(int I=0;I<31;++I)Part(Hue,{Edge*638.,S*(56420.+I*266.),2.},{11,164,5});
        if(GetNetMode()!=NM_DedicatedServer)
        {
            for(double Y:{57500.,64100.})
            {
                auto* Lamp=NewObject<UPointLightComponent>(this);
                Lamp->SetupAttachment(GetRootComponent());
                Lamp->SetRelativeLocation({0,S*Y,950});
                Lamp->SetMobility(EComponentMobility::Movable);
                Lamp->SetCastShadows(false);
                Lamp->bUseInverseSquaredFalloff=false;
                Lamp->SetLightColor(Side?FLinearColor(.53f,.23f,1.f):FLinearColor(.064f,.91f,.95f));
                Lamp->SetAttenuationRadius(6720.f);
                Lamp->SetIntensity(2.65f);
                Lamp->RegisterComponent();
            }
        }
    }
    auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Nature/Materials/M_NatureTerrain.M_NatureTerrain"));
    auto* Stone=Base?UMaterialInstanceDynamic::Create(Base,this):RiftVisual::Material(this,FLinearColor(.13f,.14f,.17f));
    if(Base&&Stone)
    {
        Stone->SetVectorParameterValue(TEXT("PlanetCenter"),FLinearColor(GetActorLocation()));
        Stone->SetScalarParameterValue(TEXT("PlanetRadius"),76000.f);
        Stone->SetScalarParameterValue(TEXT("Family"),4.f);
        Stone->SetScalarParameterValue(TEXT("NormalStrength"),.9f);
    }
    Rock.Install(this,Stone);
    const FLinearColor Shades[2][3]={
        {{.003f,.046f,.067f},{.008f,.206f,.25f},{.064f,.63f,.67f}},
        {{.053f,.018f,.117f},{.19f,.047f,.34f},{.49f,.22f,.85f}}};
    for(int Side=0;Side<2;++Side)
        for(int I=0;I<3;++I)
        {
            auto* Crystal=RiftVisual::Material(this,Shades[Side][I],true);
            if(Crystal)Crystal->SetScalarParameterValue(TEXT("Glow"),I==0?.14f:I==1?.41f:.85f);
            Ore[Side][I].Install(this,Crystal);
        }
}
