#pragma once
#include "VoyagerData.h"
#include "VoyagerItems.h"

// Orbital landmark, separate from the five radial terrain and archive slots.
namespace VoyagerHollow
{
    inline const FVector Origin(18000000.,3000000.,13000000.);
    inline const FVector Approach=Origin+FVector(-465000.,0.,13500.);
    inline const FVector Berth=Origin+FVector(-23500.,0.,480.);
    constexpr double ControlRadius=650000.;
    constexpr double HullRadius=205000.;
    constexpr int64 Discovery=-700001;
    // Negative discovery IDs are outside the five-slot planetary address space.
    inline int64 Site(FVector P)
    {
        const FVector Local=P-Origin;
        if(FMath::Abs(Local.X)>6500.||FMath::Abs(Local.Y)<56500.)return Discovery;
        return Discovery-(Local.Y>0?1:2);
    }
    inline const TCHAR* SiteName(int64 Id)
    {
        return Id==Discovery?TEXT("Vesper Hollow"):Id==Discovery-1?TEXT("Tideglass Grotto"):TEXT("Amethyst Vault");
    }
    constexpr double Counters[]={-13500.,-9000.,-4500.,4300.,8900.,13500.};
    struct FOffer
    {
        EVoyagerItem Item;
        int32 Amount,Price;
        const TCHAR* Name;
    };
    inline const FOffer* CounterAt(const FVector& Position)
    {
        const FVector At=Position-Origin;
        if(At.Z<20.||At.Z>240.||FMath::Abs(At.Y)<12850.||FMath::Abs(At.Y)>13245.)return nullptr;
        static const FOffer Stock[]={
            {EVoyagerItem::CookedMeat,1,4,TEXT("MEAL")},
            {EVoyagerItem::Medkit,1,12,TEXT("MEDKIT")},
            {EVoyagerItem::EnergyCell,24,8,TEXT("24 ENERGY CELLS")}
        };
        for(int I=0;I<UE_ARRAY_COUNT(Counters);++I)
            if(FMath::Abs(At.X-Counters[I])<925.)return &Stock[I%3];
        return nullptr;
    }
    inline bool Near(int32 System,FVector P,double Radius=ControlRadius)
    {
        return System==Voyager::HomeSystem&&FVector::DistSquared(Origin,P)<FMath::Square(Radius);
    }
    inline bool Apron(FVector P)
    {
        const FVector D=P-Origin;
        return D.X>=-35200.&&D.X<=-19500.&&FMath::Abs(D.Y)<=12500.;
    }
    inline bool InLane(FVector P)
    {
        const FVector D=P-Origin;
        return FMath::Abs(D.Y)<3200.&&FMath::Abs(D.Z-13500.)<5800.;
    }
}
