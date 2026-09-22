# Tower plan harness

Compiles `Source/Riftbound/VoyagerTowerPlan.h` against a host compiler and asserts the
massing and floorplate invariants over tens of thousands of towers in about a second, with
no Unreal present — the same fast loop as `Scripts/CityPlanHarness`, and for the same
reason (R11).

It shares that harness's shim, so there is nothing to maintain here beyond the two sources.

## Run it

MSVC, from a Developer Command Prompt at the repository root:

```
cl /std:c++20 /EHsc /nologo /I Scripts\CityPlanHarness\shim /I Source\Riftbound ^
   Scripts\TowerPlanHarness\tower_tests.cpp /Fe:tower_tests.exe && tower_tests.exe
```

GCC or Clang:

```
g++ -std=c++20 -O2 -I Scripts/CityPlanHarness/shim -I Source/Riftbound \
    Scripts/TowerPlanHarness/tower_tests.cpp -o tower_tests && ./tower_tests
```

`tower_dump.cpp` builds the same way and prints a short, a middling and a supertall tower
with their segment stacks and sample floorplates — the quickest way to see what a tuning
change did.

## Coverage

20,000 towers for massing and variety, 4,000 towers floorplate by floorplate. Last run:
**32,785,458 checks, 0 failures**; storeys p10 14 / p50 26 / p90 84 / max 109, which is
53 m to 414 m against the skyline's existing 60–420 m band.

Checked: segments tile the tower with no gap, overlap or unclaimed storey; the podium is
the widest part and setbacks never step out; the tower always leaves a street gap; crowns
are a bounded share of their tower and a flat crown has no height; plans and floorplates
are reproducible, including asked for in reverse order; the core is usable and inside its
plate; the corridor clears the core and stays inside the plate; every room is inside the
plate, clear of the corridor and the core, wide enough for its door, and overlaps no other
room; every door lies on the corridor's outer edge, on its own room's face, within the
corridor's run and facing the right way; and the skyline is mixed use with a low median and
a real tail of giants.
