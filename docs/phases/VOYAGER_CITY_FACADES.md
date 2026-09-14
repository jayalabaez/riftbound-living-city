# City facades — automatic doors, punched windows, trim and street signs

Follows [city form](VOYAGER_CITY_FORM.md) (Phase D) and its 2026-09-14 qualification.
Records decisions D-043 and D-044. Unreal 5.8.2, branch `codex/asterion-home-world`.

Before this pass every storey of every settlement building was a continuous glass ribbon,
with thin posts. Trim drew miniature window grids that read as grilles. Each doorway held two
leaves fixed permanently open, under a 7 m deep slab. Street corners carried blank glowing
panels. [Before](../benchmarks/city-form-qualification-20260914/CityExterior-WallFinishes.png),
[after](../benchmarks/city-facades-20260914/CityExterior-PunchedWindows.png).

## What changed

| Area | Now |
| --- | --- |
| Doors | Automatic. Shops slide two framed glass leaves outward along the facade. Homes swing timber doors with glazed lights, public buildings framed glass with push bars, workshops steel with vision panels. They open for any player, resident or officer on foot within 4.2 m and close 1.2 s after the last one leaves. |
| Windows | Punched openings: a solid pier on every bay boundary, half piers at wall ends. Solid share is 42% for terraces, 55% for workshops, 30% for public buildings and 26% above shops. Shop ground floors keep storefront glazing. No opening is narrower than 1.2 m; openings over 2.9 m get a mullion. |
| Trim | Belts, pilasters and parapets use the plain room material, tinted toward neutral stone. |
| Entrances | The generic canopy slab is gone. Lighting sits under the shop awning or the civic colonnade roof, or under a new small hood over terrace and workshop doors. |
| Street signs | Two green blade signs at every avenue corner, lettered on both faces: `CENTRAL AVE`, `CIVIC AVE`, `HARBOR BLVD`, `FOURTH ST` and so on. |

### How the doors stay safe

Leaves are presentation only: three small movable instanced components per city with no
collision. Each machine animates the doors near its own local players, so no door state
replicates. A player never waits on the network, and movement sweeps, citizen routes and
police sightlines are unaffected. A dedicated server does no door work and keeps its
quarter-second settlement tick. On clients the settlement ticks every frame: streaming,
destruction and lights still run every quarter second, and only door animation runs between.
A door only updates its instances on frames when it is moving. Leaves are building pieces,
so a collapsed building still hides them.

### Files

| File | Change |
| --- | --- |
| `Source/Riftbound/VoyagerCityPlan.h` | `WindowBaysFor`, `NearestWindowCentreCm`, `StreetName`, `StreetSuffix` (pure) |
| `Source/Riftbound/VoyagerSettlement.h/.cpp` | Door records, `SelectActiveDoors`, `AnimateDoors`, `DoorOpenness`; punched walls; trim material; hoods; blade signs |
| `Source/Riftbound/VoyagerCityAudit.cpp` | `DOOR_OPENED` / `DOOR_CLOSED` checks and facade captures |
| `Source/Riftbound/VoyagerDestructionAudit.cpp` | Window traces aim at a real window, not a pier |
| `Source/Riftbound/VoyagerCityPlanTests.cpp` | `Riftbound.Voyager.CityPlan.WindowRhythmAndStreetNames` |
| `Scripts/CityPlanHarness/plan_tests.cpp` | Same window and street-name checks for the host harness |

## Verification, 2026-09-14

Every result below comes from one editor build, run sequentially with no other Unreal process.

**Native automation, 7/7:** the four existing CityPlan tests, the new
`WindowRhythmAndStreetNames` (every bay centre is glass, aimed points find the nearest
window, openings are usable, street names are unique and follow road class), `Furniture`
and `Home`. The first run of the new test failed on a real case. A 4 m workshop wall got
90 cm slot windows, which is why piers are now capped at a 1.2 m opening.

**Editor gates, 13/13, normal expedition saves unchanged:**

| Gate | Result |
| --- | --- |
| Police | pass, 29.1 s |
| Crime (shelter sightline, stage 7) | pass, 90.9 s |
| City network, two processes | pass, 42.0 s |
| City seed 1 / seed 9001 | pass, 121.9 s / 121.9 s |
| Destruction, network and rendered | pass, 56.4 s |
| Buildings, including all geometry and doorway sweeps on the 13% site | pass, 333.0 s |
| City rendered seed 42 / seed 700001 | pass, 125.5 s / 121.5 s |
| City life seed 1 / seed 700001 | pass, 136.1 s / 134.5 s |
| Home, rendered | pass, 48.2 s |
| Landing safety, seeds 1, 42, 9001 | pass, 67.0 s |

