# Voyager ground flora

These meshes and texture atlases are original artwork for Riftbound. The OBJ,
MTL and TGA sources are offered under [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/)
alongside the [other nature sources](../PROVENANCE.md). All surfaces and
geometry come from equations in `Scripts/bootstrap_voyager_flora.py`. The
script reuses the project's mesh writer and Unreal import checks. No external
images or models are required for these five plants.

| Biome | Plant and habitat | Height at unit scale | Triangles near / middle / far |
| --- | --- | --- | --- |
| Verdant Garden | Sunrose in open glades | 60 cm | 764 / 108 / 44 |
| Crystal Desert | Spire aloe on exposed ground | 92 cm | 500 / 86 / 38 |
| Frozen Frontier | Snow tuft near the treeline | 43 cm | 932 / 130 / 38 |
| Ember Wastes | Ember pod in sheltered ash basins | 76 cm | 888 / 166 / 38 |
| Violet Mycelium | Violet parasol in sheltered woodland | 88 cm | 480 / 150 / 44 |

The two 1024 by 1024 atlases each contain 16 padded patches. The RGB channels
of `T_FloraCuticle` store sRGB color and alpha stores roughness.
`T_FloraVeins` carries tangent-space normals. Each mesh uses a single
`M_NatureFlora` section with foliage lighting, wind weighted by local height
and a planet-specific tint. The three screen sizes are 1, 0.22 and 0.086.
The plants replace selected grass centers in the existing ground cells.
They share the 65–110 m fade and have no individual actors or collision.

## Regenerate and check

1. From the repository root, run `python Scripts/bootstrap_voyager_flora.py --prepare`
   with NumPy installed. This rebuilds the geometry, atlases and `flora.json`
   with source hashes, dimensions and triangle budgets.
2. Run `UnrealEditor-Cmd.exe` with the absolute project path and
   `-unattended -NullRHI -nosound -NoSplash -NoP4 -ExecutePythonScript="<project>/Scripts/bootstrap_voyager_flora.py"`.
   This imports the meshes and textures into `Content/Nature/Flora` and creates
   `Content/Nature/Materials/M_NatureFlora.uasset`.
3. Repeat with `-UnderstoryAudit` to reload the saved assets and check mesh
   bounds, LODs, slots, source hashes, texture settings and material.
   The script logs `VOYAGER FLORA SUCCESS` after the checks pass.
