#pragma once
#include "VoyagerSettlement.h"
#include "VoyagerData.h"
namespace VoyagerMetroLayout {
constexpr int32 MainCuts=53,StairCuts=33,TotalCuts=MainCuts+2*(StairCuts+1);
inline FQuat Basis(){return Voyager::TangentRotation(AVoyagerSettlement::SiteDirection(Voyager::HomeSystem,0,0)).Quaternion();}
inline FVector Origin(){return Voyager::SurfacePoint(Voyager::HomeSystem,0,AVoyagerSettlement::SiteDirection(Voyager::HomeSystem,0,0));}
inline FVector Point(FVector Local){return Origin()+Basis().RotateVector(Local);}
inline FVector Local(FVector World){return Basis().UnrotateVector(World-Origin());}
inline FVector Stairs(int32 Station,double T){return FVector(6000-4600*T,Station==0?-26000:26000,100-2650*T);}
inline bool Cut(int32 Index,FVector& Centre,double& Radius) {
    if(Index<0||Index>=TotalCuts)return false;
    if(Index<MainCuts){Centre=FVector(0,-26000+Index*1000,-1900);Radius=1000;}
    else {const int32 K=Index-MainCuts,Station=K/(StairCuts+1),Step=K%(StairCuts+1);
        if(Step==StairCuts){Centre=FVector(650,Station==0?-26000:26000,-1850);Radius=2000;}
        else {Centre=Stairs(Station,Step/double(StairCuts-1))+FVector(0,0,160);Radius=500;}}
    Centre=Point(Centre);return true;
}
}
