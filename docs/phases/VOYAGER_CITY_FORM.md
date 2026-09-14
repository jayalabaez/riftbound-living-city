# Phase D — City form: zoning, road hierarchy, facade variety

`jayalabaez/riftbound-living-city`, branch `codex/public-release`, Unreal 5.8.2.
Implemented 2026-09-14 against the working tree of that date, after D-033/D-034.

Addresses immersion problem **#2 — "Uniform tower grid and repeated facades dominate the
city silhouette"** and the audit's `City generation` row
(`solid / weak / partial / partial — 60 buildings per site; repeating 8x8 grid`).

> **Verification status, 2026-09-14.** The §7 checklist has now run in-engine. It found
> five defects the pure harness could not see: unwalkable hillside entrances, floating
> road slabs, skybridges through rooms, facades that ignored a building's use, and a
> police sightline leak through glass. §7a records the fixes and evidence: 13 editor
> gates, 6 native tests, the host harness and packaged benchmarks all pass. The section
> below this note is the original proposal and is kept as written.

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

## 7a. Qualification and repair pass — 2026-09-14

The checklist ran against the integrated tree (`89ad83c`). Before any change,
`Test-VoyagerCrime`, `Test-VoyagerCity -Seed 1` and `Test-VoyagerBuildings` failed; police,
city network, seed 9001, rendered network destruction and rendered seeds 42 and 700001
passed. The seed-1 and building failures traced to system 1, planet 1, site 1, a settlement
on unflattened terrain with about a 13% grade. The crime failure, at planet 0 site 0, traced
to one police sightline rule. Decisions D-040 to D-042 record the choices.

### Defects found and fixed

| Symptom | Cause | Fix |
| --- | --- | --- |
| Seed 1 `WALK_THROUGH_DOOR`: player stuck 6.1 m from a door | The planned approach shortened the entrance ramp. The foundation stands on its highest apron corner, so a downhill entrance rose 4.5 m over a few metres. 442 of 3,600 swept entrances exceeded 30 degrees. | Search the approach outward: a ramp at 26.6 degrees or less inside the sidewalk, otherwise steps of at most 35 degrees toward the centreline. Grades over 20 degrees are drawn as level treads over the ramp collider. |
| Stair-stepped sidewalk slabs with thick exposed edges in the remote-city captures | Each block-long carriageway or sidewalk was one box tangent to the sphere at its centre | Every road, sidewalk, pad and paint strip is a plane through the ground at its four edge midpoints. Same instance count. |
| Buildings `CITY_GEOMETRY`, planet 1 site 1 (audit now names building 13, level 1, `Foundations` item 85) | Decorative skybridges ran cell centre to cell centre at 8.5 m, through both buildings' first-floor rooms and, with plot jitter, a stair landing | Skybridges span only the street between two facing walls, flush with the second-storey slab |
| Crime `SHELTER_DID_NOT_BREAK_SIGHT` | A security guard 132 m away saw the hidden player through a rear window; every sensor treated glass as transparent at any range | One `AVoyagerLaw::HasSightline` rule; glass passes sight only within `window_sight_range_cm` (3,000) in `police.json` |
| Crime `MAX_STARS` after the sight fix | The escalation fixture reported a crime from inside the shelter and relied on that leak | The fixture reports from the open plaza with an explicit patrol witness |

Also fixed in passing:

- Facades follow the building's use, not only its district. On established planets a market
  no longer wears a row-house stoop, and on the home world ten cafes no longer get terrace
  fronts.
- Six wall finishes now vary façade colour, the item §8 listed as not done.
- Lane paint sits 3 cm proud of the carriageway, not 11.
- The city-plan harness compile line picked up the real `VoyagerData.h`; it now stages
  through `Scripts/CityPlanHarness/Run.ps1`.
- `Scripts/Package.ps1` called an API missing from Windows PowerShell 5.1.

### Evidence

- **Native automation, 6/6:** `CityPlan.DistrictsAndRoleBudget`,
  `PlotContainmentAndMassing`, `StreetGraph`, and the new `EntranceRampGrade`, which sweeps
  3,600 entrances on seeds 1, 42, 9001 and 700001 (worst 34.6 degrees; 772 drawn as steps).
  Also `Furniture.FacingSupportAndRadialFrames` and `Home.SpatialAddressAndMap`, which still
  checks all 2,700 legacy role assignments.
- **Host harness:** 8,068,269 checks over 6,045 sites, 0 failures. All six wall finishes
  appear on every site; the most plots sharing one finish is 15 of 60.
- **Pure core:** `Run-CI.ps1 -Quick` green, 216/216, cross-process determinism and 40-checkpoint
  replay, 35.4 s.
