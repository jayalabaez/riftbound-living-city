# Voyager flight performance - 19 December 2026

## What caused the pause

On the previous build, leaving a settlement crossed several streaming thresholds in quick succession. Static furniture and building collision were released together. On descent the game could synchronously recreate the remaining Chaos bodies while it also built interiors. On Asterion a 383.66 ms descent frame near 300 m coincided with that work. On the second world the worst frame was 505.61 ms near 962 m. Neither spike occurred at the 60 km atmosphere boundary.

The new streamer retains one loaded district under a vertical departure. A lateral departure releases bodies in smaller groups. A descending ship over an unfamiliar city requests collision and detail at different heights before it reaches the safety radius. The nearby player safety path still finishes required collision immediately, so a teleport into an unloaded interior can still hitch. See [D-073](../../../DECISIONS.md#d-073---stream-collision-by-flight-path-2026-12-19).

## Original regression

The original scene benchmark moves a character directly from indoors to 90 km and then to a park. The maximum frame during the orbit settling window fell from **307.68 to 24.01 ms**. Frames over 50 ms fell from two to zero. The park transition went from **44.18 to 35.18 ms**. An intermediate implementation had a 105.51 ms park frame, fixed by keeping furniture while the parent district still requires collision. The test now checks both transitions.

Process resident memory in orbit rose from 1,568 to 1,693 MiB. The streamer retained 60 buildings while the vehicle and citizen counts were zero. Draw calls on the final orbital frame were 211 before and 213 after. All five settled samples were 600 frames over ten seconds. [Scene measurements](scenes.json) include the remaining metrics. The fixture named Wilderness on Asterion is an elevated view 750 m above the city. The separate home audit checks the actual wilderness unload.

## Flight measurements

| Route | Worst ascent frame | Worst descent frame |
|---|---:|---:|
| Asterion Prime, 88 vehicles at the surface | 182.84 to 21.04 ms | 383.66 to 21.79 ms |
| Seed 42, planet 4 | 209.33 to 24.23 ms | 505.61 to 23.78 ms |
| Seed 42, planet 4 to planet 0 | 28.12 ms | 32.92 ms |

No frame exceeded 50 ms in the 9,029 final flight samples. Cruise peaked at 23.69 ms. The longest frame within 5 km of the atmosphere boundary was 18.94 ms. The 32.92 ms frame occurred during furnishing on approach at 19.6 km. The full home, destruction and two-player city audits passed, including the wilderness unload and save checks.

[Flight results](flight.csv) include mean frame rate, 95th percentile and maximum frame time, peak altitude and the worst frame within 5 km of the 60 km boundary. Each row represents one leg. `over50` counts wall intervals longer than 50 ms. The baseline used the flight recorder and diagnostic timers with the previous streaming logic at af7370a. The transfer has no baseline.

The ship uses normal boosted lift from the central plaza up to 90 km and reverses thrust down to within four metres of the analytic ground. The optional transfer uses the ship's cruise route between worlds. The final four seconds hover near the ground. No screenshot, scene teleport or resource inventory runs during the timed flight. CSV intervals are measured between world post-actor ticks, including frame pacing. The raw files also include engine thread timings, which can lag the corresponding wall interval by a frame.

## Reproduction

Packaged Windows Development, UE 5.8.2, D3D12, Ryzen 7 7800X3D, Radeon RX 7900 XT, 1920 x 1080, High, 60 FPS cap. Run the tests separately. They use isolated saves, disable sound and local AI, check normal save hashes, and write reports to Saved/VoyagerProduction. These are single-machine samples of scripted vertical flight and one transfer. They do not cover all approach angles, network flight or every hardware tier.

```powershell
./Scripts/Test-VoyagerProduction.ps1 -Packaged -Benchmark -HomeBase -TrafficStress -Quality 2 -TimeoutSeconds 300
./Scripts/Test-VoyagerProduction.ps1 -Packaged -FlightProfile -HomeBase -TrafficStress -Quality 2 -TimeoutSeconds 300
./Scripts/Test-VoyagerProduction.ps1 -Packaged -FlightProfile -Seeds 42 -Quality 2 -TimeoutSeconds 300
./Scripts/Test-VoyagerProduction.ps1 -Packaged -Transfer -Seeds 42 -Quality 2 -TimeoutSeconds 300
```

Each flight must complete every leg and pass the altitude and frame-time checks. The default maximum is 50 ms. The raw Flight.csv phase values are 1 for ascent, 5 for cruise, 2 for descent and 3 for hover.
