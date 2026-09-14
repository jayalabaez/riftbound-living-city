#include "VoyagerCityPlan.h"
#include <cstdio>
#include <cmath>
#include <vector>
#include <set>
#include <string>

using namespace VoyagerCityPlan;

static int Failures = 0, Checks = 0;
static void Check(bool Condition, const char* What, const char* Detail = "")
{
    ++Checks;
    if (!Condition) { ++Failures; std::printf("  FAIL %s %s\n", What, Detail); }
}

// The game's site seed, mirroring VoyagerSettlement's existing stream.
static uint32 PlanetSeedOf(int32 System, int32 Planet)
{
    return Voyager::Hash(uint32(System)*7919u + uint32(Planet)*104729u + 4829u) & 0x7fffffffu;
}
static uint32 SiteSeedOf(int32 System, int32 Planet, int32 Site)
{
    return Voyager::Hash(PlanetSeedOf(System,Planet) ^ uint32(Site + 1) * 73856093u);
}

struct FSite { int32 System, Planet, Site; uint32 Seed; };
static std::vector<FSite> AllSites()
{
    std::vector<FSite> Sites;
    std::vector<int32> Systems = {1, 42, 9001};
    // A wide sweep beyond the three fixture seeds: procedural bugs hide in the tail.
    for (int32 Extra = 2; Extra <= 400; ++Extra) Systems.push_back(Extra * 7919 + 13);
    for (int32 System : Systems)
        for (int32 Planet = 0; Planet < 5; ++Planet)
            for (int32 Site = 0; Site < 3; ++Site)
                Sites.push_back({System,Planet,Site,SiteSeedOf(System,Planet,Site)});
    return Sites;
}

