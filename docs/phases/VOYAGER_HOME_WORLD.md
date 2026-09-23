# Asterion Prime — city home world and contextual navigation

An additive, original destination in reserved system **700001**, planet **0**. Existing
saved systems keep their seeds, terrain and progression. New expeditions start at
Asterion; `Play Voyager Home.cmd` visits it while preserving cargo and archives. In space,
**Home** uses the existing shared interstellar jump to return, or cruises to Asterion if
already in its system. Surface-to-space flight remains continuous.

## Controls

- **M** opens/closes navigation; a small map remains visible during ordinary play.
- The local map projects real streets, detailed building footprints, streamed exterior
  footprints, entrances, the capital plaza, player heading and owned ship into the
  player's radial tangent frame. **+/-** or the mouse wheel changes scale.
- Above 60 km it becomes a perspective 3D map of actual planetary positions and radii.
  **Arrows** rotate, **+/-** zooms, **[ / ]** selects, **Enter** requests cruise.
- On descent the local map returns below 55 km to avoid boundary flicker. Gravity does
  not physically become zero at either threshold; these are navigation flight bands.
- Opening releases held tools/thrust and gates pawn input. Closing restores it. The
  world continues simulating; phone/menu/map state is mutually exclusive.

## Representation and limits

The spherical terrain uses an original cube-addressed urban material. Nearby districts
generate from canonical face/cell addresses, including seams. Every tower is now generated
from `Source/Riftbound/VoyagerTowerPlan.h` (D-056) rather than from six fixed arrangements:
a podium, up to five setback segments that step in and twist, one of six footprints (rect,
chamfered, cross, round, twin, slab) and one of six crowns (flat, mast, dome, blade,
terrace, cluster), all storey-aligned. Close towers have query/physics collision in the
same radial world frame. Ship obstruction sweeps include them through a 600-metre height
band.

One additional presenter retains at most **24 close + 24 coarse cells**, four instanced
components per cell and two cell installations per update. Far districts use masked
horizon geometry and the terrain shader. They do not spawn individual building actors.
The total streaming allowance is bounded across up to four player views.

**Asterion Capital**, **Meridian Port** and **Helix Commons** retain the existing detailed
settlement interiors, jobs, shops, homes, citizens, destruction and persistence. Exterior
towers reserve these clearances. Vegetation, wildlife and mineral scatter are excluded
from the engineered urban world. CityLife retains its existing ownership and population
budget; there is no new population manager or Actor-per-citizen scheme.

The surrounding skyline is exterior city fabric, **not billions of fully simulated
buildings**. It has no support-damage records, resident accounts or traffic; those
functions exist in the detailed settlements. Coarse skyline shapes approximate groups of
blocks rather than every individual close tower; transitions still need refinement.
Existing procedural art is not being labelled photorealistic.

What did change (D-057) is that **any tower a player walks up to can be entered**. Up to
four towers within 110 m are promoted to real geometry — floor slabs, a glazed perimeter
with a street door, a stair core, a corridor and partitioned rooms — and demoted back to
fabric on leaving. A nine-storey window follows the player up the stairs; the storeys
outside it stand as solid fabric so the silhouette is never a floating slice. Promoted
towers are walkable shells: they carry no citizens, no economy, no furniture and no
destruction records, and nothing about them is saved.

## Towers — what was built (2026-09-21)

The owner asked for Asterion's buildings to be procedural, massive, varied, with the rooms
available, and cyberpunk. Two decisions came out of it: D-056 for the plan and the art
direction, D-057 for promotion.

### The plan

`VoyagerTowerPlan.h` is pure, deterministic from one block seed, and read by both
presenters, which is what keeps a promoted tower's floors inside the silhouette the player
was looking at. It carries the massing (podium, setback segments, crown), the programme
stack (lobby, retail, market, office, habitation, plant, civic, penthouse), and the
floorplate: a double-loaded central-core plate with a stair core, a corridor band spanning
the full width, and two rows of rooms on the long facades.

A ring-around-the-core plate was tried first and thrown away: it leaves the rooms at the
ends of a floorplate opening onto nothing, because the corridor's runs do not reach them.
The double-loaded plate is what a tower of this height actually uses and it is provable —
the corridor spans the full width, so every door lands on it wherever its room sits.

### Art direction

Cyberpunk density on grounded materials (D-056). The variety is in massing, setbacks,
crowns and the programme stack; the emissive components are two sign-and-strip meshes on
close cells only. §60 of the master brief stands: no neon-everywhere, no saturated
cartoon palette, concrete and steel and glass throughout.

