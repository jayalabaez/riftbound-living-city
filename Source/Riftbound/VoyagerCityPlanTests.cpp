#include "VoyagerCityPlan.h"
#include "VoyagerSettlement.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace VoyagerCityPlan;

namespace
{
    uint32 TestSiteSeed(int32 System, int32 Planet, int32 Site)
    {
        return Voyager::CitySeed(System,Planet,Site);
    }
    struct FTestSite { int32 System, Planet, Site; uint32 Seed; };
    TArray<FTestSite> TestSites()
    {
        TArray<FTestSite> Sites;
        for (int32 System : {1,42,9001})
            for (int32 Planet = 0; Planet < Voyager::PlanetCount; ++Planet)
                for (int32 Site = 0; Site < Voyager::CitySiteCount(System,Planet); ++Site)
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
            const bool bShop = Plot.Role == 0 || Plot.Role == 2, bPublic = Plot.Role == 1 || Plot.Role == 5;
            TestTrue(*FString::Printf(TEXT("The facade shows the building's use: %s role=%d facade=%d"),*What,Plot.Role,int32(Plot.Facade)),
                bShop ? Plot.Facade == EFacade::Shopfront :
                bPublic ? Plot.Facade == EFacade::Civic :
                Plot.Role == 3 ? Plot.Facade == EFacade::Shed :
                Plot.Facade == EFacade::RowHouse || Plot.Facade == EFacade::Shopfront);
            TestTrue(*FString::Printf(TEXT("The entrance approach reaches past the threshold and stays off the carriageway: %s"),*What),
                Plot.ApproachCm > 225.0 &&
                Plot.ApproachCm <= Front - (Plot.HalfYCm - OffsetY) + DoorApronCm + UE_DOUBLE_KINDA_SMALL_NUMBER);
            TestTrue(*FString::Printf(TEXT("The kerb limit is the entrance carriageway edge: %s"),*What),
                FMath::IsNearlyEqual(Plot.KerbCm,(OffsetY - Plot.HalfYCm) + HalfCellCm - RoadFormFor(Plot.Row,Form).CarriagewayCm * .5,.01));
            TestTrue(*FString::Printf(TEXT("A lengthened approach has room before the kerb: %s"),*What),
                Plot.KerbCm >= Plot.ApproachCm + 400.0);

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

/** Entrances stay walkable on real terrain. The ramp runs from the foundation apron edge
 * down to the approach point, and the foundation stands on the highest apron corner; a
 * short planned approach on a slope turned that ramp into a wall the player could not
 * climb. Every building on every fixture planet, plus the home world, is swept. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoyagerCityEntranceGrade,
    "Riftbound.Voyager.CityPlan.EntranceRampGrade",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoyagerCityEntranceGrade::RunTest(const FString& Parameters)
{
    // A plain ramp is held under 26.6 degrees; a hillside flight of steps under 35. The
    // character walks 44.8, so the half degree here only absorbs radial measurement.
    const double MaxDegrees = FMath::RadiansToDegrees(FMath::Atan(MaxEntranceStepGrade)) + .5;
    double WorstDegrees = 0;
    FString Worst;
    int32 Entrances = 0, Steep = 0, Stepped = 0, PlannedTooSteep = 0;
    const FCityForm& Form = DefaultForm();
    for (int32 System : {1,42,9001,Voyager::HomeSystem})
        for (int32 Planet = 0; Planet < Voyager::PlanetCount; ++Planet)
            for (int32 Site = 0; Site < Voyager::CitySiteCount(System,Planet); ++Site)
                for (int32 Index = 0; Index < AVoyagerSettlement::BuildingCount(); ++Index)
                {
                    FVoyagerBuildingInfo B;
                    if (!TestTrue(TEXT("Every building resolves"),AVoyagerSettlement::GetBuildingInfo(System,Planet,Site,Index,B))) return false;
                    const FVector Ramp = B.DoorThreshold - B.DoorOutside;
                    const double Rise = FMath::Abs(FVector::DotProduct(Ramp,B.Up));
                    const double Run = FVector::VectorPlaneProject(Ramp,B.Up).Size();
                    const double Degrees = FMath::RadiansToDegrees(FMath::Atan2(Rise,Run));
                    const FString What = FString::Printf(TEXT("system=%d planet=%d site=%d building=%d rise=%.0f run=%.0f (%.1f deg)"),
                        System,Planet,Site,Index,Rise,Run,Degrees);
                    TestTrue(*FString::Printf(TEXT("Approach lies beyond the foundation apron: %s"),*What),Run >= 30.0);
                    TestTrue(*FString::Printf(TEXT("Entrance ramp is walkable: %s"),*What),Degrees <= MaxDegrees);
                    ++Entrances;
                    Steep += Degrees > 20.0;
                    Stepped += Rise > Run * EntranceStepGrade;
                    if (Degrees > WorstDegrees) { WorstDegrees = Degrees; Worst = What; }

                    // Evidence only: the same ramp ending at the unextended planned approach.
                    FPlot Plot;
                    if (BuildPlot(Index,TestSiteSeed(System,Planet,Site),Form,nullptr,Plot))
                    {
                        const FVector Planned = Voyager::SurfacePoint(System,Planet,
                            (B.Floor - B.Right * (B.Depth * .5 + Plot.ApproachCm) - Voyager::PlanetCenter(System,Planet)).GetSafeNormal(),20);
                        const FVector PlannedRamp = B.DoorThreshold - Planned;
                        PlannedTooSteep += FMath::RadiansToDegrees(FMath::Atan2(FMath::Abs(FVector::DotProduct(PlannedRamp,B.Up)),
                            FVector::VectorPlaneProject(PlannedRamp,B.Up).Size())) > MaxDegrees;
                    }
                }
    TestEqual(TEXT("All ordinary and consolidated entrances checked"),Entrances,4*Voyager::SystemCityCount*AVoyagerSettlement::BuildingCount());
    AddInfo(FString::Printf(TEXT("%d entrances, %d steeper than 20 degrees, %d drawn as steps, %d would exceed %.1f degrees at the planned approach, worst %s"),
        Entrances,Steep,Stepped,PlannedTooSteep,MaxDegrees,*Worst));
    return true;
}

/** Punched facades: every bay centre is glass, so anything aiming at a window finds one,
 * and piers never close an opening down to a slot. Street names follow the hierarchy. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoyagerCityWindowRhythm,
    "Riftbound.Voyager.CityPlan.WindowRhythmAndStreetNames",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoyagerCityWindowRhythm::RunTest(const FString& Parameters)
{
    double NarrowestWindow = TNumericLimits<double>::Max();
    for (int32 FacadeIndex = 0; FacadeIndex < 4; ++FacadeIndex)
        for (bool bStorefront : {false,true})
            for (double Span = 400.0; Span <= 3400.0; Span += 7.0)
            {
                const EFacade Facade = EFacade(FacadeIndex);
                const FWindowBays Bays = WindowBaysFor(Facade,Span,bStorefront);
                const FString What = FString::Printf(TEXT("facade=%d storefront=%d span=%.0f bays=%d pier=%.0f window=%.0f"),
                    FacadeIndex,bStorefront,Span,Bays.Count,Bays.PierCm,Bays.WindowCm);
                if (!TestTrue(*FString::Printf(TEXT("Bays tile the wall: %s"),*What),
                    Bays.Count >= 2 && FMath::IsNearlyEqual(Bays.BayCm * Bays.Count,Span,1e-6))) return false;
                TestTrue(*FString::Printf(TEXT("Piers only off storefronts: %s"),*What),bStorefront ? Bays.PierCm == 0.0 : Bays.PierCm > 0.0);
                TestTrue(*FString::Printf(TEXT("Every opening is a usable window: %s"),*What),
                    Bays.WindowCm >= FMath::Min(120.0,Bays.BayCm) - 1e-6);
                if (Span >= 1400.0) NarrowestWindow = FMath::Min(NarrowestWindow,Bays.WindowCm);
                for (double Offset = -Span * .5; Offset <= Span * .5; Offset += Span / 13.0)
                {
                    const double Centre = NearestWindowCentreCm(Facade,Span,Offset,bStorefront);
                    TestTrue(*FString::Printf(TEXT("Aimed point is a bay centre: %s"),*What),
                        FMath::IsNearlyEqual(FMath::Fmod(Centre + Span * .5,Bays.BayCm),Bays.BayCm * .5,1e-6));
                    TestTrue(*FString::Printf(TEXT("Aimed point is the nearest window: %s"),*What),
                        FMath::Abs(Centre - Offset) <= Bays.BayCm * .5 + 1e-6);
                }
            }
    AddInfo(FString::Printf(TEXT("Narrowest window on a full-size wall: %.0f cm"),NarrowestWindow));

    TSet<FString> Across, Along;
    for (int32 Axis = 0; Axis < StreetAxes; ++Axis)
    {
        Across.Add(StreetName(Axis,false));
        Along.Add(StreetName(Axis,true));
        const FString Suffix = StreetSuffix(Axis);
        TestEqual(TEXT("Street suffix follows the road class"),Suffix,
            FString(RoadClassFor(Axis) == ERoadClass::Primary ? TEXT("AVE") : RoadClassFor(Axis) == ERoadClass::Secondary ? TEXT("BLVD") : TEXT("ST")));
    }
    TestEqual(TEXT("Every north-south street has its own name"),Across.Num(),StreetAxes);
    TestEqual(TEXT("Every east-west street has its own name"),Along.Num(),StreetAxes);
    return true;
}

/** Residents walk sidewalks. Every pad and every sidewalk run between pads stands on a
 * raised sidewalk, every crossing spans exactly one carriageway, every door is reached from
 * the sidewalk in front of it, and no resident is stranded on an island of pads. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoyagerCitySidewalkGraph,
    "Riftbound.Voyager.CityPlan.SidewalkGraph",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoyagerCitySidewalkGraph::RunTest(const FString& Parameters)
{
    const int32 Nodes = AVoyagerSettlement::SidewalkNodes;
    TestEqual(TEXT("Four corner pads per street node"),Nodes,AVoyagerSettlement::StreetNodes * 4);
    TestEqual(TEXT("Out of range corners are rejected"),AVoyagerSettlement::SidewalkNodeAt(0,4),int32(INDEX_NONE));
    int32 Runs = 0, Crossings = 0;
    for (const FTestSite& Site : {FTestSite{42,0,0,0},FTestSite{1,1,1,0},FTestSite{Voyager::HomeSystem,0,0,0}})
    {
        const FString Where = FString::Printf(TEXT("system=%d planet=%d site=%d"),Site.System,Site.Planet,Site.Site);
        auto Clearance = [&](const FVector& At) { return AVoyagerSettlement::WalkingClearance(Site.System,Site.Planet,Site.Site,At); };
        for (int32 Node = 0; Node < Nodes; ++Node)
        {
            FVector At;
            if (!TestTrue(TEXT("Every pad resolves"),AVoyagerSettlement::GetSidewalkNode(Site.System,Site.Planet,Site.Site,Node,At))) return false;
            if(Voyager::IsCityPlanet(Site.System,Site.Planet))
            {
                // Pads at the cardinal axes are flush crossings of the four avenues.
                TestTrue(TEXT("Promenade or crossing height"),Clearance(At)==(Node%VoyagerTerraces::Quarter==0?20.:42.));
                TArray<int32,TInlineAllocator<4>> Adjacent;
                VoyagerTerraces::Links(Node,Adjacent);
                for(int32 Next:Adjacent)
                {
                    TArray<int32,TInlineAllocator<4>> Back;
                    VoyagerTerraces::Links(Next,Back);
                    TestTrue(TEXT("Promenade links are symmetric"),Back.Contains(Node));
                    FVector End;
                    AVoyagerSettlement::GetSidewalkNode(Site.System,Site.Planet,Site.Site,Next,End);
                    if(Node%VoyagerTerraces::Quarter&&Next%VoyagerTerraces::Quarter && Node/VoyagerTerraces::Samples==Next/VoyagerTerraces::Samples)
                        for(double T:{.2,.4,.5,.6,.8})TestTrue(TEXT("Raised promenade stays walkable"),Clearance(FMath::Lerp(At,End,T))>25.);
                }
                continue;
            }
            TestTrue(*FString::Printf(TEXT("A pad stands on a raised sidewalk: %s node=%d"),*Where,Node),Clearance(At) > 25.0);
            TArray<int32,TInlineAllocator<4>> Links;
            AVoyagerSettlement::GetSidewalkLinks(Node,Links);
            // Only the four outermost pads of the city, facing away from it, have no run.
            int32 AxisX = 0, AxisY = 0;
            AVoyagerSettlement::StreetNodeAxes(Node / 4,AxisX,AxisY);
            const bool bOuterCorner = (AxisX == 0 ? (Node % 4 & 1) == 0 : AxisX == StreetAxes - 1 && (Node % 4 & 1) != 0) &&
                (AxisY == 0 ? (Node % 4 & 2) == 0 : AxisY == StreetAxes - 1 && (Node % 4 & 2) != 0);
            if (bOuterCorner)
                TestEqual(*FString::Printf(TEXT("An outer city corner has only its two crossings: %s node=%d"),*Where,Node),Links.Num(),2);
            else
                TestTrue(*FString::Printf(TEXT("Every other pad has two crossings and at least one run: %s node=%d"),*Where,Node),Links.Num() >= 3);
            for (int32 Link : Links)
            {
                TArray<int32,TInlineAllocator<4>> Back;
                AVoyagerSettlement::GetSidewalkLinks(Link,Back);
                TestTrue(TEXT("Sidewalk links are symmetric"),Back.Contains(Node));
                if (Link < Node) continue;
                FVector Other;
                AVoyagerSettlement::GetSidewalkNode(Site.System,Site.Planet,Site.Site,Link,Other);
                const FVector Middle = (At + Other) * .5;
                if (Link / 4 == Node / 4)
                {
                    ++Crossings;
                    TestEqual(*FString::Printf(TEXT("A crossing's midpoint is on the carriageway: %s %d-%d"),*Where,Node,Link),Clearance(Middle),20.0);
                }
                else
                {
                    ++Runs;
                    // Sample the whole run, not only its middle: it must never leave the sidewalk.
                    for (double T : {.2,.4,.5,.6,.8})
                        TestTrue(*FString::Printf(TEXT("A sidewalk run stays on the sidewalk: %s %d-%d t=%.1f"),*Where,Node,Link,T),
                            Clearance(FMath::Lerp(At,Other,T)) > 25.0);
                }
            }
        }
        for (int32 Building = 0; Building < AVoyagerSettlement::BuildingCount(); ++Building)
        {
            int32 A = INDEX_NONE, B = INDEX_NONE;
            FVector Front;
            TestTrue(TEXT("Every door has a sidewalk"),AVoyagerSettlement::BuildingSidewalkNodes(Building,A,B));
            TArray<int32,TInlineAllocator<4>> Links;
            AVoyagerSettlement::GetSidewalkLinks(A,Links);
            TestTrue(TEXT("A door's two pads bound one sidewalk run"),Links.Contains(B));
            TestTrue(TEXT("The point before a door resolves"),AVoyagerSettlement::GetBuildingSidewalkPoint(Site.System,Site.Planet,Site.Site,Building,Front));
            TestTrue(*FString::Printf(TEXT("The point before a door is on its sidewalk: %s building=%d"),*Where,Building),Clearance(Front) > 25.0);
            FVoyagerBuildingInfo Info;
            AVoyagerSettlement::GetBuildingInfo(Site.System,Site.Planet,Site.Site,Building,Info);
            TestTrue(*FString::Printf(TEXT("The door is on the sidewalk's building side: %s building=%d"),*Where,Building),
                FVector::DotProduct(Info.DoorThreshold - Front,Info.Right) > 0);
        }
    }
    TBitArray<> Seen(false,Nodes);
    TArray<int32> Queue;
    Queue.Add(0); Seen[0] = true;
    for (int32 Cursor = 0; Cursor < Queue.Num(); ++Cursor)
    {
        TArray<int32,TInlineAllocator<4>> Links;
        AVoyagerSettlement::GetSidewalkLinks(Queue[Cursor],Links);
        for (int32 Link : Links) if (!Seen[Link]) { Seen[Link] = true; Queue.Add(Link); }
    }
    TestEqual(TEXT("Every pad is reachable on foot"),Queue.Num(),Nodes);
    AddInfo(FString::Printf(TEXT("%d sidewalk runs and %d crossings checked per three sites"),Runs,Crossings));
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
