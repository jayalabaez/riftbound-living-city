# Voyager field coats

The two 512 × 512 TGA sources in this directory are original procedural
artwork for Riftbound, released under [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/).
No external photographs, models, animations or texture libraries are used.

* `T_FieldCoat` contains three linear masks. The red channel represents wavy
  clumps of guard hairs, green represents overlapping scales and blue varies
  the local pigmentation and roughness.
* `T_FieldNap` is the wrapping tangent-space normal derived from both relief
  fields. Both textures share the mesh's first UV channel.
* `VoyagerFaunaSkin.cpp` and `VoyagerAmbientFauna.cpp` generate the geometry,
  markings and poses at runtime. Vertex color carries the base pigment.
  UV1 selects the coat, detail strength and roughness in `M_FieldCoat`.

The same script builds `M_FieldContact` from a smooth radial mask and vertex
opacity. It uses no texture samples. The close mesh adds quads tangent to
the ground beneath the torso, skull and feet.

To reproduce from the project root run `python Scripts/bootstrap_voyager_fauna.py --prepare`
with NumPy and SciPy. To import the textures and rebuild the material, pass
the absolute project path to `UnrealEditor-Cmd.exe` followed by
`-unattended -NullRHI -nosound -NoSplash -NoP4 -ExecutePythonScript="<project>/Scripts/bootstrap_voyager_fauna.py"`.
Check for `VOYAGER FIELDCOAT SUCCESS`, cook the game and run
`Scripts/Test-VoyagerFauna.ps1` to inspect the rendered surfaces.