- **Editor gates on the final build, run sequentially, all passed** with both normal
  expedition saves unchanged:

  | Gate | Time |
  | --- | --- |
  | Police | 29.4 s |
  | Crime | 91.5 s |
  | City network, two processes | 42.4 s |
  | City, seed 1 | 120.8 s |
  | City, seed 9001 | 120.5 s |
  | Destruction, network and rendered | 55.4 s |
  | Buildings: 78 checks, including all geometry on the steep site | 334.5 s |
  | City, rendered, seed 42 | 125.0 s |
  | City, rendered, seed 700001 | 121.8 s |
  | City life, seed 1 | 133.7 s |
  | City life, seed 700001 | 133.8 s |
  | Home, rendered | 47.8 s |
  | Landing safety, seeds 1, 42 and 9001 | 66.1 s |

- **Package:** build, cook and stage in 91.8 s, 0 cook errors and 0 warnings, no compiler or
  linker warnings. `city_form.json` and the updated `police.json` are in the staged UFS
  manifest.
- **Inspected captures:** the remote Boreal Reach 02 and Cinder Foundry 02 street views
  before the fix showed stair-stepped sidewalk slabs, and afterwards continuous strips
  following the grade ([steep site after](../benchmarks/city-form-qualification-20260914/SteepSite-After.png)).
  The system-42 city exterior shows off-white, terracotta, blue-grey and concrete
  neighbours ([capture](../benchmarks/city-form-qualification-20260914/CityExterior-WallFinishes.png)).

### Performance, packaged, 1920x1080, quality 2, 60 FPS cap, RX 7900 XT

Against [production tier 2, 2026-09-13](../benchmarks/production-quality-tier2-20260913.json),
which predates all of Phase D ([raw](../benchmarks/city-form-qualification-20260914/Tier2-System42-Measurements.json)):

| Scene | GPU busy mean | Worst wall frame | Actors | Draw calls |
| --- | --- | --- | --- | --- |
| Wilderness | 4.98 → 4.79 ms | 17.45 → 17.25 ms | 166 → 166 | 1339 → 1292 |
| City exterior | 3.78 → 3.80 ms | 17.42 → 17.41 ms | 166 → 166 | 674 → 638 |
| Interior | 3.90 → 3.83 ms | 17.51 → 17.44 ms | 168 → 167 | 696 → 666 |
| Orbit | 9.13 → 8.73 ms | 17.11 → 17.23 ms | 31 → 32 | 157 → 153 |

The budget in §7 holds: city GPU busy +0.02 ms (limit +0.8), worst sampled frame 17.44 ms
(limit 18.64), no added actors. Against the
[home-world measurements](../benchmarks/asterion-home-20260914/Measurements.json) taken
earlier the same day ([raw](../benchmarks/city-form-qualification-20260914/Home-Measurements.json)),
city GPU busy is 3.61 → 3.70 ms and every worst frame stays under 17.6 ms. Components rose
by 5, the added wall-finish components. Draw calls rose by 90 in the street scene and 51
indoors, because each finish component also renders into shadow passes. That is the
measured cost of per-building colour. These are settled 10-second samples on high-end
hardware, not a streaming or mid-range qualification.

Settlement core construction is synchronous and now logs `build_ms`. Seven builds across
the final gates took 8.2–22.1 ms; the highest two were the first build in their process.
There is no earlier measurement to compare with. It remains the audit's known
synchronous-construction hitch when a settlement streams in, not a per-frame cost.

An editor-mode run of the same benchmark is not comparable for residency or game-thread
time (about 3 GB and 2.2 ms, as in the editor preview of 2026-09-13); the packaged figures
above are the comparison.

### Not verified here

Instance deltas from `ActiveDetailCount()` were not logged; the benchmark records
components and draw calls, not instances. Hillside steps are presentation over a
sloped collider, verified by walking and grade tests rather than by individual tread collision.
The glass sight range is one reviewed number, not a lighting or glazing model. Four-player,
streaming-transition and mid-range hardware qualification remain open.

---

## 8. Still not done after this phase

Traffic and vehicles. Crosswalk behaviour — the bars are paint, nothing yields. Pedestrians
on sidewalks rather than the carriageway centreline. District-specific interiors: furnishings
follow the role, but a clinic in the mixed-use ring is laid out like any other clinic.
Infrastructure networks. Facade colour now varies per building through six component tints,
but there is no per-instance weathering or material variety. Automatic doors, punched windows,
solid trim and named street signs followed in [city facades](VOYAGER_CITY_FACADES.md). Ambient audio. And the
city is still an 8x8 lattice underneath — the street graph API is the seam a real network
plugs into, and D-036 records why that was not this slice. Settlement sites off the polar
clearing still sit on unflattened terrain; D-040 makes their geometry follow it rather than
grading terraces.
