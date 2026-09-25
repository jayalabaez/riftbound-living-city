# Asterion structural arcologies — D-069

This evidence accompanies the working-tree replacement of miniature service blocks with
900 larger addressed buildings across Asterion's connected metropolis. Landmark buildings
reach 256 ordinary 4.8 m floors (1,228.8 m). Physics, simulation and rendering remain bounded.

Verified functional results:

- `SimulationCI.txt`: 280 invariant tests, selfcheck, separate-process determinism and replay.
- `NativeTests.txt`: all three native home suites passed, including 900 building plans,
  widened-road clearance, high openings/supports, save migration and serialization bounds.
- `DestructionNetworkReport.json`: two-process destruction regression, including native Chaos
  motion, local openings, collapse, persistence and client agreement (75.88 s, NullRHI).
- `CityNetworkReport.json`: authoritative population/motion, identities, dialogue RPCs and
  danger replication across two Asterion districts (58.28 s, two processes, NullRHI).
- `LiftReport.json` / `LiftStreaming.txt`: both cars, floor 256, remote call, descent, exit and
  walking (263.03 s, rendered). Destination prefetch avoids intermediate-floor rebuilds.
- `HomeReport.json`: standalone home/map/flight/return/save checks and screenshots (76.91 s).
- `CityReport.json` / `StairRegression.txt`: complete seven-building walkthrough after the
  ground/stair streaming fixes, furniture/doors/rooms, stair round trip, citizens and reactions
  (180.50 s, Editor NullRHI).
- `PackagedArcologyReport.json`: final standalone rendered high-floor shot/collapse/save
  round trip, actual gallery crossing, and removal of an unsupported gallery (68.88 s).
- `Package.txt`: standalone build/cook success. The normal save hashes in audit receipts
  confirm that these tests did not modify the user's expedition.

Regressions found and repaired include high-shot fragment sampling on wide panels, a balcony
rail and cupboard across gallery entrances, repeated upper-room rebuilds during ground walking,
and invalidated stair movement bases during descent. The older city runner's 180-second total
deadline was too short for the wider rooms; per-route blockage deadlines remain unchanged.

Scope limits: the persistent population is 54,000, with a 240-character embodied cap. Existing
lower-floor household addresses remain; the new upper rooms are not all assigned residents.
Planetwide background towers are still exterior scenery, not structural buildings. Ordinary
upper-floor/flight promotion still rebuilds whole districts and can hitch. This is prototype
procedural art, not photorealism. Four-player rendering/bandwidth stress and mid-range hardware
performance are not established by these local two-process and single-rendered-player tests.

## Final isolated performance sample

`Measurements.json` / `BenchmarkReport.json` record the final standalone at 1920×1080,
High (tier 2), 100% render scale and a 60 FPS cap on this Ryzen 7800X3D / RX 7900 XT.
No other test game was running. Each of five scenes contributes 600 measured frames after
settling; the capital street receives 45 seconds for its crowd to fill.

Mean wall frames were 16.6665–16.6680 ms (about 60 FPS); the worst sampled frame was
21.69 ms in the park. Street/interior contained **240 embodied citizens**; surface scenes
had **88 ambient vehicles**. The street averaged 2.632 ms game thread, 3.325 ms render thread
and 4.950 ms GPU work, with 440 actors, 3,657 components, 1,187 draw calls at the final sample,
and 2,672 MiB resident memory. Across scenes, GPU mean work ranged 3.599–7.347 ms and process
memory 1,818–2,896 MiB. Compared with D-068's 144-character street sample, this supports a
larger bounded crowd without claiming that every citizen is on screen or every frame is 60 FPS.

Cold district/detail creation and ordinary flight window changes are outside these settled
samples. `StreamingTimings.txt` retains build timings; these costs still require incremental
streaming work. The screenshots are actual gameplay captures, not concept images.

## Expedition reset and source control

`ResetReceipt.json` confirms reset serial 2 and the normal save after launch, retaining
6,744 minerals and 23 discoveries. The 65,843,208-byte backup is
`Voyager-PreAsterionReset-20260925-065531.sav`, with the exact pre-reset SHA256
`F11218CCC2B958695FF3175E0701A2784B6F5FA22D14ED6D0DBFC9A7F4AE0E6C`.
The playable standalone was left running. The required local commit gate passed all 280
tests and determinism/replay checks without bypasses (`CommitGate.txt`). No GitHub push
was attempted; public publishing remains subject to the earlier approval-review rejection.
