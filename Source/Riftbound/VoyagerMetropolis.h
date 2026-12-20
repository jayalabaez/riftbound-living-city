#pragma once
#include "VoyagerUrbanLayout.h"
#include <array>

/** Shared plan for the capital's boulevard, parks, district roads and map. */
namespace VoyagerMetropolis
{
    constexpr double RingRadius=56000., RoadHalfWidth=650., Pavement=320., ParkRadius=5200.;
    constexpr int32 RingSegments=192, ParkCount=8;
    // One metropolitan street network. District 0 retains the established metro datum.
    // Distances are centimetres; the asymmetric plan follows two urban growth corridors.
    constexpr int32 DistrictCount=15, LinkCount=18, LinkSegments=24;
    inline FVector2D District(int32 I)
    {
        static const FVector2D Centres[]={{0,0},{112000,20000},{-102000,-26000},
            {58000,111000},{-55000,119000},{175000,112000},{-170000,80000},
            {75000,-108000},{-65000,-131000},{195000,-83000},{-188000,-109000},
            {297000,5000},{-287000,17000},{213000,229000},{-170000,237000}};
        return Centres[FMath::Clamp(I,0,DistrictCount-1)]*1.25;
    }
    inline FIntPoint Link(int32 I)
    {
        static const FIntPoint Edges[]={{0,1},{0,2},{0,3},{0,4},{1,5},{2,6},{0,7},{0,8},
            {7,9},{8,10},{1,11},{2,12},{5,13},{6,14},{3,4},{3,5},{7,8},{4,6}};
        return Edges[FMath::Clamp(I,0,LinkCount-1)];
    }
    // The four bridges feed a distributor ring. Outbound roads start at
    // ring joints, so a second road never crosses an arch or its handrail.
    inline FVector2D LinkPoint(int32 I,double T)
    {
        const auto E=Link(I);const auto A=District(E.X),B=District(E.Y),D=B-A;
        const bool X=FMath::Abs(D.X)>FMath::Abs(D.Y);
        const FVector2D Exit=X?FVector2D(D.X>0?20800.:-20800.,0):FVector2D(0,D.Y>0?20800.:-20800.);
        const FVector2D End=B+VoyagerTerraces::Point(2,FMath::Atan2(-Exit.Y,-Exit.X),0.,E.Y),N=FVector2D(-D.Y,D.X).GetSafeNormal();
        FVector2D Start=A+VoyagerTerraces::Point(2,FMath::Atan2(Exit.Y,Exit.X),0.,E.X);
        if(E.X==0)
        {
            const double Step=UE_TWO_PI/RingSegments;
            const double Angle=Step*FMath::RoundToInt(FMath::Atan2(End.Y,End.X)/Step);
            Start=FVector2D(FMath::Cos(Angle),FMath::Sin(Angle))*RingRadius;
        }
        // Leave each outer neighbourhood on its avenue before turning.
        const auto Tangent=Exit.GetSafeNormal()*6650.;
        const auto Departure=E.X==0?Start:Start+Tangent;
        const auto Arrival=End-Tangent;
        const double Lead=2./LinkSegments;
        if(E.X!=0 && T<Lead)return FMath::Lerp(Start,Departure,T/Lead);
        if(T>1.-Lead)return FMath::Lerp(Arrival,End,(T-1.+Lead)/Lead);
        const double U=E.X==0?T/(1.-Lead):(T-Lead)/(1.-2.*Lead);
        const double Bend=(I%2?1.:-1.)*FMath::Min(12500.,D.Size()*.08);
        return FMath::Lerp(Departure,Arrival,U)+N*(FMath::Square(FMath::Sin(U*UE_PI))*Bend);
    }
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
        const double Inner=VoyagerTerraces::Radius(2,Index*UE_PI*.5);
        return VoyagerTerraces::Radial(Angle)*FMath::Lerp(Inner,RingRadius,T);
    }
    // The arterial deck uses the original datum across the cut, while the
    // ground beneath it retains its true radial elevation.
    inline FVector DeckPoint(FVector2D P,double Height)
    {
        const FVector Up=Direction(P);
        return Voyager::PlanetCenter(Voyager::HomeSystem,0)+Up*(Voyager::PlanetRadius(Voyager::HomeSystem,0)+Height);
    }
    inline bool Reserved(FVector Up,double Padding)
    {
        static const auto Roads=[] {
            std::array<std::array<FVector2D,LinkSegments+1>,LinkCount> Result;
            for(int32 I=0;I<LinkCount;++I)for(int32 J=0;J<=LinkSegments;++J)Result[I][J]=LinkPoint(I,double(J)/LinkSegments);
            return Result;
        }();
        const FVector2D P=Local(Up);
        if(FMath::Abs(P.Size()-RingRadius)<RoadHalfWidth+Pavement+Padding)return true;
        if(P.Size()<RingRadius+Padding)
        {
            for(int32 I=0;I<4;++I)
            {
                const double Inner=VoyagerTerraces::Radius(2,I*UE_PI*.5);
                const double T=FMath::Clamp((P.Size()-Inner)/(RingRadius-Inner),0.,1.);
                if((P-Connector(I,T)).Size()<RoadHalfWidth+Pavement+Padding)return true;
            }
        }
        for(int32 I=0;I<ParkCount;++I)if((P-Park(I)).SizeSquared()<FMath::Square(ParkRadius+Padding))return true;
        for(int32 I=0;I<LinkCount;++I)
        {
            const auto E=Link(I);const auto A=District(E.X),B=District(E.Y);
            if(P.X<FMath::Min(A.X,B.X)-25000.-Padding||P.X>FMath::Max(A.X,B.X)+25000.+Padding||
               P.Y<FMath::Min(A.Y,B.Y)-25000.-Padding||P.Y>FMath::Max(A.Y,B.Y)+25000.+Padding)continue;
            for(int32 J=0;J<LinkSegments;++J)
                if(FMath::PointDistToSegment(FVector(P,0),FVector(Roads[I][J],0),FVector(Roads[I][J+1],0))<RoadHalfWidth+Pavement+Padding)return true;
        }
        return false;
    }
    // Wildlife and natural cover share the built footprint. The five-kilometre
    // grading envelope also contains undeveloped land between neighbourhoods.
    constexpr double CivicReserve=RingRadius+2.*ParkRadius+RoadHalfWidth+Pavement+1200.;
    inline bool Developed(FVector Up,double Padding)
    {
        Padding=FMath::Max(0.,Padding);
        const FVector2D P=Local(Up);
        if(P.SizeSquared()>FMath::Square(500000.+Padding))return false;
        if(P.SizeSquared()<=FMath::Square(CivicReserve+Padding))return true;
        const FVector2D PortOffset=P-FVector2D(Voyager::PortX-30000.,Voyager::PortY-12000.);
        if(FMath::Abs(PortOffset.X)<9000.+Padding&&FMath::Abs(PortOffset.Y)<9000.+Padding)return true;
        for(int32 I=1;I<DistrictCount;++I)
            if((P-District(I)).SizeSquared()<FMath::Square(33000.+Padding))return true;
        return Reserved(Up,Padding);
    }
    inline uint64 Cell(FVector Up)
    {
        int32 Face;double U,V;VoyagerUrban::Address(Up,Face,U,V);const int32 N=1<<VoyagerUrban::FineLevel;
        return VoyagerUrban::Key(Face,VoyagerUrban::FineLevel,FMath::Clamp(FMath::FloorToInt((U+1)*.5*N),0,N-1),FMath::Clamp(FMath::FloorToInt((V+1)*.5*N),0,N-1));
    }
}