### Evidence

Pure rules only. **No Unreal code here has been compiled or run** — this machine reaches
the repository but not the engine.

`Scripts/TowerPlanHarness` on the host compiler: **32,785,458 checks, 0 failures** over
20,000 towers for massing and variety and 4,000 towers floorplate by floorplate. The
skyline it describes has storeys p10 14 / p50 26 / p90 84 / max 109 — 53 m to 414 m against
the old fabric's 60–420 m band — so a low-rise median with a real tail of giants rather
than a field of equal blocks. Every footprint and every crown appears on at least 5% of
seeds; 46% of towers are residential; 1.98 million rooms were checked for containment,
overlap, door placement and reachability.

`Scripts/TowerPlanHarness/tower_budget.cpp` measures what the presenter emits:
**13.4 instances a fine tower and 5.9 a coarse one — about 20,500 across 24 fine cells and
9,000 across 24 coarse, roughly 29,600 in total**, against about 7,400 for the six-style
fabric it replaces. Dressing is capped at 8 parts a tower for exactly this reason. Fine
cells now own seven instanced components instead of four and coarse cells four, so the
streamed skyline is 264 components rather than 192.

### Still to run

```powershell
.\Scripts\Build.ps1
.\Scripts\Test-VoyagerHome.ps1 -Render        # stream bounds, tower collision, captures
.\Scripts\Test-VoyagerHome.ps1 -Packaged
.\Scripts\Test-VoyagerCity.ps1 -Seed 700001   # the capital's own interiors, unchanged
.\Scripts\Test-VoyagerProduction.ps1 -Benchmark -Quality 2
```

What to watch, in order of how likely it is to be wrong:

1. **The instance budget.** 29,600 is measured from the plan, not from a running build.
   `MaxDressingParts` in `VoyagerEcumenopolis.cpp` is the dial if draw cost bites.
2. **Promotion seams.** The caps outside the storey window are emitted per segment from the
   same plan as the exterior, so they should meet exactly — but if a promoted tower shows a
   step or a gap at the window edge, that is where to look.
3. **`SetBlockHidden` instance indices.** Hiding shrinks instances rather than removing
   them, so indices stay stable; if a whole block vanishes or the wrong one does, the
   per-block prefix offsets in `Build` are the suspect.
4. **Ship obstruction sweeps.** They read the skyline's collision. A promoted tower's
   interior collides, but its hidden massing does not, so a ship flying at a promoted tower
   now meets floor slabs instead of one solid box.

### Not done

Promoted towers take no part in the city simulation: no citizens, no jobs, no shops, no
destruction records, no persistence, no furniture. Lobbies and plant floors are deliberately
unpartitioned. Skybridges are fabric and stop short of the neighbouring block rather than
connecting to it. Coarse cells carry no dressing at all.

## Reproduce validation

`Scripts/Test-VoyagerHome.ps1 -Render` isolates saves and verifies the home destination,
stream bounds, real tower collision, travel gating, map input ownership/release, 3D
controls, departure/return and save/load. Four fresh captures and before/after hashes of
both normal expedition saves are retained. Add `-Packaged` for the standalone game.

`Riftbound.Voyager.Home.SpatialAddressAndMap` covers cube addresses/seams, the shared
radial datum, preserved ordinary worlds, projection at large coordinates and hysteresis.
`Riftbound.Voyager.CityPlan` covers the city form already present in the working tree.
The capital also uses `Scripts/Test-VoyagerCity.ps1 -Seed 700001` for existing interior,
stair, furniture and citizen checks.
`Scripts/Test-VoyagerCityLife.ps1 -Seed 700001` verifies the real home economy, including
actual workplaces, wages, purchases, civic fines, housing, citizen death and archive reload.

`Scripts/Test-VoyagerProduction.ps1 -Packaged -Benchmark -HomeBase` measures four settled
1080p scenes including the live HUD/minimap. Its historical `Wilderness` row views the
home skyline from 750 m; other reference seeds remain unchanged.

Initial evidence: native home spatial/map automation passed. The first rendered home run
passed ten checks in 49.24 seconds, with 48 cells / 7,527 instances and unchanged normal
saves. Inspection prompted minimap relocation, opaque expanded panels, closer local map
scale, exterior footprints and improved distant facades. Final packaged evidence follows
after validation below.

