#include "VoyagerHollowLayout.h"

namespace VoyagerHollow
{
namespace
{
    TArray<FVoyagerBuildingInfo> Plan()
    {
        TArray<FVoyagerBuildingInfo> Towers;
        Towers.Reserve(BuildingCount());
        auto Add=[&](double X,double Y,double Width,double Height,double Yaw)
        {
            static const TCHAR* Names[]={TEXT("Halcyon"),TEXT("Aster"),TEXT("Kepler"),TEXT("Coral"),TEXT("Pallas"),
                TEXT("Cassini"),TEXT("Solis"),TEXT("Mica"),TEXT("Atlas"),TEXT("Polaris"),TEXT("Vela")};
            const int32 Id=Towers.Num();
            auto& B=Towers.AddDefaulted_GetRef();
            B.Index=Id;
            B.Role=Id==21||Id==34?5:Id%3==1?3:Id%2?2:0;
            B.Name=FString::Printf(TEXT("%02d  /  %s"),Id+1,Names[Id%UE_ARRAY_COUNT(Names)]);
            B.Floor=Origin+FVector(X,Y,0);
            B.Rotation=FRotator(0,Yaw,0).Quaternion();
            B.Forward=B.Rotation.GetAxisX();
            B.Right=B.Rotation.GetAxisY();
            B.Width=B.Depth=Width;
            B.FloorHeight=840.;
            B.Height=Height;
            B.FloorCount=FMath::Clamp(FMath::FloorToInt(Height*(.52+.06*((Id+1)%4))/B.FloorHeight),6,26);
            B.DoorThreshold=B.Floor-B.Right*(B.Depth*.5);
            B.DoorOutside=B.DoorThreshold-B.Right*340.;
            B.DoorInside=B.DoorThreshold+B.Right*345.;
            B.InteriorPoint=B.Floor;
        };
        // Indices are persistent business and tenancy keys. Keep their order.
        for(int I=0;I<28;++I)
        {
            const double A=I*2.*UE_DOUBLE_PI/28.;
            const double R=38000.+950.*FMath::Sin(3*A);
            const double X=R*FMath::Cos(A),Y=R*FMath::Sin(A);
            if(FMath::Abs(Y)<9600||FMath::Abs(X)<5200||(X<0&&FMath::Abs(Y)<20200))continue;
            Add(X,Y,4900.+(I*131)%1180,10200.+(I*4717)%21300,A*180./UE_DOUBLE_PI-90.);
        }
        for(double S:{-1.,1.})
        {
            const double Inward=S>0?0.:180.;
            for(double X:{-11900.,-5450.,7800.,15800.,23000.})
            {
                const double H=X==7800?51600.:X<0?11600.+(S+1)*2400.+(X+11900.)*.9:43500.-X*.97+S*4500.;
                Add(X,S*7730,4090.,H,Inward);
            }
            for(double X:{-17000.,-10000.,-4600.,4600.,11900.,18600.})
                Add(X,S*(X< -16000.?18100.:17200.),4860.,14600.+(Towers.Num()*7741)%20300,Inward);
            for(double X:{-5800.,5800.})
                Add(X,S*24900,4950.,17400.+((Towers.Num()+1)%4)*3300,Inward+180.);
        }
        check(Towers.Num()==BuildingCount());
        return Towers;
    }
}

const FVoyagerBuildingInfo* Tower(int32 Index)
{
    static const auto Towers=Plan();
    return Towers.IsValidIndex(Index)?&Towers[Index]:nullptr;
}
bool Building(int32 Index,FVoyagerBuildingInfo& Out)
{
    const auto* B=Tower(Index);
    if(!B)return false;
    Out=*B;
    return true;
}
int32 FindTower(const FVector& P,int32& Floor,double Margin)
{
    int32 Found=INDEX_NONE;
    Floor=INDEX_NONE;
    double Best=DBL_MAX;
    for(int32 I=0;I<BuildingCount();++I)
    {
        const auto& B=*Tower(I);
        const FVector A=P-B.Floor;
        if(A.Z< -45.||A.Z>=B.FloorHeight*B.FloorCount||A.SizeSquared2D()>FMath::Square(B.Width+Margin))continue;
        const FVector L=B.Rotation.UnrotateVector(A);
        const double X=FMath::Abs(L.X)-B.Width*.5,Y=FMath::Abs(L.Y)-B.Depth*.5;
        const double D=FMath::Max(X,Y);
        if(D>Margin||D>=Best)continue;
        Best=D;
        Found=I;
        Floor=FMath::Clamp(FMath::FloorToInt((A.Z+4.)/B.FloorHeight),0,B.FloorCount-1);
    }
    return Found;
}
}
