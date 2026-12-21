#pragma once

#include "VoyagerSettlement.h"

namespace VoyagerHollow
{
    // Tower-local coordinates in cm. Every public desk has a visitor side
    // and a staff side. Access around the ends remains open for employees.
    constexpr double CounterY = 530.;
    constexpr double ClerkY = 690.;
    constexpr double CustomerY = 390.;
    constexpr double CounterHalfWidth = 600.;

    inline bool AtCounter(const FVector& Local)
    {
        return Local.Z >= 20. && Local.Z < 240. &&
            FMath::Abs(Local.X) <= CounterHalfWidth &&
            Local.Y >= CustomerY - 150. && Local.Y <= CounterY - 49.;
    }

    uint8 ResolveHomeUse(const FHitResult& Hit, const FVector& Feet, int32& BuildingIndex,
                         int32& Apartment, uint8& Place);

    // The shop occupies level zero. From the first residential floor up,
    // Asterion's tenancy addresses and furniture animations apply directly.
    inline FVoyagerBuildingInfo ApartmentFrame(const FVoyagerBuildingInfo& Tower)
    {
        FVoyagerBuildingInfo Home = Tower;
        Home.Role = 4;
        Home.Floor += Tower.Up * Tower.FloorHeight;
        Home.FloorCount = FMath::Max(0, Tower.FloorCount - 1);
        Home.Height = Home.FloorCount * Tower.FloorHeight;
        return Home;
    }
}
