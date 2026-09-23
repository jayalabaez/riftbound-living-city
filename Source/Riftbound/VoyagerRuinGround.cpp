#include "VoyagerRuinGround.h"
#include "VoyagerCityPlan.h"
#include "VoyagerData.h"

void FVoyagerRuinGround::Init(int32 System,int32 Planet,const FVector& Origin,const FQuat& Rotation,double HalfWidth,double HalfDepth,
    double InFloorHeight,int32 InStanding,double ReachCm)
{
    HalfW=FMath::Clamp(HalfWidth,0.,20000.);HalfD=FMath::Clamp(HalfDepth,0.,20000.);
    FloorHeight=FMath::Clamp(InFloorHeight,100.,2000.);Standing=FMath::Clamp(InStanding,0,64);
    Apron=VoyagerCityPlan::FoundationEdgeCm;
    // One square lattice centred on the building covers everything within reach. The ground curves
    // over kilometres, so nine samples a side reproduce it to about a centimetre.
    LatticeHalf=FMath::Max(HalfW,HalfD)+FMath::Clamp(ReachCm,0.,20000.)+100.;
    LatticeStep=2.*LatticeHalf/(LatticeSize-1);
    const FQuat Frame=Rotation.GetNormalized();
    const FVector Up=Frame.GetAxisZ(),Centre=Voyager::PlanetCenter(System,Planet);
    for(int32 IY=0;IY<LatticeSize;++IY)for(int32 IX=0;IX<LatticeSize;++IX)
    {
        const FVector At=Origin+Frame.RotateVector(FVector(-LatticeHalf+IX*LatticeStep,-LatticeHalf+IY*LatticeStep,0.));
        Lattice[IY*LatticeSize+IX]=FVector::DotProduct(Voyager::SurfacePoint(System,Planet,At-Centre)-Origin,Up);
    }
}
double FVoyagerRuinGround::Ground(double X,double Y) const
{
    const double Last=double(LatticeSize-1)-1.e-6;
    const double U=FMath::Clamp((X+LatticeHalf)/LatticeStep,0.,Last),V=FMath::Clamp((Y+LatticeHalf)/LatticeStep,0.,Last);
    const int32 IX=FMath::FloorToInt(U),IY=FMath::FloorToInt(V);
    const double FX=U-IX,FY=V-IY;
    const double* Near=&Lattice[IY*LatticeSize+IX];const double* Far=Near+LatticeSize;
    return FMath::Lerp(FMath::Lerp(Near[0],Near[1],FX),FMath::Lerp(Far[0],Far[1],FX),FY);
}
double FVoyagerRuinGround::Below(double X,double Y,double FromZ) const
{
    if(IsInside(X,Y))
    {
        const double Crown=Top();
        if(FromZ>=Crown-StepCm)return Crown;
        // Already inside a standing storey: its own floor.
        return FMath::Max(0.,FMath::FloorToDouble(FromZ/FloorHeight))*FloorHeight;
    }
    if(IsOnApron(X,Y))return 0.;
    return Ground(X,Y);
}
