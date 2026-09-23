# Excavation and capital usability validation — 2026-09-22

Evidence from the packaged UE 5.8.2 game on this workstation. Reports record isolated
automation save slots and matching normal-expedition hashes before/after the runs.

- `UXReport.json`: generated buried ore, invalid-slot rejection, phone input precedence,
  food consumption, ammunition reload, excavation exposure, one-time collection and
  restored scorch presentation. `ExcavationFromAbove.png` is the outside/top-down
  view that reproduced the reported black sheet; `RestoredExcavationFromAbove.png`
  checks burn-record restoration. `ExposedCrystalAndHotbar.png` precedes collection.
- `LiftReport.json`: both cars called, boarded, ridden to the eighteenth floor and
  back, then exited in the rendered packaged game.
- `LiftNetworkReport.json`: one host plus three clients board the same car through
  the normal character RPCs, reach floor eighteen and exit.
- `HomeReport.json`: capital home, map, household and directory regression gate.
- `CoreValidation.json`: engine-independent CI, deterministic replay and unit tests.
- `BreakageNetworkReport.json`: authority, remote destruction presentation and save restoration.
- `CityReport.json`: capital entrances, stairs, furniture and citizen reactions.
- `Measurements.json` / `BenchmarkReport.json`: five isolated rendered scenes at 1080p,
  quality 2 and a 60 FPS cap; 88 ambient cars/ships per surface scene. Approximately
  60 FPS average, worst sampled frame 21.963 ms, resident memory 2,506–3,723 MiB.
  This local high-end-machine result does not qualify mid-range hardware or streaming hitches.

The editor automation test `Riftbound.Voyager.Home.SpatialAddressAndMap` also passed
on 2026-09-23 00:39:24 UTC, including the fifteen relocated capital districts and
legacy planet seeds. Full local log: `Saved/UX-Spatial.log`.

Limits: these are bounded regression fixtures, not a claim that all skyline towers
have detailed interiors or that thousands of residents are simultaneously rendered.
Ore harvest memory retains the existing bounded, current-system session cache.
