# Voyager wormhole frame times

## Results

The two original 1080p solo arrivals peaked at 75.86 and 76.83 ms with
screenshots disabled. Those frames fell to 21.47 and 20.64 ms. The original
two-player host had a longer 218.29 ms frame while retiring a passenger's
city. The same headless test now peaks at 20.81 ms across both arrivals.

| Test | Worst transit, jumps 1 / 2 (ms) | Worst arrival, jumps 1 / 2 (ms) | Arrival p95, jumps 1 / 2 (ms) | Arrival FPS, jumps 1 / 2 |
|---|---:|---:|---:|---:|
| Solo before | 19.13 / 17.49 | 75.86 / 76.83 | 19.47 / 19.56 | 56.31 / 56.20 |
| Solo after | 19.18 / 18.44 | 21.47 / 20.64 | 19.23 / 19.33 | 58.93 / 58.91 |
| Headless network before | 18.23 / 17.28 | 218.29 / 74.70 | 18.98 / 19.20 | 53.94 / 59.18 |
| Headless network after | 25.69 / 18.46 | 20.37 / 20.81 | 18.82 / 19.09 | 60.00 / 60.00 |
| Rendered network host after | 27.16 / 18.51 | 22.52 / 21.03 | 19.46 / 20.12 | 58.76 / 58.76 |
| Solo from Asterion orbit after | 19.16 / 18.42 | 23.72 / 21.31 | 19.19 / 19.20 | 58.93 / 58.91 |

[Frame samples](frames.csv) cover all measured frames in these windows.
The first arrival sample includes the handoff. A window includes the next
three seconds in orbit. The separate full approach from Asterion
covered 18,209 km in 41.98 seconds before guided entry. Recording takes place after actor ticks using wall
time, including frame pacing and waits. Percentiles use nearest rank.
The first crossing uses autopilot. The second uses simulated boost input
from just outside the next mouth. The test positions the ship for that
second approach. These figures exclude startup and the cruise to the mouth.

## What changed

On f6d9e86 with the timing probe added, the game spent about 58 ms
rebuilding the orbital scene and the next rendered frame took another
59 ms. The first optimization moved the uploads into the existing transit
and reused the sky and ocean geometry. One more 34 ms frame appeared as
terrain detail loaded. The final version streams orbital siblings in groups
before subdividing further. Near-surface observers keep the original
collision priority. The resulting solo scene switch took 3.19 and 3.18 ms
inside the terrain actor, including 0.04 ms for the sky on both jumps.

The network fixture leaves a second player in a furnished city until
transit. Ground collision now retires over multiple frames before arrival.
Both processes observed both new seeds. The tests checked ship condition,
cargo, orbital altitude, weather placement, ocean assignment and archive
restoration. Normal expedition save hashes were unchanged.

## Reproduction and limits

Packaged Win64 Development build, Unreal 5.8.2, Ryzen 7 7800X3D and Radeon
RX 7900 XT. Rendered runs requested 1920 × 1080 with a 60 FPS cap. All runs
used the isolated Cosmos save, disabled sound and local AI, and ran one at a
time. Network tests used two processes on the same machine with a headless
client. Reported network frame times are for the host. Other hardware, cold
shader caches, four players and network latency can produce different results.
The script fails a timing run if any measured frame exceeds 50 ms by default
or if either jump fails to stage all 30 faces.

```powershell
./Scripts/Test-VoyagerCosmos.ps1 -Packaged -Render -WormholeOnly -NoCapture -Seed 700001
./Scripts/Test-VoyagerCosmos.ps1 -Packaged -Network -WormholeOnly -NoCapture -Seed 42
./Scripts/Test-VoyagerCosmos.ps1 -Packaged -Network -Render -WormholeOnly -NoCapture -Seed 42
./Scripts/Test-VoyagerCosmos.ps1 -Packaged -Render -WormholeOnly -FromOrbit -NoCapture -Seed 700001
./Scripts/Test-VoyagerCosmos.ps1 -Packaged -Render -FromOrbit -Seed 700001
```

The final command captures the sky, open space, route, approach, transit
and arrival under `Saved/VoyagerCosmosAudit`. Synchronous screenshot capture
can take over 200 ms. Keep those runs separate from timing runs.
