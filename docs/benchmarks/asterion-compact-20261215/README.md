# Asterion compact capital - 2026-12-15

Windows Development build, solo, seed 700001, High at 1920 x 1080 with a 60 FPS cap.
Run `Scripts/Test-VoyagerProduction.ps1 -Packaged -Benchmark -HomeBase -TrafficStress -Quality 2 -TimeoutSeconds 300`.
Each of the five scenes samples ten seconds after settling. Traffic is forced to 88
vehicles except in orbit. See [the full results](Measurements.json).

## Street scene

| Measure | Sep 25 arcologies | Compact, initial | 850 m collision | 590 m collision |
| --- | ---: | ---: | ---: | ---: |
| wall_frame_mean_ms | 16.67 | 16.67 | 17.51 | 21.32 |
| actors | 440 | 271 | 271 | 271 |
| components | 3657 | 2599 | 2610 | 2609 |
| embodied_citizens | 240 | 72 | 72 | 72 |
| last_rhi_draw_calls | 1187 | 846 | 824 | 822 |
| process_resident_mib | 2672.45 | 2018.48 | 1919.55 | 1903.37 |
| game_thread_mean_ms | 2.63 | 2.15 | 1.96 | 2.56 |
| gpu_busy_mean_ms | 4.95 | 3.99 | 4.01 | 4.39 |
| settle_frame_max_ms | unmeasured | 891.86 | 33.95 | 37.81 |

The September column uses the archived arcology run. Population, geometry and
camera surroundings differ. The initial and final compact runs use the same
scripted camera jumps. The latter stages collisions and retains the nearest
visited district during a short ascent. Settling frames include the teleport
and streaming, outside the ten-second samples. These numbers do not establish
performance during a continuous flight or a four-player session.

The historical scene name Wilderness here means a position 750 m above the
capital. The actual wilderness is checked independently by the rendered home
audit. In the packaged run the start had 60 active buildings and 3,473 road
and park instances. About 20 km away both counts were zero and vegetation
was present. All 14 home checks passed, including system return and save
round-trip. City access and twin lift tests also passed in the editor after
the ascent retention change. The final range change passed the editor home
audit and native regressions. The packaged benchmark was started during the last
seconds of the editor home test, which had exited before the street scene.

## Final run

| Scene | FPS | Settled p95 (ms) | Peak settling frame (ms) | Buildings |
| --- | ---: | ---: | ---: | ---: |
| Wilderness | 46.3 | 30.2 | 36.1 | 60 |
| CityExterior | 46.9 | 30.5 | 37.8 | 60 |
| Interior | 47.4 | 30.2 | 37.8 | 60 |
| Orbit | 46.1 | 30.2 | 369.3 | 0 |
| BoulevardPark | 47.5 | 30.2 | 58.6 | 120 |

The park transition had a 134.9 ms peak with the wider 850 m collision entry. A cold arrival inside 440 m still enables collision synchronously.

The hidden-window runs varied. The final run missed 60 FPS even in orbit with zero
buildings. Orbit also had a 220 ms frame after settling. The lower street memory and
draw count do not establish a higher mean frame rate. A cold load or teleport can
still hitch.
