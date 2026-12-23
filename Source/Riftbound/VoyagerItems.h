#pragma once
#include "CoreMinimal.h"
#include "VoyagerItems.generated.h"

UENUM()
enum class EVoyagerItem : uint8 { RawMeat, CookedMeat, Hide, Bone, Medkit, DemolitionCharge, EnergyCell, Carbine, Shotgun, Sniper, Pistol, Count };

namespace VoyagerItems
{
    // The original seven supplies use the Q cycle and handheld supply models.
    constexpr int32 SupplyCount=int32(EVoyagerItem::Carbine);
    constexpr bool IsWeapon(EVoyagerItem Item){return Item>=EVoyagerItem::Carbine&&Item<EVoyagerItem::Count;}
    inline const TCHAR* Name(EVoyagerItem Item)
    {
        static const TCHAR* Names[]={TEXT("Raw meat"),TEXT("Cooked meat"),TEXT("Hide"),TEXT("Bone"),TEXT("Medkit"),TEXT("Demolition charge"),TEXT("Energy cells"),TEXT("Patrol carbine"),TEXT("Breach shotgun"),TEXT("Marksman sniper rifle"),TEXT("Service pistol")};
        static_assert(UE_ARRAY_COUNT(Names)==int32(EVoyagerItem::Count));
        const int32 Index=int32(Item);return Index>=0&&Index<int32(EVoyagerItem::Count)?Names[Index]:TEXT("Unknown item");
    }
    inline TArray<int32> StartingInventory(){TArray<int32> Result;Result.Init(0,int32(EVoyagerItem::Count));Result[int32(EVoyagerItem::EnergyCell)]=120;return Result;}
}

namespace VoyagerHotbar
{
    constexpr int32 CarbineSlot=8;
    constexpr int32 Count=CarbineSlot+int32(EVoyagerItem::Count)-VoyagerItems::SupplyCount;
    constexpr int32 WeaponSlot(EVoyagerItem Weapon){return CarbineSlot+int32(Weapon)-VoyagerItems::SupplyCount;}
    inline const TCHAR* Key(int32 Slot)
    {
        static const TCHAR* Keys[]={TEXT("1"),TEXT("2"),TEXT("3"),TEXT("4"),TEXT("5"),TEXT("6"),TEXT("7"),TEXT("8"),TEXT("9"),TEXT("0"),TEXT("-"),TEXT("=")};
        static_assert(UE_ARRAY_COUNT(Keys)==Count);
        return Keys[FMath::Clamp(Slot,0,Count-1)];
    }
    // -1 extraction tool, -2 sidearm; the others map to the existing authoritative pack.
    inline int32 Item(int32 Slot){static const int32 Items[]={-1,-2,1,0,4,5,6,2,int32(EVoyagerItem::Carbine),int32(EVoyagerItem::Shotgun),int32(EVoyagerItem::Sniper),int32(EVoyagerItem::Pistol)};static_assert(UE_ARRAY_COUNT(Items)==Count);return Slot>=0&&Slot<Count?Items[Slot]:-1;}
    inline const TCHAR* Label(int32 Slot){static const TCHAR* Labels[]={TEXT("DIG"),TEXT("SIDEARM"),TEXT("FOOD"),TEXT("RAW MEAT"),TEXT("MEDKIT"),TEXT("CHARGE"),TEXT("CELLS"),TEXT("HIDE"),TEXT("CARBINE"),TEXT("SHOTGUN"),TEXT("SNIPER"),TEXT("PISTOL")};static_assert(UE_ARRAY_COUNT(Labels)==Count);return Labels[FMath::Clamp(Slot,0,Count-1)];}
}
