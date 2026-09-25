# Asterion metropolis evidence — 2026-09-25

This directory records D-068's connected capital, skyline, crowd and selective reset work.

- `Measurements.json` and `BenchmarkReport.json`: isolated final packaged 1080p/high five-scene
  benchmark, with the real minimap and 88 ambient vehicles in surface scenes. Street/interior
  contain 144 embodied citizens. Mean wall frame is about 16.67 ms; worst sample 22.52 ms.
- `InitialMeasurements.json`: the first run exposed a 1.66-second streaming frame. Lowering
  Asterion's interior-detail radius from 1.8 km to 600 m cuts unnecessary furnished districts.
  Individual cold detail builds still cost roughly 0.7 seconds; settled samples exclude this.
- `HomeReport.json`, `HomeCitySkyline.png`, `HomeSurfaceMap.png`, `HomeBoulevardPark.png`:
  final rendered home gate, including directory, maps, collision, departure, return and save.
- `NetworkReport.json`: two real processes, listen host and remote client, verifying city
  population/motion, interaction RPCs and danger reactions. NullRHI; no rendering performance claim.
- `NativeTests.txt`: native spatial, connected-layout, tower-floor and selective-reset/save tests.
- `CityReport.json`: final rendered walkthrough, 119.83 seconds, including furniture, doors,
  stairs, rooms and NPC routines. Earlier door-close fixture assumptions are documented in the phase notes.
- `Metropolis-TowerTests.txt`: 72,453,708 invariant checks, zero failures, using the exact header.
- `Metropolis-TowerBudget.txt`: fine-instance upper-bound estimate and current coarse clusters.
- `ResetReceipt.json`: original-backup hash match and subsequently confirmed normal expedition save.
- `CommitGate.txt`: local hook blocked by Windows Smart App Control refusing the core test binary.
  Purity and compilation passed; core runtime checks did not run. Changes remain staged, uncommitted.

Screenshots are actual game output. The skyline remains prototype art. The giant towers do
not yet have persistent household/economy integration; residents' real homes remain in the
service-building model. Performance measurements are from the local 7800X3D/RX 7900 XT and
do not establish mid-range or four-rendered-player performance. Normal saves were preserved
by the automated gates. The user's separately requested reset is an explicit backed-up action.
