#pragma once
#include "CoreMinimal.h"
#include "VoyagerItems.generated.h"

UENUM()
enum class EVoyagerItem : uint8 { RawMeat, CookedMeat, Hide, Bone, Medkit, DemolitionCharge, EnergyCell, Carbine, Count };

namespace VoyagerItems
{
    // The original seven supplies use the Q cycle and handheld supply models.
    constexpr int32 SupplyCount=int32(EVoyagerItem::Carbine);
    inline const TCHAR* Name(EVoyagerItem Item)
    {
        static const TCHAR* Names[]={TEXT("Raw meat"),TEXT("Cooked meat"),TEXT("Hide"),TEXT("Bone"),TEXT("Medkit"),TEXT("Demolition charge"),TEXT("Energy cells"),TEXT("Patrol carbine")};
        const int32 Index=int32(Item);return Index>=0&&Index<int32(EVoyagerItem::Count)?Names[Index]:TEXT("Unknown item");
    }
    inline TArray<int32> StartingInventory(){TArray<int32> Result;Result.Init(0,int32(EVoyagerItem::Count));Result[int32(EVoyagerItem::EnergyCell)]=120;return Result;}
}

namespace VoyagerHotbar
{
    constexpr int32 CarbineSlot=8;
    constexpr int32 Count=CarbineSlot+1;
    // -1 extraction tool, -2 sidearm; the others map to the existing authoritative pack.
    inline int32 Item(int32 Slot){static const int32 Items[]={-1,-2,1,0,4,5,6,2,int32(EVoyagerItem::Carbine)};return Slot>=0&&Slot<Count?Items[Slot]:-1;}
    inline const TCHAR* Label(int32 Slot){static const TCHAR* Labels[]={TEXT("DIG"),TEXT("SIDEARM"),TEXT("FOOD"),TEXT("RAW MEAT"),TEXT("MEDKIT"),TEXT("CHARGE"),TEXT("CELLS"),TEXT("HIDE"),TEXT("CARBINE")};return Labels[FMath::Clamp(Slot,0,Count-1)];}
}
