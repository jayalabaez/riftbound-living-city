# Voyager wilderness survey, December 20, 2026

The packaged Development build ran on Windows 11, UE 5.8.2, a Ryzen 7 7800X3D
and Radeon RX 7900 XT. The survey requested a 1920 x 1080 window, DirectX 12
SM5 and no audio. Use `Scripts/Test-VoyagerWilderness.ps1 -Timing` for the
[sample counts and frame intervals](asterion.csv). Remove `-Timing` for nine
gameplay captures. Measurements are wall-clock intervals between game frames,
not separate CPU or GPU timings. Each view warms for three seconds and then
samples about 2.5 seconds. The camera is positioned directly at each fixture.
This does not measure continuous flight, initial startup or mid-range hardware.

## Checks

- All five planets on seeds 1, 42, 700001 and 2147483647 passed. Each planet
  contributed 1,536 sphere samples plus targeted checks for height, seed cache
  invalidation, landing clearings, applicable coasts and volcanic lips.
- Asterion Prime ranged from -1,821 to +1,912 m in the sample. The sample
  put 51.6% of its surface below sea level. Its old capital datum is preserved.
- Nine Asterion views passed, including moving air and marine groups, open-water
  landing rejection and vent visibility. Meadow contained 12 huntable animals
  of two species and 20 flyers. The shoal contained 20 swimmers.
- Scene p95 ranged from 3.96 to 7.89 ms. The worst frame was 40.56 ms over the
  caldera. Terrain logs show 271 visibility changes in a nearby reporting interval,
  but do not isolate how much time that frame spent on the render thread or GPU.
- The packaged 60 fps capped wormhole round trip had both sets of 30 planetary
  roots staged. The worst outbound and return arrival frames took 23.93 and
  36.39 ms respectively. The ship and cargo checks passed. These figures come
  from a separate run of `Scripts/Test-VoyagerCosmos.ps1 -Packaged -Render -WormholeOnly -RoundTrip -NoCapture -Seed 700001`.
- The home route passed 24 checks including the remote wilderness, departure,
  return and saving. The subsequent terrain palette and species pass was also
  checked with `Scripts/Test-VoyagerHunt.ps1 -Packaged -Network` using a
  headless host and peer. Normal expedition save fingerprints were unchanged.

A later experiment to change high-altitude loading order was discarded. Two
DirectX 12 launches with that experiment reported `DXGI_ERROR_DEVICE_HUNG`
before reaching any survey fixture. The logs do not establish a cause.
The packaged executable was restored and its hash checked against the staged
build that produced the measurements above.
A diagnostic DirectX 11 attempt with the restored executable timed out
during device initialization. The normal game still uses DirectX 12. The
rendered measurements predate those failures. The two-process headless hunting
check passed after the executable was restored.
