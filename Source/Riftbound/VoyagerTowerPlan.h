#pragma once

#include "CoreMinimal.h"
#include "VoyagerData.h"

/** Pure procedural rules for one Asterion Prime tower.
 *
 * Everything a tower is - its massing, what each storey is for, and where the rooms and
 * doors on a storey sit - comes from one block seed and the size of the block it stands on.
 * No world queries, no actors, no allocation. The exterior presenter and the interior
 * presenter both read this, which is what keeps a promoted tower's floors lining up with
 * the silhouette the player saw from the street.
 *
 * Heights are whole storeys throughout. A segment boundary is a floor slab, a crown starts
 * on one, and the podium ends on one, so nothing has to be reconciled later.
 *
 * Art direction (D-056): cyberpunk density on grounded materials. The variety here is in
 * massing, setbacks, crowns and the programme stack - the neon lives in the dressing, not
 * in the shapes.
 */
namespace VoyagerTower
{
    /** Human-scale floors, with rare 300-storey landmarks in the capital skyline. */
    constexpr double StoreyCm = 380.0;
    constexpr int32 MinStoreys = 14;
    constexpr int32 MaxStoreys = 300;
    constexpr double SkylineHeightCm = MaxStoreys * StoreyCm;
    constexpr int32 MaxSegments = 6;
    constexpr int32 MaxRoomsPerStorey = 24;

    /** Circulation. The core carries the stairs and lifts; the corridor ring reaches every
     * room on the storey, so a floorplate is always fully walkable. */
    constexpr double CorridorCm = 190.0;
    constexpr double WallCm = 22.0;
    constexpr double DoorWidthCm = 110.0;
    constexpr double MinRoomCm = 260.0;
    /** The core is sized from the floorplate but never below a usable stair and lift. */
    constexpr double MinCoreHalfCm = 300.0;
    /** No room is deeper than this. A wide plate does not get a 23 m deep bedroom: the
     * surplus becomes lift lobby and service space, which is what the corridor band is. */
    constexpr double MaxRoomDepthCm = 1400.0;

    enum class EFootprint : uint8 { Rect = 0, Chamfered, Cross, Round, Twin, Slab };
    enum class ECrown : uint8 { Flat = 0, Mast, Dome, Blade, Terrace, Cluster };
    /** What a band of storeys is for. It drives the floorplate, the furniture and the
     * facade: retail wants a tall glazed base, plant wants louvres and no windows. */
    enum class EProgramme : uint8 { Lobby = 0, Retail, Market, Office, Habitation, Plant, Civic, Penthouse };
    constexpr int32 ProgrammeCount = 8;

    struct FSegment
    {
        int32 FirstStorey = 0, Storeys = 0;
        double HalfWidthCm = 0, HalfDepthCm = 0;
        /** A small twist per segment. Storey-aligned massing does not have to be square on. */
        double YawRadians = 0;
        EProgramme Programme = EProgramme::Office;
        bool bBalconies = false, bRibs = false;
    };

    struct FTowerPlan
    {
        uint32 Seed = 0;
        EFootprint Footprint = EFootprint::Rect;
        ECrown Crown = ECrown::Flat;
        int32 Storeys = MinStoreys;
        int32 SegmentCount = 0;
        FSegment Segments[MaxSegments];
        /** The podium: the wide base an ecumenopolis tower meets the street with. */
        int32 PodiumStoreys = 0;
        double PodiumHalfWidthCm = 0, PodiumHalfDepthCm = 0;
        /** Above the top slab; not a storey, and never enterable. */
        double CrownHeightCm = 0;
        /** Every Nth storey is plant: a blank louvred band that breaks a glass shaft up. */
        int32 PlantStride = 0;
        /** Which face the street entrance is on, 0..3. */
        int32 EntranceSide = 0;
        /** Dressing, seeded here so the exterior is reproducible on every machine. */
        int32 SignCount = 0;
        bool bSkybridge = false;
        int32 SkybridgeStorey = 0;

