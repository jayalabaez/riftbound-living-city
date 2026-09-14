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
