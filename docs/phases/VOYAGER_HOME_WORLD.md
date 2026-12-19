# Asterion Prime — city home world and contextual navigation

An additive, original destination in reserved system **700001**, planet **0**. Existing
saved systems keep their seeds, terrain and progression. New expeditions start at
Asterion; `Play Voyager Home.cmd` visits it while preserving cargo and archives. In space,
**Home** uses the existing shared interstellar jump to return, or cruises to Asterion if
already in its system. Surface-to-space flight remains continuous.

## Controls

- **M** opens/closes navigation; a small map remains visible during ordinary play.
- The local map projects real streets, detailed building footprints, entrances, the capital plaza, player heading and owned ship into the
  player's radial tangent frame. **+/-** or the mouse wheel changes scale.
- Above 60 km it becomes a perspective 3D map of actual planetary positions and radii.
  **Arrows** rotate, **+/-** zooms, **[ / ]** selects, **Enter** requests cruise.
- On descent the local map returns below 55 km to avoid boundary flicker. Gravity does
  not physically become zero at either threshold; these are navigation flight bands.
- Opening releases held tools/thrust and gates pawn input. Closing restores it. The
  world continues simulating; phone/menu/map state is mutually exclusive.

## Current representation (D-070, 2026-12-15)

Asterion has one urban region and a natural exterior. The fifteen districts share a
5 km landing plain. Terrain transitions to the planet's seeded relief over the next
5.2 km. The road and park network loads within 6 km and leaves beyond 6.7 km.
A district enters at 950 m and leaves at 1,150 m, using distance to its centre.
Collision streams in from 590 m, with a synchronous safety margin at 440 m.
Details load at 395 m. They leave at 490 m except for a short ascent over the nearest
district, where existing details can stay until 825 m.
Apartment walls and furniture are created for nearby floors on foot and retained
until detail unload. City addresses and the save format are unchanged.

Run `Scripts/Test-VoyagerHome.ps1 -Packaged -Render` for both the capital and an
outlying location about 20 km away. The latter must unload buildings and roads,
and stream vegetation. The following development history describes older builds.
The planet-wide tower presenter and its walkable shells are retired.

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

## D-068 — Irregular capital metropolis and explicit reset — 2026-09-25

The fifteen service districts now form one asymmetric capital region, with centre extents
5.84 km east/west and 3.68 km north/south. Eighteen curved road connections join their existing
road ends; the shared plan controls meshes, skyline exclusions and the surface map. Existing
parks and the capital metro remain. This is a connected metropolitan road layout; service
districts retain separate economic archives and internal street grids, and NPC/vehicle routes
do not yet commute along the new inter-district links.

The shared skyline plan permits up to 300 storeys with six shapes, setbacks and crowns. A
20,000-seed sweep reached 299 storeys; p10/p50/p90 are 14/49/223. Nearby tower interiors still
stream a nine-floor window, now selected using true floor elevations and horizontal distance
so upper floors do not disappear merely because the player climbed. Distant aircraft lanes
clear the new tallest towers. Service residential buildings remain 18 floors with existing
apartments, households, stairs and two lifts; the giant skyline towers still need household,
economy and full circulation integration before they can be called populated skyscrapers.

The global embodied population is 144, shared across players and districts. Visual tiers are
48 full-rate skeletons with shadows, 48 at 15 Hz and the remainder at about 7 Hz. Local peers
rank presentation; the server owns identity, movement and simulation. The underlying 54,000
residents remain persistent simulation records. This does not put all residents on-screen.

The first benchmark found a 1,662.7 ms park streaming frame. Full interior dressing was being
created for several districts up to 1.8 km away. Asterion now brings detailed interiors/props in
at 600 m and retains them to 900 m; exterior cores remain visible. Explicit detail build timings
identify a remaining cold-load cost (about 715 ms for the first capital district). This reduces
unnecessary distant component construction but does not constitute hitch-free streaming or a
complete incremental interior builder.

