#pragma once
#include "VoyagerShip.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

// Material batches shared by the two procedural airframes. Geometry is built
// once on spawn. No triangles are used for flight or boarding collision.
namespace VoyagerDeck::Geometry
{
enum EFinish {Ivory,Charcoal,Alloy,Teal,Seat,Brass,Strip,Ice,Amber,Window,DriveBlue,Linen,Quilt,Count};
struct FBatch
{
    TArray<FVector> V,N;
    TArray<int32> Tri;
    TArray<FVector2D> UV;
    TArray<FProcMeshTangent> T;
};

// Clockwise Unreal triangles, outward normals, UV repeat in local metres.
struct FBuilder
{
    FBatch Parts[Count];
    double Shift=0;
    void Face(EFinish M,FVector A,FVector B,FVector C,FVector D,FVector Out)
    {
        auto& P=Parts[M];
        const FVector U=(B-A).GetSafeNormal();
        FVector Normal=FVector::CrossProduct(U,D-A).GetSafeNormal();
        const bool Reverse=FVector::DotProduct(Normal,Out)<0;
        if(Reverse)Normal*=-1.;
        const FVector V=FVector::CrossProduct(Normal,U);
        const int32 I=P.V.Num();
        for(const FVector& Point:{A,B,C,D})
        {
            P.V.Add(Point);P.N.Add(Normal);P.T.Add(FProcMeshTangent(U,false));
            P.UV.Add(FVector2D(Point.Dot(U),Point.Dot(V))/175.);
        }
        if(Reverse)P.Tri.Append({I,I+1,I+2,I,I+2,I+3});
        else P.Tri.Append({I,I+2,I+1,I,I+3,I+2});
    }
    void Block(EFinish M,FVector P,FVector Size,FQuat R=FQuat::Identity)
    {
        P.X+=Shift;
        const FVector X=R.GetAxisX()*Size.X*.5,Y=R.GetAxisY()*Size.Y*.5,Z=R.GetAxisZ()*Size.Z*.5;
        for(double S:{-1.,1.})
        {
            const FVector A=P+X*S,B=P+Y*S,C=P+Z*S;
            Face(M,A-Y-Z,A+Y-Z,A+Y+Z,A-Y+Z,X*S);
            Face(M,B-X-Z,B+X-Z,B+X+Z,B-X+Z,Y*S);
            Face(M,C-X-Y,C+X-Y,C+X+Y,C-X+Y,Z*S);
        }
    }
    // Inset the upper and lower fabric panels and round the four corners.
    void Cushion(EFinish M,FVector P,FVector Size)
    {
        P.X+=Shift;
        const double X=Size.X*.5,Y=Size.Y*.5,H=Size.Z*.5;
        const FVector Corners[]={{X-6,Y,0},{-X+6,Y,0},{-X,Y-6,0},{-X,6-Y,0},
            {6-X,-Y,0},{X-6,-Y,0},{X,6-Y,0},{X,Y-6,0}};
        for(double Sign:{-1.,1.})
        {
            const FVector Z(0,0,Sign*H);
            auto Inset=[&](FVector V){return P+V*FVector(1.-5./X,1.-5./Y,1.)+Z;};
            for(int I=0;I<8;++I)
            {
                const auto A=Corners[I],B=Corners[(I+1)%8];
                Face(M,P+A,P+B,Inset(B),Inset(A),A+B+Z);
            }
            for(int I=0;I<3;++I)
                Face(M,Inset(Corners[0]),Inset(Corners[1+I*2]),Inset(Corners[2+I*2]),Inset(Corners[3+I*2]),Z);
        }
    }
    void Beam(EFinish M,FVector A,FVector B,double Gauge,double Height)
    {
        const FQuat R=FRotationMatrix::MakeFromX(B-A).ToQuat();
        Block(M,(A+B)*.5,{(B-A).Size(),Gauge,Height},R);
    }
    void Ring(EFinish M,FVector P,double L,double R0,double R1,int32 Sides=24)
    {
        for(int32 I=0;I<Sides;++I)
        {
            auto Unit=[&](int32 J){const double A=2*UE_PI*J/Sides;return FVector(0,FMath::Cos(A),FMath::Sin(A));};
            const FVector A=Unit(I),B=Unit(I+1),End=P+FVector(L,0,0);
            Face(M,P+A*R0,P+B*R0,End+B*R1,End+A*R1,A+B);
        }
    }
    UProceduralMeshComponent* Finish(AVoyagerShip* Owner,USceneComponent* Root,UMaterialInstanceDynamic** Mats)
    {
        auto* Mesh=NewObject<UProceduralMeshComponent>(Owner);
        Mesh->SetupAttachment(Root);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetGenerateOverlapEvents(false);
        Mesh->SetCanEverAffectNavigation(false);
        for(int32 I=0;I<Count;++I)
        {
            auto& P=Parts[I];
            if(P.V.IsEmpty())continue;
            Mesh->CreateMeshSection_LinearColor(I,P.V,P.Tri,P.N,P.UV,TArray<FLinearColor>(),P.T,false);
            Mesh->SetMaterial(I,Mats[I]);
        }
        Mesh->RegisterComponent();
        return Mesh;
    }
};

void BuildPeregrine(FBuilder& Hull,FBuilder& Legs,FBuilder& Cabin);
}
