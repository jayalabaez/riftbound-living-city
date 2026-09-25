# Tower plan harness

Compiles `Source/Riftbound/VoyagerTowerPlan.h` against a host compiler and asserts the
massing and floorplate invariants over tens of thousands of towers in about a second, with
no Unreal present — the same fast loop as `Scripts/CityPlanHarness`, and for the same
reason (R11).

It shares that harness's shim; the local runner stages the production header and selected source.

## Run it

MSVC Build Tools, from PowerShell at the repository root:

```
./Scripts/TowerPlanHarness/Run.ps1
./Scripts/TowerPlanHarness/Run.ps1 -Mode Budget
./Scripts/TowerPlanHarness/Run.ps1 -Mode Dump
```

The runner stages a byte-identical production header beside the shared shim. Compiling in
place resolves the quoted `VoyagerData.h` include to the real Unreal header before any include
path, so the old direct compiler instructions were incorrect. With GCC/Clang, stage the same
way and compile the selected source with C++20 and the staged include directory.

`tower_dump.cpp` builds the same way and prints a short, a middling and a supertall tower
with their segment stacks and sample floorplates — the quickest way to see what a tuning
change did.

## Coverage

20,000 towers for massing and variety, 4,000 towers floorplate by floorplate. Last run:
**72,453,708 checks, 0 failures** (2026-09-25); storeys p10 14 / p50 49 / p90 223 / max 299,
using the shared 300-storey cap. The sampled floorplate count is 4,322,364 rooms; these are
generated layout tests, not a claim of millions of occupied apartments in the simulation.

Checked: segments tile the tower with no gap, overlap or unclaimed storey; the podium is
the widest part and setbacks never step out; the tower always leaves a street gap; crowns
are a bounded share of their tower and a flat crown has no height; plans and floorplates
are reproducible, including asked for in reverse order; the core is usable and inside its
plate; the corridor clears the core and stays inside the plate; every room is inside the
plate, clear of the corridor and the core, wide enough for its door, and overlaps no other
room; every door lies on the corridor's outer edge, on its own room's face, within the
corridor's run and facing the right way; and the skyline is mixed use with a low median and
a real tail of giants.
