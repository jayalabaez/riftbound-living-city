#pragma once
#include "VoyagerData.h"

/** Stateless spatial addressing for the city planet's exterior fabric, not citizen state. */
namespace VoyagerUrban
{
    constexpr int32 FineLevel=11, CoarseLevel=8, Blocks=8;
    constexpr int32 MaxFineCells=24, MaxCoarseCells=24;
    inline FVector Direction(int32 Face,double U,double V)
    {
        switch(Face){case 0:return FVector(1,U,V).GetSafeNormal();case 1:return FVector(-1,-U,V).GetSafeNormal();
        case 2:return FVector(-U,1,V).GetSafeNormal();case 3:return FVector(U,-1,V).GetSafeNormal();
        case 4:return FVector(U,V,1).GetSafeNormal();default:return FVector(U,-V,-1).GetSafeNormal();}
    }
    inline void Address(FVector D,int32& Face,double& U,double& V)
    {
        const FVector A=D.GetAbs();
        if(A.X>=A.Y&&A.X>=A.Z){Face=D.X>=0?0:1;U=D.Y/A.X*(Face==0?1:-1);V=D.Z/A.X;}
        else if(A.Y>=A.Z){Face=D.Y>=0?2:3;U=D.X/A.Y*(Face==2?-1:1);V=D.Z/A.Y;}
        else{Face=D.Z>=0?4:5;U=D.X/A.Z;V=D.Y/A.Z*(Face==4?1:-1);}
    }
    inline uint64 Key(int32 Face,int32 Level,int32 X,int32 Y)
    {return uint64(Y)|(uint64(X)<<16)|(uint64(Face)<<32)|(uint64(Level)<<36);}
    inline int32 X(uint64 K){return int32((K>>16)&65535);}
    inline int32 Y(uint64 K){return int32(K&65535);}
    inline int32 Face(uint64 K){return int32((K>>32)&7);}
    inline int32 Level(uint64 K){return int32((K>>36)&15);}
    inline FVector CellDirection(uint64 K,double XOffset=.5,double YOffset=.5)
    {const double Span=2.0/double(1<<Level(K));return Direction(Face(K),-1+(X(K)+XOffset)*Span,-1+(Y(K)+YOffset)*Span);}
    inline uint32 BuildingSeed(uint64 K,int32 XIndex,int32 YIndex)
    {return Voyager::Hash(uint32(K)^uint32(K>>32)*7919u^uint32(XIndex+8*YIndex)*104729u);}
    // Hysteresis avoids map flicker around the flight-mode boundary. Gravity itself
    // does not end at a hard line; these are the existing navigation flight bands.
    inline bool SpaceMap(bool WasSpace,double AltitudeCm)
    {return FMath::IsFinite(AltitudeCm)&&AltitudeCm>=(WasSpace?5500000.0:Voyager::AtmosphereHeight);}
    inline FVector2D LocalMap(FVector Position,FVector Origin,FVector East,FVector North,double Scale)
    {const FVector D=Position-Origin;return FVector2D(FVector::DotProduct(D,East),-FVector::DotProduct(D,North))*Scale;}
}
