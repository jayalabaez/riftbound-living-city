# Mineable outcrops

All four rock shapes, twelve OBJ models, their material definitions and both
packed maps are original procedural work for Riftbound. The generator lives in
[bootstrap_voyager_ore.py](../../../Scripts/bootstrap_voyager_ore.py). It uses
the project OBJ writer and explicit normals. Each rock has a different set of
fracture planes, bedding and proportions. Each detail tier samples the same
form. The base extends 40 cm under the nominal grade and 100 cm above it
before instance scaling.

The red, green and blue channels of T_OreFaults encode vein coverage,
mineral facets and host weathering. T_OreRelief contains tangent-space relief.
Both maps come from an offline 3D noise field intersecting a closed surface.
M_OreVeins combines them with the existing CC0 Poly Haven Rock Boulder
Cracked colour, roughness and normal maps listed in the
[nature credits](../PROVENANCE.md). The material is opaque and has no
emission. The different vein colours represent the three existing resources.

## Rebuild

1. Install the project nature assets including the Rock textures.
2. Run `python Scripts/bootstrap_voyager_ore.py --prepare` with NumPy and
   SciPy available to the standalone interpreter. Only this step needs them.
3. Run the same file using Unreal Editor's `-ExecutePythonScript` option
   with the Riftbound project. Check the log for `VOYAGER ORE SUCCESS`.
   Import verifies three levels, one convex hull and the pivot of each rock.
4. Cook the game. Run `Scripts/Test-VoyagerUX.ps1 -Packaged -Render -SurfaceOres`
   on seeds 1 and 3 for the four surface profiles. Omit `-SurfaceOres` on
   seed 1 to excavate a buried vein and check its footing and collection.