[Original geometry/material provenance](../../Art/Urban/PROVENANCE.md). No franchise
asset, paid plugin or external model was acquired.

## Verified integration, 2026-09-14

- Unreal 5.8.2 Editor and packaged Windows Development builds succeeded.
- Native home regression passed, including 2,700 exact legacy role assignments; the
  three native city-plan tests also passed.
- Capital walkthrough passed (seed 700001, 105.08 s); established-world walkthrough
  passed (seed 42, 116.24 s). Seven building visits cover doors in both directions,
  room collision, connected stairs, furniture orientation/support, conversations and
  citizen movement/indoor occupancy. Occupancy is observed across the remote visit;
  a single snapshot can legitimately find everyone commuting.
- The home-world City Life audit passed all 41 runner checks in 134.65 s: money
  conservation, real wages/trades, civic fines, housing, needs, resident identity/death,
  15 city archives, reload, corruption rejection, and unchanged normal saves.
- Packaged home navigation/travel audit passed ten checks with four inspected captures.
  Close geometry was bounded at 48 cells / 7,527 instances and real traces hit towers.
- Two-process city replication passed. This exercises existing citizens, dialogue,
  motion and alarm RPCs, not four-player stress or the new home-jump RPC specifically.

The incoming city-form work contained a one-way porch and a stair access pinch. The porch
now meets the room floor, and the stair core leaves a full cross aisle behind open doors.
Services and labels resolve generated building roles. New zoning is restricted to the
home world to preserve established city archive layout hashes (D-039).

### Rendered performance

[Raw measurements](../benchmarks/asterion-home-20260914/Measurements.json): 1920x1080,
quality 2, 60 FPS cap, RX 7900 XT / Ryzen 7800X3D. Each scene settled for 8 seconds and
sampled for 10 seconds with the live HUD/map. No concurrent build or Unreal test ran
during sampling. All four scenes averaged 16.67 ms wall frames; the worst sampled frame
was 17.42 ms. Mean GPU busy times were 5.25 ms skyline, 3.61 ms city street, 3.32 ms
interior and 7.40 ms orbit. Mean game-thread times were 0.89–1.39 ms; process resident
memory was 1,332–1,594 MiB. Street/interior samples had 68 actors, at most 1,399 components
and 552 last-frame RHI draw calls. These are settled local scenes, not a streaming stress
or mid-range hardware qualification. The subsequent changes only moved the minimap
below the guide panel and made the explicit home launcher select surface arrival.

[City skyline](../benchmarks/asterion-home-20260914/CitySkyline.png),
[local map](../benchmarks/asterion-home-20260914/SurfaceMap.png),
[3D system map](../benchmarks/asterion-home-20260914/SystemMap.png),
[orbit](../benchmarks/asterion-home-20260914/UrbanOrbit.png).

## 2026-09-21 city consolidation and excavation integration

All fifteen home-system city simulations now have physical destinations on Asterion. The
54,000 resident budget, canonical archive seeds and exact saved building-role indices remain
unchanged. Twelve former off-world sites become boroughs around the capital; the original
three Asterion sites remain fixed. Far star systems keep their colonies. The phone directory
lists every city and pins a destination visible on foot or aboard the ship.

The capital gains a curved ring boulevard, four connecting streets, eight planted parks,
benches and shared tower-exclusion masks. The incoming tower plan/interior implementation
was integrated and its compiler shadowing error fixed. Distant blocks use bounded, single-mesh
silhouettes with plausible footprints instead of district-wide boxes. They remain an approximation,
not a claim that every horizon window is a simulated apartment.

Ambient transit uses forty hovercars and twelve airships by default, capped at sixty-four and
twenty-four in the repeatable stress benchmark. Positions are sampled from fixed integer tick
phases and interpolated in the view; instance translations stay city-relative for precision.
These vehicles are scheduled ambient scenery, not drivable vehicles or passenger/economy
simulation. Police behavior, economic ownership and citizen actor budgets remain unchanged.

The excavation presenter now commits the voxel replacement and surface lid together, waits
for visible coarse terrain cover to retire, and notifies the correct planet. It updates local
bounds rather than rebuilding the viewport. See D-058–D-060. Validation evidence for this
integration is recorded below; older measurements above describe their dated builds only.

### Integration qualification (2026-09-22)

