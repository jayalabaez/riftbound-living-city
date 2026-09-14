#pragma once

#include "CoreMinimal.h"
#include "VoyagerData.h"

/** Pure city layout rules. Deterministic from a single site seed, allocation free and
 * free of world queries: nothing here touches an actor, a component or the terrain
 * field. The settlement presenter applies the radial transform and builds geometry.
 *
 * Two invariants in this file are gameplay invariants, not art:
 *
 *  1. Exactly ten plots carry each of the six roles. `VoyagerCityLife` turns roles into
 *     `lc::PlanetaryBuildingKind`, so the role budget is the city's housing and job
 *     supply. Districts change where a role sits, never how many exist.
 *  2. Every plot's footprint stays strictly inside its own grid cell. `FindBuildingAt`
 *     resolves a world position to a cell before testing local bounds, and weapon hits,
 *     destruction targets and interaction all go through it.
 */
namespace VoyagerCityPlan
{
    constexpr int32 GridSize = 8;
    constexpr int32 PlotCount = 60;                       // 8x8 minus the central 2x2 square
    constexpr int32 StreetAxes = GridSize + 1;            // nine axes each way
    constexpr int32 StreetNodeCount = StreetAxes * StreetAxes;
    constexpr int32 RoleCount = 6;
    constexpr int32 PlotsPerRole = PlotCount / RoleCount; // ten of each, always
    constexpr int32 DistrictCount = 5;
    constexpr int32 RoadClassCount = 3;

    constexpr double PlotSpacingCm = 5200.0;
    constexpr double HalfCellCm = PlotSpacingCm * .5;
    constexpr double CityHalfWidthCm = GridSize * .5 * PlotSpacingCm + 2900.0;
    /** Clear gap from the footprint to the cell boundary. It has to cover the 225 cm
     * foundation apron the presenter draws around every building, or neighbouring
     * foundations overlap and the nearest one spills onto the sidewalk. */
    constexpr double FoundationPadCm = 225.0;
    constexpr double PlotMarginCm = FoundationPadCm + 35.0;
    constexpr double DoorApronCm = 300.0;                 // reserved in front of every entrance
    constexpr double MaxJitterCm = 550.0;
    constexpr double MaxYawRadians = 0.06;
    constexpr double RoomHeightCm = 480.0;
    constexpr int32 MinStoreys = 3, MaxStoreys = 18;
    constexpr double MaxRoadGradeCm = 190.0;              // per 1500 cm road segment

    enum class EDistrict : uint8 { Civic = 0, Commercial, MixedUse, Residential, Industrial };
    enum class ERoadClass : uint8 { Primary = 0, Secondary, Local };
    enum class EFacade : uint8 { Civic = 0, Shopfront, RowHouse, Shed };

    struct FRoadForm
    {
        double CarriagewayCm, SidewalkCm, CurbHeightCm;
        bool bCentreLine, bLaneDashes, bCrosswalks;
        /** Half the full right of way: carriageway centre to the outer sidewalk edge. */
        double HalfFootprintCm() const { return CarriagewayCm * .5 + SidewalkCm; }
    };
    struct FDistrictForm
    {
        double MinWidthCm, MaxWidthCm;
        double MinDepthCm, MaxDepthCm;
        double MinHeightCm, MaxHeightCm;
        double SetbackCm;
    };
    struct FCityForm
    {
        FRoadForm Roads[RoadClassCount];
        FDistrictForm Districts[DistrictCount];
    };

    /** Reviewed built-in values. `Content/CityData/city_form.json` overrides them and is
     * clamped against these bounds on load; an unreadable file leaves these in place. */
    inline const FCityForm& DefaultForm()
    {
        static const FCityForm Form =
        {
            {
                // carriageway, sidewalk, curb, centre line, lane dashes, crosswalks
                {1000.0, 220.0, 14.0, true,  true,  true },   // Primary
                { 800.0, 180.0, 14.0, true,  false, true },   // Secondary
                { 560.0, 140.0, 10.0, false, false, false}    // Local
            },
            {
                // minW, maxW, minD, maxD, minH, maxH, setback
                {2400.0, 3100.0, 2400.0, 3100.0, 2400.0, 4300.0, 260.0},  // Civic
                {2200.0, 2900.0, 2100.0, 2800.0, 3400.0, 8400.0, 120.0},  // Commercial
                {2000.0, 2700.0, 2000.0, 2700.0, 1900.0, 4200.0, 200.0},  // MixedUse
                {1700.0, 2400.0, 2300.0, 3000.0, 1400.0, 2800.0, 420.0},  // Residential
                {2500.0, 3200.0, 2300.0, 3000.0, 1050.0, 2000.0, 240.0}   // Industrial
            }
        };
        return Form;
    }