The opt-in reset first preserves original save bytes in `Voyager-PreAsterionReset-<UTC>.sav`.
Only after that succeeds does it clear Asterion city archives and damage, reset active residency
bindings and return the expedition home. Cargo, items, upgrades, discoveries, other-system
cities and other-world damage remain. Ordinary launches never reset. Regression coverage
checks this selective behavior and the reset marker's save round-trip.

Host-compiler tower checks use the exact production header, staged beside the shim; the old
direct include-path instructions resolved the real Unreal header and have been replaced by
`Scripts/TowerPlanHarness/Run.ps1`. The sweep passed **72,453,708 checks** with no failures.
Native `Riftbound.Voyager.Home` passed both the spatial and metropolis/reset tests. The latter
also checks all district graph connections, occupied-plot clearance, all six tower shapes and
upper-floor streaming boundaries.

The isolated final five-scene benchmark used 1080p, quality 2, a 60 FPS cap and 88 ambient
vehicles in surface scenes. Street/interior samples contained all **144** active citizens.
Mean wall frames were **16.666–16.669 ms**, with a worst measured frame of **22.522 ms** in
the park. Mean GPU work was **3.946–7.392 ms**, mean game-thread work **1.145–2.804 ms**,
resident memory **2,358–2,834 MiB**, and component counts **698–3,678**. Street memory
fell from 3,242 to 2,598 MiB and components from 7,605 to 3,678 compared with the first
run of this change, without lowering the crowd count. This establishes settled performance
on the local Ryzen 7800X3D/RX 7900 XT only. The recorded cold detail build cost above remains
outside the settled sampling window; mid-range and four-rendered-player performance are unproven.

Evidence: [measurements](../benchmarks/asterion-metropolis-20260925/Measurements.json),
[initial measurements](../benchmarks/asterion-metropolis-20260925/InitialMeasurements.json),
and [benchmark gate](../benchmarks/asterion-metropolis-20260925/BenchmarkReport.json).

Final packaged home validation passed in **59.61 s** with fresh map/skyline/park captures;
the real two-process city network gate passed in **41.21 s**, verifying authority, replicated
population, motion, dialogue and danger reactions in two Asterion districts. This is a NullRHI
network correctness test, not multiplayer rendering performance. Both preserved normal saves.

The final rendered packaged city walkthrough passed in **119.83 s**, covering doors, stairs,
furniture placement, rooms, the remote district and NPC routines/reactions. An intermediate
run found that its door-close assertion assumed the player was the only pedestrian. The test
now allows the real hold timer to expire and accepts an open door only when a living citizen
is inside its actual trigger volume; an unoccupied open door still fails. The final run observed
all six departure doors closing. No gameplay door behavior was changed to satisfy the fixture.
Editor/Game packaging succeeded without compiler/cook warnings or errors. Existing Chaos bad-
triangle diagnostic displays and occasional excavation timing warnings remain recorded in logs;
this is not a claim that the entire prototype has no runtime diagnostics.

The requested reset was applied to the running expedition, with a verified byte-identical
68,281,905-byte backup (`Voyager-PreAsterionReset-20260925-053257.sav`). The subsequent normal
save was confirmed at 05:38:52 UTC, retaining 6,744 minerals and 23 discoveries. See the reset
receipt in the evidence directory. The playable game was left running for the user.

The local commit gate passed architecture purity and compiled both simulation executables,
but Windows Smart App Control refused to execute `livingcity_tests.exe`. The invariant suite,
selfcheck, cross-process determinism and replay were therefore **not verified by this gate**.
The hook rejected the commit; changes remain staged. No bypass, security-setting change or
GitHub publication was attempted. `CommitGate.txt` retains the exact result. Native Unreal
tests, the host tower harness and the packaged validations above are separate passing checks.

## D-069 — Structural arcology city

