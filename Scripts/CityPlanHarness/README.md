# City plan harness

Compiles `Source/Riftbound/VoyagerCityPlan.h` against a host compiler and asserts the
layout invariants over thousands of sites in about a second, with no Unreal present.
This follows R11 in `CLAUDE.md`: keep the logic buildable outside UBT so most of the
iteration happens in a fast compiler loop.

`shim/` supplies only what the plan header touches — `int32`/`uint32`, a handful of
`FMath` functions, `TEXT`, and `Voyager::Hash` copied byte-for-byte from
`Source/Riftbound/VoyagerData.h` so the random stream matches the game exactly. If the
plan header ever needs something else from `CoreMinimal.h`, add it here rather than
weakening the header.

The same invariants are asserted in-engine by `Source/Riftbound/VoyagerCityPlanTests.cpp`.
This harness is the fast loop, not a replacement for that.

## Run it

```powershell
.\Scripts\CityPlanHarness\Run.ps1          # invariant sweep
.\Scripts\CityPlanHarness\Run.ps1 -Dump    # district / role / storey map of a site
```

The plan header includes `"VoyagerData.h"` with quotes, and compilers search the including
file's own directory before any `/I` path. Compiling it in place therefore finds the real
Unreal header rather than the shim. `Run.ps1` stages a byte-identical copy of the header
beside the shim in a temporary directory and builds it with the MSVC Build Tools at
`C:\BuildTools`. To use GCC or Clang, stage the same way and compile with `-std=c++20`.

Exit code 0 means every check passed. It prints the check and failure counts, the worst
storey-count standard deviation and the worst footprint width span across the sweep.

## Coverage

Three fixture seeds (1, 42, 9001) plus a 400-system sweep — 6,045 sites. Last run
(2026-09-14, MSVC 14.44): 6,970,809 checks, 0 failures, worst sigma 2.60, worst width
span 1141 cm.

Checked: index order matches the original generation loop and round-trips; ten plots per
role on every seed; district censuses; every home outside the civic core; all five
simulation building kinds present; reproducibility including in reverse order; road class
census and ordering; footprint and foundation containment in both axes; clearance from all
four bounding streets; no two footprints or foundations overlapping; storey clamp; door
approach past the threshold and off the carriageway; the kerb limit a sloped approach may
extend to; a facade that matches the building's use; storey-count spread; and the
commercial-over-residential skyline gap.

Entrance ramp grade depends on terrain, so it is checked in-engine by
`Riftbound.Voyager.CityPlan.EntranceRampGrade`, not here.
