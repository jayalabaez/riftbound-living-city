#pragma once
#include "CoreMinimal.h"

/** Shared human-scale apartment layout. Local X/Y are the building axes. */
namespace VoyagerResidential {
constexpr int32 UnitsPerFloor=8, TenanciesPerUnit=4, Floors=18;
struct FUnit { double MinX,MaxX,MinY,MaxY; int32 Index; double X() const{return (MinX+MaxX)*.5;} double Y() const{return (MinY+MaxY)*.5;} double DoorY() const{return Index<4?-150.:150.;} };
inline double Table(double Depth){return FMath::Min(371.,Depth-607.);}
inline double Spine(double Width){return (-Width*.5+50+Width*.5-720)*.5;}
inline FUnit Unit(double Width,double Depth,int32 Index) {
    const double Lo=-Width*.5+50,Hi=Width*.5-720,Middle=(Lo+Hi)*.5;
    const int32 Column=Index%4;const double W=(Hi-Lo-300)/4;
    const double X=Column<2?Lo+Column*W:Middle+150+(Column-2)*W;
    return {X,X+W,Index<4?-Depth*.5+400:150,Index<4?-150:Depth*.5-50,Index};
}
inline int32 UnitAt(double Width,double Depth,FVector Local) {
    for(int32 I=0;I<8;++I){const auto U=Unit(Width,Depth,I);if(Local.X>U.MinX&&Local.X<U.MaxX&&Local.Y>U.MinY&&Local.Y<U.MaxY)return I;}
    return INDEX_NONE;
}
inline FString Address(int32 Slot){const int32 Unit=Slot/TenanciesPerUnit;return FString::Printf(TEXT("%02d-%02d"),Unit/UnitsPerFloor+1,Unit%UnitsPerFloor+1);}
}
