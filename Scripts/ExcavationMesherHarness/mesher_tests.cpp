// Host-compiler entry point for the excavation mesher checks (D-048 A1, S2). No Unreal present.
// The checks themselves live in Source/Riftbound/VoyagerExcavationMesherChecks.h and also run
// as the automation test Riftbound.Voyager.Excavation.Mesher.
#include "VoyagerExcavationMesherChecks.h"
#include <cstdio>

namespace
{
struct FPrintedReport
{
    int Checks = 0, Failures = 0;
    void Check(bool ok, const char* name, const std::string& detail)
    {
        ++Checks;
        if (ok) return;
        ++Failures;
        std::printf("FAIL %s %s\n", name, detail.c_str());
    }
    void Pass(const char* name, const std::string& detail) { std::printf("PASS %s %s\n", name, detail.c_str()); }
};
}

int main()
{
    FPrintedReport report;
    VoyagerMesherChecks::RunMesherChecks(report);
    std::printf("checks=%d failures=%d\n", report.Checks, report.Failures);
    return report.Failures == 0 ? 0 : 1;
}
