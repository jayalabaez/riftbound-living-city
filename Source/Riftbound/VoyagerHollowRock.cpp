#include "VoyagerHollow.h"
#include "RiftVisual.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace HollowRock
{
// Sweep a *closed* profile round the X axis. The return leg follows the wall
// of the two caves and the vault between them. Both rims share their vertices
// with the outside, including in the collision mesh.
constexpr int32 Sides=112, Outside=80, Inside=96;
constexpr double Axis=13500.;

struct FStone
{
    TArray<FVector> V,N;
    TArray<int32> Indices;

    void Triangle(int32 A,int32 B,int32 C)
    {
        const FVector Normal=FVector::CrossProduct(V[C]-V[A],V[B]-V[A]).GetSafeNormal();
        N[A]+=Normal;N[B]+=Normal;N[C]+=Normal;
        Indices.Append({A,B,C});
    }

    void Install(AVoyagerHollow* Owner,UMaterialInterface* Surface,bool Solid)
    {
        for(FVector& Normal:N)Normal.Normalize();
        auto* Mesh=NewObject<UProceduralMeshComponent>(Owner);
        Mesh->SetupAttachment(Owner->GetRootComponent());
        Mesh->SetMobility(EComponentMobility::Static);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->SetCollisionProfileName(TEXT("BlockAll"));
        Mesh->SetCollisionObjectType(ECC_WorldStatic);
        Mesh->SetCollisionEnabled(Solid?ECollisionEnabled::QueryOnly:ECollisionEnabled::NoCollision);
        Mesh->SetGenerateOverlapEvents(false);
        Mesh->bUseComplexAsSimpleCollision=true;
        // The shell streams in tens of kilometres before a ship can reach it.
        Mesh->bUseAsyncCooking=true;
        Mesh->bVisibleInRealTimeSkyCaptures=false;
        Mesh->SetMaterial(0,Surface);
        Mesh->RegisterComponent();
        Mesh->CreateMeshSection_LinearColor(0,V,Indices,N,{}, {}, {},Solid);
    }
};

double Bowl(double D)
{
    // Shallow impact basin with a raised ring of ejecta.
    return -.105*(1.-FMath::SmoothStep(.38,1.,D))+.042*FMath::Max(0.,1.-FMath::Abs(D-1.)*3.5);
}

FVector Wall(int32 Row,int32 Side)
{
    const double Angle=2.*UE_DOUBLE_PI*Side/Sides;
    const double C=FMath::Cos(Angle),S=FMath::Sin(Angle);
    const bool Outer=Row<=Outside;
    const double T=Outer?FMath::Sin(UE_DOUBLE_PI*(double(Row)/Outside-.5)):
        1.-2.*(Row-Outside)/Inside;
    const double End=FMath::SmoothStep(.72,1.,FMath::Abs(T));
    const double X=T*153000.+End*(7700.*FMath::Sin(Angle*3.+T)+3600.*FMath::Cos(Angle*7.-T*3.));
    const double Scale=FMath::Sqrt(1.-.9375*T*T);
    const FVector P(T*153000.,C*119000.*Scale,S*119000.*Scale);
    // A common radius profile near each lip keeps both walls apart even
    // where a crater and a deep cave recess coincide. Relief can perturb the
    // mouth along X but must not fold one side through the other.
    const double Sign=T<0.?-1.:1.;
    const double Rim=30200.+3050.*FMath::Sin(Angle*5.+Sign)+1700.*FMath::Cos(Angle*8.-Sign)
        +1250.*FMath::Sin(Angle*13.+2.*Sign);
    double R;
    if(Outer)
    {
        const double Warp=FMath::PerlinNoise3D(P/57000.+FVector(3.8,2.4,9.6));
        const double Ridge=FMath::Abs(FMath::PerlinNoise3D(P/20800.+FVector(.17,.52,6.7)));
        const double Grit=FMath::PerlinNoise3D(P/6840.);
        double Scar=0;
        for(const FVector& Basin:{FVector(-99000.,68000.,61000.),FVector(-74000.,-92000.,-40000.),
            FVector(21000.,-24000.,115000.),FVector(85000.,94000.,29000.),FVector(95500.,-84000.,-49000.)})
            Scar+=Bowl(FVector::Distance(P,Basin)/25700.);
        const double Relief=FMath::Clamp(.24*Warp+.18*Ridge+.092*Grit+Scar-.035,-.138,.15);
        const double Radius=Scale*(119000.+4000.*C*C-3000.*S*S)*(1.+Relief);
        R=FMath::Max(Rim+61000.*(1.-FMath::Abs(T)),Rim+(Radius-Rim)*FMath::SmoothStep(.25,.35,Scale));
    }
    else
    {
        // The throat stays broad around the navigation lights. Branching
        // alcoves cut back into either flank of the central chamber.
        const double Vault=1.-FMath::SmoothStep(.27,.595,FMath::Abs(T));
        const double Pocket=FMath::SmoothStep(.56,1.,FMath::Cos(Angle*4.+2.*T+.7));
        const double Arch=FMath::Cos(22.*T+.6*FMath::Sin(Angle*4.));
        const double Passage=23000.+3900.*Arch+5300.*Pocket;
        const double Hall=83000.+8400.*Pocket+3900.*Arch;
        const FVector Q(T*153000.,C*53000.,S*53000.);
        const double Karst=FMath::PerlinNoise3D(Q/18600.)*8900.+FMath::PerlinNoise3D(Q/5950.)*3820.;
        const double Rough=FMath::Lerp(Passage,Hall,Vault)+Karst;
        // Enforce crown clearance over the full city footprint, even in a
        // trough. Keep the cuts well inside the exterior crust.
        const double MinWall=15700.+56400.*(1.-FMath::SmoothStep(.34,.505,FMath::Abs(T)));
        R=FMath::Lerp(FMath::Clamp(Rough,MinWall,93500.),Rim,End);
        if(FMath::Abs(T)>.88)R=FMath::Min(R,Rim-12000.*(1.-FMath::Abs(T)));
    }
    return FVector(X,C*R,Axis+S*R);
}

// Faceted, prismatic deposits grow from real vertices on the inner wall.
// The dark relief and emissive tips are grouped by finish, never by shard.
void Shard(FStone& Body,FStone& Cap,FVector P,FVector Dir,double Length,double Width)
{
    FVector U,V;
    Dir.FindBestAxisVectors(U,V);
    V=Dir.Cross(U);
    const auto Edge=[&](int32 I)
    {
        const double A=I*UE_DOUBLE_PI/3.;
        return Width*(U*FMath::Cos(A)+V*FMath::Sin(A));
    };
    for(int32 I=0;I<6;++I)
    {
        const FVector E=Edge(I),F=Edge(I+1);
        const FVector Shoulder=P+Dir*(Length*.78);
        const FVector A=Shoulder+E*.67,B=Shoulder+F*.67;
        const int32 K=Body.V.Num();
        Body.V.Append({P+E,P+F,B,A});
        Body.N.AddZeroed(4);
        Body.Triangle(K,K+2,K+1);Body.Triangle(K,K+3,K+2);
        const int32 J=Cap.V.Num();
        Cap.V.Append({A,B,P+Dir*Length});
        Cap.N.AddZeroed(3);
        Cap.Triangle(J,J+2,J+1);
    }
}
}