    /** Deterministic scalar in [0,1) from an integer stream. No FRandomStream, no float
     * accumulation, so the value does not depend on evaluation order. */
    inline double Unit(uint32 Value)
    {
        return double(Voyager::Hash(Value) & 0xffffffu) / double(0x1000000u);
    }
    inline double Range(uint32 Value, double Min, double Max)
    {
        return Min + (Max - Min) * Unit(Value);
    }
    inline uint32 PlotStream(uint32 SiteSeed, int32 Index, uint32 Channel)
    {
        return Voyager::Hash(SiteSeed ^ (uint32(Index) * 2654435761u) ^ (Channel * 40503u + 17u));
    }

    inline bool IsCivicSquare(int32 Column, int32 Row)
    {
        return (Column == 3 || Column == 4) && (Row == 3 || Row == 4);
    }
    inline bool IsCell(int32 Column, int32 Row)
    {
        return Column >= 0 && Column < GridSize && Row >= 0 && Row < GridSize && !IsCivicSquare(Column,Row);
    }
    /** Chebyshev rings around the civic square: 1 (12 cells), 2 (20), 3 (28). */
    inline int32 RingOf(int32 Column, int32 Row)
    {
        const int32 DX = FMath::Max(0, FMath::Max(3 - Column, Column - 4));
        const int32 DY = FMath::Max(0, FMath::Max(3 - Row, Row - 4));
        return FMath::Max(DX, DY);
    }
    /** Row-major index skipping the square, matching the original generation order so
     * building indices — which are save data — keep their meaning. Closed form: rows 0-2
     * and 5-7 are full eights, rows 3-4 are sixes because the square removes two cells.
     * Both directions are constant time; `GetBuildingInfo` sits on hot citizen paths. */
    inline int32 PlotIndexAt(int32 Column, int32 Row)
    {
        if (!IsCell(Column,Row)) return INDEX_NONE;
        if (Row < 3) return Row * GridSize + Column;
        if (Row < 5) return 24 + (Row - 3) * 6 + (Column < 3 ? Column : Column - 2);
        return 36 + (Row - 5) * GridSize + Column;
    }
    inline bool PlotCellOf(int32 Index, int32& Column, int32& Row)
    {
        if (Index < 0 || Index >= PlotCount) return false;
        if (Index < 24) { Row = Index / GridSize; Column = Index % GridSize; return true; }
        if (Index < 36)
        {
            const int32 Local = Index - 24, Offset = Local % 6;
            Row = 3 + Local / 6; Column = Offset < 3 ? Offset : Offset + 2;
            return true;
        }
        const int32 Local = Index - 36;
        Row = 5 + Local / GridSize; Column = Local % GridSize;
        return true;
    }

    /** One central avenue each way through the civic square, two arterials, the rest local. */
    inline ERoadClass RoadClassFor(int32 Axis)
    {
        if (Axis == 4) return ERoadClass::Primary;
        if (Axis == 2 || Axis == 6) return ERoadClass::Secondary;
        return ERoadClass::Local;
    }
    inline const FRoadForm& RoadFormFor(int32 Axis, const FCityForm& Form)
    {
        return Form.Roads[int32(RoadClassFor(Axis))];
    }
    inline double RoadHalfFootprintCm(int32 Axis, const FCityForm& Form)
    {
        return RoadFormFor(Axis,Form).HalfFootprintCm();
    }

