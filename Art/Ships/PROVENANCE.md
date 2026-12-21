# Kestrel spacecraft

Original static geometry authored in `Scripts/bootstrap_voyager_ships.py` for this game. No source meshes, models, scanned surfaces, brand designs, or external textures were downloaded. Source OBJ and MTL files are generated with Python's standard library. The texture pipeline is described below. Units are centimetres, +X forward, +Z up. Three LODs preserve the hull silhouette.

The explorer, patrol, and raider liveries share the original airframe and use runtime material tint parameters. The geometry is decorative and does not replace gameplay collision.

## Survey ship (D-079)

The player's survey ship supersedes the explorer variant above. Its hull,
inclined glass, drive nacelles, folding gear, gallery, bridge, pilot seat,
instruments and switches are original procedural geometry authored in
VoyagerSurveyHull.cpp and VoyagerFlightDeck.cpp. It uses the fleet hull
finish, Kestrel interior materials and Unreal's text components. The Kestrel
import pipeline remains in use for autonomous spacecraft.

## Asterion fleet (D-080)

Odyssey and Swift extend the original survey hull. VoyagerSurveyHull.cpp
extends the shell. VoyagerFlightDeck.cpp builds the furniture, galley appliances,
cushions and washroom.
VoyagerHangar.cpp builds the landing bays and roof from instanced Unreal primitives,
text, lights and project materials. Fabric uses the existing Voyager interior shader.
No new third-party assets were imported.

## Peregrine interceptor

The original Peregrine hull, cranked wings, canted rudders, engines, gear and
cockpit are built in centimetres by `VoyagerPeregrine.cpp`. The ship shares the
project's procedural mesh builder, helm instruments, Kestrel exhaust mesh and
material library. All panels and livery are defined in source. No third-party
models, textures, insignia or character assets are used.

## Peregrine dogfighting

Guided projectiles use original geometry assembled from Unreal basic shapes
and existing project materials and sounds. The corsair variant uses the
project's Kestrel hull and beacon mesh for its two illuminated weapon ports.
Target brackets and the lock indicator are drawn with Unreal Canvas.

The missile bearing dial and flare fan are original runtime drawings and
instanced engine spheres using the existing glow material. Warning chirps
are synthesized from sine waves in VoyagerCountermeasures.cpp. The dispenser
reuses the project's pitched S_Gun sound.

## Fleet finishes (D-090)

`Scripts/FleetPaint.cs` draws the original compass, sunrise, slipstream and
falcon devices, cut-corner numerals, wing flashes, access ports and engine bands.
It synthesizes paint grain and height gradients directly from the drawing.
There are no source photos, licensed fonts, downloaded insignia or external
texture sets. `VoyagerAirframe.h` and the drawing share aircraft coordinates
in centimetres with the nose facing up the plate.

* Run `powershell.exe -NoProfile -ExecutionPolicy Bypass -File Scripts/New-FleetPaint.ps1`
  from the project root to regenerate `Art/Ships/Textures`. This uses Windows
  PowerShell 5.1 and System.Drawing. The ship importer's `--prepare` also
  invokes this bake when rebuilding the original static meshes.
* In Unreal 5.8 run `UnrealEditor-Cmd.exe <absolute-project.uproject> -unattended -NullRHI -ShipSurfacesOnly -ExecutePythonScript=<absolute-path-to-bootstrap_voyager_ships.py>`.
  This imports the maps and builds `M_FleetHull` without changing the static meshes.
* Each player model has a 1024 px sRGB paint map, tangent normal and linear
  finish map. Red modulates roughness, green selects the coloured markings
  over the slot tint, and blue shades recessed engravings. The separate 512 px
  neutral Kestrel set is for the smaller repeating surfaces and static traffic.
  Keep the matching TGA and Unreal assets together under Git LFS.
* `Scripts/Test-VoyagerHangar.ps1 -Packaged -Render -FleetOnly` checks the
  cooked geometry and bindings and saves four unobstructed views under
  `Saved/HangarValidation`.