        double HeightCm() const { return Storeys * StoreyCm; }
        double TotalHeightCm() const { return HeightCm() + CrownHeightCm; }
    };

    /** One room on a floorplate, in the storey's own frame: X across the width, Y across
     * the depth, origin at the floorplate centre. The door sits on the room's corridor edge. */
    struct FRoom
    {
        double CentreXCm = 0, CentreYCm = 0;
        double HalfWidthCm = 0, HalfDepthCm = 0;
        double DoorXCm = 0, DoorYCm = 0;
        EProgramme Programme = EProgramme::Office;
        /** Which facade this room backs onto, 0 = -X, 1 = +X, 2 = -Y, 3 = +Y. */
        uint8 Side = 0;
        bool bWindow = false;
    };

    /** The stair and lift core at the middle of a floorplate. */
    struct FCore
    {
        double HalfWidthCm = 0, HalfDepthCm = 0;
        /** The stair run's own half extents, inside the core. */
        double StairHalfWidthCm = 0, StairHalfDepthCm = 0;
    };

    inline double Unit(uint32 Value)
    {
        return double(Voyager::Hash(Value) & 0xffffffu) / double(0x1000000u);
    }
    inline double Range(uint32 Value, double Min, double Max) { return Min + (Max - Min) * Unit(Value); }
    inline uint32 Stream(uint32 Seed, uint32 Channel)
    {
        return Voyager::Hash(Seed ^ (Channel * 2654435761u + 1013904223u));
    }

    inline const TCHAR* ProgrammeName(EProgramme P)
    {
        switch (P)
        {
        case EProgramme::Lobby:      return TEXT("Lobby");
        case EProgramme::Retail:     return TEXT("Retail");
        case EProgramme::Market:     return TEXT("Market");
        case EProgramme::Office:     return TEXT("Office");
        case EProgramme::Habitation: return TEXT("Habitation");
        case EProgramme::Plant:      return TEXT("Plant");
        case EProgramme::Civic:      return TEXT("Civic");
        default:                     return TEXT("Penthouse");
        }
    }
    /** Plant floors have louvres instead of glazing; everything else is glazed. */
    inline bool Glazed(EProgramme P) { return P != EProgramme::Plant; }
    /** Retail and market floors are double height at the base, so they read as a street. */
    inline bool TallBase(EProgramme P) { return P == EProgramme::Retail || P == EProgramme::Market; }

