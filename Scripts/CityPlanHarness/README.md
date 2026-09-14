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

MSVC, from a Developer Command Prompt at the repository root:

```
cl /std:c++20 /EHsc /nologo /I Scripts\CityPlanHarness\shim /I Source\Riftbound ^
   Scripts\CityPlanHarness\plan_tests.cpp /Fe:plan_tests.exe && plan_tests.exe
```

GCC or Clang:

```
g++ -std=c++20 -O2 -I Scripts/CityPlanHarness/shim -I Source/Riftbound \
    Scripts/CityPlanHarness/plan_tests.cpp -o plan_tests && ./plan_tests
```

Exit code 0 means every check passed. It prints the check and failure counts, the worst
storey-count standard deviation and the worst footprint width span across the sweep.

`plan_dump.cpp` builds the same way and prints a readable district / role / storey map of
a site, which is the quickest way to see what a tuning change to `city_form.json` did.

## Coverage

Three fixture seeds (1, 42, 9001) plus a 400-system sweep — 6,045 sites. Last run:
5,885,409 checks, 0 failures, worst sigma 2.60, worst width span 1141 cm.

Checked: index order matches the original generation loop and round-trips; ten plots per
role on every seed; district censuses; every home outside the civic core; all five
simulation building kinds present; reproducibility including in reverse order; road class
census and ordering; footprint and foundation containment in both axes; clearance from all
four bounding streets; no two footprints or foundations overlapping; storey clamp; door
approach past the threshold and off the carriageway; storey-count spread; and the
commercial-over-residential skyline gap.