- Editor and standalone Development build/cook/stage succeeded on UE 5.8.2.
- Pure-core CI: 272 tests passed, separate-process determinism passed at 20,000 ticks,
  and replay matched 40 checkpoints across 524,000 ticks. The tower harness passed
  32,785,458 invariants over 20,000 massing seeds and 4,000 complete floorplates.
- `Riftbound.Voyager.Home.SpatialAddressAndMap` passed in Unreal. It checks all 900
  service-building addresses, original city seeds, exact legacy roles, curve continuity,
  park exclusion, spherical addressing and map hysteresis.
- [City walkthrough](../benchmarks/asterion-consolidation-20260922/CityWalk.json) passed
  for home seed 700001, including physical door entry, stair access and a relocated borough.
- [Network economy/save](../benchmarks/asterion-consolidation-20260922/CityLifeNetwork.json)
  passed real wages, purchases, fines, housing, identity, archives and round-trip checks.
  [City replication](../benchmarks/asterion-consolidation-20260922/CityNetwork.json)
  passed on the home seed. These are two-process tests, not four-player stress qualification.
- [Network destruction](../benchmarks/asterion-consolidation-20260922/DestructionNetwork.json)
  passed local damage, staged collapse, Chaos presentation, authority and persistence.
  The fixture now loads three support regions under the incoming redundancy rule; one
  failed region retains its storeys. The test no longer expects a single facade charge
  to destroy a building whose remaining supports are still sound.
- [Packaged home walkthrough](../benchmarks/asterion-consolidation-20260922/PackagedHome.json)
  passed all 13 checks, six captures, directory pinning, city population, bounded traffic,
  surface/system map controls, departure, return and save/load in 64.1 seconds. This run
  preceded the final distant-silhouette sizing pass; the benchmark below uses that pass.
- [Planet-2 rendered excavation](../benchmarks/asterion-consolidation-20260922/ExcavationPlanet2.json)
  passed in 147.7 seconds: no terrain lid after commit, watertight seams, continuous collision,
  correct-planet refresh, vegetation removal, traversal, weapons, save/load and underground
  luminance. The earlier planet-0 rendered run also passed. Normal expedition save hashes
  were unchanged by the audits.

The visual result remains procedural prototype art. Distant towers are proxies; promoted
skyline interiors are traversable shells, while actual residents/jobs/shops belong to the
fifteen detailed settlements. Civilian transit has no collision, passengers or driving controls.

### Final standalone performance

[Measurements](../benchmarks/asterion-consolidation-20260922/Measurements.json) and
[benchmark gate](../benchmarks/asterion-consolidation-20260922/BenchmarkReport.json):
1920x1080, quality 2, 60 FPS cap, Ryzen 7800X3D / RX 7900 XT. No other build or Unreal test
ran during sampling. Each of five scenes settled for eight seconds and sampled for ten.
All four city scenes contained the full 88-vehicle stress population; orbit contained zero.

Mean wall frames were 16.667 ms in every scene (about 60 FPS); the worst frame was 17.264 ms.
Mean GPU busy times were 5.80 ms skyline, 3.62 ms street, 3.23 ms interior, 7.56 ms orbit and
3.34 ms park. Mean game-thread work ranged from 0.88 to 1.61 ms. End-of-scene resident memory
was 1,525–1,876 MiB, actor counts 195–231 and component counts 682–2,028. Actor counts include
the prewarmed bounded Chaos pool. This is a settled local benchmark, not a mid-range GPU,
destruction-under-load, rapid-flight streaming or four-player performance guarantee.

Inspected final captures: [skyline](../benchmarks/asterion-consolidation-20260922/Wilderness.png)
(the benchmark retains its original `Wilderness` scene identifier),
[park](../benchmarks/asterion-consolidation-20260922/BoulevardPark.png),
[directory](../benchmarks/asterion-consolidation-20260922/CityDirectory.png), and
[excavation](../benchmarks/asterion-consolidation-20260922/Crater.png).

## Apartment and transit redesign — 2026-09-22

Implemented: persistent tenancy slots with v2-to-v3 migration; eight apartments per floor with
four tenancies each; eighteen-floor Asterion residences fitted to the existing plot clearances;
shared hall/stair routes; supported dining/bunk furniture, kitchens and bathrooms; real venue
stock/money consumption and autonomous off-shift visits; household phone entries; original
concrete material; two-station 520 m underground metro with four player places and directory/map
wayfinding. See D-061/D-062 and `Art/Urban/PROVENANCE.md`.

