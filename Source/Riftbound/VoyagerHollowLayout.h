#pragma once
#include "VoyagerHollowSite.h"
#include "VoyagerSettlement.h"

// Physical tower indices also identify the businesses on the public level.
// Give housing its own ledger address, so an upstairs tenant cannot trade
// or clock in without coming downstairs.
namespace VoyagerHollow
{
    constexpr int32 CityKey=Voyager::SystemCityCount;
    constexpr int32 LiftCity=-700001;
    constexpr int32 ResidenceBase=100;
    constexpr int32 BuildingCount(){return 44;}
    constexpr int32 Residence(int32 Index){return ResidenceBase+Index;}
    constexpr int32 TowerIndex(int32 Unit){return Unit>=ResidenceBase?Unit-ResidenceBase:Unit;}
    constexpr bool IsDistrict(int32 System,int32 Site){return System==Voyager::HomeSystem&&Site==CityKey;}
    const FVoyagerBuildingInfo* Tower(int32 Index);
    bool Building(int32 Index,FVoyagerBuildingInfo& Out);
    int32 FindTower(const FVector& WorldPosition,int32& OutFloor,double Margin=0.);
    inline int32 AddressAt(const FVector& Position)
    {
        int32 Floor;
        const int32 Index=FindTower(Position,Floor);
        return Index!=INDEX_NONE&&Floor>0?Residence(Index):Index;
    }
}
