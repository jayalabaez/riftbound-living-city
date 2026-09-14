# Phase D — City form: zoning, road hierarchy, facade variety

`jayalabaez/riftbound-living-city`, branch `codex/public-release`, Unreal 5.8.2.
Implemented 2026-09-14 against the working tree of that date, after D-033/D-034.

Addresses immersion problem **#2 — "Uniform tower grid and repeated facades dominate the
city silhouette"** and the audit's `City generation` row
(`solid / weak / partial / partial — 60 buildings per site; repeating 8x8 grid`).

> **Verification status.** The pure layout rules are compile-verified and exercised:
> 5,885,409 assertions over 6,045 sites, 0 failures, on a host compiler. **Nothing in the
> Unreal layer has been built, cooked or run.** The engine automation tests, editor audits,
> renders and benchmarks in §7 are all outstanding. Treat every claim about in-engine
> behaviour as unproven until those pass.

---

## 1. What changed

| Area | Before | After |
| --- | --- | --- |
| Role | `Out.Role = Index % 6` — every block held one of everything | District wish lists with a fixed ten-per-role budget |
| Layout | 8x8 cells at 45 m, uniform footprints, one radial height curve | 8x8 cells at 52 m, five districts, per-district massing, setback, jitter and yaw |
| Roads | Nine identical 9 m strips each way, no curb or marking | Three classes: avenue, arterial, local — carriageway, sidewalk, curb, corner pads, lane markings, crosswalks |
| Facade | One belt-and-pilaster treatment, `Style & 1` swapped two tints | Four modules — shopfront, row house, shed, civic — with per-building trim |
| Routing | `VoyagerCitizen` and `VoyagerPolice` hardcoded `N = Y*9 + X` and `%9` | Both consume a street graph API on `AVoyagerSettlement` |

### Files

| File | |
| --- | --- |
| `Source/Riftbound/VoyagerCityPlan.h` | **new** — pure, allocation-free layout rules. No actor, component or terrain access. Deterministic from one site seed. |
| `Source/Riftbound/VoyagerCityPlanTests.cpp` | **new** — three engine automation tests. |
| `Content/CityData/city_form.json` | **new** — 44 reviewed road and district dimensions, clamped on load. |
| `Source/Riftbound/VoyagerSettlement.cpp` / `.h` | zoning, massing, roads, facades, street graph API. |
| `Source/Riftbound/VoyagerCitizen.cpp` | navigation consumes the street graph. |
| `Source/Riftbound/VoyagerPolice.cpp` | pursuit routing consumes the street graph. |
| `Source/Riftbound/VoyagerLaw.cpp` | dispatch point search consumes the street graph. |

`DECISIONS.md` gains D-035 to D-038.

---

## 2. Zoning

Chebyshev rings around the civic square give three bands — 12, 20 and 28 cells — which map
to five districts:

| District | Cells | Where |
| --- | --- | --- |
| Civic | 12 | ring 1, hugging the square |
| Commercial | 8 | ring 2, fronting the central avenue |
| MixedUse | 12 | the rest of ring 2 |
| Residential | 21 | the outer ring |
| Industrial | 7 | one seed-chosen quadrant of the outer ring |

The industrial quadrant rotates with the site seed, so the three sites on a planet are not
concentric copies of each other.

Districts are served in the order Residential, Civic, Industrial, Commercial, MixedUse, each
plot taking its highest-preference role that still has budget. A typical site comes out as a
housing rim of homes and corner cafes, a workshop quarter on one edge, a market spine on the
avenues, a civic core, and clinics and workshops through the mixed-use ring.

**The ten-per-role budget is unchanged and asserted on every seed.** `VoyagerCityLife.cpp`
turns roles into `lc::PlanetaryBuildingKind`, so the role census is the city's housing and
job supply and feeds I4, I10 and I11. Rebalancing toward a realistic residential majority is
an economy change and is deliberately left to a later slice (D-035).

### Save compatibility — integration decision D-039

The released integration applies new role placement only to the additive Asterion Prime
destination (system 700001, planet 0). Established planets keep the original role at each
building index, retaining the exact building-kind layout hash used by city delta archives.
They receive the road, footprint and facade improvements without rerolling homes, jobs or
accounts. No archive reset or schema bump is needed. The native home regression verifies
every role at every index across 45 established settlements, as well as new home zoning.