The existing service buildings, not a new game mode, have been rebuilt at skyline scale.
Their plots and street rights of way are 2.5 times wider, within a larger asymmetric connected
metropolis. Workshops/markets form 24–48-floor podiums; taller roles vary up to 224 floors,
with one 256-floor landmark per district. Real floor height stays 4.8 m (1,228.8 m landmark).
Four segmented curved ribs and terrace bands add exterior shape without detaching geometry
from structural damage. Selected paired buildings have covered galleries at floors 3, 17
and 33, with actual side-wall entrances and support-dependent collision removal.

Two elevators use bounded deterministic express travel in tall towers. Shift+wheel selects
ten floors at a time. Floor detail uses up to four nearby player windows; passengers prepare
their destination window once while travelling in the closed cabin. Distant structural floors
use coarse envelopes with an original antialiased façade material. Near walls retain the
original generated concrete and physical window geometry. The 240-character presentation
cap is not the population: 54,000 persistent residents remain, with existing lower-floor
homes, jobs, accounts and needs. Upper-floor household assignment is still incomplete.

Structural rules now support 256 floors, 32-bit vertical breach positions and schema-9
versioned migration. Old 72-word support arrays and four-word breaches remain readable.
Ten bounded shards per district prevent enlarged records exceeding the replication limit.
The existing cosmetic Chaos pool stays bounded at 160 bodies. A real high-floor trace test
exposed a wide-panel fragment-grid bug: small shots fell between all four sampled cell centres.
Cells containing the impact are now removed, preserving an actual opening at large scales.

The first full-height lift run timed out: repeated district rebuilds while passing floors
caused severe stalls. Destination prefetch removes those intermediate rebuilds. Ordinary
floor-window changes still rebuild the district; the measured 140–260 ms detail construction
cost excludes some registration/render work and remains an explicit performance limitation.
The first gallery walk also found a balcony railing crossing its doorway; portal rails now
split around the walkable entrance. These are real collision tests, not camera teleports.

The pure simulation gate passed **280/280 tests**, selfcheck, 20,000-tick separate-process
determinism and 40 replay checkpoints over 524,000 ticks. All three native home regressions
passed, including 900 addressed building plans, high breaches, upper support collapse,
four-player floor windows, migration, wire bounds and widened-road plot clearance. The
two-process legacy-world destruction regression passed in 75.88 s with real Chaos motion,
local wall/glass openings, structural collapse, save/load and replication. This gate passed
normally; no Smart App Control or hook bypass was used.

Detailed final runtime and profiling receipts accompany
`docs/benchmarks/asterion-arcology-20260925/`. The planetwide decorative fabric remains outside
the structural-building conversion. This slice is not a claim of photorealism, full-city
fracture physics, every upper room being inhabited, or verified mid-range performance.

The final editor arcology walkthrough passed in **68.82 s**: a real shot at 960 m opens
collision, three failed supports collapse floor 201 upward, save/load retains it, the player
walks through a gallery into the neighboring building, and destroying its support removes
the bridge deck. A second obstruction found during that walk was the old side-wall storage
assembly; it now moves clear of gallery entrances. Both express elevator cars passed actual
boarding, top-floor arrival, remote calling, descent, exit and walking in **263.03 s**. Only
two detail rebuilds occurred during the three long journeys, at destination changes, rather
than continual rebuilding during ascent/descent. The two-process city test passed in
**58.28 s**, including identities, crowd limits, replicated movement, dialogue RPCs and alarm
authority. Its old 350 m pose bound was replaced by the real street-grid corner radius,
because Asterion's widened districts legitimately extend beyond the old fixture.

The first packaged seven-building walkthrough exceeded its old 180-second runner deadline
after completing four building cases. The expanded corridors take longer to traverse; its
per-door/per-route obstruction deadlines remain unchanged, while the whole-run budget is now
configurable (420 seconds by default). That run also exposed unnecessary ground-level window
changes: walking past neighboring buildings was requesting upstairs detail. Floors zero/one
are always detailed, so upper windows now begin only when the observer climbs above the first
floor datum. An occupied ground-floor building still retains furniture even at a district edge.
This fixes repeated street-level rebuilds rather than increasing gameplay CPU/GPU budgets.

