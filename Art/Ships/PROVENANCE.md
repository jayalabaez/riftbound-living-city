# Kestrel spacecraft

Original geometry and panel textures authored in `Scripts/bootstrap_voyager_ships.py` for this game. No source meshes, models, scanned surfaces, brand designs, or external textures were downloaded. Source OBJ/MTL files and TGA maps are reproducible with Python's standard library. Units are centimetres, +X forward, +Z up. Three LODs preserve the hull silhouette.

The explorer, patrol, and raider liveries share the original airframe and use runtime material tint parameters. The geometry is decorative and does not replace gameplay collision.

## Survey ship (D-079)

The player's survey ship supersedes the explorer variant above. Its hull,
inclined glass, drive nacelles, folding gear, gallery, bridge, pilot seat,
instruments and switches are original procedural geometry authored in
Source/Riftbound/VoyagerFlightDeck.cpp. It uses the project's original
Kestrel materials and textures and Unreal's text components. The Kestrel
import pipeline remains in use for autonomous spacecraft.

## Asterion fleet (D-080)

Odyssey and Swift extend the original survey hull. The extended shell, furniture,
galley appliances, cushions and washroom are authored in VoyagerFlightDeck.cpp.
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
