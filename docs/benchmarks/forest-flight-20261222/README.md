# Voyager forest flight on RX 7900 XT

Windows Development build, UE 5.8.2, DirectX 12, Adrenalin 26.12.1
(32.0.32031.5009). High preset, 100% rendering scale, dynamic resolution
and VSync off. Tests run in a window. [Results by leg](results.csv) include
frame counts, seconds, percentiles, slow frames and GPU sample counts.

| Setting on seed 700001 | Low pass FPS | Approach FPS | Touchdown FPS | Low pass 1% low | Worst interval across all legs |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1080p before, explicit 90 cap | 86.80 | 86.73 | 86.81 | 56.25 | 19.61 ms |
| 1080p after, game pacing | 86.83 | 86.81 | 86.85 | 73.38 | 14.93 ms |
| 1080p before, uncapped | 132.14 | 138.87 | 263.92 | 61.98 | 23.01 ms |
| 1080p after, uncapped | 130.46 | 136.77 | 239.72 | 80.58 | 13.72 ms |
| 5120×1440 before sky lookup, game pacing | 54.60 | 57.82 | 86.54 | 40.55 | 26.34 ms |
| 5120×1440 after, game pacing, run 1 | 61.13 | 64.65 | 86.67 | 43.11 | 23.99 ms |
| 5120×1440 after, game pacing, run 2 | 59.50 | 65.43 | 86.75 | 31.68 | 34.52 ms |

The 1080p comparison starts at `724bd61` with flight instrumentation.
The older game overwrote the project limit, so the paced baseline requests
90 explicitly. The new paced runs verify the game applied its own limit.
At 1080p on this route the number of intervals over 16.67 ms fell from 29
to zero with pacing and from eight to zero uncapped. Uncapped averages
fell slightly in flight and more on foot. Serial work can cost throughput.
The ultrawide comparison isolates the sky lookup after the queue and
streaming changes. One repeated pass had a 34.52 ms outlier. Neither
ultrawide run maintained 60 FPS for every frame.

## Reproduce

After packaging, run the following from the project directory in PowerShell.

```powershell
./Scripts/Test-VoyagerForestFlight.ps1 -GamePacing -RequireSerialCompute
./Scripts/Test-VoyagerForestFlight.ps1 -RequireSerialCompute
./Scripts/Test-VoyagerForestFlight.ps1 -GamePacing -Seed 42 -RequireSerialCompute
./Scripts/Test-VoyagerForestFlight.ps1 -GamePacing -Width 5120 -Height 1440 -RequireSerialCompute
```

The pilot warms up for ten seconds and flies about 654 m at roughly
49 m above the ground. Approach includes braking and descending over the
clearing. Touchdown starts at the landing interaction and includes four
seconds on foot. Passing requires a live grounded explorer, the ship
parked, nearby foliage collision, retirement of distant batches and
unchanged expedition files. Seed 42 uses another garden planet. Launch
`-Editor` for the separate UnrealEditor game path.

FPS is the count of world tick intervals divided by elapsed wall time.
The 1% low uses the mean duration of the slowest 1% of intervals rounded
up to whole frames. These are in-engine samples, not monitor presentation
times. GPU counters arrive asynchronously and are grouped by receipt leg.
The runner keeps the game log and per-frame data under
`Saved/VoyagerForestFlight`. Collect runs one at a time.

These short runs verify that both compute settings took effect with no
reported GPU timeout during the measured flights. The pre-change build
also ran after a reboot. That prevents attributing recovery to one game
change or ruling out future driver resets. See [D-095](../../../DECISIONS.md)
for the exact scope and overrides.

## Additional checks

The packaged safety audit passed seeds 1, 42 and 9001. The excavation,
breakage, wilderness, ascent and rendered nature checks also passed. Fixed
camera comparisons covered the forest floor, 15 km and 65 km. The repeated
survey counted 19,200 grass instances in the meadow, 10,650 trees at 320 m
and 869 distant trees in the high view frustum beyond 650 m in both builds.

The runner uses its own buffered timing samples. Separate development runs
using UE's optional `-csvCaptureFrames` finished the route and wrote data
but exited with 777003 during teardown, including with GPU stats disabled.
Adding `-csvNoProcessingThread` to the diagnostic capture produced a clean
exit on this machine. That option moves work into the frame. Exclude such
profiling runs from timing comparisons. Neither normal play nor the test
runner needs Unreal's CSV capture.