    /** The tower's massing. BlockHalfCm is half the block it stands on; the tower always
     * leaves a street gap around itself, and its podium is the widest thing it has. */
    inline FTowerPlan PlanFor(uint32 Seed, double BlockHalfCm, double MaxHeightCm)
    {
        FTowerPlan Plan;
        Plan.Seed = Seed;
        BlockHalfCm = FMath::Clamp(BlockHalfCm, 900.0, 40000.0);
        MaxHeightCm = FMath::Clamp(MaxHeightCm, MinStoreys * StoreyCm, MaxStoreys * StoreyCm);

        // Height first: a district of towers wants a few giants, many mid-rise and some
        // low blocks, not a uniform draw. Cubing the unit biases low and leaves the tail.
        const double Tall = Unit(Stream(Seed, 1));
        const double Shape = Tall * Tall * Tall;
        const int32 Ceiling = FMath::Clamp(int32(MaxHeightCm / StoreyCm), MinStoreys, MaxStoreys);
        Plan.Storeys = FMath::Clamp(MinStoreys + int32(Shape * double(Ceiling - MinStoreys)), MinStoreys, Ceiling);

        Plan.Footprint = EFootprint(Stream(Seed, 2) % 6);
        Plan.Crown = ECrown(Stream(Seed, 3) % 6);
        Plan.EntranceSide = int32(Stream(Seed, 4) % 4);

        // A slab is wide and shallow; a round or twin tower is narrower. The street gap is
        // never less than a fifth of the block, so the canyons stay walkable.
        const double MaxHalf = BlockHalfCm * 0.80;
        double HalfW = MaxHalf * Range(Stream(Seed, 5), .62, 1.0);
        double HalfD = MaxHalf * Range(Stream(Seed, 6), .62, 1.0);
        if (Plan.Footprint == EFootprint::Slab) { HalfW = MaxHalf; HalfD = MaxHalf * Range(Stream(Seed, 7), .30, .46); }
        if (Plan.Footprint == EFootprint::Round || Plan.Footprint == EFootprint::Twin)
        {
            const double R = FMath::Min(HalfW, HalfD) * .92;
            HalfW = R; HalfD = R;
        }

        // The podium. Taller towers get a deeper one; it is what the street actually meets.
        Plan.PodiumStoreys = Plan.Storeys >= 30 ? 2 + int32(Stream(Seed, 8) % 3) : 1 + int32(Stream(Seed, 8) % 2);
        Plan.PodiumStoreys = FMath::Min(Plan.PodiumStoreys, Plan.Storeys - 2);
        Plan.PodiumHalfWidthCm = FMath::Min(BlockHalfCm * .92, HalfW * Range(Stream(Seed, 9), 1.08, 1.30));
        Plan.PodiumHalfDepthCm = FMath::Min(BlockHalfCm * .92, HalfD * Range(Stream(Seed, 10), 1.08, 1.30));

        // Plant floors every so often, and never on a short tower.
        Plan.PlantStride = Plan.Storeys >= 34 ? 12 + int32(Stream(Seed, 11) % 9) : 0;

        // The shaft above the podium, in setback segments. Each one steps in and may twist.
        const int32 ShaftStoreys = Plan.Storeys - Plan.PodiumStoreys;
        // A tall tower wants more setbacks than a low block: the tallest draw up to six
        // segments, which is what turns a shaft into a stepped silhouette.
        int32 Wanted = 1 + int32(Stream(Seed, 12) % (Plan.Storeys >= 60 ? 6u : Plan.Storeys >= 30 ? 5u : 4u));
        if (Plan.Footprint == EFootprint::Slab) Wanted = FMath::Min(Wanted, 2);
        const int32 Segments = FMath::Clamp(FMath::Min(Wanted, ShaftStoreys / 6), 1, MaxSegments - 1);

        Plan.SegmentCount = 0;
        FSegment& Base = Plan.Segments[Plan.SegmentCount++];
        Base.FirstStorey = 0; Base.Storeys = Plan.PodiumStoreys;
        Base.HalfWidthCm = Plan.PodiumHalfWidthCm; Base.HalfDepthCm = Plan.PodiumHalfDepthCm;
        Base.Programme = (Stream(Seed, 13) % 3) == 0 ? EProgramme::Market : EProgramme::Retail;
        Base.bRibs = false; Base.bBalconies = false;

        // Habitation towers get balconies and a residential stack; office towers get ribs.
        const bool bResidential = (Stream(Seed, 14) % 100) < 46;
        int32 Storey = Plan.PodiumStoreys;
        double SegW = HalfW, SegD = HalfD;
        for (int32 Index = 0; Index < Segments; ++Index)
        {
            const int32 Remaining = Plan.Storeys - Storey;
            const int32 Left = Segments - Index;
            const int32 Take = Index + 1 == Segments ? Remaining
                : FMath::Clamp(Remaining / Left + int32(Stream(Seed, 20u + uint32(Index)) % 5) - 2, 4, FMath::Max(4, Remaining - 4 * (Left - 1)));
            if (Take <= 0) break;
            FSegment& S = Plan.Segments[Plan.SegmentCount++];
            S.FirstStorey = Storey; S.Storeys = Take;
            S.HalfWidthCm = SegW; S.HalfDepthCm = SegD;
            S.YawRadians = (Unit(Stream(Seed, 30u + uint32(Index))) * 2.0 - 1.0) * 0.09 * double(Index);
            S.Programme = bResidential ? EProgramme::Habitation : EProgramme::Office;
            S.bBalconies = bResidential && (Stream(Seed, 40u + uint32(Index)) % 3) != 0;
            S.bRibs = !bResidential;
            Storey += Take;
            // Step in for the next segment. A slab keeps its width and only loses depth.
            const double Step = Range(Stream(Seed, 50u + uint32(Index)), .80, .93);
            SegD *= Step;
            if (Plan.Footprint != EFootprint::Slab) SegW *= Step;
            SegW = FMath::Max(SegW, MinCoreHalfCm + CorridorCm + MinRoomCm + WallCm * 3);
            SegD = FMath::Max(SegD, MinCoreHalfCm + CorridorCm + MinRoomCm + WallCm * 3);
            if (Storey >= Plan.Storeys) break;
        }
        // The top storey of a tall tower is its own address.
        FSegment& Top = Plan.Segments[Plan.SegmentCount - 1];
        if (Plan.Storeys >= 26 && Top.Storeys >= 3 && Top.Programme != EProgramme::Plant)
        {
            FSegment Cap = Top;
            Top.Storeys -= 2;
            Cap.FirstStorey = Top.FirstStorey + Top.Storeys;
            Cap.Storeys = 2;
            Cap.Programme = EProgramme::Penthouse;
            Cap.bBalconies = true; Cap.bRibs = false;
            if (Plan.SegmentCount < MaxSegments) Plan.Segments[Plan.SegmentCount++] = Cap;
            else Top.Storeys += 2;
        }

        // The crown sits on the top slab. Its height is a share of the tower, so a short
        // block never wears a four hundred metre mast.
        const double CrownShare = Plan.Crown == ECrown::Mast ? Range(Stream(Seed, 60), .10, .26)
            : Plan.Crown == ECrown::Blade ? Range(Stream(Seed, 60), .06, .15)
            : Plan.Crown == ECrown::Cluster ? Range(Stream(Seed, 60), .05, .12)
            : Plan.Crown == ECrown::Dome ? Range(Stream(Seed, 60), .04, .09)
            : Plan.Crown == ECrown::Terrace ? Range(Stream(Seed, 60), .02, .05) : 0.0;
        Plan.CrownHeightCm = Plan.HeightCm() * CrownShare;

        Plan.SignCount = int32(Stream(Seed, 70) % 5);
        Plan.bSkybridge = Plan.Storeys >= 24 && (Stream(Seed, 71) % 100) < 22;
        Plan.SkybridgeStorey = Plan.bSkybridge
            ? FMath::Clamp(Plan.PodiumStoreys + 3 + int32(Stream(Seed, 72) % FMath::Max(1, Plan.Storeys - Plan.PodiumStoreys - 6)), 1, Plan.Storeys - 1)
            : 0;
        return Plan;
    }