int main()
{
    const FCityForm& Form = DefaultForm();
    const std::vector<FSite> Sites = AllSites();
    char Detail[256];

    // --- Cell indexing round trip -------------------------------------------------
    {
        std::printf("CellIndexing\n");
        int32 Seen = 0;
        for (int32 Row = 0; Row < GridSize; ++Row)
            for (int32 Column = 0; Column < GridSize; ++Column)
            {
                const int32 Index = PlotIndexAt(Column,Row);
                if (IsCivicSquare(Column,Row)) { Check(Index == INDEX_NONE,"square has no index"); continue; }
                Check(Index == Seen,"row-major order matches the original generation loop");
                int32 BackColumn = -1, BackRow = -1;
                Check(PlotCellOf(Index,BackColumn,BackRow) && BackColumn == Column && BackRow == Row,"cell round trip");
                ++Seen;
            }
        Check(Seen == PlotCount,"exactly sixty plots");
        int32 Ring1 = 0, Ring2 = 0, Ring3 = 0;
        for (int32 I = 0; I < PlotCount; ++I)
        {
            int32 C = 0, R = 0; PlotCellOf(I,C,R);
            const int32 Ring = RingOf(C,R);
            if (Ring == 1) ++Ring1; else if (Ring == 2) ++Ring2; else ++Ring3;
        }
        std::snprintf(Detail,sizeof Detail,"rings %d/%d/%d",Ring1,Ring2,Ring3);
        Check(Ring1 == 12 && Ring2 == 20 && Ring3 == 28,"ring populations",Detail);
    }

    // --- Role budget ---------------------------------------------------------------
    {
        std::printf("RoleBudget\n");
        for (const FSite& S : Sites)
        {
            int32 Roles[PlotCount];
            AssignRoles(S.Seed,Roles);
            int32 Tally[RoleCount] = {0,0,0,0,0,0};
            for (int32 I = 0; I < PlotCount; ++I)
            {
                if (Roles[I] < 0 || Roles[I] >= RoleCount) { Check(false,"every plot has a role"); continue; }
                ++Tally[Roles[I]];
            }
            for (int32 R = 0; R < RoleCount; ++R)
            {
                std::snprintf(Detail,sizeof Detail,"system=%d planet=%d site=%d role=%d count=%d",
                    S.System,S.Planet,S.Site,R,Tally[R]);
                Check(Tally[R] == PlotsPerRole,"ten plots per role",Detail);
            }
        }
    }

    // --- District coherence ---------------------------------------------------------
    {
        std::printf("DistrictCoherence\n");
        for (const FSite& S : Sites)
        {
            int32 Roles[PlotCount];
            AssignRoles(S.Seed,Roles);
            int32 DistrictTally[DistrictCount] = {0,0,0,0,0};
            int32 CivicInCore = 0, IndustrialInnerRing = 0, HomesOutsideCore = 0;
            for (int32 I = 0; I < PlotCount; ++I)
            {
                int32 C = 0, R = 0; PlotCellOf(I,C,R);
                const EDistrict D = DistrictFor(C,R,S.Seed);
                ++DistrictTally[int32(D)];
                if (D == EDistrict::Industrial && RingOf(C,R) < 3) ++IndustrialInnerRing;
                if (D == EDistrict::Civic && Roles[I] == 5) ++CivicInCore;
                if (Roles[I] == 4 && RingOf(C,R) >= 2) ++HomesOutsideCore;
            }
            std::snprintf(Detail,sizeof Detail,"system=%d planet=%d site=%d",S.System,S.Planet,S.Site);
            Check(IndustrialInnerRing == 0,"workshops stay on the outer ring",Detail);
            Check(DistrictTally[int32(EDistrict::Civic)] == 12,"civic core is ring one",Detail);
            Check(DistrictTally[int32(EDistrict::Industrial)] == 7,"one industrial quadrant",Detail);
            Check(DistrictTally[int32(EDistrict::Residential)] == 21,"residential outer ring",Detail);
            Check(CivicInCore >= 8,"the core actually holds civic buildings",Detail);
            Check(HomesOutsideCore == PlotsPerRole,"every home sits outside the civic core",Detail);
            // Every kind the simulation core consumes must exist at least once.
            bool bShop = false, bClinic = false, bHome = false, bCivic = false, bWork = false;
            for (int32 I = 0; I < PlotCount; ++I)
            {
                switch (Roles[I])
                {
                case 0: case 2: bShop = true; break;
                case 1: bClinic = true; break;
                case 4: bHome = true; break;
                case 5: bCivic = true; break;
                default: bWork = true; break;
                }
            }
            Check(bShop && bClinic && bHome && bCivic && bWork,"all five simulation kinds present",Detail);
        }
    }

    // --- Determinism ----------------------------------------------------------------
    {
        std::printf("Determinism\n");
        for (const FSite& S : Sites)
        {
            int32 A[PlotCount], B[PlotCount];
            AssignRoles(S.Seed,A);
            AssignRoles(S.Seed,B);
            for (int32 I = 0; I < PlotCount; ++I) Check(A[I] == B[I],"role assignment is reproducible");
            for (int32 I = PlotCount - 1; I >= 0; --I)
            {
                FPlot First, Second;
                BuildPlot(I,S.Seed,Form,A,First);
                BuildPlot(I,S.Seed,Form,A,Second);
                Check(First.CentreXCm == Second.CentreXCm && First.CentreYCm == Second.CentreYCm &&
                      First.WidthCm == Second.WidthCm && First.DepthCm == Second.DepthCm &&
                      First.Storeys == Second.Storeys,"plot geometry is reproducible in reverse order");
            }
        }
    }

    // --- Road hierarchy --------------------------------------------------------------
    {
        std::printf("RoadHierarchy\n");
        const double Primary = RoadHalfFootprintCm(4,Form);
        const double Secondary = RoadHalfFootprintCm(2,Form);
        const double Local = RoadHalfFootprintCm(1,Form);
        std::snprintf(Detail,sizeof Detail,"primary=%.0f secondary=%.0f local=%.0f",Primary,Secondary,Local);
        Check(Primary > Secondary && Secondary > Local,"three distinct road widths",Detail);
        Check(Form.Roads[0].bCrosswalks && !Form.Roads[2].bCrosswalks,"crosswalks only on ranked roads");
        int32 PrimaryAxes = 0, SecondaryAxes = 0, LocalAxes = 0;
        for (int32 Axis = 0; Axis < StreetAxes; ++Axis)
            switch (RoadClassFor(Axis))
            {
            case ERoadClass::Primary: ++PrimaryAxes; break;
            case ERoadClass::Secondary: ++SecondaryAxes; break;
            default: ++LocalAxes; break;
            }
        std::snprintf(Detail,sizeof Detail,"%d/%d/%d",PrimaryAxes,SecondaryAxes,LocalAxes);
        Check(PrimaryAxes == 1 && SecondaryAxes == 2 && LocalAxes == 6,"axis class census",Detail);
    }

    // --- Plot containment and road clearance ------------------------------------------
    {
        std::printf("PlotContainment\n");
        for (const FSite& S : Sites)
        {
            int32 Roles[PlotCount];
            AssignRoles(S.Seed,Roles);
            for (int32 I = 0; I < PlotCount; ++I)
            {
                FPlot P;
                if (!BuildPlot(I,S.Seed,Form,Roles,P)) { Check(false,"plot resolves"); continue; }

                const double CellX = (double(P.Column) - (GridSize - 1) * .5) * PlotSpacingCm;
                const double CellY = (double(P.Row)    - (GridSize - 1) * .5) * PlotSpacingCm;
                const double OffsetX = P.CentreXCm - CellX, OffsetY = P.CentreYCm - CellY;

                std::snprintf(Detail,sizeof Detail,
                    "system=%d planet=%d site=%d plot=%d cell=(%d,%d) w=%.0f d=%.0f ox=%.0f oy=%.0f hx=%.0f hy=%.0f",
                    S.System,S.Planet,S.Site,I,P.Column,P.Row,P.WidthCm,P.DepthCm,OffsetX,OffsetY,P.HalfXCm,P.HalfYCm);

                // 1. Strictly inside its own cell, which is what FindBuildingAt relies on.
                Check(std::fabs(OffsetX) + P.HalfXCm + PlotMarginCm <= HalfCellCm + 1e-6,"footprint inside its cell in X",Detail);
                Check(std::fabs(OffsetY) + P.HalfYCm + PlotMarginCm <= HalfCellCm + 1e-6,"footprint inside its cell in Y",Detail);

                // 2. Clear of every bounding right of way.
                double Left = 0, Right = 0, Front = 0, Back = 0;
                CellLimits(P.Column,P.Row,Form,Left,Right,Front,Back);
                Check(P.HalfXCm - OffsetX <= Left + 1e-6,"clear of the left street",Detail);
                Check(P.HalfXCm + OffsetX <= Right + 1e-6,"clear of the right street",Detail);
                Check(P.HalfYCm - OffsetY <= Front + 1e-6,"clear of the entrance street and its apron",Detail);
                Check(P.HalfYCm + OffsetY <= Back + 1e-6,"clear of the rear street",Detail);

                // 2b. The drawn foundation apron clears the right of way too. The buildable
                // edge is the cell half width less the bounding road; the plot margin is
                // what the apron is allowed to spend.
                Check(P.HalfXCm + FoundationPadCm - OffsetX <= Left + PlotMarginCm + 1e-6,"foundation clears the left street",Detail);
                Check(P.HalfXCm + FoundationPadCm + OffsetX <= Right + PlotMarginCm + 1e-6,"foundation clears the right street",Detail);
                Check(P.HalfYCm + FoundationPadCm - OffsetY <= Front + PlotMarginCm + DoorApronCm + 1e-6,"foundation clears the entrance street",Detail);
                Check(P.HalfYCm + FoundationPadCm + OffsetY <= Back + PlotMarginCm + 1e-6,"foundation clears the rear street",Detail);

                // 3. Usable interior: the stair core needs real width and depth.
                Check(P.WidthCm >= 1400.0 && P.DepthCm >= 1400.0,"footprint large enough for a stair core",Detail);
                Check(P.Storeys >= MinStoreys && P.Storeys <= MaxStoreys,"storey clamp",Detail);
                Check(P.Role == 0 || P.Role == 2 ? P.Facade == EFacade::Shopfront :
                      P.Role == 1 || P.Role == 5 ? P.Facade == EFacade::Civic :
                      P.Role == 3 ? P.Facade == EFacade::Shed :
                      P.Facade == EFacade::RowHouse || P.Facade == EFacade::Shopfront,"facade shows the building's use",Detail);
                Check(P.WallFinish >= 0 && P.WallFinish < WallFinishCount,"wall finish in range",Detail);
                Check(P.Facade != EFacade::Shed || (P.WallFinish != 0 && P.WallFinish != 5),"sheds are never limestone or off-white",Detail);
                Check(P.Facade != EFacade::Civic || P.WallFinish == 0 || P.WallFinish == 1 || P.WallFinish == 5,"public buildings are stone, concrete or off-white",Detail);

                // 4. The entrance approach stays off the carriageway.
                const double FaceToStreet = Front - (P.HalfYCm - OffsetY) + DoorApronCm;
                Check(P.ApproachCm <= FaceToStreet + 1e-6,"door approach stays off the carriageway",Detail);
                Check(P.ApproachCm > 225.0,"door approach reaches past the threshold",Detail);
                // The presenter lengthens a sloped approach up to the kerb, never past it.
                const double Kerb = (OffsetY - P.HalfYCm) + HalfCellCm - RoadFormFor(P.Row,Form).CarriagewayCm * .5;
                Check(std::fabs(P.KerbCm - Kerb) <= .01,"kerb limit is the entrance carriageway edge",Detail);
                Check(P.KerbCm >= P.ApproachCm + 400.0,"a lengthened approach has room before the kerb",Detail);
            }
        }
    }

    // --- No two footprints overlap -----------------------------------------------------
    {
        std::printf("NoOverlap\n");
        for (const FSite& S : Sites)
        {
            int32 Roles[PlotCount];
            AssignRoles(S.Seed,Roles);
            FPlot Plots[PlotCount];
            for (int32 I = 0; I < PlotCount; ++I) BuildPlot(I,S.Seed,Form,Roles,Plots[I]);
            for (int32 A = 0; A < PlotCount; ++A)
                for (int32 B = A + 1; B < PlotCount; ++B)
                {
                    // Foundations included: two aprons must not fight over the same ground.
                    const bool bApart =
                        std::fabs(Plots[A].CentreXCm - Plots[B].CentreXCm) >= Plots[A].HalfXCm + Plots[B].HalfXCm + 2 * FoundationPadCm ||
                        std::fabs(Plots[A].CentreYCm - Plots[B].CentreYCm) >= Plots[A].HalfYCm + Plots[B].HalfYCm + 2 * FoundationPadCm;
                    if (!bApart)
                    {
                        std::snprintf(Detail,sizeof Detail,"system=%d planet=%d site=%d plots %d and %d",
                            S.System,S.Planet,S.Site,A,B);
                        Check(false,"footprints and foundations do not overlap",Detail);
                    }
                }
        }
    }

    // --- Massing spread: the objective "it no longer reads as one grid" test -------------
    {
        std::printf("MassingSpread\n");
        double WorstSigma = 1e9, WorstSpan = 1e9;
        int32 WorstCommonest = 0, FewestFinishes = WallFinishCount;
        for (const FSite& S : Sites)
        {
            int32 Roles[PlotCount];
            AssignRoles(S.Seed,Roles);
            double Mean = 0, MinWidth = 1e9, MaxWidth = 0;
            int32 Storeys[PlotCount];
            int32 Finishes[WallFinishCount] = {};
            for (int32 I = 0; I < PlotCount; ++I)
            {
                FPlot P; BuildPlot(I,S.Seed,Form,Roles,P);
                Storeys[I] = P.Storeys; Mean += P.Storeys;
                MinWidth = FMath::Min(MinWidth,P.WidthCm);
                MaxWidth = FMath::Max(MaxWidth,P.WidthCm);
                ++Finishes[P.WallFinish];
            }
            int32 DistinctFinishes = 0, CommonestFinish = 0;
            for (int32 Count : Finishes) { DistinctFinishes += Count > 0; CommonestFinish = FMath::Max(CommonestFinish,Count); }
            WorstCommonest = FMath::Max(WorstCommonest,CommonestFinish);
            FewestFinishes = FMath::Min(FewestFinishes,DistinctFinishes);
            std::snprintf(Detail,sizeof Detail,"system=%d planet=%d site=%d distinct=%d commonest=%d",
                S.System,S.Planet,S.Site,DistinctFinishes,CommonestFinish);
            Check(DistinctFinishes >= 5,"at least five wall finishes per site",Detail);
            Check(CommonestFinish <= PlotCount * 30 / 100,"no wall finish covers more than 30% of a site",Detail);
            Mean /= PlotCount;
            double Variance = 0;
            for (int32 I = 0; I < PlotCount; ++I) Variance += (Storeys[I] - Mean) * (Storeys[I] - Mean);
            const double Sigma = std::sqrt(Variance / PlotCount);
            WorstSigma = FMath::Min(WorstSigma,Sigma);
            WorstSpan = FMath::Min(WorstSpan,MaxWidth - MinWidth);
            std::snprintf(Detail,sizeof Detail,"system=%d planet=%d site=%d sigma=%.2f widthSpan=%.0f",
                S.System,S.Planet,S.Site,Sigma,MaxWidth - MinWidth);
            Check(Sigma >= 2.0,"storey count varies across the city",Detail);
            Check(MaxWidth - MinWidth >= 900.0,"footprint widths vary across the city",Detail);
        }
        std::printf("  worst sigma %.2f, worst width span %.0f cm\n",WorstSigma,WorstSpan);
        std::printf("  fewest wall finishes on a site %d, most plots sharing one finish %d of %d\n",
            FewestFinishes,WorstCommonest,PlotCount);
    }

    // --- Skyline reads as a commercial spine, not a uniform field ------------------------
    {
        std::printf("Skyline\n");
        for (const FSite& S : Sites)
        {
            int32 Roles[PlotCount];
            AssignRoles(S.Seed,Roles);
            double Commercial = 0, Residential = 0; int32 CommercialCount = 0, ResidentialCount = 0;
            for (int32 I = 0; I < PlotCount; ++I)
            {
                FPlot P; BuildPlot(I,S.Seed,Form,Roles,P);
                if (P.District == EDistrict::Commercial) { Commercial += P.Storeys; ++CommercialCount; }
                if (P.District == EDistrict::Residential) { Residential += P.Storeys; ++ResidentialCount; }
            }
            Commercial /= FMath::Max(1,CommercialCount);
            Residential /= FMath::Max(1,ResidentialCount);
            std::snprintf(Detail,sizeof Detail,"system=%d planet=%d site=%d commercial=%.1f residential=%.1f",
                S.System,S.Planet,S.Site,Commercial,Residential);
            Check(Commercial >= Residential + 4.0,"the commercial spine stands above the housing ring",Detail);
        }
    }

    // --- Window rhythm: every bay centre is glass and every opening is a usable window ---
    {
        std::printf("WindowRhythm\n");
        double NarrowestWindow = 1e9, WidestPierShare = 0;
        for (int32 FacadeIndex = 0; FacadeIndex < 4; ++FacadeIndex)
            for (int32 Store = 0; Store < 2; ++Store)
                for (double Span = 400.0; Span <= 3400.0; Span += 7.0)
                {
                    const EFacade Facade = EFacade(FacadeIndex);
                    const bool bStorefront = Store == 1;
                    const FWindowBays Bays = WindowBaysFor(Facade,Span,bStorefront);
                    std::snprintf(Detail,sizeof Detail,"facade=%d storefront=%d span=%.0f bays=%d pier=%.0f window=%.0f",
                        FacadeIndex,Store,Span,Bays.Count,Bays.PierCm,Bays.WindowCm);
                    Check(Bays.Count >= 2,"at least two bays per wall",Detail);
                    Check(std::fabs(Bays.BayCm * Bays.Count - Span) < 1e-6,"bays tile the span exactly",Detail);
                    Check(bStorefront ? Bays.PierCm == 0.0 : Bays.PierCm > 0.0,"piers only where the wall is not a storefront",Detail);
                    Check(Bays.WindowCm >= FMath::Min(120.0,Bays.BayCm) - 1e-6,"every opening is a usable window",Detail);
                    if (Span >= 1400.0) NarrowestWindow = FMath::Min(NarrowestWindow,Bays.WindowCm);
                    WidestPierShare = FMath::Max(WidestPierShare,Bays.PierCm / Bays.BayCm);
                    for (double Offset = -Span * .5; Offset <= Span * .5; Offset += Span / 13.0)
                    {
                        const double Centre = NearestWindowCentreCm(Facade,Span,Offset,bStorefront);
                        const double FromBoundary = std::fmod(Centre + Span * .5,Bays.BayCm);
                        Check(std::fabs(FromBoundary - Bays.BayCm * .5) < 1e-6,"aimed point is a bay centre",Detail);
                        Check(std::fabs(Centre) <= Span * .5 - Bays.BayCm * .5 + 1e-6,"aimed point stays on the wall",Detail);
                        Check(std::fabs(Centre - Offset) <= Bays.BayCm * .5 + 1e-6,"aimed point is the nearest window",Detail);
                    }
                }
        std::printf("  narrowest window on a full-size wall %.0f cm, widest pier share %.2f\n",NarrowestWindow,WidestPierShare);
    }

    // --- Street names follow the road hierarchy ---------------------------------------
    {
        std::printf("StreetNames\n");
        std::set<std::wstring> Across, Along;
        for (int32 Axis = 0; Axis < StreetAxes; ++Axis)
        {
            Across.insert(StreetName(Axis,false));
            Along.insert(StreetName(Axis,true));
            const std::wstring Suffix = StreetSuffix(Axis);
            Check(RoadClassFor(Axis) == ERoadClass::Primary ? Suffix == L"AVE" :
                  RoadClassFor(Axis) == ERoadClass::Secondary ? Suffix == L"BLVD" : Suffix == L"ST","suffix follows road class");
        }
        Check(Across.size() == StreetAxes && Along.size() == StreetAxes,"every street in a city has its own name");
    }

    std::printf("\n%d checks, %d failures\n",Checks,Failures);
    return Failures == 0 ? 0 : 1;
}
