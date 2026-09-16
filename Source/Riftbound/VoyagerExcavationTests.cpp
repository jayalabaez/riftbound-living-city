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
