#include "VoyagerTowerPlan.h"
#include <cstdio>
#include <cmath>
#include <set>
#include <vector>

using namespace VoyagerTower;

static int Failures = 0, Checks = 0;
static void Check(bool Condition, const char* What, const char* Detail = "")
{
    ++Checks;
    if (!Condition) { ++Failures; if (Failures < 40) std::printf("  FAIL %s %s\n", What, Detail); }
}

int main()
{
    char D[220];
    // Asterion's fine cells are about 85 m a block; height uses the shared skyline band.
    const double BlockHalf = 4270.0, MaxHeight = SkylineHeightCm;
    const int32 Seeds = 20000;

    std::printf("Massing\n");
    int32 Footprints[6] = {}, Crowns[6] = {};
    std::vector<int32> StoreyTally;
    int32 WithSkybridge = 0, WithPlant = 0, Residential = 0, Penthouses = 0;
    for (int32 S = 0; S < Seeds; ++S)
    {
        const uint32 Seed = Voyager::Hash(uint32(S) * 2654435761u + 17u);
        const FTowerPlan Plan = PlanFor(Seed, BlockHalf, MaxHeight);
        std::snprintf(D, sizeof D, "seed=%u storeys=%d segments=%d", Seed, Plan.Storeys, Plan.SegmentCount);

        Check(Plan.Storeys >= MinStoreys && Plan.Storeys <= MaxStoreys, "storey band", D);
        Check(Plan.Storeys * StoreyCm <= MaxHeight + 1e-6, "inside the height band", D);
        Check(Plan.SegmentCount >= 2 && Plan.SegmentCount <= MaxSegments, "segment count", D);

        // Segments must tile the tower exactly: no gap, no overlap, no storey unclaimed.
        int32 Cursor = 0;
        for (int32 I = 0; I < Plan.SegmentCount; ++I)
        {
            const FSegment& Seg = Plan.Segments[I];
            Check(Seg.FirstStorey == Cursor, "segments tile without a gap", D);
            Check(Seg.Storeys >= 1, "no empty segment", D);
            Cursor += Seg.Storeys;
        }
        Check(Cursor == Plan.Storeys, "segments cover every storey", D);

        // The podium is the widest thing the tower has, and the shaft only steps in.
        Check(Plan.PodiumStoreys >= 1 && Plan.PodiumStoreys < Plan.Storeys, "podium height", D);
        Check(Plan.PodiumHalfWidthCm <= BlockHalf * .92 + 1e-6 &&
              Plan.PodiumHalfDepthCm <= BlockHalf * .92 + 1e-6, "tower leaves a street gap", D);
        for (int32 I = 1; I < Plan.SegmentCount; ++I)
        {
            const FSegment& Seg = Plan.Segments[I];
            Check(Seg.HalfWidthCm <= Plan.PodiumHalfWidthCm + 1e-6 &&
                  Seg.HalfDepthCm <= Plan.PodiumHalfDepthCm + 1e-6, "shaft is inside the podium", D);
            if (I > 1)
            {
                const FSegment& Below = Plan.Segments[I - 1];
                Check(Seg.HalfWidthCm <= Below.HalfWidthCm + 1e-6 &&
                      Seg.HalfDepthCm <= Below.HalfDepthCm + 1e-6, "setbacks never step out", D);
            }
            Check(Seg.HalfWidthCm >= MinCoreHalfCm && Seg.HalfDepthCm >= MinCoreHalfCm, "segment stays buildable", D);
        }
        Check(Plan.CrownHeightCm >= 0 && Plan.CrownHeightCm <= Plan.HeightCm() * .30 + 1e-6, "crown is a share of the tower", D);
        if (Plan.Crown == ECrown::Flat) Check(Plan.CrownHeightCm == 0.0, "a flat crown has no height", D);

        Footprints[int32(Plan.Footprint)]++;
        Crowns[int32(Plan.Crown)]++;
        StoreyTally.push_back(Plan.Storeys);
        if (Plan.bSkybridge) { ++WithSkybridge; Check(Plan.SkybridgeStorey >= 1 && Plan.SkybridgeStorey < Plan.Storeys, "skybridge storey", D); }
        if (Plan.PlantStride > 0) ++WithPlant;
        bool bRes = false, bPent = false;
        for (int32 I = 0; I < Plan.SegmentCount; ++I)
        {
            if (Plan.Segments[I].Programme == EProgramme::Habitation) bRes = true;
            if (Plan.Segments[I].Programme == EProgramme::Penthouse) bPent = true;
        }
        Residential += bRes ? 1 : 0;
        Penthouses += bPent ? 1 : 0;
    }

    std::printf("Determinism\n");
    for (int32 S = 0; S < 400; ++S)
    {
        const uint32 Seed = Voyager::Hash(uint32(S) * 40503u + 7u);
        const FTowerPlan A = PlanFor(Seed, BlockHalf, MaxHeight);
        const FTowerPlan B = PlanFor(Seed, BlockHalf, MaxHeight);
        Check(A.Storeys == B.Storeys && A.SegmentCount == B.SegmentCount &&
              A.Footprint == B.Footprint && A.Crown == B.Crown &&
              A.CrownHeightCm == B.CrownHeightCm, "a plan is reproducible");
        FRoom RA[MaxRoomsPerStorey], RB[MaxRoomsPerStorey];
        for (int32 Storey = A.Storeys - 1; Storey >= 0; --Storey)
        {
            const int32 NA = StoreyLayout(A, Storey, RA, MaxRoomsPerStorey);
            const int32 NB = StoreyLayout(B, Storey, RB, MaxRoomsPerStorey);
            Check(NA == NB, "a floorplate is reproducible in reverse order");
            for (int32 I = 0; I < NA; ++I)
                Check(RA[I].CentreXCm == RB[I].CentreXCm && RA[I].CentreYCm == RB[I].CentreYCm &&
                      RA[I].HalfWidthCm == RB[I].HalfWidthCm, "a room is reproducible");
        }
    }

    std::printf("Floorplates\n");
    int64 TotalRooms = 0, PartitionedStoreys = 0, EmptyStoreys = 0;
    int32 MinRoomsSeen = 1 << 30, MaxRoomsSeen = 0;
    for (int32 S = 0; S < 4000; ++S)
    {
        const uint32 Seed = Voyager::Hash(uint32(S) * 104729u + 3u);
        const FTowerPlan Plan = PlanFor(Seed, BlockHalf, MaxHeight);
        for (int32 Storey = 0; Storey < Plan.Storeys; ++Storey)
        {
            FRoom Rooms[MaxRoomsPerStorey];
            const int32 Count = StoreyLayout(Plan, Storey, Rooms, MaxRoomsPerStorey);
            const EProgramme Programme = ProgrammeAt(Plan, Storey);
            double HalfW = 0, HalfD = 0, Yaw = 0;
            PlateAt(Plan, Storey, HalfW, HalfD, Yaw);
            const FCore Core = CoreAt(Plan, Storey);
            double CorrW = 0, CorrD = 0;
            CorridorAt(Plan, Storey, CorrW, CorrD);
            std::snprintf(D, sizeof D, "seed=%u storey=%d/%d programme=%d rooms=%d plate=%.0fx%.0f",
                Seed, Storey, Plan.Storeys, int32(Programme), Count, HalfW, HalfD);

            // The core always fits its plate with a corridor and a room row either side.
            Check(Core.HalfWidthCm >= MinCoreHalfCm && Core.HalfDepthCm >= MinCoreHalfCm, "core is usable", D);
            Check(Core.HalfWidthCm < HalfW && Core.HalfDepthCm < HalfD, "core inside the plate", D);
            Check(Core.StairHalfWidthCm > 0 && Core.StairHalfWidthCm < Core.HalfWidthCm, "stair inside the core", D);
            Check(CorrW <= HalfW - WallCm + 1e-6, "corridor inside the plate", D);
            Check(CorrD > Core.HalfDepthCm, "corridor clears the core", D);

            if (Count == 0) { ++EmptyStoreys; continue; }
            ++PartitionedStoreys; TotalRooms += Count;
            MinRoomsSeen = Count < MinRoomsSeen ? Count : MinRoomsSeen;
            MaxRoomsSeen = Count > MaxRoomsSeen ? Count : MaxRoomsSeen;
            Check(Programme != EProgramme::Plant && Programme != EProgramme::Lobby, "only partitioned programmes get rooms", D);

            for (int32 I = 0; I < Count; ++I)
            {
                const FRoom& R = Rooms[I];
                Check(R.HalfWidthCm >= (MinRoomCm - WallCm) * .5 && R.HalfDepthCm >= (MinRoomCm - WallCm) * .5, "room is usable", D);
                // Inside the plate.
                Check(std::fabs(R.CentreXCm) + R.HalfWidthCm <= HalfW - WallCm + 1e-6, "room inside the plate across", D);
                Check(std::fabs(R.CentreYCm) + R.HalfDepthCm <= HalfD - WallCm + 1e-6, "room inside the plate along", D);
                // Clear of the core and of the corridor band.
                Check(std::fabs(R.CentreYCm) - R.HalfDepthCm >= CorrD - 1e-6, "room clears the corridor and the core", D);
                // The door is on the corridor's outer edge, and on this room's own face.
                Check(std::fabs(std::fabs(R.DoorYCm) - CorrD) < 1e-6, "door is on the corridor", D);
                Check(std::fabs(R.DoorXCm - R.CentreXCm) <= R.HalfWidthCm + 1e-6, "door is on this room", D);
                Check(std::fabs(R.DoorXCm) <= CorrW + 1e-6, "door is within the corridor's run", D);
                Check((R.DoorYCm > 0) == (R.CentreYCm > 0), "door faces the corridor", D);
                Check(R.HalfWidthCm * 2 >= DoorWidthCm, "room is wide enough for its door", D);
                // No two rooms overlap.
                for (int32 J = I + 1; J < Count; ++J)
                {
                    const FRoom& O = Rooms[J];
                    const bool bApart = std::fabs(R.CentreXCm - O.CentreXCm) >= R.HalfWidthCm + O.HalfWidthCm - 1e-6 ||
                                        std::fabs(R.CentreYCm - O.CentreYCm) >= R.HalfDepthCm + O.HalfDepthCm - 1e-6;
                    Check(bApart, "rooms do not overlap", D);
                }
            }
        }
        // Programme stack: the ground floor is a lobby, the top is never plant.
        Check(ProgrammeAt(Plan, 0) == EProgramme::Lobby, "the street floor is a lobby", D);
        Check(SegmentAt(Plan, Plan.Storeys - 1) >= 0, "the top storey belongs to a segment", D);
        Check(SegmentAt(Plan, Plan.Storeys) < 0 && SegmentAt(Plan, -1) < 0, "storeys outside the tower are rejected", D);
        // Built height agrees with the massing, allowing for double-height retail.
        Check(BuiltHeightCm(Plan) >= Plan.HeightCm() - 1e-6, "built height covers the massing", D);
    }

    std::printf("\nVariety over %d seeds\n", Seeds);
    std::printf("  footprints  rect %d  chamfered %d  cross %d  round %d  twin %d  slab %d\n",
        Footprints[0], Footprints[1], Footprints[2], Footprints[3], Footprints[4], Footprints[5]);
    std::printf("  crowns      flat %d  mast %d  dome %d  blade %d  terrace %d  cluster %d\n",
        Crowns[0], Crowns[1], Crowns[2], Crowns[3], Crowns[4], Crowns[5]);
    for (int32 I = 0; I < 6; ++I)
    {
        Check(Footprints[I] > Seeds / 20, "every footprint appears");
        Check(Crowns[I] > Seeds / 20, "every crown appears");
    }
    std::sort(StoreyTally.begin(), StoreyTally.end());
    const int32 P10 = StoreyTally[StoreyTally.size() / 10];
    const int32 P50 = StoreyTally[StoreyTally.size() / 2];
    const int32 P90 = StoreyTally[StoreyTally.size() * 9 / 10];
    const int32 Tallest = StoreyTally.back();
    std::printf("  storeys     p10 %d  p50 %d  p90 %d  max %d  (%.0f m to %.0f m)\n",
        P10, P50, P90, Tallest, P10 * StoreyCm / 100, Tallest * StoreyCm / 100);
    // A skyline, not a field of equal blocks: a low median with a real tail of giants.
    Check(P50 < P90, "the median tower is shorter than the tall decile");
    Check(Tallest >= 90, "the tail reaches real giants");
    Check(P10 <= 25, "most of the fabric is low rise");
    std::printf("  skybridges %d  plant stacks %d  residential %d  penthouses %d\n",
        WithSkybridge, WithPlant, Residential, Penthouses);
    Check(WithSkybridge > 0 && WithSkybridge < Seeds, "skybridges are a minority");
    Check(Residential > Seeds / 5 && Residential < Seeds * 4 / 5, "the city is mixed use");
    std::printf("  rooms       storeys partitioned %lld  empty %lld  total rooms %lld  per storey %d..%d\n",
        (long long)PartitionedStoreys, (long long)EmptyStoreys, (long long)TotalRooms, MinRoomsSeen, MaxRoomsSeen);
    Check(PartitionedStoreys > 0 && TotalRooms > 0, "floorplates produce rooms");
    Check(MinRoomsSeen >= 2, "a partitioned storey has both rows");

    std::printf("\n%d checks, %d failures\n", Checks, Failures);
    return Failures == 0 ? 0 : 1;
}