Scope remains explicit: the 54,000 residents belong to fifteen service cities, not every skyline
window. Ambient hovercars remain separate from the player-carrying metro. There is no planet-wide
rail network, simulated citizen train demand, callable phone service, property-title market or
claim of finished photorealism. Public bathrooms/entertainment are building-level interactions.

### Apartment/transit validation

- Core CI: **277/277** invariants, purity, conservation, cross-process hashes and a replay of
  **604,000 ticks / 100 checkpoints** passed. Legacy v2 bytes retain cash and addresses after
  migration; unique tenancy, full-home rejection and idempotent venue spending are covered.
- Unreal `Riftbound.Voyager.Home.SpatialAddressAndMap` passed all city-index, apartment-size,
  address, stair-strip and preserved legacy role checks across the fifteen home-city sites.
- [Packaged city walkthrough](../benchmarks/asterion-apartments-20260922/PackagedCity.json)
  passed in 107.4 s, including actual doors, stairs, lobby circulation, citizen checks and
  furniture orientation/support. This is representative traversal, not every apartment door.
- [Packaged metro](../benchmarks/asterion-apartments-20260922/PackagedMetro.json) passed in
  137.9 s: physical stair descent, boarding, full 520 m ride, exit, no rescue teleport,
  protected player digging and omission of seed-derived tunnels from expedition deltas.
- [Four-player metro](../benchmarks/asterion-apartments-20260922/FourPlayerMetro.json) passed
  on one editor listen host plus three remote processes in 133.1 s. All four boarded through
  normal interaction requests and left at the other platform. This is functional network
  coverage, not four-player rendered performance qualification.
- [City-life network](../benchmarks/asterion-apartments-20260922/CityLifeNetwork.json) passed
  authority, money, stock, needs, UI and persistence checks. [Packaged home audit](../benchmarks/asterion-apartments-20260922/PackagedHome.json)
  passed departure/return, directory, city counts, map transitions and save/load in 49.8 s.
- Every isolated audit preserved both normal expedition save hashes. Builds and cooking passed.

Failures found and fixed during validation: the old center-room audit point intersected the new
apartments (it now uses the front lobby); rendered concrete initially lacked instancing support;
remote metro proxies accessed an unowned controller while carried (orientation now occurs only
at server boarding). The network fixture now preloads the station and bounds its headless clients
at 60 FPS after connection. Initial failures are not counted as successful evidence.

Reviewed captures: [apartment](../benchmarks/asterion-apartments-20260922/ApartmentEntrance.png),
[station](../benchmarks/asterion-apartments-20260922/StationEntrance.png),
[metro](../benchmarks/asterion-apartments-20260922/TrainInterior.png). These show the actual procedural
art level, including utilitarian shared flats and exposed excavated tunnel walls.


### Final apartment/metro package benchmark

[Measurements](../benchmarks/asterion-apartments-20260922/Measurements.json),
[gate](../benchmarks/asterion-apartments-20260922/BenchmarkReport.json) and
[skyline](../benchmarks/asterion-apartments-20260922/Wilderness.png): 1080p, quality 2,
60 FPS cap, 7800X3D/RX 7900 XT. The five scenes each settled eight seconds and sampled ten;
no other Unreal process or build ran during sampling. Each city scene had 88 ambient vehicles.
The final package emitted no missing-instancing material warning.

Mean wall frames were 16.667 ms in all five scenes. Worst frame was **22.293 ms** on the street,
so this is not a perfectly locked 60 FPS result. Mean GPU work was 3.19–7.39 ms; mean game-thread
work 1.04–2.07 ms. Resident memory was **2,114–3,178 MiB**, 199–235 actors and 698–3,089 components.
The additional full residence floors and near-station voxel tunnel cost memory and components
compared with the earlier 1,525–1,876 MiB city build. Per-floor interior streaming and more compact
tunnel representation remain useful optimization work; no budget was enlarged to hide this cost.
This settled local test does not qualify mid-range hardware, streaming under rapid flight,
destruction under load, or four-player frame rate. The four-player result above checks transit
functionality only. The original-art surface remains visibly procedural rather than photorealistic.


## 2026-09-22 – Excavation visibility, quick slots and twin lifts

D-063 fixes the separate scorch overlay that remained above an otherwise correctly excavated
hole. Such a mark is noncolliding, so earlier downward traces missed the visual defect. The
presenter now omits any planar scorch meeting excavation geometry, including saved marks when
the cell is rebuilt. Burn records and removed vegetation persist. Top-down render validation
is required in addition to collision checks.

