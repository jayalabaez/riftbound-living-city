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
generate from canonical face/cell addresses, including seams. Six arrangements create
setbacks, cylinders, paired spires, stepped towers, dome complexes and pointed roofs.
Close towers have query/physics collision in the same radial world frame. Ship obstruction
sweeps include them through a 600-metre height band.

One additional presenter retains at most **24 close + 24 coarse cells**, four instanced
components per cell and two cell installations per update. Far districts use masked
horizon geometry and the terrain shader. They do not spawn individual building actors.
The total streaming allowance is bounded across up to four player views.

**Asterion Capital**, **Meridian Port** and **Helix Commons** retain the existing detailed
settlement interiors, jobs, shops, homes, citizens, destruction and persistence. Exterior
towers reserve these clearances. Vegetation, wildlife and mineral scatter are excluded
from the engineered urban world. CityLife retains its existing ownership and population
budget; there is no new population manager or Actor-per-citizen scheme.

The surrounding skyline is exterior city fabric, **not billions of enterable or fully
simulated buildings**. It has no individual interiors, support-damage records, resident
accounts or traffic. Those functions exist in the detailed settlements. Coarse skyline
shapes approximate groups of blocks rather than every individual close tower; transitions
still need refinement. Existing procedural art is not being labelled photorealistic.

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
