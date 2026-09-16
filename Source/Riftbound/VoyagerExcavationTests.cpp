#include "VoyagerExcavationMesherChecks.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
    /** Reports the shared mesher checks through the automation framework. */
    struct FMesherTestReport
    {
        FAutomationTestBase& Test;
        int32 Checks = 0;
        void Check(bool ok, const char* name, const std::string& detail)
        {
            ++Checks;
            Test.TestTrue(FString::Printf(TEXT("%hs %hs"), name, detail.c_str()), ok);
        }
        void Pass(const char* name, const std::string& detail)
        {
            Test.AddInfo(FString::Printf(TEXT("PASS %hs %hs"), name, detail.c_str()));
        }
    };
}

/** The face-consistent marching cubes mesher of D-048 A1 S2: the table is face-consistent and
 * closed, meshes are edge-manifold once welded, wall vertices lie on the lattice polyline,
 * triangles and normals face air, adjacent chunks share their boundary bitwise, seals cover
 * their masks and clip to the surface, and octant parts keep the triangles. The same checks
 * run on a host compiler through Scripts/ExcavationMesherHarness/Run.ps1. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoyagerExcavationMesherTest,
    "Riftbound.Voyager.Excavation.Mesher",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoyagerExcavationMesherTest::RunTest(const FString& Parameters)
{
    FMesherTestReport Report{*this};
    const double Started = FPlatformTime::Seconds();
    const int32 Failures = VoyagerMesherChecks::RunMesherChecks(Report);
    UE_LOG(LogTemp, Display, TEXT("VOYAGER EXCAVATION MESHER TEST checks=%d failures=%d seconds=%.2f"), Report.Checks, Failures, FPlatformTime::Seconds() - Started);
    return Failures == 0;
}

#endif

#if WITH_DEV_AUTOMATION_TESTS
#include "VoyagerExcavationField.h"
#include "VoyagerData.h"

/** An unedited level-17 column meshed by the voxel field reproduces the terrain patch's own
 * lattice: every one of the 33 x 33 surface crossings on radial edges lands on the patch vertex
 * for that lattice corner, and every vertex lies within 2 cm of the analytic surface (D-048 A1
 * S5, plan §3.5). Planet 0 of seeds 1 and 42, at a column near each pole and one on a cube
 * edge, so the seam addressing is exercised too. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FVoyagerExcavationUneditedMatchesPatch,
    "Riftbound.Voyager.Excavation.UneditedMatchesPatch",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FVoyagerExcavationUneditedMatchesPatch::RunTest(const FString& Parameters)
{
    using namespace VoyagerExcavation;
    int32 Columns = 0, Corners = 0, Matched = 0, Vertices = 0, Triangles = 0;
    double WorstCornerCm = 0, WorstSurfaceCm = 0, WorstMs = 0;
    for (int32 System : {1, 42})
        for (const FVector& Probe : {FVector(0.05, 0.02, 1.0), FVector(1.0, 1.0, 0.03), FVector(-0.4, 0.9, -0.2)})
        {
            const int32 Planet = 0;
            const FVector Direction = Probe.GetSafeNormal();
            const uint64 Column = ColumnOf(Planet, Direction);
            FColumnSnapshot Snapshot; Snapshot.System = System; Snapshot.Planet = Planet; Snapshot.Column = Column;
            const FVoyagerColumnBuild Build = BuildColumn(Snapshot, true);
            WorstMs = FMath::Max(WorstMs, Build.WorkerMs);
            ++Columns;
            const int32 Face = PatchFace(Column);
            const double N = double(1 << ColumnLevel), Span = 2.0 / N;
            const double U0 = -1.0 + PatchX(Column) * Span, V0 = -1.0 + PatchY(Column) * Span;
            const FVector Origin = Voyager::SurfacePoint(System, Planet, CubeDirection(Face, U0 + Span * .5, V0 + Span * .5));
            const FVector Centre = Voyager::PlanetCenter(System, Planet);
            TArray<FVector> All;
            for (const FVoyagerVoxelChunkMesh& Chunk : Build.Chunks) { All.Append(Chunk.Vertices); Triangles += Chunk.Indices.Num() / 3; }
            Vertices += All.Num();
            for (int32 Y = 0; Y <= LatticeCells; ++Y)
                for (int32 X = 0; X <= LatticeCells; ++X)
                {
                    const FVector Up = CubeDirection(Face, U0 + Span * X / LatticeCells, V0 + Span * Y / LatticeCells);
                    const FVector Patch = Voyager::SurfacePoint(System, Planet, Up) - Origin;
                    double Best = 1e9; for (const FVector& V : All) Best = FMath::Min(Best, FVector::Dist(V, Patch));
                    ++Corners; if (Best <= 1e-3) ++Matched; WorstCornerCm = FMath::Max(WorstCornerCm, Best);
                }
            for (const FVector& V : All)
            {
                const FVector World = V + Origin - Centre;
                const double Hs = Voyager::PlanetRadius(System, Planet) + Voyager::TerrainHeight(System, Planet, World.GetSafeNormal());
                WorstSurfaceCm = FMath::Max(WorstSurfaceCm, FMath::Abs(World.Size() - Hs));
            }
        }
    AddInfo(FString::Printf(TEXT("columns=%d corners=%d matched=%d worst_corner_cm=%.6f vertices=%d triangles=%d worst_surface_cm=%.4f worst_ms=%.2f"), Columns, Corners, Matched, WorstCornerCm, Vertices, Triangles, WorstSurfaceCm, WorstMs));
    TestEqual(TEXT("every lattice corner has a voxel vertex on the patch vertex"), Matched, Corners);
    TestTrue(TEXT("every voxel vertex is within 2 cm of the analytic surface"), WorstSurfaceCm <= 2.0);
    TestTrue(TEXT("each column produced at least the surface band"), Triangles >= Columns * 2 * LatticeCells * LatticeCells);
    return Matched == Corners && WorstSurfaceCm <= 2.0;
}
#endif
