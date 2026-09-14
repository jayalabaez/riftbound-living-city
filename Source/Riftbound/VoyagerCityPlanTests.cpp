#include "VoyagerCityPlan.h"
#include "VoyagerSettlement.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace VoyagerCityPlan;

namespace
{
    uint32 TestSiteSeed(int32 System, int32 Planet, int32 Site)
    {
        return Voyager::Hash(uint32(Voyager::PlanetSeed(System,Planet)) ^ uint32(Site + 1) * 73856093u);
    }
    struct FTestSite { int32 System, Planet, Site; uint32 Seed; };
    TArray<FTestSite> TestSites()
    {
        TArray<FTestSite> Sites;
        for (int32 System : {1,42,9001})
            for (int32 Planet = 0; Planet < Voyager::PlanetCount; ++Planet)
                for (int32 Site = 0; Site < AVoyagerSettlement::SitesPerPlanet; ++Site)
                    Sites.Add({System,Planet,Site,TestSiteSeed(System,Planet,Site)});
        return Sites;
    }
}

/** The role budget is the city's housing and job supply: `VoyagerCityLife` turns roles
 * into simulation building kinds, so a district may move a role but never add or drop
 * one. Ten of each, on every seed, or citizens lose homes and workplaces. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoyagerCityPlanZoning,
    "Riftbound.Voyager.CityPlan.DistrictsAndRoleBudget",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoyagerCityPlanZoning::RunTest(const FString& Parameters)
{
    // Index order is save data: persisted structural damage is keyed by building index.
    int32 Expected = 0;
    for (int32 Row = 0; Row < GridSize; ++Row)
        for (int32 Column = 0; Column < GridSize; ++Column)
        {
            if (IsCivicSquare(Column,Row))
            {
                TestEqual(TEXT("The civic square has no plot"),PlotIndexAt(Column,Row),int32(INDEX_NONE));
                continue;
            }
            TestEqual(TEXT("Plot indices keep the original row-major order"),PlotIndexAt(Column,Row),Expected);
            int32 BackColumn = -1, BackRow = -1;
            TestTrue(TEXT("Plot index round trips to its cell"),
                PlotCellOf(Expected,BackColumn,BackRow) && BackColumn == Column && BackRow == Row);
            ++Expected;
        }
    TestEqual(TEXT("Sixty plots"),Expected,PlotCount);
    TestEqual(TEXT("The settlement agrees on the plot count"),AVoyagerSettlement::BuildingCount(),PlotCount);

    for (const FTestSite& Site : TestSites())
    {
        const FString Where = FString::Printf(TEXT("system=%d planet=%d site=%d"),Site.System,Site.Planet,Site.Site);
        int32 Roles[PlotCount];
        AssignRoles(Site.Seed,Roles);

        int32 RoleTally[RoleCount] = {};
        int32 DistrictTally[DistrictCount] = {};
        int32 HomesOutsideCore = 0, CivicInCore = 0;
        for (int32 Index = 0; Index < PlotCount; ++Index)
        {
            int32 Column = 0, Row = 0;
            TestTrue(TEXT("Every plot has a cell"),PlotCellOf(Index,Column,Row));
            const EDistrict District = DistrictFor(Column,Row,Site.Seed);
            ++DistrictTally[int32(District)];
            if (!TestTrue(*FString::Printf(TEXT("Every plot has a role: %s"),*Where),
                Roles[Index] >= 0 && Roles[Index] < RoleCount)) return false;
            ++RoleTally[Roles[Index]];
            if (District == EDistrict::Industrial)
                TestTrue(*FString::Printf(TEXT("Workshops stay on the outer ring: %s"),*Where),RingOf(Column,Row) >= 3);
            if (Roles[Index] == 4 && RingOf(Column,Row) >= 2) ++HomesOutsideCore;
            if (Roles[Index] == 5 && District == EDistrict::Civic) ++CivicInCore;
        }
        for (int32 Role = 0; Role < RoleCount; ++Role)
            TestEqual(*FString::Printf(TEXT("Ten plots of role %d: %s"),Role,*Where),RoleTally[Role],PlotsPerRole);
        TestEqual(*FString::Printf(TEXT("The civic core is ring one: %s"),*Where),DistrictTally[int32(EDistrict::Civic)],12);
        TestEqual(*FString::Printf(TEXT("One industrial quadrant: %s"),*Where),DistrictTally[int32(EDistrict::Industrial)],7);
        TestEqual(*FString::Printf(TEXT("A residential outer ring: %s"),*Where),DistrictTally[int32(EDistrict::Residential)],21);
        TestEqual(*FString::Printf(TEXT("Every home sits outside the civic core: %s"),*Where),HomesOutsideCore,PlotsPerRole);
        TestTrue(*FString::Printf(TEXT("The core actually holds civic buildings: %s"),*Where),CivicInCore >= 8);

        // Reproducible, and independent of the order plots are asked for.
        int32 Again[PlotCount];
        AssignRoles(Site.Seed,Again);
        for (int32 Index = PlotCount - 1; Index >= 0; --Index)
            TestEqual(TEXT("Role assignment is reproducible"),Again[Index],Roles[Index]);
    }
    return true;
}

/** Every footprint, and the foundation apron drawn around it, stays inside its own grid
 * cell and clear of every bounding right of way. `FindBuildingAt` resolves a world
 * position to a cell before testing local bounds, and weapon hits, destruction targets
 * and interaction all go through it — so a containment failure is a gameplay bug. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoyagerCityPlanPlacement,
    "Riftbound.Voyager.CityPlan.PlotContainmentAndMassing",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoyagerCityPlanPlacement::RunTest(const FString& Parameters)
{
    const FCityForm& Form = DefaultForm();
    TestTrue(TEXT("Three distinct road widths"),
        RoadHalfFootprintCm(4,Form) > RoadHalfFootprintCm(2,Form) &&
        RoadHalfFootprintCm(2,Form) > RoadHalfFootprintCm(1,Form));
    int32 Primary = 0, Secondary = 0, Local = 0;
    for (int32 Axis = 0; Axis < StreetAxes; ++Axis)
        switch (RoadClassFor(Axis))
        {
        case ERoadClass::Primary: ++Primary; break;
        case ERoadClass::Secondary: ++Secondary; break;
        default: ++Local; break;
        }
    TestEqual(TEXT("One avenue each way"),Primary,1);
    TestEqual(TEXT("Two arterials each way"),Secondary,2);
    TestEqual(TEXT("Six local streets each way"),Local,6);

    for (const FTestSite& Site : TestSites())
    {
        const FString Where = FString::Printf(TEXT("system=%d planet=%d site=%d"),Site.System,Site.Planet,Site.Site);
        int32 Roles[PlotCount];
        AssignRoles(Site.Seed,Roles);
        FPlot Plots[PlotCount];
        double Mean = 0, MinWidth = TNumericLimits<double>::Max(), MaxWidth = 0;
        double CommercialStoreys = 0, ResidentialStoreys = 0;
        int32 CommercialCount = 0, ResidentialCount = 0;

        for (int32 Index = 0; Index < PlotCount; ++Index)
        {
            FPlot& Plot = Plots[Index];
            if (!TestTrue(TEXT("Every plot resolves"),BuildPlot(Index,Site.Seed,Form,Roles,Plot))) return false;
            const FString What = FString::Printf(TEXT("%s plot=%d cell=(%d,%d)"),*Where,Index,Plot.Column,Plot.Row);

            const double CellX = (double(Plot.Column) - (GridSize - 1) * .5) * PlotSpacingCm;
            const double CellY = (double(Plot.Row)    - (GridSize - 1) * .5) * PlotSpacingCm;
            const double OffsetX = Plot.CentreXCm - CellX, OffsetY = Plot.CentreYCm - CellY;

            TestTrue(*FString::Printf(TEXT("Footprint inside its cell across: %s"),*What),
                FMath::Abs(OffsetX) + Plot.HalfXCm + PlotMarginCm <= HalfCellCm + UE_DOUBLE_KINDA_SMALL_NUMBER);
            TestTrue(*FString::Printf(TEXT("Footprint inside its cell along: %s"),*What),
                FMath::Abs(OffsetY) + Plot.HalfYCm + PlotMarginCm <= HalfCellCm + UE_DOUBLE_KINDA_SMALL_NUMBER);

            double Left = 0, Right = 0, Front = 0, Back = 0;
            CellLimits(Plot.Column,Plot.Row,Form,Left,Right,Front,Back);
            TestTrue(*FString::Printf(TEXT("Clear of the left street: %s"),*What),Plot.HalfXCm - OffsetX <= Left + UE_DOUBLE_KINDA_SMALL_NUMBER);
            TestTrue(*FString::Printf(TEXT("Clear of the right street: %s"),*What),Plot.HalfXCm + OffsetX <= Right + UE_DOUBLE_KINDA_SMALL_NUMBER);
            TestTrue(*FString::Printf(TEXT("Clear of the entrance street and its apron: %s"),*What),Plot.HalfYCm - OffsetY <= Front + UE_DOUBLE_KINDA_SMALL_NUMBER);
            TestTrue(*FString::Printf(TEXT("Clear of the rear street: %s"),*What),Plot.HalfYCm + OffsetY <= Back + UE_DOUBLE_KINDA_SMALL_NUMBER);

            TestTrue(*FString::Printf(TEXT("Footprint large enough for a stair core: %s"),*What),
                Plot.WidthCm >= 1400.0 && Plot.DepthCm >= 1400.0);
            TestTrue(*FString::Printf(TEXT("Storey clamp: %s"),*What),
                Plot.Storeys >= MinStoreys && Plot.Storeys <= MaxStoreys);
            TestTrue(*FString::Printf(TEXT("The entrance approach reaches past the threshold and stays off the carriageway: %s"),*What),
                Plot.ApproachCm > 225.0 &&
                Plot.ApproachCm <= Front - (Plot.HalfYCm - OffsetY) + DoorApronCm + UE_DOUBLE_KINDA_SMALL_NUMBER);

            Mean += Plot.Storeys;
            MinWidth = FMath::Min(MinWidth,Plot.WidthCm);
            MaxWidth = FMath::Max(MaxWidth,Plot.WidthCm);
            if (Plot.District == EDistrict::Commercial) { CommercialStoreys += Plot.Storeys; ++CommercialCount; }
            if (Plot.District == EDistrict::Residential) { ResidentialStoreys += Plot.Storeys; ++ResidentialCount; }
        }

        for (int32 A = 0; A < PlotCount; ++A)
            for (int32 B = A + 1; B < PlotCount; ++B)
                TestTrue(*FString::Printf(TEXT("Footprints and foundations do not overlap: %s plots %d and %d"),*Where,A,B),
                    FMath::Abs(Plots[A].CentreXCm - Plots[B].CentreXCm) >= Plots[A].HalfXCm + Plots[B].HalfXCm + 2 * FoundationPadCm ||
                    FMath::Abs(Plots[A].CentreYCm - Plots[B].CentreYCm) >= Plots[A].HalfYCm + Plots[B].HalfYCm + 2 * FoundationPadCm);

        // The objective form of "it no longer reads as one repeated grid".
        Mean /= PlotCount;
        double Variance = 0;
        for (const FPlot& Plot : Plots) Variance += FMath::Square(Plot.Storeys - Mean);
        const double Sigma = FMath::Sqrt(Variance / PlotCount);
        TestTrue(*FString::Printf(TEXT("Storey counts vary across the city (sigma %.2f): %s"),Sigma,*Where),Sigma >= 2.0);
        TestTrue(*FString::Printf(TEXT("Footprint widths vary across the city (%.0f cm): %s"),MaxWidth - MinWidth,*Where),
            MaxWidth - MinWidth >= 900.0);
        CommercialStoreys /= FMath::Max(1,CommercialCount);
        ResidentialStoreys /= FMath::Max(1,ResidentialCount);
        TestTrue(*FString::Printf(TEXT("The commercial spine stands above the housing ring (%.1f vs %.1f): %s"),
            CommercialStoreys,ResidentialStoreys,*Where),CommercialStoreys >= ResidentialStoreys + 4.0);
    }
    return true;
}

/** The street graph API must reproduce the lattice the citizen and security routers used
 * to hardcode, so moving them onto it changes no behaviour today — and a later street
 * network only has to change the generator and these functions. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoyagerCityPlanStreetGraph,
    "Riftbound.Voyager.CityPlan.StreetGraph",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoyagerCityPlanStreetGraph::RunTest(const FString& Parameters)
{
    const int32 Span = AVoyagerSettlement::StreetSpan;
    TestEqual(TEXT("Eighty-one street nodes"),AVoyagerSettlement::StreetNodeCount(),Span * Span);

    for (int32 Node = 0; Node < AVoyagerSettlement::StreetNodeCount(); ++Node)
    {
        int32 AxisX = -1, AxisY = -1;
        TestTrue(TEXT("Every node maps to a pair of axes"),AVoyagerSettlement::StreetNodeAxes(Node,AxisX,AxisY));
        TestEqual(TEXT("Node identity round trips"),AVoyagerSettlement::StreetNodeAt(AxisX,AxisY),Node);

        TArray<int32,TInlineAllocator<4>> Links;
        AVoyagerSettlement::GetStreetLinks(Node,Links);
        TArray<int32,TInlineAllocator<4>> Lattice;
        if (AxisX > 0) Lattice.Add(Node - 1);
        if (AxisX < Span - 1) Lattice.Add(Node + 1);
        if (AxisY > 0) Lattice.Add(Node - Span);
        if (AxisY < Span - 1) Lattice.Add(Node + Span);
        TestEqual(TEXT("Link count matches the original lattice"),Links.Num(),Lattice.Num());
        for (int32 Link : Lattice) TestTrue(TEXT("Link set matches the original lattice"),Links.Contains(Link));
        for (int32 Link : Links)
        {
            TArray<int32,TInlineAllocator<4>> Back;
            AVoyagerSettlement::GetStreetLinks(Link,Back);
            TestTrue(TEXT("Street links are symmetric"),Back.Contains(Node));
        }
    }

    TestFalse(TEXT("Out of range nodes are rejected"),
        AVoyagerSettlement::StreetNodeAt(-1,0) != INDEX_NONE || AVoyagerSettlement::StreetNodeAt(0,Span) != INDEX_NONE);

    // Breadth-first reachability: no citizen may be stranded on an island.
    TBitArray<> Seen(false,AVoyagerSettlement::StreetNodeCount());
    TArray<int32> Queue;
    Queue.Add(0); Seen[0] = true;
    for (int32 Cursor = 0; Cursor < Queue.Num(); ++Cursor)
    {
        TArray<int32,TInlineAllocator<4>> Links;
        AVoyagerSettlement::GetStreetLinks(Queue[Cursor],Links);
        for (int32 Link : Links) if (!Seen[Link]) { Seen[Link] = true; Queue.Add(Link); }
    }
    TestEqual(TEXT("Every street node is reachable"),Queue.Num(),AVoyagerSettlement::StreetNodeCount());

    for (int32 Building = 0; Building < AVoyagerSettlement::BuildingCount(); ++Building)
    {
        int32 NodeA = INDEX_NONE, NodeB = INDEX_NONE, Column = 0, Row = 0;
        TestTrue(TEXT("Every building has a frontage"),AVoyagerSettlement::BuildingFrontageNodes(Building,NodeA,NodeB));
        TestTrue(TEXT("Every building has a cell"),PlotCellOf(Building,Column,Row));
        TestEqual(TEXT("Frontage matches the original attachment"),NodeA,AVoyagerSettlement::StreetNodeAt(Column,Row));
        TestEqual(TEXT("Frontage matches the original attachment"),NodeB,AVoyagerSettlement::StreetNodeAt(Column + 1,Row));
    }
    return true;
}

#endif
