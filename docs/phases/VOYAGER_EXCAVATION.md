# Voyager excavation A1: first crater, first tunnel

This is option A of D-048: local volumetric excavation. The owner chose it on 2026-09-14. The
design, its reasoning and a completeness review live in
[VOYAGER_EXCAVATION_A1_PLAN.md](../design/VOYAGER_EXCAVATION_A1_PLAN.md). This page tracks the
steps and holds their evidence.

A1 is one milestone with nine commit-sized steps. Each step builds, passes the quick CI gate,
passes the audits it names and is committed. Only S8 qualifies A1. Players cannot create an
excavation until S7, after every safety consumer is excavation-aware (S6).

| Step | Content | Status |
|---|---|---|
| S0 | Measure runtime mesh install, async cook, flips, show and dispose; instrument today's patches | Probe and instrumentation built; headless measured during an owner session (below); rendered, packaged and idle-machine runs pending |
| S1 | Pure core `lc` `world/Excavation.h`: capsules, cells, cut, chain, merge, pack, restore; landing `groundIntact` | Not started |
| S2 | Standalone face-consistent marching-cubes mesher and harness | Not started |
| S3 | Records subsystem, protection, schema-7 `VEX1` saves, dormant cell actors | Not started |
| S4 | Forced patch chains with async cooking and readiness | Not started |
| S5 | Voxel presenter, commit planner, wall seals, presented queries | Not started |
| S6 | Rescue, movement hold, debris, landing, police, drones, wildlife, vegetation, crystals, HUD, lighting, ocean, headlamp | Not started |
| S7 | Craters from blasts, the dig tool, charges on terrain | Not started |
| S8 | Full audit matrix, benchmark, Insights, D-049 | Not started |

## S0 — measure first

`Scripts/Test-VoyagerExcavation.ps1` runs `-VoyagerExcavationAudit` in its own save slot. The
audit installs `UProceduralMeshComponent`s on the real `AVoyagerWorld` actor, with the settings
voxel chunks will use:

- `BlockAll` / `WorldStatic` with every response set to Ignore;
- asynchronous complex-as-simple cooking;
- no overlap events, no navigation, hidden.

The meshes are 2k–16k triangle heightfields, a 4k triangle tunnel bore, and a burst of eight 4k
triangle components in one frame. Each case runs 20 samples; the burst runs 6 bursts of 8
components. Measured for each:

- install time;
- cook latency, with a readiness predicate that requires a new body setup, created trimesh
  geometry and a valid body;
- the cook-finish frame's wall time;
- a flip to Block, with and without overlap events;
- the frame that builds the scene proxy after showing;
- disposal.

Frame times are wall time between post-actor ticks, so engine work deferred past any timer is
counted. `AVoyagerWorld` also logs its existing patch costs once a second as
`VOYAGER TERRAIN COST`: install (including today's synchronous cook), visibility passes and
toggles.

### Preliminary headless result (editor, NullRHI, 60 FPS cap), 2026-09-14

**Not qualified.** The owner was playing a packaged session on the same machine. The run's only
failed check was the normal-save guard, which that session tripped. Treat these figures as
indicative until an idle rerun.

| Case | Triangles | Install p95 / max ms | Cook | Cook-finish frame p95 | Flip p95 ms (overlap off / on) | Dispose p95 ms | CPU section / collision bytes |
|---|---|---|---|---|---|---|---|
| grid_2k | 2,048 | 0.49 / 0.80 | 1 frame | 17.1 ms | 0.025 / 0.009 | 0.35 | 190,104 / 100,309 |
| grid_4k | 4,050 | 0.52 / 0.58 | 1 frame | 17.4 ms | 0.021 / 0.008 | 0.18 | 370,232 / 196,749 |
| grid_8k | 8,192 | 0.64 / 0.65 | 1 frame | 17.4 ms | 0.017 / 0.007 | 0.18 | 740,504 / 396,437 |
| grid_16k | 16,200 | 1.05 / 1.06 | 1 frame | 17.1 ms | 0.018 / 0.006 | 0.16 | 1,453,112 / 781,941 |
| tube_4k | 4,032 | 0.54 / 1.09 | 1 frame | 17.3 ms | 0.017 / 0.007 | 0.18 | 359,680 / 195,077 |
| burst8_4k | 8 × 4,050 | 0.39 / 0.48 each | 1 frame | 17.3 ms | 0.015 / 0.005 | 0.14 | per component as grid_4k |

The "overlap on" flip ran second, on a component already flipped once, 5 km above the explorer
with nothing to overlap. It therefore does not show what an overlap query costs near other
geometry, and chunks keep overlap events off regardless.

At a 60 FPS cap, idle frames are about 16.7 ms. No cook-finish frame exceeded 17.5 ms, even
with eight 4k-triangle cooks finishing together, so cook completion showed no measurable spike
at these sizes. The headless run cannot measure scene-proxy cost; the rendered rerun will.

For comparison, the arrival build installed 350 patches in 358 ms of synchronous work. The
largest single install, including its synchronous cook, took 2.69 ms (19,968 triangles), and
one visibility pass took 2.16 ms for 270 toggles.

Constants derived from S0 — `InstallBudgetMs`, `MaxInFlightCooks`, `CommitMaxFlips`,
`PreShowTriangleBudget`, `MaxComponentTriangles` and the chunk memory caps — are fixed only
after the rendered and packaged idle reruns.
