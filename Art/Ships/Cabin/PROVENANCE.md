# Voyager cabin surfaces

The eight tileable source maps in this folder were authored for Riftbound
with `Scripts/CabinSurfaces.cs`. They use periodic value noise, jittered cells,
signed distances and height gradients. No third-party images, fonts, scanned
surfaces, brands or external art libraries were used.

| Finish | Detail | UV repeat | Interior slots |
| --- | --- | ---: | --- |
| Ceramic | Satin glaze with fine pores and low-frequency tonal variation | 73 cm | Ivory, Teal |
| Graphite | Matte urethane with inclined, staggered grips | 43 cm | Charcoal |
| Leather | Pressed grain, puckered seams, recessed holes and raised stitches | 76 cm | Seat |
| Metal | Directional brush marks, buffing and sparse tool scratches | 60 cm | Alloy, Brass |

Each pair contains a linear surface map and a tangent-space normal map at
512 × 512. The surface map's red channel controls tint brightness, green
holds roughness and blue controls thread coverage. The stored normals use
periodic height differences on both axes. The material samples these two
textures once per surface. Each cockpit uses its own palette and shares
the same eight source maps.

`VoyagerCabinFinish.cpp` sets the cabin slots once at construction. The
slot count, emissive fixtures, glass, bedding and exterior finishes remain
independent. Missing art keeps the original cabin materials and logs a warning.

## Reproduction

1. From the repository root run `powershell.exe -NoProfile -ExecutionPolicy Bypass -File Scripts/New-CabinSurfaces.ps1`.
2. In Unreal Engine 5.8 with the Python editor plugin enabled, run
   `UnrealEditor-Cmd.exe "<absolute path to Riftbound.uproject>" -unattended -NullRHI -NoSplash -ExecutePythonScript="<absolute path to Scripts/bootstrap_voyager_cabin.py>"`.
3. Check the log for `VOYAGER CABIN SUCCESS`. The importer validates dimensions,
   roughness variation and normal direction, imports the eight texture assets,
   and rebuilds `/Game/Ships/Cabin/M_CabinFinish`. Keep the source TGAs and the
   corresponding nine Unreal assets together under Git LFS.

## Instrument glass

The instrument glass, `M_CockpitDisplay`, uses a material with a runtime color input.
Its only static texture reference is a project-owned sampler default. At
runtime `VoyagerInstruments.cpp` draws the artwork and telemetry with Unreal
Canvas primitives and the engine's default bold typeface. The nine glass
rectangles and their local coordinates come from `VoyagerCockpit.cpp`.

To rebuild the display material repeat step 2 with
`Scripts/bootstrap_voyager_cockpit.py` and check for
`VOYAGER COCKPIT MATERIAL READY`. The resulting material is stored under
`Content/Ships/Cabin` alongside the other nine assets.
