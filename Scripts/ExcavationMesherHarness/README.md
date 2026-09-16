# Excavation mesher harness

Compiles `Source/Riftbound/VoyagerExcavationMesher.h` with a host compiler and checks the
marching-cubes table and the chunk and seal meshers in about a second, with no Unreal present
(R11 in `CLAUDE.md`). This is D-048 A1 step S2; the plan is
`docs/design/VOYAGER_EXCAVATION_A1_PLAN.md` §3.4 and §7.1.

```powershell
.\Scripts\ExcavationMesherHarness\Run.ps1              # host compiler, about a second
.\Scripts\ExcavationMesherHarness\Run.ps1 -Automation  # the built editor, about a minute
```

The checks live in `Source/Riftbound/VoyagerExcavationMesherChecks.h`, plain C++20 next to the
mesher, and run both here and as the automation test `Riftbound.Voyager.Excavation.Mesher`
(`Source/Riftbound/VoyagerExcavationTests.cpp`). Windows Smart App Control (D-014) can refuse a
freshly built executable; when it does, `-Automation` runs the same checks inside the already
built editor. Security settings are never changed to work around it.

Exit code 0 means every check passed. Checks:

- `MC_TABLE_FACE_CONSISTENT`: every face's segment pairing depends only on its four corners, so
  the two cubes sharing a face agree (256 cases x 3 axes x 16 neighbour configurations).
- `MC_LOOPS_CLOSED`: every case's triangles close into loops over its crossing edges, and every
  crossing edge is used.
- `CLOSED_FIELD_EDGE_MANIFOLD`: a random union of 24 spheres inside 2x2x2 chunks, welded by
  position across chunks, has every edge shared by exactly two opposite triangles.
- `ANALYTIC_WALL_EQUALS_LATTICE_POLYLINE`: on a heightfield whose density is linear in height,
  wall vertices on radial edges sit on the surface within 0.01 cm.
- `WINDING_FACES_AIR`, `NORMALS_FACE_AIR`, `NO_DEGENERATE_TRIANGLES`.
- `ADJACENT_CHUNKS_SHARE_BOUNDARY`: two chunks side by side produce the same wall vertices
  bitwise; `BITWISE_DETERMINISTIC`: meshing again, in the other order, gives identical bytes.
- `SEAL_COVERS_MASK`, `SEAL_CLIPS_TO_SURFACE`: a wall seal covers the flagged cells and their
  one-cell dilation, skips cells wholly above the surface, and clips straddling cells' high
  corners to the surface line.
- `TRIANGLE_COUNTS_FLAT_CRATER_TUNNEL_SHAFT` and `OCTANT_PARTS_KEEP_TRIANGLES`: counts and
  timing for the shapes A1 produces, and the octant split at a 2,000-triangle cap.

The heightfield fixtures are flat lattices with a 28 cm step, the radial layer at a 600 km
planet. The in-engine comparison against `GeneratePatch` on the real gnomonic lattice is
`Riftbound.Voyager.Excavation.UneditedMatchesPatch` (S5).