Service validation, phone names/prices, citizen occupations and upper-floor furnishing
archetypes now use actual generated roles instead of `Index % 6` assumptions. This section
supersedes the initial proposal to reroll archived cities. Building indices remain stable
for structural damage. All fixture runs hash normal saves before and after.

---

## 3. Road hierarchy

| Class | Axes | Carriageway | Sidewalk | Markings |
| --- | --- | --- | --- | --- |
| Primary | 4 | 1000 cm | 220 cm | lane dashes, crosswalks at every crossing |
| Secondary | 2, 6 | 800 cm | 180 cm | centre line |
| Local | 0, 1, 3, 5, 7, 8 | 560 cm | 140 cm | none |

Carriageways stop at each crossing, which is paved once. Sidewalks are raised by their curb
height and meet in square corner pads, with segment lengths computed so pads and runs abut
exactly instead of overlapping and z-fighting. Street lamps and signs stand on the corner
pad rather than at the old fixed 540 cm offset, which would now land on a carriageway of one
class and inside a plot of another.

Measured cost, from the loop bounds as written: **+549 core road instances and +292 markings
per site**, plus about +48 net from the facade modules — roughly **+889**, against the
+2,500 budget. Everything goes into existing instanced components plus one new sidewalk
component, so this adds one draw call per resident city, not per object.

**Not in this phase:** intersection, signal and right-of-way logic belong with traffic.
Pedestrians still walk the carriageway centreline — sidewalk-accurate walking needs
edge-based paths rather than node-based ones, and is deferred rather than faked.

---

## 4. Massing and facades

Per-district footprint and height bands, with setback, bounded jitter and up to 0.06 rad of
yaw (zero on the central avenue, which keeps a crisp street wall). Heights are biased inside
each band: the commercial spine leans tall, the housing ring leans low.

Four facade modules replace the single treatment: **shopfront** (tight 340 cm bay rhythm,
projecting canopy, sign band), **row house** (wide 560 cm rhythm, party-wall edges instead
of corner columns, stoop, parapet), **shed** (820 cm rhythm, side buttresses, loading bay
clear of the doorway), **civic** (the original belt-and-pilaster treatment plus a colonnade).
Belt height and depth vary per building from the site seed.

Everything added sits **outside the wall plane**. The walkable room, the 4.2 m doorway and
the stair core are untouched, which is what the existing building, city, destruction and
furniture audits cover.

**Not done:** per-building wall colour. The architecture components are shared per city, so
tinting individual buildings needs per-instance custom data on `M_VoyagerArchitecture`.

---

## 5. The containment invariant

Every footprint, and the 225 cm foundation apron drawn around it, stays strictly inside its
own grid cell. This is a gameplay invariant, not an art one: `FindBuildingAt` resolves a
world position to a cell before testing local bounds, and weapon hits, destruction targets
and interaction all go through it.

The placement window is asymmetric — the entrance side also reserves a 300 cm door apron, so
the approach point and every ground-floor facade element sit off the carriageway. Dimensions
are clamped to the window before placement, then repaired proportionally if a configured
right of way ever leaves no buildable block. A plot that shrinks below a usable stair core
fails the plan test loudly rather than generating an unreachable interior.

Plot spacing moved from 45 m to 52 m for exactly this reason: a 45 m block cannot carry a
carriageway, two sidewalks, a foundation apron and a door approach at once. Grid topology,
index order and the 81 street nodes are unchanged.

---

## 6. What was actually verified

A host-compiler harness exercises `VoyagerCityPlan.h` directly, over **3 fixture seeds plus
a 400-system sweep = 6,045 sites**:

```
CellIndexing  RoleBudget  DistrictCoherence  Determinism
RoadHierarchy  PlotContainment  NoOverlap  MassingSpread  Skyline
5885409 checks, 0 failures
worst storey-count sigma 2.60, worst footprint width span 1141 cm
```

Checked: index order matches the original generation loop and round-trips; ten plots per role
on every seed; district censuses; every home outside the civic core; all five simulation
kinds present; reproducibility including in reverse order; road class census and ordering;
footprint and foundation containment in both axes; clearance from all four bounding streets;
no two footprints or foundations overlapping; storey clamp; door approach past the threshold
and off the carriageway; storey-count spread and the commercial-over-residential gap.