    /** Ring 1 is the civic core. Ring 2 fronting the central avenue is the commercial
     * spine; the rest of ring 2 is mixed use. The outer ring is residential except one
     * seed-chosen quadrant of workshops, so the five sites in a system are not
     * concentric copies of one another. */
    inline EDistrict DistrictFor(int32 Column, int32 Row, uint32 SiteSeed)
    {
        const int32 Ring = RingOf(Column,Row);
        if (Ring <= 1) return EDistrict::Civic;
        if (Ring == 2)
            return (Column == 3 || Column == 4 || Row == 3 || Row == 4)
                ? EDistrict::Commercial : EDistrict::MixedUse;
        const uint32 Quadrant = Voyager::Hash(SiteSeed ^ 0x9e3779b9u) & 3u;
        const bool bLow = Column < 4, bNear = Row < 4;
        const uint32 Here = (bLow ? 1u : 0u) | (bNear ? 2u : 0u);
        return Here == Quadrant ? EDistrict::Industrial : EDistrict::Residential;
    }

    /** Districts are served in this order so the outer ring keeps its homes and the core
     * keeps its civic buildings, instead of whichever plots happen to hold low indices. */
    inline const EDistrict* DistrictPriority()
    {
        static const EDistrict Order[DistrictCount] =
            { EDistrict::Residential, EDistrict::Civic, EDistrict::Industrial,
              EDistrict::Commercial, EDistrict::MixedUse };
        return Order;
    }
    /** Role wish list per district, best first. Roles:
     * 0 cafe, 1 clinic, 2 market, 3 workshop, 4 residence, 5 civic. */
    inline const int32* RolePreference(EDistrict District)
    {
        static const int32 Table[DistrictCount][RoleCount] =
        {
            {5,1,2,0,3,4},  // Civic
            {2,0,3,5,1,4},  // Commercial
            {0,2,4,1,3,5},  // MixedUse
            {4,0,1,2,3,5},  // Residential
            {3,2,5,0,1,4}   // Industrial
        };
        return Table[int32(District)];
    }

    /** Fills OutRoles with one role per plot. Exactly `PlotsPerRole` plots carry each
     * role. Greedy over districts in priority order and plots in ascending index, so the
     * result never depends on iteration order or on floating point. */
    inline void AssignRoles(uint32 SiteSeed, int32 OutRoles[PlotCount])
    {
        for (int32 I = 0; I < PlotCount; ++I) OutRoles[I] = INDEX_NONE;
        int32 Budget[RoleCount];
        for (int32 R = 0; R < RoleCount; ++R) Budget[R] = PlotsPerRole;

        const EDistrict* Order = DistrictPriority();
        for (int32 Pass = 0; Pass < DistrictCount; ++Pass)
        {
            const EDistrict District = Order[Pass];
            const int32* Wish = RolePreference(District);
            for (int32 Index = 0; Index < PlotCount; ++Index)
            {
                int32 Column = 0, Row = 0;
                if (!PlotCellOf(Index,Column,Row)) continue;
                if (DistrictFor(Column,Row,SiteSeed) != District) continue;
                for (int32 Choice = 0; Choice < RoleCount; ++Choice)
                {
                    const int32 Role = Wish[Choice];
                    if (Budget[Role] <= 0) continue;
                    --Budget[Role];
                    OutRoles[Index] = Role;
                    break;
                }
            }
        }
    }

    inline EFacade FacadeFor(EDistrict District)
    {
        switch (District)
        {
        case EDistrict::Commercial: return EFacade::Shopfront;
        case EDistrict::MixedUse:   return EFacade::Shopfront;
        case EDistrict::Residential:return EFacade::RowHouse;
        case EDistrict::Industrial: return EFacade::Shed;
        default:                    return EFacade::Civic;
        }
    }
    inline const TCHAR* DistrictName(EDistrict District)
    {
        switch (District)
        {
        case EDistrict::Civic:      return TEXT("Civic");
        case EDistrict::Commercial: return TEXT("Commercial");
        case EDistrict::MixedUse:   return TEXT("MixedUse");
        case EDistrict::Residential:return TEXT("Residential");
        default:                    return TEXT("Industrial");
        }
    }
    /** Role names vary by district so the workshop quarter does not read as a cafe strip. */
    inline const TCHAR* RoleName(int32 Role, EDistrict District)
    {
        const bool bWorks = District == EDistrict::Industrial;
        switch (Role)
        {
        case 0: return bWorks ? TEXT("WORKS CANTEEN")   : TEXT("HORIZON CAFE");
        case 1: return TEXT("FRONTIER CLINIC");
        case 2: return bWorks ? TEXT("SUPPLY DEPOT")    : TEXT("ORBITAL MARKET");
        case 3: return bWorks ? TEXT("FABRICATION HALL"): TEXT("SHIPWRIGHT WORKSHOP");
        case 4: return TEXT("EXPLORER RESIDENCES");
        default:return TEXT("CIVIC SECURITY");
        }
    }

