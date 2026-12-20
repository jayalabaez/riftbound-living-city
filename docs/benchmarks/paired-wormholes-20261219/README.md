# Paired wormhole flight tests

Packaged Unreal 5.8.2 Development build on Windows 11, Ryzen 7 7800X3D,
Radeon RX 7900 XT, 1920 x 1080, D3D12, 60 FPS cap. The host measures
post-actor wall time, including waits and frame pacing. Each arrival starts
with the handoff frame and includes three seconds of flight. The numbers
exclude startup, cruise and screenshot capture. Each row represents one
sample window. See [raw frame times](frames.csv).

| Run | Hop | Window | Frames | FPS | p95 ms | Worst ms | Over 33 ms |
|---|---:|---|---:|---:|---:|---:|---:|
| guided_solo | 1 | transit | 165 | 58.90 | 18.15 | 19.41 | 0 |
| guided_solo | 1 | arrival | 179 | 58.95 | 19.26 | 23.52 | 0 |
| guided_solo | 2 | transit | 166 | 58.94 | 19.50 | 20.93 | 0 |
| guided_solo | 2 | arrival | 179 | 58.77 | 17.24 | 35.53 | 1 |
| manual_network | 1 | transit | 164 | 58.56 | 19.87 | 26.69 | 0 |
| manual_network | 1 | arrival | 178 | 58.83 | 19.96 | 23.68 | 0 |
| manual_network | 2 | transit | 165 | 58.80 | 20.03 | 21.58 | 0 |
| manual_network | 2 | arrival | 178 | 58.78 | 17.18 | 23.51 | 0 |
| onward_solo | 1 | transit | 166 | 58.97 | 18.01 | 20.63 | 0 |
| onward_solo | 1 | arrival | 179 | 58.90 | 19.26 | 25.34 | 0 |
| onward_solo | 2 | transit | 166 | 58.98 | 17.93 | 18.38 | 0 |
| onward_solo | 2 | arrival | 179 | 58.94 | 19.22 | 23.05 | 0 |

All flights used B to reach and enter the first mouth. The solo guided run
used the Y action twice on arrival. The network run used a rendered host
and a headless peer on the same machine. The host turned at the arrival
position and boosted back while the peer followed both switches. The
onward run started 90 km over Asterion Prime and used a short reposition
to test manual entry into the next outbound mouth after the first arrival.
These tests check both saves, cargo, ship condition, city archives and
staging all 30 root terrain patches. They leave normal saves unchanged.

```powershell
./Scripts/Test-VoyagerCosmos.ps1 -Packaged -Render -WormholeOnly -NoCapture -Seed 700001 -GuideReturn
./Scripts/Test-VoyagerCosmos.ps1 -Packaged -Render -WormholeOnly -NoCapture -Seed 42 -Network -RoundTrip
./Scripts/Test-VoyagerCosmos.ps1 -Packaged -Render -WormholeOnly -NoCapture -Seed 700001 -FromOrbit
```

To inspect the sky, transit and view back through the mouth, run the first
command without `-NoCapture` and replace `-GuideReturn` with `-RoundTrip`.
Screenshots go to `Saved/VoyagerCosmosAudit`. No estimates for slower
GPUs, four-player sessions or WAN latency are inferred from these runs.
