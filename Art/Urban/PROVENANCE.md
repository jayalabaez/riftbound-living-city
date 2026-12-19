# Asterion Prime

Original city-world exterior geometry is authored in `VoyagerEcumenopolis.cpp` using
Epic's installed basic cube, cylinder, cone and sphere meshes. Six arrangements create
setback towers, cylindrical towers, paired spires, stepped pyramids, dome complexes and
wedged roofs. No franchise asset, marketplace pack or downloaded model is used.

`Scripts/bootstrap_voyager_urban.py` authors `/Game/Urban/M_UrbanPlanet` and
`M_UrbanSkyline`. These are original shader graphs/HLSL with no raster inputs. The planet
uses a cube-addressed urban pattern on its actual terrain, with bounded exterior geometry
near players. Detailed capital architecture retains the existing project materials and
licensed engine primitives documented elsewhere.

The navigation display draws actual world positions and generated streets in Canvas.
It does not copy any game's map artwork or interface assets.

2026-09-21 integration: `VoyagerTowerPlan.h` supplies original varied tower footprints,
setbacks, crowns and interior floor plans. `VoyagerMetropolis.h` and the city presenter
supply original curved roads, parks and street furniture. Park trees reuse the already
licensed nature assets documented in `Art/Nature/PROVENANCE.md`; no new art was downloaded.
Ambient vehicles reuse the original Vesper and Kestrel meshes documented in
`Art/Security/PROVENANCE.md` and `Art/Ships/PROVENANCE.md`. The phone directory and map
extensions are original Canvas UI code. No commercial marketplace plugin or franchise
asset was installed or copied during this integration.

2026-09-22 apartment pass:
- `asterion_concrete_albedo.png` was generated with the built-in imagegen tool for this project.
  Original generated file: `exec-89dada06-8654-4e45-aede-5932dc0fe6a2.png`.
  Prompt: "Create a square seamless tileable architectural PBR BASE COLOR texture, 2048x2048 if
  possible: realistic warm gray fine exposed-aggregate architectural concrete, subtle tiny stone
  pores, restrained mottled mineral variation, slight weathering, premium grounded near-future
  apartment facade material. Orthographic straight-on flat surface filling entire image.
  Completely even diffuse illumination, no directional shadows, no highlights, no perspective,
  no objects, no letters, no frames, no panel seams. Moderate albedo uniform enough to tile
  without recognizable features. This is a game-ready texture asset, NOT a building photograph."
- `Scripts/bootstrap_asterion_residential_materials.py` imports that file as T_AsterionConcrete
  and authors M_AsterionConcrete, with world-scale triplanar sampling, matte nonmetal response,
  restrained derivative bump and instanced-mesh usage enabled. This is generated texture art,
  not a scanned/calibrated photogrammetry material. No existing raster was edited.
- Apartment layouts, furniture supports, metro cars/stations and navigation markers are original
  code-built geometry using the installed licensed Engine basic meshes. No paid asset/plugin or
  copied franchise model was used. This pass does not claim photorealistic finished art.

The same pass enables the existing original Kestrel/security materials for instanced ambient
traffic; no texture or model source is replaced by that shader-permutation fix.

2026-09-25 arcology pass: `Scripts/bootstrap_asterion_arcology.py` authors
`M_AsterionArcology` from original HLSL window-bay masks, derivative antialiasing,
roughness and glass/stone response. It contains no external raster or downloaded asset.
Near walls retain the generated concrete documented above. Curved ribs, galleries and
expanded room geometry are original code using licensed Engine primitives. This is
procedural prototype art, not scanned architecture or a claim of photorealism.

2026-12-15 (D-070) retired the arcology material and its authoring script.
The compact capital uses the existing concrete and furniture assets. No new art was imported.

2026-12-19 (D-072) adds four plaza counters assembled in VoyagerSettlement.cpp
from Engine cubes and spheres with existing city materials and lettering.
Vehicle paint variants reuse the project's Vesper mesh. Air traffic reuses the
Kestrel hull and canopy. All placement and motion code was written for Voyager.

2026-12-19 (D-074) adds six original building profiles, roof trusses,
arches, railings, ice and apartment furnishings. All are generated in C++ from
Engine basic shapes using the project's material library. Streets and embankments
reuse the project's SM_Broadleaf, SM_Conifer and SM_Boulder.
No external art or plugins were added.

2026-12-19 (D-075) adds the original curved street plan, elevation profile,
kitchen fittings, pendant lights and trim. The new geometry uses Engine shapes
and existing project materials. No external art was added.

2026-12-19 (D-076) adds original procedural growth bands and woven fabric
in Scripts/bootstrap_voyager_city_materials.py. Run with -RiftInteriorOnly
to rebuild M_VoyagerInterior alone. The furniture, bedside lights, fruit,
notebook, cup, snack and fabric sleep mask use Engine basic shapes and
project materials. No new third-party assets are required.

2026-12-19 (D-078) uses original procedural cabin, lobby and partition
geometry built from Unreal basic shapes, project interior finishes,
existing lighting materials and Unreal text components. No additional
external assets or plugins are required.