    /** Axis-aligned half extents of a yawed footprint. */
    inline void RotatedHalfExtents(double WidthCm, double DepthCm, double YawRadians,
        double& OutHalfXCm, double& OutHalfYCm)
    {
        const double C = FMath::Abs(FMath::Cos(YawRadians)), S = FMath::Abs(FMath::Sin(YawRadians));
        OutHalfXCm = (WidthCm * C + DepthCm * S) * .5;
        OutHalfYCm = (DepthCm * C + WidthCm * S) * .5;
    }

    struct FPlot
    {
        int32 Index = INDEX_NONE, Column = 0, Row = 0;
        EDistrict District = EDistrict::Civic;
        EFacade Facade = EFacade::Civic;
        int32 Role = 0, Style = 0, Storeys = MinStoreys;
        /** Footprint centre in the city tangent frame: +X along Forward, +Y along Right. */
        double CentreXCm = 0, CentreYCm = 0;
        double WidthCm = 0, DepthCm = 0, HeightCm = 0, YawRadians = 0;
        /** Half extents after yaw, for containment and road clearance checks. */
        double HalfXCm = 0, HalfYCm = 0;
        /** Entrance approach distance in front of the street-facing face. */
        double ApproachCm = 0;
    };

    /** Free span between a cell's two bounding streets, minus margins. Asymmetric,
     * because the entrance side also reserves a door apron. */
    inline void CellLimits(int32 Column, int32 Row, const FCityForm& Form,
        double& OutLeft, double& OutRight, double& OutFront, double& OutBack)
    {
        OutLeft  = HalfCellCm - RoadHalfFootprintCm(Column,Form)   - PlotMarginCm;
        OutRight = HalfCellCm - RoadHalfFootprintCm(Column+1,Form) - PlotMarginCm;
        OutFront = HalfCellCm - RoadHalfFootprintCm(Row,Form)      - PlotMarginCm - DoorApronCm;
        OutBack  = HalfCellCm - RoadHalfFootprintCm(Row+1,Form)    - PlotMarginCm;
    }