    /** The segment a storey belongs to, or -1 when the storey is out of range. */
    inline int32 SegmentAt(const FTowerPlan& Plan, int32 Storey)
    {
        if (Storey < 0 || Storey >= Plan.Storeys) return -1;
        for (int32 Index = 0; Index < Plan.SegmentCount; ++Index)
        {
            const FSegment& S = Plan.Segments[Index];
            if (Storey >= S.FirstStorey && Storey < S.FirstStorey + S.Storeys) return Index;
        }
        // Rounding can leave the last storey unclaimed; it belongs to the topmost segment.
        return Plan.SegmentCount - 1;
    }
    inline EProgramme ProgrammeAt(const FTowerPlan& Plan, int32 Storey)
    {
        const int32 Index = SegmentAt(Plan, Storey);
        if (Index < 0) return EProgramme::Office;
        if (Storey == 0) return EProgramme::Lobby;
        if (Plan.PlantStride > 0 && Storey > Plan.PodiumStoreys && (Storey % Plan.PlantStride) == 0) return EProgramme::Plant;
        return Plan.Segments[Index].Programme;
    }
    /** The floorplate half extents at a storey, after its segment's setback. */
    inline void PlateAt(const FTowerPlan& Plan, int32 Storey, double& OutHalfWidthCm, double& OutHalfDepthCm, double& OutYawRadians)
    {
        const int32 Index = FMath::Max(0, SegmentAt(Plan, Storey));
        const FSegment& S = Plan.Segments[Index];
        OutHalfWidthCm = S.HalfWidthCm; OutHalfDepthCm = S.HalfDepthCm; OutYawRadians = S.YawRadians;
    }
    /** The core is a share of the plate, bounded so the stairs always fit. */
    inline FCore CoreAt(const FTowerPlan& Plan, int32 Storey)
    {
        double HalfW = 0, HalfD = 0, Yaw = 0;
        PlateAt(Plan, Storey, HalfW, HalfD, Yaw);
        FCore Core;
        Core.HalfWidthCm = FMath::Clamp(HalfW * .24, MinCoreHalfCm, FMath::Max(MinCoreHalfCm, HalfW - CorridorCm - MinRoomCm - WallCm * 2));
        Core.HalfDepthCm = FMath::Clamp(HalfD * .24, MinCoreHalfCm, FMath::Max(MinCoreHalfCm, HalfD - CorridorCm - MinRoomCm - WallCm * 2));
        Core.StairHalfWidthCm = Core.HalfWidthCm * .52;
        Core.StairHalfDepthCm = Core.HalfDepthCm * .78;
        return Core;
    }

