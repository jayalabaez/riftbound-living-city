#pragma once
#include "VoyagerShip.h"
#include "ProceduralMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"

// Material batches shared by the procedural airframes. Geometry is built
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

// Project in aircraft space, independent of vertex order and subdivision.
// Hull UV islands in cm match the 2560 cm plate in Scripts/FleetPaint.cs.
// Other parts (seats, instruments, landing gear) use a repeating fine grain.
struct FBuilder
{
    FBatch Parts[Count];
    double Shift=0;
    bool HullAtlas=false;
    bool Lining=false; // Unmarked bulkheads inside the pressure shell.

    void Face(EFinish M,FVector A,FVector B,FVector C,FVector D,FVector Out)
    {
        Quad(M,A,B,C,D,Out,nullptr);
    }
    void SmoothFace(EFinish M,FVector A,FVector B,FVector C,FVector D,
                    FVector NA,FVector NB,FVector NC,FVector ND)
    {
        const FVector Normals[]={NA,NB,NC,ND};
        Quad(M,A,B,C,D,NA+NB+NC+ND,Normals);
    }

private:
    static void Triangles(FBatch& P,int32 I,bool Reverse)
    {
        // Unreal uses clockwise winding. A tapered panel may end in a single
        // point, so emit only the non-degenerate half in that case.
        const FVector AC=P.V[I+2]-P.V[I];
        if(!(AC^(P.V[I+1]-P.V[I])).IsNearlyZero())
            P.Tri.Append({I,Reverse?I+1:I+2,Reverse?I+2:I+1});
        if(!(AC^(P.V[I+3]-P.V[I])).IsNearlyZero())
            P.Tri.Append({I,Reverse?I+2:I+3,Reverse?I+3:I+2});
    }
    void Quad(EFinish M,FVector A,FVector B,FVector C,FVector D,FVector Out,const FVector* Normals)
    {
        FVector FaceNormal=((C-A)^(D-B)).GetSafeNormal();
        if(FaceNormal.IsNearlyZero())return;
        const bool Reverse=FaceNormal.Dot(Out)<0;
        if(Reverse)FaceNormal*=-1.;
        const FVector Weights=FaceNormal.GetAbs();
        const bool Top=Weights.Z>=FMath::Max(Weights.X,Weights.Y);
        const bool End=!Top&&Weights.X>=Weights.Y;
        const FVector U=Top||End?FVector::RightVector:-FVector::UpVector;
        const FVector V=End?-FVector::UpVector:-FVector::ForwardVector;
        const FVector2D Origin(Top?840.:2070.,900.);
        // Spend extra texels on the rear pressure door, where a player
        // stands to board. Only accept faces wholly within the decal.
        const auto OnDoor=[](FVector P)
        {
            return P.X<-540&&FMath::Abs(P.Y)<=116.&&P.Z>=-102.&&P.Z<=165.;
        };
        const bool Door=End&&FaceNormal.X<0&&OnDoor(A)&&OnDoor(B)&&OnDoor(C)&&OnDoor(D);
        auto& P=Parts[M];
        const int32 I=P.V.Num();
        const FVector Points[]={A,B,C,D};
        const bool Flip=(U^V).Dot(FaceNormal)<0;
        for(int32 J=0;J<4;++J)
        {
            const FVector& Point=Points[J];
            const FVector Normal=Normals?Normals[J].GetSafeNormal(UE_SMALL_NUMBER,FaceNormal):FaceNormal;
            // Follow increasing U at constant V, even on mirrored bevels.
            const FVector T=(V^Normal).GetSafeNormal(UE_SMALL_NUMBER,(V^FaceNormal).GetSafeNormal());
            P.T.Add(FProcMeshTangent(Flip?-T:T,Flip));
            P.V.Add(Point);
            P.N.Add(Normal);
            const FVector2D Local(Point.Dot(U),Point.Dot(V));
            if(!HullAtlas)P.UV.Add(Local/175.);
            else if(!Lining&&Door)P.UV.Add((Local*2.75+FVector2D(345.,2250.))/2560.);
            else if(Lining||(Top&&FaceNormal.Z<0)||End)
            {
                // Neutral area below the wing, also used for the belly. Keep
                // exterior emblems off ceilings, consoles and forward inlets.
                P.UV.Add((Local*.33+FVector2D(1370.,2030.))/2560.);
            }
            else P.UV.Add((Local+Origin)/2560.);
        }
        Triangles(P,I,Reverse);
    }

public:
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
    // Oval landing shoe with a rubber contact patch and a rolled metal lip.
    // Keep the old stance, ground plane and retraction envelope.
    void Skid(double X,double Y,double HalfLength,double HalfWidth,EFinish Cap=Alloy)
    {
        constexpr int32 Sides=12;
        const FVector Bottom(X,Y,-160),Top(X,Y,-140);
        auto Edge=[&](int32 I)
        {
            const double Angle=2.*UE_PI*I/Sides;
            return FVector(HalfLength*FMath::Cos(Angle),HalfWidth*FMath::Sin(Angle),0);
        };
        for(int32 I=0;I<Sides;++I)
        {
            const FVector A=Edge(I),B=Edge(I+1);
            const FVector Rim(X,Y,-151);
            Face(Charcoal,Bottom,Bottom+A*.87,Bottom+B*.87,Bottom,-FVector::UpVector);
            Face(Charcoal,Bottom+A*.87,Bottom+B*.87,Rim+B,Rim+A,A+B);
            Face(Cap,Rim+A,Rim+B,Top+B*.67,Top+A*.67,A+B+FVector(0,0,140));
            Face(Cap,Top,Top+A*.67,Top+B*.67,Top,FVector::UpVector);
        }
    }
    void Ring(EFinish M,FVector P,double L,double R0,double R1,int32 Sides=24,bool Inward=false)
    {
        if(Sides<3||FMath::IsNearlyZero(L))return;
        // Use the actual cone slope for both lengths, including return folds.
        // The closure duplicates its UV only. Light wraps through the seam.
        auto& Batch=Parts[M];
        const double Slope=(R1-R0)/L;
        for(int32 I=0;I<Sides;++I)
        {
            const int32 First=Batch.V.Num();
            for(int32 J=0;J<4;++J)
            {
                const double Turn=double(I+(J==1||J==2))/Sides;
                const double Angle=Turn*2.*UE_PI;
                const FVector R(0,FMath::Cos(Angle),FMath::Sin(Angle));
                const FVector Point=P+R*(J<2?R0:R1)+FVector(J<2?0.:L,0,0);
                Batch.V.Add(Point);
                Batch.N.Add((R-FVector(Slope,0,0)).GetSafeNormal()*(Inward?-1.:1.));
                Batch.T.Add(FProcMeshTangent(FVector(0,-R.Z,R.Y),!Inward));
                Batch.UV.Add(HullAtlas?FVector2D(2320.+Turn*200.,900.-Point.X)/2560.
                                      :FVector2D(Turn,-Point.X/175.));
            }
            Triangles(Batch,First,(L<0)!=Inward);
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

void BuildCabin(FBuilder& C,uint8 Model);
void DressCabin(AVoyagerShip* Owner,UMaterialInstanceDynamic** Mats);
void BuildHelm(FBuilder& C,uint8 Model);
void BuildSurveyHull(FBuilder& H,FBuilder& Feet,bool Long,bool Swift);
void BuildPeregrine(FBuilder& Hull,FBuilder& Legs,FBuilder& Cabin);
}