The full stair round trip then exposed movement-base invalidation during an upper-window
refresh: descending could put the character under its rebuilt ramp. Stair ramps and their
half-storey landings now carry a district tag; the streamer defers replacement until all
players using those stair bases reach a full-floor landing. A focused case-4 replay verified
climbing, descent and grounded exterior exit. `-VoyagerCityAuditCase=4` reproduces that case
through the existing opt-in audit path; ordinary gameplay never reads it.

The complete seven-building re-test passed in **180.50 s** after that fix, including stair
ascent/descent/exterior exit, all doors, room/furniture validation, citizen routines and danger
reactions. The final standalone rendered arcology test passed in **68.88 s**, including the
960 m wall opening, floor-201 collapse, save round-trip, gallery walk and support loss. The
standalone build/cook succeeded. These audits preserved both normal expedition save hashes.

The final isolated standalone benchmark recorded five 600-frame samples at 1080p High,
100% render scale and a 60 FPS cap. Mean wall frames were 16.6665–16.6680 ms; worst sampled
frame 21.69 ms. Street/interior contained **240 active citizens**, with **88 vehicles** in
surface scenes. Street mean game/render/GPU work was **2.632/3.325/4.950 ms**, resident memory
2,672 MiB, 440 actors and 3,657 components. Scene memory ranged 1,818–2,896 MiB. These are
settled local 7800X3D/7900 XT measurements, not a guarantee for streaming transitions or
mid-range machines. See the D-069 evidence directory for screenshots and full measurements.

The requested Asterion reset was applied and automatically saved at 06:55:46 UTC, retaining
6,744 minerals and 23 discoveries. Reset serial 2 has a verified byte-identical 65,843,208-byte
backup, `Voyager-PreAsterionReset-20260925-065531.sav`. The standalone was left running.
The local required commit gate passed all 280 tests, selfcheck, determinism and replay without
security or hook bypasses. D-068's recorded earlier blocked gate is historical and is superseded
by this passing gate. No GitHub publication retry was made.

## D-072 � Street life in the compact capital (2026-12-19)

The current limit is 72 embodied citizens shared across active districts.
The older arcology measurements above describe an earlier build. Asterion
remains a compact capital with wilderness outside it. Other systems also
stream local ambient vehicles when you approach a settlement.

Four plaza stops branch from existing sidewalks. The server sets the route
and varies cadence, turn speed and pauses. The renderer offsets animation
phases. Citizens already on a public break can start at a counter. Preserve
the original deferred spawn transform when finishing a citizen. Reapplying
the adjusted pose offset previously put stationary interaction capsules
away from the location chosen by navigation.

### Reproduction

- Run `Scripts/Test-VoyagerHome.ps1 -Packaged -Render` for seed 700001.
  Check `MarketWalk.png` and the `VOYAGER HOME STREET` line. The fixture
  measures actual resident locations near a counter, outdoor goals and
  distinct walking speed bands. It also requires the fleet to unload in
  wilderness and verifies return travel and the save round trip.
- Run `Scripts/Test-VoyagerCity.ps1 -Packaged -Seed 42` for the off-world
  traffic check, door crossings and resident behavior. The stock fleet has
  40 hovercars and 12 aircraft. Check replication separately with
  `Scripts/Test-VoyagerCityNetwork.ps1 -Packaged`.
- Run `Scripts/Test-VoyagerProduction.ps1 -Packaged -Benchmark -HomeBase -TrafficStress -Quality 2`
  for a 1080p 60 FPS capped sample with 64 cars and 24 ships. This verifies
  presentation load. The vehicles follow fixed lanes and have no collision,
  passenger simulation, or impact on city accounts. Outdoor counters do not
  transact. The signed indoor stores still handle commerce.