The sweep earned its keep: the uniform height draw passed all three fixture seeds and failed
at site 2,866,691 / planet 4 with sigma 1.98. The district height bias fixes that and raises
the floor to 2.60.

`Content/CityData/city_form.json` was checked field by field against the reviewed defaults
in `VoyagerCityPlan.h` — they match, so a data load is a no-op until someone edits the file.

---

## 7. Validation checklist

Integration update, 2026-09-14: the three native plan tests, both Unreal build targets,
capital and seed-42 interior/citizen walkthroughs, the 41-check home economy/save audit,
and two-process city replication passed. `city_form.json` is in the staged UFS manifest.
The home reference benchmark averaged 60 FPS with mean city-street GPU busy 3.61 ms on
the RX 7900 XT. See [the home-world report](VOYAGER_HOME_WORLD.md) for evidence, budgets
and limits. This is not an exact comparison against the old seed-42 scene. The broader
police/destruction/multi-seed checklist below remains further qualification work.

```powershell
.\Scripts\Build.ps1
.\Scripts\Run-CI.ps1                               # purity, determinism, record/replay
.\Scripts\Test-VoyagerCityLife.ps1                 # I4 / I10 / I11 under the new roles
.\Scripts\Test-VoyagerCity.ps1 -Seed 1
.\Scripts\Test-VoyagerCity.ps1 -Seed 42
.\Scripts\Test-VoyagerCity.ps1 -Seed 9001
.\Scripts\Test-VoyagerCity.ps1 -Render -Seed 42    # inspect every capture
.\Scripts\Test-VoyagerBuildings.ps1
.\Scripts\Test-VoyagerPolice.ps1                   # the rewritten pursuit router
.\Scripts\Test-VoyagerCrime.ps1                    # dispatch placement
.\Scripts\Test-VoyagerCityNetwork.ps1              # two-process citizen routing
.\Scripts\Test-VoyagerDestruction.ps1 -Network -Render
.\Scripts\Test-VoyagerProduction.ps1 -Benchmark -Quality 2
```

New automation tests: `Riftbound.Voyager.CityPlan.DistrictsAndRoleBudget`,
`Riftbound.Voyager.CityPlan.PlotContainmentAndMassing`,
`Riftbound.Voyager.CityPlan.StreetGraph`.

Gates that matter most, and why:

- `Test-VoyagerCityLife.ps1` — proves no citizen lost a home or gained an unroutable
  workplace under the new role placement.
- `Test-VoyagerPolice.ps1` and `Test-VoyagerCityNetwork.ps1` — prove the router rewrite
  changed no behaviour. If pursuit paths regress, the graph API is wrong. Fix it; do not
  widen a tolerance.
- `Test-VoyagerDestruction.ps1` — the facade modules change the captured piece set per
  building; support regions and schema-5 support records must still resolve.
- `Test-VoyagerProduction.ps1 -Benchmark -Quality 2` — against
  `docs/benchmarks/production-quality-tier2-20260913.json`. Budget: actor count unchanged
  (nothing here adds an `AActor`), city-scene mean GPU busy no more than +0.8 ms, worst
  sampled wall frame under the recorded 18.64 ms.

Also confirm `city_form.json` appears in the staged UFS manifest, the way `destruction.json`
does, and that no settings-fallback warning appears in a packaged run.

Then record in this file which seeds ran, which captures were inspected, the measured
instance-count delta from `ActiveDetailCount()`, and the benchmark delta — and update
`docs/VOYAGER_WORLD_AUDIT.md`'s `City generation` and `Buildings` rows with the evidence
rather than a claim.

---

## 8. Still not done after this phase

Traffic and vehicles. Crosswalk behaviour — the bars are paint, nothing yields. Pedestrians
on sidewalks rather than the carriageway centreline. District-specific interiors: furnishings
follow the role, but a clinic in the mixed-use ring is laid out like any other clinic.
Infrastructure networks. Per-building facade colour. Ambient audio. And the city is still an
8x8 lattice underneath — the street graph API is the seam a real network plugs into, and
D-036 records why that was not this slice.
