#pragma once
#include "VoyagerUrbanLayout.h"

/** Shared spatial plan for the capital's curved boulevard and garden reserve. The same
 * mask is used by exterior and interior streaming: a park can never promote a tower. */
namespace VoyagerMetropolis
{
    constexpr double RingRadius=70000., RoadHalfWidth=650., Pavement=320., ParkRadius=5200.;
    constexpr int32 RingSegments=192, ParkCount=8;
    inline FVector2D Local(FVector Up)
    {
        if(Up.Z<=.5)return FVector2D(1.e12,1.e12);
        const double R=Voyager::PlanetRadius(Voyager::HomeSystem,0);
        return FVector2D(Up.X/Up.Z*R-30000.,Up.Y/Up.Z*R-12000.);
    }
    inline FVector Direction(FVector2D P)
    {return FVector(P.X+30000.,P.Y+12000.,Voyager::PlanetRadius(Voyager::HomeSystem,0)).GetSafeNormal();}
    inline FVector2D Ring(double Angle,double Offset=0.)
    {return FVector2D(FMath::Cos(Angle),FMath::Sin(Angle))*(RingRadius+Offset);}
    inline FVector2D Park(int32 Index)
    {return Ring((Index+.5)*UE_TWO_PI/ParkCount,ParkRadius+RoadHalfWidth+Pavement+600.);}
    inline FVector2D Connector(int32 Index,double T)
    {
        const double Angle=Index*UE_PI*.5+.13*FMath::Sin(T*UE_PI);
        return FVector2D(FMath::Cos(Angle),FMath::Sin(Angle))*(20800.+(RingRadius-20800.)*T);
    }
    inline bool Reserved(FVector Up,double Padding)
    {
        const FVector2D P=Local(Up);
        if(FMath::Abs(P.Size()-RingRadius)<RoadHalfWidth+Pavement+Padding)return true;
        if(P.Size()<RingRadius+Padding)
        {
            const double T=FMath::Clamp((P.Size()-20800.)/(RingRadius-20800.),0.,1.);
            for(int32 I=0;I<4;++I)if((P-Connector(I,T)).Size()<RoadHalfWidth+Pavement+Padding)return true;
        }
        for(int32 I=0;I<ParkCount;++I)if((P-Park(I)).SizeSquared()<FMath::Square(ParkRadius+Padding))return true;
        return false;
    }
    inline uint64 Cell(FVector Up)
    {
        int32 Face;double U,V;VoyagerUrban::Address(Up,Face,U,V);const int32 N=1<<VoyagerUrban::FineLevel;
        return VoyagerUrban::Key(Face,VoyagerUrban::FineLevel,FMath::Clamp(FMath::FloorToInt((U+1)*.5*N),0,N-1),FMath::Clamp(FMath::FloorToInt((V+1)*.5*N),0,N-1));
    }
}