    /** Splits a storey's depth into the corridor band and the two room rows. Both the
     * floorplate and the corridor read it, so a door always lands on the corridor: the
     * rooms sit against the facade and the corridor fills everything in to the core. */
    inline void PlateBands(const FTowerPlan& Plan, int32 Storey,
        double& OutInnerWidthCm, double& OutInnerDepthCm, double& OutCorridorEdgeCm, double& OutRoomDepthCm)
    {
        double HalfW = 0, HalfD = 0, Yaw = 0;
        PlateAt(Plan, Storey, HalfW, HalfD, Yaw);
        const FCore Core = CoreAt(Plan, Storey);
        OutInnerWidthCm = HalfW - WallCm;
        OutInnerDepthCm = HalfD - WallCm;
        OutRoomDepthCm = FMath::Min(OutInnerDepthCm - (Core.HalfDepthCm + CorridorCm), MaxRoomDepthCm);
        OutCorridorEdgeCm = OutInnerDepthCm - OutRoomDepthCm;
    }

    /** The rooms on one storey.
     *
     * A double-loaded central-core plate, which is what a tower of this height actually
     * uses and which is provably walkable: the core sits in the middle, a corridor band
     * spans the full width either side of it, and two rows of rooms back onto the long
     * facades. Because the corridor runs the whole width, every room's door lands on it
     * whatever the room's position - including the ones at the ends, which is where a
     * ring-around-the-core plan leaves rooms opening onto nothing.
     *
     * Coordinates are the storey's own frame: X across the width, Y across the depth,
     * origin at the plate centre. Returns the number of rooms written. */
    inline int32 StoreyLayout(const FTowerPlan& Plan, int32 Storey, FRoom* Out, int32 MaxRooms)
    {
        if (!Out || MaxRooms <= 0 || Storey < 0 || Storey >= Plan.Storeys) return 0;
        double HalfW = 0, HalfD = 0, Yaw = 0;
        PlateAt(Plan, Storey, HalfW, HalfD, Yaw);
        const FCore Core = CoreAt(Plan, Storey);
        const EProgramme Programme = ProgrammeAt(Plan, Storey);
        // Plant is machinery and a lobby is one open volume; neither is partitioned.
        if (Programme == EProgramme::Plant || Programme == EProgramme::Lobby) return 0;

        double InnerW = 0, InnerD = 0, CorridorEdge = 0, Band = 0;
        PlateBands(Plan, Storey, InnerW, InnerD, CorridorEdge, Band);
        if (Band < MinRoomCm || InnerW < MinRoomCm) return 0;

        // Bigger programmes want fewer, larger rooms; habitation wants many small ones.
        const double Target = Programme == EProgramme::Habitation ? 620.0
            : Programme == EProgramme::Office ? 780.0
            : Programme == EProgramme::Penthouse ? 1500.0
            : Programme == EProgramme::Civic ? 1100.0 : 900.0;
        const int32 PerRow = FMath::Clamp(int32(FMath::RoundToInt(InnerW * 2.0 / Target)), 1, MaxRooms / 2);
        if (PerRow <= 0) return 0;
        const double Step = InnerW * 2.0 / PerRow;
        if (Step - WallCm < MinRoomCm) return 0;

        int32 Count = 0;
        for (int32 Row = 0; Row < 2 && Count < MaxRooms; ++Row)
        {
            const double Sign = Row ? 1.0 : -1.0;
            for (int32 Index = 0; Index < PerRow && Count < MaxRooms; ++Index)
            {
                FRoom& Room = Out[Count++];
                Room.CentreXCm = -InnerW + (Index + .5) * Step;
                Room.CentreYCm = Sign * (CorridorEdge + Band * .5);
                Room.HalfWidthCm = Step * .5 - WallCm * .5;
                Room.HalfDepthCm = Band * .5 - WallCm * .5;
                // On the corridor, which spans the full width: always a real doorway.
                Room.DoorXCm = Room.CentreXCm;
                Room.DoorYCm = Sign * CorridorEdge;
                Room.Programme = Programme;
                Room.Side = uint8(Row);
                Room.bWindow = Glazed(Programme);
            }
        }
        return Count;
    }
    /** The corridor band a storey's doors open onto: full width, either side of the core,
     * reaching out to whatever the room rows leave it. */
    inline void CorridorAt(const FTowerPlan& Plan, int32 Storey, double& OutHalfWidthCm, double& OutHalfDepthCm)
    {
        double InnerW = 0, InnerD = 0, CorridorEdge = 0, Band = 0;
        PlateBands(Plan, Storey, InnerW, InnerD, CorridorEdge, Band);
        OutHalfWidthCm = InnerW;
        OutHalfDepthCm = CorridorEdge;
    }

    /** Storey height. A retail or market floor at the base is double height. */
    inline double StoreyHeightCm(const FTowerPlan& Plan, int32 Storey)
    {
        return TallBase(ProgrammeAt(Plan, Storey)) ? StoreyCm * 1.6 : StoreyCm;
    }
    /** Height of a storey's floor above the tower's ground datum. */
    inline double FloorHeightCm(const FTowerPlan& Plan, int32 Storey)
    {
        double Height = 0;
        for (int32 Index = 0; Index < FMath::Min(Storey, Plan.Storeys); ++Index) Height += StoreyHeightCm(Plan, Index);
        return Height;
    }
    inline double BuiltHeightCm(const FTowerPlan& Plan) { return FloorHeightCm(Plan, Plan.Storeys); }

    /** Inverse of the actual floor elevations, including the taller podium floors. */
    inline int32 StoreyAtHeight(const FTowerPlan& Plan, double HeightCm)
    {
        int32 Low=0, High=FMath::Max(0,Plan.Storeys-1);
        while(Low<High)
        {
            const int32 Mid=(Low+High+1)/2;
            if(FloorHeightCm(Plan,Mid)<=HeightCm)Low=Mid;else High=Mid-1;
        }
        return Low;
    }
}