Wilderness detail cells can now contain buried deposits 5–20 m below the original surface.
The server refuses collection through intact rock; the crystal only becomes visible after local
terrain presentation catches up. F scanning shows nearby buried ore, LMB excavates and E collects
an exposed deposit. The bottom bar provides 1–8 / wheel selection with real inventory quantities,
LMB supply use, and protection against invalid slots or phone/map input conflicts. Ammunition
use equips the sidearm and starts the established reload transaction. Existing surface deposits
remain. Harvest memory retains the existing bounded session semantics; this slice does not add
a permanent universe mineral archive.

Asterion's fifteen service districts occupy one compact capital region. Archive keys, existing
households and apartment numbers, credits, roles, jobs and phone contacts remain unchanged.
There is no destructive expedition reset. Up to 72 residents may be embodied in one district,
within the unchanged global 72-actor crowd limit. Most residents remain persistent simulation
records, and NPC promotion now preserves the initialized apartment position.

Detailed high-rise facades have two usable lift ports per floor. The existing settlement streamer
promotes at most four pairs; each pair uses instanced geometry and two independently controlled
cars. E calls/boards, the wheel selects, E departs and E exits. Four passengers fit in each car;
only the lead passenger selects the destination. The pure fixed-tick trajectory is interpolated
for smooth presentation. Idle geometry is not resubmitted every frame. Landing doors block empty
shafts. Surviving structural floors constrain service and trim damaged shaft geometry. Distant
skyline towers are still coarse fabric; this is not a claim of simulated apartments/elevators in
every visible tower, or NPC passenger scheduling.

Validation evidence for this slice is stored in
[asterion-ux-20260922](../benchmarks/asterion-ux-20260922/).

The final packaged render gates passed: excavation/hotbar/ore in **74.40 s**, both
elevators in **145.40 s**, and capital home/directory validation in **76.89 s**.
The four-player packaged lift gate passed in **62.68 s** using the normal boarding,
floor-selection and exit RPCs. The two-process breakage gate passed in **58.46 s**,
including remote scorch presentation, fallen-body presentation, save restoration and
malformed-record rejection. Normal expedition hashes were unchanged in all these runs.
Native `Riftbound.Voyager.Home.SpatialAddressAndMap` passed, as did **278/278** core
tests and deterministic replay (40 checkpoints / 524,000 ticks; quick CI **51.6 s**).
The final package completed with zero compiler/cook warnings or errors; existing
Chaos triangulation diagnostic displays remain outside this excavation-overlay fix.

The first lift network attempt exposed grouped `UPROPERTY` declarations that did not
reflect every field. Each replicated field now has its own annotation. Fixture startup
also now waits for the normal multiplayer join placement and caps all four headless
clients after connection. The passing evidence above comes from the corrected package.
An intermediate scorch-stamp experiment produced visible dots; the final implementation
omits intersecting planar overlays instead. Only the final clear-hole captures are retained
here. These tests establish the named behavior, not photorealistic art or production-wide
multiplayer/performance certification.

The final packaged city walkthrough passed in **94.81 s**, including doors, stairs,
furniture alignment/support/circulation, citizen navigation and danger reactions.
The isolated five-scene rendered benchmark used 1080p, quality 2, a 60 FPS cap and
88 ambient vehicles in each surface scene. Mean wall frames were **16.667–16.675 ms**;
the worst was **21.963 ms** on the street. This is approximately 60 FPS on the local
7800X3D/RX 7900 XT, with occasional longer frames, not a locked-60 guarantee.
Mean GPU work was **3.84–7.33 ms**, game-thread work **1.06–2.38 ms**, and resident
memory **2,506–3,723 MiB**. Actor counts were 199–272; components 698–7,052.
The compact district layout streams more city geometry simultaneously than the previous
spread-out capital (previous maximum 3,089 components / 3,178 MiB). This cost is recorded,
not concealed by a larger budget. City batching and floor-level interior LOD remain
optimization needs. These settled samples exclude traversal/loading hitches and do not
establish performance on mid-range hardware or with four rendered clients.
See [measurements](../benchmarks/asterion-ux-20260922/Measurements.json),
[benchmark gate](../benchmarks/asterion-ux-20260922/BenchmarkReport.json),
[street](../benchmarks/asterion-ux-20260922/CityExterior.png) and
[interior](../benchmarks/asterion-ux-20260922/Interior.png).