void AVoyagerHollow::BuildRock()
{
    using namespace HollowRock;
    const double Start=FPlatformTime::Seconds();
    FStone Shell;
    constexpr int32 Count=(Outside+Inside)*Sides;
    Shell.V.Reserve(Count);
    Shell.Indices.Reserve(Count*6);
    Shell.N.AddZeroed(Count);
    for(int32 Row=0;Row<Outside+Inside;++Row)
        for(int32 I=0;I<Sides;++I)Shell.V.Add(Wall(Row,I));
    for(int32 Row=0;Row<Outside+Inside;++Row)
        for(int32 I=0;I<Sides;++I)
        {
            const int32 A=Row*Sides+I,B=Row*Sides+(I+1)%Sides;
            const int32 C=(A+Sides)%Count,D=(B+Sides)%Count;
            Shell.Triangle(A,C,B);Shell.Triangle(B,C,D);
        }
    auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Nature/Materials/M_NatureTerrain.M_NatureTerrain"));
    auto* Stone=Base?UMaterialInstanceDynamic::Create(Base,this):RiftVisual::Material(this,FLinearColor(.13f,.14f,.17f));
    if(Base&&Stone)
    {
        Stone->SetVectorParameterValue(TEXT("PlanetCenter"),FLinearColor(GetActorLocation()+FVector(0,0,Axis)));
        Stone->SetScalarParameterValue(TEXT("Family"),3.f);
        // Oxidised basalt, with the volcanic vent outside the body.
        Stone->SetScalarParameterValue(TEXT("PlanetRadius"),270000.f);
        Stone->SetVectorParameterValue(TEXT("VentDirection"),FLinearColor(0.f,0.f,-1.f));
        Stone->SetScalarParameterValue(TEXT("NormalStrength"),.88f);
        Stone->SetVectorParameterValue(TEXT("FarLandTint"),FLinearColor(.127f,.121f,.15f));
        Stone->SetScalarParameterValue(TEXT("SnowCoverage"),0.f);
    }
    Shell.Install(this,Stone,true);
    FStone Veins,Blue,Lilac;
    FRandomStream Rand(897047);
    for(int32 I=0;I<44;++I)
    {
        const int32 Row=Outside+2+Rand.RandRange(0,Inside-4);
        const int32 Side=Rand.RandRange(0,Sides-1);
        const FVector P=Shell.V[Row*Sides+Side];
        const FVector Inward=FVector(0,-P.Y,Axis-P.Z).GetSafeNormal();
        const double R=FVector::Dist(P,FVector(P.X,0,Axis));
        const bool Hall=FMath::Abs(P.X)<79000.;
        const double KeepClear=Hall?73300.:FMath::Abs(P.X)>126000.?20700.:14500.;
        const double Length=FMath::Min(R-KeepClear,Hall?14500.:8900.);
        if(Length<3100.)continue;
        for(int32 J=0;J<4;++J)
        {
            const FVector Growth=(Inward+Rand.VRand()*.45).GetSafeNormal();
            const double H=Length*(J==0?1.:Rand.FRandRange(.38f,.84f));
            Shard(Veins,I%4?Blue:Lilac,P-Inward*1800.,Growth,H+1800.,H*.14);
        }
    }
    Veins.Install(this,RiftVisual::Material(this,FLinearColor(.006f,.054f,.112f),true),true);
    Blue.Install(this,RiftVisual::Material(this,FLinearColor(.02f,.42f,.52f),true),true);
    Lilac.Install(this,RiftVisual::Material(this,FLinearColor(.27f,.13f,.61f),true),true);
    UE_LOG(LogTemp,Display,TEXT("VOYAGER HOLLOW rock triangles=%d build_ms=%.2f"),
        (Shell.Indices.Num()+Veins.Indices.Num()+Blue.Indices.Num()+Lilac.Indices.Num())/3,
        (FPlatformTime::Seconds()-Start)*1000.);
}