    /** Resolves one plot completely. Returns false only for an out-of-range index. */
    inline bool BuildPlot(int32 Index, uint32 SiteSeed, const FCityForm& Form,
        const int32 Roles[PlotCount], FPlot& Out)
    {
        int32 Column = 0, Row = 0;
        if (!PlotCellOf(Index,Column,Row)) return false;

        Out = FPlot();
        Out.Index = Index; Out.Column = Column; Out.Row = Row;
        Out.District = DistrictFor(Column,Row,SiteSeed);
        Out.Facade = FacadeFor(Out.District);
        Out.Role = Roles ? Roles[Index] : 0;
        Out.Style = int32(Unit(PlotStream(SiteSeed,Index,5)) * 4.0) & 3;

        const FDistrictForm& D = Form.Districts[int32(Out.District)];
        double Left = 0, Right = 0, Front = 0, Back = 0;
        CellLimits(Column,Row,Form,Left,Right,Front,Back);

        Out.YawRadians = (Unit(PlotStream(SiteSeed,Index,4)) * 2.0 - 1.0) * MaxYawRadians;
        // The central avenue keeps a crisp street wall.
        if (Column == 3 || Column == 4 || Row == 3 || Row == 4) Out.YawRadians = 0.0;

        double Width = Range(PlotStream(SiteSeed,Index,0),D.MinWidthCm,D.MaxWidthCm);
        double Depth = Range(PlotStream(SiteSeed,Index,1),D.MinDepthCm,D.MaxDepthCm);

        // Shrink to fit the cell before placing. Solving for the pre-yaw dimension keeps
        // the clamp stable: a yaw of at most 0.06 rad adds under 6% of the other axis.
        const double C = FMath::Abs(FMath::Cos(Out.YawRadians)), S = FMath::Abs(FMath::Sin(Out.YawRadians));
        const double MaxHalfX = (Left + Right) * .5, MaxHalfY = (Front + Back) * .5;
        for (int32 Pass = 0; Pass < 3; ++Pass)
        {
            const double HalfX = (Width * C + Depth * S) * .5;
            const double HalfY = (Depth * C + Width * S) * .5;
            if (HalfX > MaxHalfX) Width = FMath::Max(1200.0, (2.0 * MaxHalfX - Depth * S) / C);
            if (HalfY > MaxHalfY) Depth = FMath::Max(1200.0, (2.0 * MaxHalfY - Width * S) / C);
        }
        // Deterministic repair rather than a silently overlapping plot, if the form is
        // ever configured with a right of way that leaves no buildable block. A plot that
        // shrinks below a usable stair core fails the plan test loudly.
        {
            double HalfX = 0, HalfY = 0;
            RotatedHalfExtents(Width,Depth,Out.YawRadians,HalfX,HalfY);
            const double Shrink = FMath::Min(1.0,FMath::Min(
                HalfX > 0 ? MaxHalfX / HalfX : 1.0,HalfY > 0 ? MaxHalfY / HalfY : 1.0));
            Width *= Shrink; Depth *= Shrink;
        }
        Out.WidthCm = Width; Out.DepthCm = Depth;
        RotatedHalfExtents(Width,Depth,Out.YawRadians,Out.HalfXCm,Out.HalfYCm);

        // Placement window. Positive Y is away from the entrance street, so the setback
        // is a positive offset and the window's upper bound is the rear clearance.
        const double LowY = Out.HalfYCm - Front, HighY = Back - Out.HalfYCm;
        const double LowX = Out.HalfXCm - Left,  HighX = Right - Out.HalfXCm;

        // Jitter never reaches the window edge: containment is asserted with an exact
        // inequality and must not depend on the last bit of a cosine.
        constexpr double JitterInset = .98;
        double OffsetY = FMath::Clamp(D.SetbackCm,LowY,FMath::Max(LowY,HighY));
        const double JitterY = FMath::Min(MaxJitterCm,
            FMath::Max(0.0,FMath::Min(OffsetY - LowY, HighY - OffsetY))) * JitterInset;
        OffsetY += (Unit(PlotStream(SiteSeed,Index,3)) * 2.0 - 1.0) * JitterY;

        const double MidX = (LowX + HighX) * .5;
        const double JitterX = FMath::Min(MaxJitterCm,FMath::Max(0.0,(HighX - LowX) * .5)) * JitterInset;
        const double OffsetX = MidX + (Unit(PlotStream(SiteSeed,Index,2)) * 2.0 - 1.0) * JitterX;

        Out.CentreXCm = (double(Column) - (GridSize - 1) * .5) * PlotSpacingCm + OffsetX;
        Out.CentreYCm = (double(Row)    - (GridSize - 1) * .5) * PlotSpacingCm + OffsetY;

        // The entrance apron sits between the face and the sidewalk, never on a carriageway.
        const double FaceToStreet = Front - (Out.HalfYCm - OffsetY);
        Out.ApproachCm = FMath::Clamp(FaceToStreet + DoorApronCm * .6,260.0,DoorApronCm + 520.0);

        // Height bias per district. A uniform draw inside each band still produced sites
        // where the commercial spine happened to sample low and the skyline flattened
        // into an even field. The spine leans tall, the housing ring leans low, and the
        // rest stays uniform, so the centre of the city is legible from every approach.
        const double Bias =
            Out.District == EDistrict::Commercial  ? .5 :
            Out.District == EDistrict::Residential ? 2.0 : 1.0;
        const double Height = D.MinHeightCm + (D.MaxHeightCm - D.MinHeightCm)
            * FMath::Pow(Unit(PlotStream(SiteSeed,Index,6)),Bias);
        Out.Storeys = FMath::Clamp(FMath::CeilToInt(Height / RoomHeightCm),MinStoreys,MaxStoreys);
        Out.HeightCm = Out.Storeys * RoomHeightCm;
        return true;
    }
}
