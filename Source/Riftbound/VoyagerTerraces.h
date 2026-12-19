#pragma once
#include "CoreMinimal.h"

// Streets, pavements, plots, traffic and the map sample the same three contours.
// The archived address remains the plot ID, independent of physical location.
namespace VoyagerTerraces
{
    constexpr int32 Rings=3, Samples=108, Quarter=Samples/4;
    constexpr double Step=UE_TWO_PI/Samples, Walk=535., HalfRoad=420.;
    inline int32 Band(int32 Plot){return Plot<12?0:Plot<32?1:2;}
    inline int32 Start(int32 BandIndex){return BandIndex==0?0:BandIndex==1?12:32;}
    inline double Radius(int32 BandIndex,double A,int32 Site=0)
    {
        const double Phase=(Site%7)*.86;
        // Follow an elongated ridge with two unequal lobes. Streets fan
        // farther apart near the eastern overlook and the west gardens.
        const double Ridge=FMath::Cos(2.*A+Phase);
        const double Inlet=FMath::Sin(3.*A-Phase+.65);
        const double Bend=FMath::Sin(5.*A+Phase);
        return 7360.+6780.*BandIndex+(1.+BandIndex*1.35)*
            (312.*Ridge+207.*Inlet+95.*Bend+125.*FMath::Cos(A+Phase));
    }
    inline FVector2D Radial(double A){return FVector2D(FMath::Cos(A),FMath::Sin(A));}
    inline FVector2D Point(int32 BandIndex,double A,double Offset=0.,int32 Site=0)
    {return Radial(A)*(Radius(BandIndex,A,Site)+Offset);}
    inline double PlotAngle(int32 Plot,int32 Site)
    {
        const int32 B=Band(Plot),N=3+2*B,K=Plot-Start(B);
        const double Edge=B==0?.331:B==1?.206:.161;
        const double Span=(UE_PI*.5-2*Edge)/(N-1);
        const double Jitter=(K%N==0||K%N==N-1)?0.:(B==0?.004:.009)*FMath::Sin(Plot*29.+Site*17.);
        return (K/N)*UE_PI*.5+Edge+Span*(K%N)+Jitter;
    }
    inline int32 Node(int32 B,int32 I){return B*Samples+(I+Samples)%Samples;}
    inline FVector2D Pad(int32 N,int32 Site)
    {
        const int32 I=N%Samples,B=N/Samples;
        double A=I*Step;
        if(I%Quarter==1||I%Quarter==Quarter-1)
        {
            const double Axis=FMath::RoundToDouble(A/(UE_PI*.5))*(UE_PI*.5);
            A=Axis+FMath::Sign(A-Axis)*Walk/(Radius(B,Axis,Site)+Walk);
        }
        return Point(B,A,Walk,Site);
    }
    inline void Links(int32 N,TArray<int32,TInlineAllocator<4>>& Out)
    {
        Out.Reset();
        const int32 B=N/Samples,I=N%Samples;
        Out.Add(Node(B,I-1));Out.Add(Node(B,I+1));
        // Join the same side of each radial avenue on neighbouring promenades.
        const int32 K=I%Quarter;
        if(K==1||K==Quarter-1)
        {
            if(B>0)Out.Add(Node(B-1,I));
            if(B+1<Rings)Out.Add(Node(B+1,I));
        }
    }
    inline double Height(double X,double Y,double R)
    {
        // Keep the ship pad, station mouths and bridge abutments level.
        const double Rise=FMath::SmoothStep(4500.,20200.,FMath::Abs(X));
        const double Shoulder=(1.-FMath::SmoothStep(22200.,30000.,R))*
            (1.-FMath::SmoothStep(23000.,25300.,FMath::Abs(Y)));
        return Rise*Shoulder*(X<0?-785.:1130.)*(.91+.09*FMath::Sin(Y/5700.));
    }
}