In every city walkthrough, all seven entrances reported `DOOR_OPENED` at 0.98–1.00 as the
player walked in, and `DOOR_CLOSED` at 0.00 four seconds after leaving.

**Inspected captures:**
[cafe closed](../benchmarks/city-facades-20260914/Cafe-SlidingDoorsClosed.png),
[cafe open](../benchmarks/city-facades-20260914/Cafe-SlidingDoorsOpen.png),
[clinic](../benchmarks/city-facades-20260914/Clinic-GlassSwingDoors.png),
[workshop](../benchmarks/city-facades-20260914/Workshop-SteelDoors.png),
[home-world terrace](../benchmarks/city-facades-20260914/Home-TerraceDoors.png),
[1080p street](../benchmarks/city-facades-20260914/CityExterior-PunchedWindows.png). The clinic
capture shows its address label, which the removed canopy slab used to hide.

**Performance, editor mode, tier 2, 1920x1080, 60 FPS cap, RX 7900 XT, system 42.** Compared
with the editor run of the same benchmark earlier the same day, before this pass
([before](../benchmarks/city-facades-20260914/Editor-Tier2-System42-Before.json),
[after](../benchmarks/city-facades-20260914/Editor-Tier2-System42-Measurements.json)):

| Scene | GPU busy mean | Game thread mean | Worst wall frame | Components | Draw calls |
| --- | --- | --- | --- | --- | --- |
| Wilderness | 4.77 → 4.88 ms | 2.17 → 2.01 ms | 17.67 → 17.56 ms | 2657 → 2728 | 1282 → 1305 |
| City exterior | 3.81 → 3.72 ms | 2.14 → 2.18 ms | 17.77 → 17.77 ms | 2560 → 2631 | 736 → 563 |
| Interior | 3.89 → 3.73 ms | 2.26 → 2.27 ms | 21.39 → 21.29 ms | 2636 → 2707 | 642 → 632 |
| Orbit | 8.78 → 8.44 ms | 0.74 → 0.84 ms | 17.11 → 17.11 ms | 357 → 357 | 158 → 156 |

The added components are the door and sign components. City draw calls fell, most likely
because the windowed trim material and the canopy slabs are gone. The 21 ms interior worst
frame was already present in editor mode; the packaged run of the earlier build measured
17.44 ms. A packaged run of this build was not repeated. These are settled 10-second
samples on high-end hardware.

## Residents on sidewalks (D-045)

Residents used to route over street-node centres and snap to 20 cm above the terrain, so
they walked down the middle of every carriageway. They now walk a separate sidewalk graph:

- Four corner pads per street node, linked along each sidewalk and across each street at
  the corner.
- A sidewalk node opposite every door, so a resident walks the pavement and turns in.
- Walking height from `AVoyagerSettlement::WalkingClearance`: the raised sidewalk top, or
  20 cm on a carriageway and bare ground. They step up at the kerb instead of sinking into it.
- A 38 cm passing offset instead of 80, so passing residents stay within the narrowest
  1.4 m sidewalk.

Police vehicles and officers still use the unchanged street graph.

**Verified on one build, 2026-09-14:** native automation 8/8, including the new
`Riftbound.Voyager.CityPlan.SidewalkGraph`. On three sites, including the 13% hillside, it
checks every pad, every run sampled at five points, every crossing midpoint, the sidewalk
point before every door, symmetric links and reachability of all 324 pads. All 13 editor
gates passed again, with normal saves unchanged: police 30.3 s, crime 92.7 s, city network
44.1 s, seeds 1 and 9001 122.4 s and 122.7 s, destruction 57.1 s, buildings 335.9 s,
rendered seeds 42 and 700001 125.4 s and 121.9 s, city life 135.5 s and 136.1 s, home 48.8 s,
landing safety 67.4 s. The walkthrough's new check counted
**29 of 35** outdoor residents on raised sidewalks at the remote seed-42 site and **30 of 35**
on the home world. The rest were crossing at corners or walking up to a door
([capture](../benchmarks/city-facades-20260914/Resident-WalkingOnSidewalk.png)).

## Not verified or not done

- The host harness compiles, but Windows application control blocked the rebuilt
  `plan_tests.exe` twice. Its new checks were not run there; the native test covers the same rules.
- No packaged build, cook or packaged benchmark was run for this pass.
- Door animation cost was not isolated. It touches at most the doors within 60 m of a local
  player, and only while they move.
- Doors cannot be locked or used as cover, and a sprinting player can clip a leaf before it
  finishes opening (D-043).
- Window rhythm follows the wall span, not the rooms behind it. Upper floors have no
  balconies, and interiors are unchanged.
- There is no traffic, and nothing yields at crossings. Residents step onto the kerb rather
  than easing up it.
