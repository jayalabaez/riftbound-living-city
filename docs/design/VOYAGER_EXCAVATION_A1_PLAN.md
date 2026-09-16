<!-- Produced 2026-09-14 by a design panel (three independent designs, three judges, synthesis) and a completeness critic, from a 7-subsystem map of the codebase. Line references drift; every step re-reads the code it edits. The appendix lists defects found in this plan; each is to be fixed in the step it names. -->

# Voyager local volumetric excavation (D-048 option A): final implementation plan

**Status:** final plan for milestone A1, 2026-09-14, branch `codex/asterion-home-world`.

**Basis:** This plan starts from the winning **risk** design (transactions, inert async cooking, measure first, capsules, analytic ship flight). It fixes every factual error the judges found, and it grafts the strongest ideas from **mvp** and **player**:

- from mvp: step order with triggers last, a standalone mesher harness, merge filters, a density-marched dig target, frame-delta spike gates, and pinning;
- from player: listen-server collision-only presentation, restore before the world spawns, capsule extension from stored data, and the rhombic corner width.

**Line numbers:** Every line reference was re-read in today's working tree. `VoyagerSettlement.cpp`, `VoyagerDestruction.*` and `VoyagerGameMode.*` carry uncommitted edits, so re-check those references when an S-step touches them. Engine references are UE 5.8.2 at `C:\Program Files\Epic Games\UE_5.8`.

**Estimates:** Figures marked *(est.)* have not been measured. S0 measures them before any budget constant is fixed.

---

## 1. Summary and scope

### 1.1 The design in one paragraph

**The analytic field stays.** `Voyager::TerrainHeight`, `SurfacePoint` and `SurfaceAltitude` (`VoyagerData.h:47-74`) remain the datum and the far field. They never learn about excavations, and `VoyagerUrbanTests.cpp:12-13` stays the tripwire that proves it.

**Records.** Excavations are subtractive integer **capsules** in planet-centred centimetres. They are sharded into level-13 cube-sphere record cells and owned by a header-only pure rule set, `lc` `world/Excavation.h`. That rule set validates, applies, chains, merges and packs them.

**Presentation.**
- Near players, every level-17 quadtree column that comes within 150 cm of a capsule is drawn by marching-cubes chunks. The chunks sample the analytic surface minus the capsules on the heightfield's own vertex lattice.
- New chunks cook their collision asynchronously with every response set to Ignore.
- A per-frame planner commits whole column generations in bounded groups. Commit means flipping filters to Block, hiding the replaced patch and retiring old chunks.
- Any wall between two columns whose presented generations disagree is closed by a small **seal** component. So is any wall facing a covered column that is not presented.

**Replication and saves.** Records replicate through dormant, distance-relevant actors, one per record cell. They save as packed `VEX1` archives under save schema 8 (schema 7 is D-050 breakage).

**Queries.** Gameplay ground queries read either the snapshot each machine's collision was built from, or the authoritative records.

### 1.2 Construction invariants

| # | Invariant | Failure mode it removes | Mechanism |
|---|---|---|---|
| **INV-1** | On every machine and in every frame, each column's collision is one consistent generation, either the lid or one voxel build. Every wall between disagreeing generations is sealed. | Collision gaps during swaps, including multi-column tunnels | Inert async cooking (Â§3.7). Commit groups flip in one frame. Wall seals (Â§3.5). |
| **INV-2** | Every carved point is at least M = 150 cm from every uncovered column. | Skirt curtains, seams against patches, voids under lids | Coverage rule (Â§3.2). Patch skirts lie in column-wall planes (`VoyagerWorld.cpp:234-252`), so they stay buried. |
| **INV-3** | Any subset of covered columns can be presented without a path into unpresented underground. | Falls at streaming, cap and budget boundaries | Seals toward covered, unpresented columns. The planner commits no group whose seals are not cooked. |
| **INV-4** | Chunk content is a pure function of (system, planet, chunk key, primitives intersecting the chunk's inflated bounds). It never depends on views, caps or neighbours. | Client/server mesh divergence and differing component names | Seals are separate components, so no neighbour state enters chunk content. Chunk names are `Vox_<key>_<digest>`. |
| **INV-5** | Unedited voxel ground matches the patch surface: wall vertices lie on the L17 patch edge polyline within 0.01 cm, and interior points within 1 cm. | Seams; floating roads, trees and animals | Marching cubes on the same gnomonic lattice, with a density that is linear in radius (Â§3.3-3.4). |
| **INV-6** | Edits only remove. Chains and merges contain what they replace and never enter protected volumes or pass the record floor. | Restored rock after reload (I7 break); damage-ceiling regressions | Core cover rules with a protection functor (Â§2.4). |
| **INV-7** | No commit lets a player create an excavation before every safety consumer is excavation-aware. | Intermediate builds with floating trees or rescue ping-pong | Step order in Â§8: consumers in S6, triggers in S7. |

### 1.3 A1 is one milestone

A1 has one decision record (D-049), one qualification pass, and one closing commit and tag (`voyager-excavation-a1`). Its steps S0-S8 are commits, not milestones. Each step builds, passes Quick CI and runs the audits it names, but only S8 qualifies A1.

**The player gets:**
- sidearm bolts, ship bolts and demolition charges that leave persistent craters;
- an extraction tool that bores a walkable tunnel down to 400 m below the local surface (owner decision O3);
- every other player seeing and colliding with the same holes;
- the world near a hole reacting correctly: rescue, rubble, landing, police, drones, animals, trees, crystals, interest gates, HUD depth, dark tunnels with a headlamp, and no ocean sheet underground.

**In A1:**
- **Core:** pure `world/Excavation.h` with 20 tests, plus a `groundIntact` landing observation with 1 test.
- **Mesher:** a standalone header plus its harness.
- **Records:** subsystem, cell actors, schema-8 save, protection and JSON tunables.
- **Patches:** forced-patch support, with async cooking for forced nodes only.
- **Presenter:** coverage, chunks, inert cooking, the commit planner, seals, and caps for listen and dedicated servers.
- **Safety and consumers:** rescue, client movement hold, debris, bolt origin, landing, police, drones, wildlife, interest gates, vegetation, crystals, HUD, enclosure lighting, ocean hide and a local headlamp.
- **Triggers:** craters from `Explode`, the dig tool, and charges on terrain.
- **Qualification:** full audit matrix, benchmark scene, Insights trace and a mid-range preset.

**Not in A1 (A2):**
- the full 2.9 km depth, using banded vertical presentation with lateral seals;
- far-field crater dents;
- mining yield and strata;
- the cave material (rock mask and baked occlusion through `bootstrap_voyager_nature.py`);
- client-predicted digging;
- ships settling into craters;
- rock-occluded blast damage;
- remote players' headlamps;
- the D-004 PMC-versus-DMC comparison;
- async cooking of ordinary patches.

**A3:**
- ground support for `lc::BuildingStructure` and relaxed settlement protection;
- runtime edge blocking in the citizen street graph;
- 3D tunnel pursuit;
- authored excavation districts on Asterion Prime;
- flooding;
- additive building.

**C (D-048):** the planet-destruction event, independent of A.

**Amendment to D-048.** D-048 places "a pure, integer density function in `LivingCitySim`" in the core. That cannot be done: `TerrainHeight` is double `FMath::PerlinNoise3D` (`VoyagerData.h:54-57`), and floats and FMath are banned in the core (`Check-SimPurity.ps1:119,135`). The core therefore owns the records, the rules and integer point queries on primitives, and **never evaluates the surface**. The host passes in quantized surface radii.

### 1.4 Corrections applied from review (all re-verified)

**Source locations**

1. `SaveEncoding` is at `VoyagerGameMode.h:123`, `CapturedBuildingDamage` at `:135`, `BuildingDamage` at `:71` and `UVoyagerSave` at `:57-84`. `AVoyagerSettlement::IsWithinSite` is currently at `VoyagerSettlement.cpp:1154-1169`. The citizen interest gate is at `VoyagerCitizen.cpp:708`; line 707 only computes altitude.

**Geometry**

2. Level-13 cells at cube corners are 60Â° rhombi. Their minimum width is 0.408 Ã— 2R/2Â¹Â³, which is 59.8 m at R = 600 km, not 69 m.
3. `ConstrainFlightSegment` evaluates 1 start altitude, 12 samples and 16 bisections per planet per step (`VoyagerShip.cpp:73-90`). It runs at 1/120 s and is replayed in `OnRep_FlightState` (`:316-325`). Ship flight stays analytic.

**Save and memory costs**

4. Game-thread save serialization is **measured**, not â‰¤ 1 ms: 1.940-4.122 ms for a 2,432,688-byte city payload (`docs/phases/VOYAGER_CITY_LIFE.md:100-105`). Excavation archives add to that cost, and Â§6 accounts for it.
5. A `std::array<primitive,256>` costs about 5.1 KB whatever the count. The host therefore stores variable-length packed arrays, and full core cells exist only on the stack during a mutation.

**Engine behaviour**

6. `SetCollisionResponseToAllChannels` calls `OnComponentCollisionSettingsChanged`, which calls `UpdateOverlaps` (`PrimitiveComponentPhysics.cpp:1360-1365, 1434-1447`). The overlap query runs only when `GetGenerateOverlapEvents()` is true (`PrimitiveComponent.cpp:4480`). Voxel and seal components therefore disable overlap events.
7. `SetVisibility(true)` rebuilds the scene proxy at end of frame. The PMC proxy constructor copies every vertex (`ProceduralMeshComponent.cpp:101-141`), outside any timer wrapped around the call. The planner therefore pre-shows a group one frame before commit, and audits gate on frame delta, not only on internal timers.
8. `UpdateMeshSection` on a collision section calls `FBodyInstance::UpdateTriMeshVertices`, which deep-copies the trimesh on the game thread (`ProceduralMeshComponent.cpp:724-744`; `BodyInstance.cpp:495-547`). It is never used for voxel chunks.
9. PMC `GetBodySetup()` lazily creates an empty setup (`ProceduralMeshComponent.cpp:1121-1124`). The proxy constructor calls it (`:103`). A failed async cook drops the queue entry and leaves `ProcMeshBodySetup` unchanged (`:1114-1117`). A non-null pointer is therefore never proof of readiness (Â§3.7).
10. The project already overrides the `FMovementBaseInterfaceData` overload of `OnClientCorrectionReceived` (`VoyagerMovement.h:37-40`, engine `CharacterMovementComponent.h:2695`), not the `:2692` overload.
11. An unresolved absolute (static) movement base is tolerated. The engine logs verbosely, keeps the position and re-finds the floor (`CharacterMovementComponent.cpp:11269-11282, 11349-11365`). Names that differ between peers at a presentation boundary therefore degrade gracefully, and they are audited.
12. Dormant actors are skipped before relevancy close (`NetDriver.cpp:5620-5623`). A channel closes for relevancy only while awake and not recently relevant (`:5773`). A client therefore keeps a dormant cell after leaving range, and a cell flushed while out of range closes and is sent again on return.

**Design fixes**

13. The risk design put a cap mask in chunk content, which made content depend on each peer's presented set and contradicted its own INV-4. Seals are now separate components.
14. Merge covers anchored at the farthest endpoint pair could leave the owner cell. Merges now check anchor-in-cell for both orientations.
15. `tailSlot` chaining was not restorable. Chaining now reads stored data only.
16. Merges and escalations ignored protection. All covers now pass a protection functor and the record floor.
17. The test "30 cuts at 55 cm â†’ â‰¤ 2 primitives" contradicted the 1,600 cm chain length. The replacement is deterministic: 31 colinear cuts give exactly 2.
18. The risk density's "record floor" term made space below the floor air. It is removed, because primitives are validated above the floor.

---

## 2. Pure core (`LivingCitySim`)

### 2.1 Files and layering

- **`Sim/include/livingcity/world/Excavation.h`.** Header-only `inline` and `template` code in namespace `lc`.
  - The `world` layer may use only `core` (`Check-SimPurity.ps1:161`). `destruct`, `economy` and `sim` can consume it later.
  - Being header-only means `UnrealEditor-LivingCitySim.dll` is never relinked, which matters under D-014.
  - It must not call `StructureIsqrt` from `destruct`. Instead it defines `ExcavationIsqrt` with the same Newton method (`BuildingStructure.h:77-82`).
- **`Sim/tests/test_excavation.cpp`.** Picked up recursively by `Build-Sim.ps1:92-99`. Including the header here is what forces the Unreal-free compile. No floats are allowed (`Check-SimPurity.ps1:136`).
- **`Sim/include/livingcity/world/Landing.h`.** Appends `bool groundIntact = true;` to `LandingObservation` (`:14-21`) and `Excavated` at the **end** of `LandingDecision` (`:22`). `EvaluateLanding` returns `Excavated` after the `Uneven` check and before `Obstructed`. Tested in `Sim/tests/test_landing.cpp`.
- **Riftbound.** Includes these headers privately. `LivingCitySim` is already a private dependency.

### 2.2 Addressing and data layout

**Record cell: level 13.**
- Width 2R/8,192 is 14,648-21,973 cm at a face centre. The minimum rhombic corner width is 5,976-8,966 cm.
- `u32 key = planet<<29 | face<<26 | x<<13 | y`, using 3+3+13+13 bits.
- The host deduplication key is `(u64(u32 System)<<32) | key`.

**`ExcavationCellOf(i32 planet, i32 x, i32 y, i32 z, u32& key)`** works in integers only:
- **Face.** With `ax,ay,az = |x|,|y|,|z|`: if `ax>=ay && ax>=az`, face = `x>=0?0:1`. Otherwise if `ay>=az`, face = `y>=0?2:3`. Otherwise face = `z>=0?4:5`. This is the tie order of `DominantFace` (`VoyagerWorld.cpp:88-94`).
- **Face frame (d,a,b)**, matching `FaceUV` (`:73-87`):

  | Face | (d, a, b) |
  |---|---|
  | 0 | (x, y, z) |
  | 1 | (âˆ’x, âˆ’y, z) |
  | 2 | (y, âˆ’x, z) |
  | 3 | (âˆ’y, x, z) |
  | 4 | (z, x, y) |
  | 5 | (âˆ’z, x, âˆ’y) |

- **Index.** `cx = min(8191, ((a+d)Â·4096)/d)`, and likewise for `cy`. Because `0 â‰¤ a+d â‰¤ 2d`, the numerator is below 7.4e11, so i64 is enough.
- **Origin.** `(0,0,0)` returns false.

**Primitive (capsule).**
- `struct ExcavationPrimitive { i32 ax, ay, az; i16 dx, dy, dz; u16 radiusCm; ExcavationKind kind; }`, with `enum class ExcavationKind : u8 { Crater = 0, Tunnel = 1, Merged = 2 }`.
- The segment runs from a to b = a + d. With d = 0 the primitive is a sphere.
- The owner cell is `CellOf(a)`.

**Packed form.** 5 i32 fields per primitive (20 B):

| Field | Content |
|---|---|
| F0, F1, F2 | ax, ay, az |
| F3 | `u16(dx)<<16 \| u16(dy)` |
| F4 | `u16(dz)<<16 \| radius (13 bits) \| kind<<13` (2 bits); bit 15 must be 0 |

**Cell.** `struct ExcavationCell { u32 key = 0; i32 count = 0; std::array<ExcavationPrimitive,256> primitives{}; }`.
- This is only a mutation and validation workspace, about 5.2 KB on the stack.
- The host stores cells as packed `countÂ·5` arrays (Â§5.1).
- Revision is host-side.

**Digest.** `u64 ExcavationCellDigest(const ExcavationCell&)`: `lc::Hasher` (FNV-1a 64, `Core.h:140-174`) over key, count and packed fields in slot order. Per-cell caching follows D-027.

### 2.3 Constants

| Name | Value | Reason |
|---|---|---|
| `ExcavationMaxPrimitives` | 256, i.e. 1,280 fields | Same bound as breaches. The merge ranking scans 32,640 pairs. Far below the 65,535-element replication limit. |
| `ExcavationMinRadiusCm` / `MaxCutRadiusCm` | 25 / 2,000 | Command range |
| `ExcavationMergeRadiusCm` / `MergeLengthCm` | 2,000 / 8,000 | Preferred cover limits |
| `ExcavationMaxRadiusCm` / `MaxLengthCm` | 6,000 / 16,000 | Escalated cover limits, and the record validity limit. Radius fits 13 bits. |
| `ExcavationChainLengthCm` / `ChainGrowthCm` | 1,600 / 12 | Tool-tunnel extension |
| `ExcavationMergeCandidates` | 64 | Exact covers tried per merge |
| `ExcavationCutFloorDepthCm` | 290,000 | Cut floor at R âˆ’ 2.9 km, above the SkyAtmosphere ground at R âˆ’ 3 km (`VoyagerWorld.cpp:651`) |
| `ExcavationRecordFloorDepthCm` | 295,000 | 50 m of slack for merged covers |
| `ExcavationMaxAboveDatumCm` | 226,000 | Terrain amplitude 223,500 cm (`VoyagerData.h:54-57`) plus margin |
| Planet radius | 60,000,000-90,000,000, a multiple of 100,000 | `VoyagerData.h:37-38` |

**`ExcavationLimits`** (from host JSON, re-validated by `ValidExcavationLimits`):
- `maxDepthBelowSurfaceCm`: default 40,000, valid range [1,000, 290,000].

### 2.4 Rules

**Validation.** `ValidExcavationPrimitive(R, p)` requires all of the following:
- radius in [25, 6,000], `kind â‰¤ 2`, reserved bit 0;
- |d|Â² â‰¤ 16,000Â²;
- `min(|a|,|b|) âˆ’ r âˆ’ 1 â‰¥ R âˆ’ 295,000`. The extra 1 cm covers chord sag over 160 m, which is 0.05 cm at R = 600 km.
- `min(|a|,|b|) âˆ’ r â‰¤ R + 226,000`.

`ValidExcavationCell` additionally requires `count âˆˆ [0,256]` and `CellOf(a) == key` for every primitive.

**`ApplyExcavationCut`.** Its signature is `template<class Protect> ExcavationCutResult ApplyExcavationCut(ExcavationCell& cell, std::span<const ExcavationPrimitive> nearby, i32 planetRadiusCm, const ExcavationLimits&, const ExcavationCut& cut, const Protect& isProtected)`, where `cut = {x,y,z, radiusCm, surfaceRadiusCm, kind âˆˆ {Crater, Tunnel}}`. `nearby` must include the cell's own primitives. The steps, in order:

1. **Validate.** Planet radius, radius in [25, 2,000], `|surface âˆ’ R| â‰¤ 226,000`, kind, and `CellOf(centre) == cell.key`. Failures return `Invalid` or `WrongCell` without mutation.
2. **Clamp.** With `m = isqrt(|c|Â²)`:
   - if `m âˆ’ r < R âˆ’ 290,000`, then `r â† m âˆ’ (R âˆ’ 290,000) âˆ’ 1`;
   - if `m âˆ’ r < surface âˆ’ maxDepthBelowSurface`, then `r â† m âˆ’ (surface âˆ’ maxDepth) âˆ’ 1`.
   - If `r < 25`, return `BelowFloor` or `TooDeep`.
3. **Removed solid.**
   - Sample an integer lattice of step `s = max(10, âŒˆ2r/9âŒ‰)`, at most 9Â³ = 729 points.
   - A point counts when it is inside the cut sphere, satisfies `|q|Â² < surfaceÂ²`, and is carved by no nearby primitive. Primitives are AABB-prefiltered once per cut, with an early exit per point.
   - `removedSolidCm3 = countÂ·sÂ³`. A count of 0 returns `NoSolid`, with no revision and no edit.
   - One rule therefore covers air bursts, idempotent re-cuts, and zero value from existing voids.
   - Limitation: rock slivers thinner than the step (at most 98 cm for every A1 radius of 440 cm or less) can survive a cut that removes nothing else.
4. **Chain** (kind Tunnel only; stored data only).
   - Scan slots in ascending order for the first `T` with `T.kind == Tunnel`, `r â‰¤ T.r â‰¤ r + 12`, `|c âˆ’ b_T| â‰¤ T.r` and `|c âˆ’ a_T| â‰¤ 1,600`.
   - Proposal: capsule `(a_T, c)` with `r' = T.r + dev`, where `dev = âŒˆdist(b_T, seg(a_T, c))âŒ‰`, computed exactly as the smallest `k` with `kÂ²Â·|câˆ’a|Â² â‰¥ |bâˆ’a|Â²|câˆ’a|Â² âˆ’ dotÂ²`.
   - Accept when `r' â‰¤ r + 12`, the result is a valid primitive, and `!isProtected(proposal)`. The slot is overwritten, one slot write, and the result is `Extended`.
   - Containment: by convexity of the distance to `seg(a_T,c)`, the old capsule lies inside `capsule(a_T, c, T.r + dev)`, and the new sphere lies inside it because `T.r â‰¥ r`. Nothing is restored.
   - Because candidacy reads only stored fields, pack â†’ restore â†’ continue matches uninterrupted play.
5. **Append.** If `count == 256`, run `MergeCheapestExcavationPair` first. If it fails, return `Saturated` with no mutation. Otherwise append at `count`: `Applied`, at most 3 slot writes including the merge.

**`MergeCheapestExcavationPair(cell, R, isProtected, writes)`.** *S1 amendment: steps 1 and 3 changed. The rule as first written refused 2,882 of 10,000 stress cuts and grew covers to 60 m; see `docs/phases/VOYAGER_EXCAVATION.md`, S1.*
1. **Rank.** Rank all pairs `i<j` by the volume their union AABB adds to the larger AABB (containment ranks at 0), then by union volume, then by lowest `(i,j)`. Keep the best 64 in a fixed-size max-heap.
2. **Covers, pass 1 then pass 2.** Pass 1 uses the preferred limits (2,000 / 8,000); pass 2 uses the escalated limits (6,000 / 16,000). Each candidate offers these covers:
   - **(a) Containment.** If one primitive contains the other (both inner endpoints within `outer.r − inner.r` of the outer segment), keep the outer unchanged, including its kind.
   - **(b) Farthest-pair capsule.** Take the farthest pair among the four endpoints, with radius `max_e(⌈dist(e, seg)⌉ + r_e) + 1`. Try both orientations so the anchor lies in the cell.
   - **(c) Enclosing sphere.** Use the integer enclosing sphere of the two bounding spheres, with 2 cm slack, if its centre lies in the cell.
3. **Accept.** A cover is acceptable when it is a valid primitive within the pass limits, has `CellOf(anchor) == key`, and `!isProtected(cover)`. Of all acceptable covers of all 64 candidates, take the one whose volume proxy `4r³+3r²L` exceeds the larger of its pair's by the least; ties keep the earlier candidate and cover.
4. **Write.** Put the cover in slot `i` (kind `Merged` unless containment kept the outer), swap-remove the last primitive into slot `j`, and set `count−1`. That is at most 2 slot writes. The cover contains both originals, so nothing is restored.
5. **Failure.** If no candidate passes, return false, which surfaces as `Saturated` with no mutation.
   - S1 measured no refusal in any history tested, including 10,000 cuts up to 20 m wide in one cell. Protection or the floor can still block every candidate.
   - Audits `FULL_CELL_NEVER_REFUSES` and `FULL_CELL_REFUSALS_ZERO` assert it.

**`RestoreExcavationCell(ExcavationCell& out, i32 R, u32 key, std::span<const i32> fields)`.**
- Rejects the whole cell, leaving `out` unchanged, when the field count is not a multiple of 5 or exceeds 1,280, or when any primitive is invalid or outside the cell.
- Validates a candidate first, then commits (the `RestoreStructure` pattern, `BuildingStructure.h:158`).

**System compaction** is host-driven (Â§5.1). It calls `MergeCheapestExcavationPair` on one cell per applied cut. No new rule is needed.

### 2.5 Signatures

```cpp
namespace lc {
inline u64  ExcavationIsqrt(u64 v);
inline u32  ExcavationCellKey(i32 planet, i32 face, i32 x, i32 y);
inline i32  ExcavationKeyPlanet(u32), ExcavationKeyFace(u32), ExcavationKeyX(u32), ExcavationKeyY(u32);
inline bool ExcavationCellOf(i32 planet, i32 x, i32 y, i32 z, u32& key);
inline void ExcavationBounds(const ExcavationPrimitive&, std::array<i32,3>& lo, std::array<i32,3>& hi);
inline bool ExcavationInside(const ExcavationPrimitive&, i32 x, i32 y, i32 z);      // AABB reject, exact i64
inline bool ExcavationCarved(std::span<const ExcavationPrimitive>, i32 x, i32 y, i32 z);
inline bool ValidExcavationLimits(const ExcavationLimits&);
inline bool ValidExcavationPrimitive(i32 planetRadiusCm, const ExcavationPrimitive&);
inline bool ValidExcavationCell(i32 planetRadiusCm, const ExcavationCell&);
inline u64  ExcavationCellDigest(const ExcavationCell&);
template<class Protect> ExcavationCutResult ApplyExcavationCut(ExcavationCell&, std::span<const ExcavationPrimitive> nearby,
    i32 planetRadiusCm, const ExcavationLimits&, const ExcavationCut&, const Protect& isProtected);
template<class Protect> bool MergeCheapestExcavationPair(ExcavationCell&, i32 planetRadiusCm, const Protect&, ExcavationWrites&);
inline void PackExcavationPrimitive(const ExcavationPrimitive&, i32* out5);
inline ExcavationPrimitive UnpackExcavationPrimitive(const i32* in5);
inline i32  PackExcavationCell(const ExcavationCell&, std::span<i32> out);            // returns count*5
inline bool RestoreExcavationCell(ExcavationCell& out, i32 planetRadiusCm, u32 key, std::span<const i32> fields);
}
// ExcavationCutResult { ExcavationOutcome outcome; i32 radiusCm; i64 removedSolidCm3; ExcavationWrites writes; }
// ExcavationOutcome { Applied, Extended, NoSolid, BelowFloor, TooDeep, Invalid, WrongCell, Saturated }
// ExcavationWrites  { std::array<i16,3> slots; i32 countAfter; }
```

### 2.6 What the host quantizes and passes in

| Input | Host computation |
|---|---|
| `planetRadiusCm` | `int32(Voyager::PlanetRadius)`, which is exact |
| Cut centre | `FMath::RoundToInt64(World âˆ’ PlanetCenter)`; reject values outside Â±2Â³Â¹ |
| `radiusCm` | After the protected-volume shrink (Â§4.2), rounded down |
| `surfaceRadiusCm` | `RoundToInt(R + TerrainHeight(dir(centre)))` |
| `nearby` | Primitives from the L15 bucket index (Â§5.1) whose AABB meets the cut AABB, gathered into a reserved host scratch array |
| `isProtected` | A functor over the conservative bounding sphere (`mid(a,b)`, `|d|/2 + r`) against the Â§4.2 volumes |
| Limits | `Content/CityData/excavation.json`, clamped, then `ValidExcavationLimits` |

**Authority.** Cut centres come from server float traces and detonations, so they are not bit-reproducible across machines. **Only the recorded integers are authoritative**, which is the D-047 model: the authority applies cuts from one FIFO in sequence order, and replicas restore whole cells and never re-run the rules.

### 2.7 Allocation and overflow guarantees

**No allocation.** Every function works on caller spans and fixed arrays, so I5 holds.

**Integer headroom:**
- **Capsule point test.** After the AABB reject, `|pâˆ’a| â‰¤ 22,000`, so `|pâˆ’a|Â²Â·|d|Â² â‰¤ 4.84e8Â·2.56e8 = 1.24e17` and `rÂ²|d|Â² â‰¤ 9.2e15`, both below the i64 maximum of 9.22e18.
- **Radial terms.** `|a|Â² â‰¤ 8.2e15`.
- **Cell index numerator.** Below 7.4e11.

### 2.8 Pure tests (`test_excavation.cpp`, `LC_TEST`)

**Addressing and geometry**
1. `excavation_cell_of_known_answers`: faces, edges, corners, ties and all six sign cases.
2. `excavation_cell_centres_round_trip_all_faces`: integer cell-centre directions map back to their own cell.
3. `excavation_capsule_inside_exact`: sphere, endpoints, interior, and the i64 extremes.

**Cut rules**
4. `excavation_cut_in_air_is_no_change`
5. `excavation_repeated_cut_is_no_solid`
6. `excavation_floor_and_depth_limit_clamp_then_refuse`

**Chaining**
7. `excavation_colinear_tool_line_chains`: 31 colinear r=110 cuts at 55 cm pitch give **exactly 2** primitives, because the 31st exceeds 1,600 cm. Every centre is carved.
8. `excavation_jittered_tool_line_stays_small`: 36 cuts with ±5 cm jitter give ≤ 13 primitives (S1 measured 7–13 over 4,000 seeds; the first estimate of ≤ 8 was wrong), no chained capsule wider than r + 12, and every centre is carved.
9. `excavation_chain_never_restores`: a random walk checked against a probe lattice; the carved set only grows.

**Merging**
10. `excavation_full_cell_merge_never_restores`: 256 cuts plus 1,000 craters spread over depth.
11. `excavation_full_cell_never_refuses_without_protection`
12. `excavation_merge_respects_protection_floor_and_cell`: a half-space functor, the floor, and anchors near the boundary. `Saturated` leaves the cell byte-identical.
13. `excavation_merge_writes_at_most_two_slots`
14. `excavation_merge_tie_breaks_lowest_pair`

**Restore and determinism**
15. `excavation_restore_all_or_nothing`: field count, wrong cell, kind, reserved bit, and one bad primitive out of 256.
16. `excavation_pack_restore_continue_identically`: 10k SplitMix64 cuts, packed and restored at 5k, with digests equal to an uninterrupted run.
17. `excavation_removed_volume_counts_only_new_solid`
18. `excavation_integer_bounds_at_extremes`: R = 90,000,000, at maximum radius and length, at both floor and ceiling.
19. `excavation_operations_allocation_free`: `NoAllocScope` (`Core.h:200`) around cut, merge, pack, restore and carved, with no `LC_CHECK` inside the scope.
20. `excavation_seeded_sequence_digest_anchor`: 500 cuts reach a frozen digest.

**Merge quality** (added in S1)
- `excavation_busy_cell_merges_stay_compact`: 600 surface craters, no refusal, over-carve ≤ 1.5×.

**Landing**
21. `landing_excavated_ground_is_refused`

Quick CI goes from 225 to 247 tests.

---

## 3. Presentation (Riftbound)

### 3.1 Grid

| Quantity | Value |
|---|---|
| Column | L17 node, `PatchKey(P,F,17,X,Y)` (`VoyagerWorld.cpp:42-46`). Width 915-1,373 cm at face centre; minimum corner width 374-560 cm. |
| Lateral lattice | 32Ã—32 cells per column: `u = âˆ’1 + iÂ·2/2Â²Â²`. This is dyadic and bit-identical to `U0 + Span*X/N` in `GeneratePatch` (`:202-211`). Cube-edge points coincide bitwise: face 0 at U=1 and face 2 at U=âˆ’1 both build `FVector(1,1,V)` (`:65,67`). |
| Radial layer | `T = R >> 21`: 28 cm at R = 600 km, 42 cm at R = 900 km. This equals the face-centre lateral pitch. |
| Chunk | One column Ã— 32 layers = 896-1,344 cm of radius. Layer index `kc = floor((râˆ’R)/(32T))`, range âˆ’330..+253. |
| Chunk key (u64) | bit 63 tag, planet bits 60-62, face 57-59, X 40-56, Y 23-39, `kc+2048` bits 11-22, part index bits 0-2 |
| Component origin | The L17 patch origin `SurfacePoint(PatchDirection(K))` (`:204`) for every chunk and seal of the column, so texture alignment matches the patch (`:445-447`) |
| Sink | `UProceduralMeshComponent` behind `IVoyagerChunkSink` (`Create`, `Upload`, `IsCookReady`, `SetLive`, `Retire`), the D-004 boundary. PMC is kept because it is proven here, needs no module change (R11) and raycasts double-sided (`ProceduralMeshComponent.cpp:1020`). |

A1 whole-column presentation is exact because the A1 depth limit is 400 m below the local surface (O3). That is 30-45 chunks for a full-depth shaft column. A2's full 2.9 km requires banded vertical presentation with lateral seals (Â§8 A2).

### 3.2 Coverage (INV-2)

**Rule.** A column is covered when any primitive's bounding sphere, inflated by M = 150 cm, can intersect its radial prism.

**Host computation**, in deterministic doubles and identical on every peer:
1. For each face whose axis component is positive over the inflated sphere's AABB, compute the UV range from the 8 corners. `U = u/D` is monotone in u and in D for D > 0.
2. Map the range to L17 column index ranges.

The test is conservative: it may cover extra columns, which costs work but is never unsafe.

**Why M = 150 cm:**
- Chord sag is at most 3 cm *(est.)*.
- The normal apron is 1 layer, at most 42 cm.
- The capsule radius is 34 cm.
- The next column is covered while the dig face is still about 1.5 m from its wall.

**Consequences:**
- **Wall samples.** Every lattice sample on a wall facing an uncovered column is purely analytic, so the voxel wall polyline equals the patch edge.
- **Skirts.** Every skirt (`:234-252`) lies in a wall plane at least M from open space, including 10-15 m L12 skirts.

### 3.3 Density (host doubles; positive = solid)

```
D(p) = min( Hs(dir) âˆ’ |p| ,  min_i ( dist(p, seg_i) âˆ’ r_i ) )     Hs = R + TerrainHeight(dir)
```

- `Hs` is evaluated once per lattice column, 35Â² = 1,225 calls per chunk with the apron. `TerrainHeight` is pure and already runs on pool threads through `GeneratePatch`.
- Only primitives whose AABB meets the chunk's bounds inflated by 2 layers are tested.
- The radial term is linear in r, so a radial edge crossing lands exactly on `dirÂ·Hs`.
- There is no floor term: primitives are validated above the record floor.

### 3.4 Mesher: face-consistent marching cubes (`VoyagerExcavationMesher.h`)

**Form.** Plain C++20 with no Unreal types. Inputs are sample positions and densities as `std::span<const double>`. Outputs are value arrays. Compiled standalone by `Scripts/ExcavationMesherHarness` (precedent: `Scripts/CityPlanHarness`, `README.md:1-30`).

**Table, generated once from a rule:**
1. On each cube face, pair the edge crossings. An ambiguous face with 4 crossings always keeps **solid corners connected**. This is conservative: no pinholes in thin rock.
2. Orient the segments with solid on one consistent side.
3. Chain them into loops. Each crossing edge belongs to exactly two faces.
4. Fan-triangulate each loop, with triangles facing air (`M_NatureTerrain` is one-sided).

Face pairing depends only on the face's 4 corners, so both chunks sharing a face produce the same segments. This gives watertightness by construction.

**Vertices.**
- `t = Dâ‚€/(Dâ‚€âˆ’Dâ‚)`, always interpolated from the lower lattice index to the higher, so shared edges produce identical doubles.
- Welding is keyed by `(cell, axis)`.
- Triangles with repeated indices or areaÂ² < 1e-8 cmâ´ are dropped. The PMC would otherwise warn on each one (`ProceduralMeshComponent.cpp:594-606`).

**Attributes.**
- **Normals:** central differences of D on the 35Â³ apron, interpolated by `t`.
- **UVs:** `((i + tÂ·di)/32, (j + tÂ·dj)/32)`, as on an L17 patch.
- **Colours:** none in A1. The existing material already blends triplanar rock by slope (`bootstrap_voyager_nature.py:612-628`), so crater walls and tunnel walls and ceilings render as rock and tunnel floors as ground.
- **Dedicated server:** positions and indices only.

**Output.** `FVoyagerVoxelChunkMesh { Key, ContentDigest, Origin, Vertices, Normals, UVs, Indices }`, a value struct like `FVoyagerPatchMesh` (`VoyagerWorld.h:28-38`).

**Triangle cap.** A chunk above `MaxComponentTriangles` (set from S0; placeholder 8,000) is emitted as up to 8 octant parts of 16Â³, each its own component. This bounds any single `CreateMeshSection` copy.

**Seal mesher.** `BuildWallSeal(mask, lattice positions, surface polyline)`:
- emits double-wound quads (like the patch skirts, `:247-248`) over the flagged wall cells, dilated by one cell;
- clips the top vertices to the `Hs` polyline wherever a cell straddles the surface.
- At most about 33 Ã— layers cells per wall.

### 3.5 Seams and seals

| Boundary | Result |
|---|---|
| Voxel â†” voxel, same generation | Shared lattice samples and a face-consistent table give a watertight seam, including across cube edges and corners. |
| Voxel â†” L17 patch | Wall samples are analytic (INV-2). Radial crossings sit exactly on patch vertices; lateral crossings lie on the patch-edge chord within about 1e-5 cm *(est.)*. Patch skirts close the float-level T-junctions. |
| Voxel â†” L18 or coarser patch | Neighbours never straddle a covered column, because ancestors are force-split (Â§3.6). T-junction chord error is â‰¤ ~1.6 cm at L12 *(est.)*. Skirts close it and are buried by INV-2. |
| Voxel â†” voxel, different generations | **Wall seal** |
| Voxel â†” covered lid (not presented) | **Wall seal** |

**Wall digest.** For wall (A,B): FNV over the sorted packed fields of primitives whose bounds meet the wall plane region inflated by M, across the full radial range. An unpresented column's lid has the digest of âˆ….

**When a seal exists.** After any commit, a seal exists on every wall where `digest(A presented) â‰  digest(B presented)`. Its geometry depends on both sides' presented snapshots:
- **A-side sample:** air under A's primitives.
- **B-side sample:** solid under B's primitives, or under the lid when B is not presented.
- **Flagged cells:** those with any corner that is A-air and B-solid, dilated by one cell and clipped to `Hs`.
- **Both sides carved inconsistently:** two seals, one per side.

**Why seals close every gap.**
- **Consistent and uncovered walls.** A wall whose two sides agree is continuous by construction. An uncovered neighbour has digest âˆ… and no carved space within M (INV-2), so it needs no seal.
- **Diagonal neighbours.** They touch only along a vertical corner line. That line is covered by the seals of the two walls meeting at it, and a capsule cannot pass through a line.

**Seals and peers.** Seals are named `Seal_<columnKey>_<wall>_<digestA^digestB>`. They may differ between peers only at presentation boundaries. A pawn standing on a seal's top edge on one peer and not another produces an unresolved absolute base, which is tolerated (Â§1.4 item 11) and audited.

### 3.6 Heightfield integration (`VoyagerWorld.cpp`)

**Constants.**
- `MaxResidentPatches` rises from 1,500 to 2,100 (`:35`).
- New `MaxForcedPatchNodes = 600`. Ordinary LOD stays at 350 nodes per view (`:34`, `:400`), so the resident total is at most 30 + 4Ã—350 + 600 = 2,030.

**Forced sets.** `ForcedColumns` = targeted âˆª presented âˆª building. `ForcedNodes` = for each forced column, the 4 children of each of its ancestors at levels 0-16.

**`EvaluateLOD` (`:384-431`).**
- `Score` returns 0 for L17 keys in `ForcedColumns`, so covered columns never split to L18.
- After the greedy loop (`:414`), `InjectForcedNodes()` adds nearest columns first until the forced allowance is spent. Columns beyond it are dropped from targets this pass and stay lids.
- `DesiredOrder` keeps the ancestor-first sort (`:415-426`).
- Forced nodes are in `DesiredNodes`, so the removal loop (`:427-429`) never retires them.

**`InstallPatch(FVoyagerPatchMesh&&, bool bAsyncCook)` (`:432-461`).**
- Returns `false` on the refusal at `:434`, logged as `VOYAGER EXCAVATION FORCED_BUDGET_EXHAUSTED`, rate-limited to 1 Hz.
- Sets `bUseAsyncCooking = bAsyncCook` (`:453`).
- For async installs with `bCollision`, it records `SetupBeforeUpload = ProcMeshBodySetup` immediately before `CreateMeshSection` and sets `bCookPending`.
- `StreamPatches` (`:475`) passes `ForcedNodes.Contains(Key)`.
- The arrival build (`:353`) stays synchronous.
- Ordinary LOD installs are unchanged.

**`IsPatchReady(Chunk)`** is true when any of these holds:
- `!bCookPending`;
- `!bCollision`, since L<12 patches have no collision (`:205`);
- `Setup != SetupBeforeUpload && Setup->bCreatedPhysicsMeshes && Setup->TriMeshGeometries.Num() > 0`.

There is no body check, because patches install with `NoCollision` (`:450`).

**`ShowBranch` (`:493-509`).**
- `bChildrenReady` also requires `IsPatchReady(child)` (`:499`).
- At an L17 key whose column is **presented**: hide the patch (visibility and `NoCollision` together, as at `:504-505`), recurse with `bParentVisible = false`, and return.

**Presentation precondition.** A column may be committed as presented only when its whole forced chain is installed and `IsPatchReady`. The chain is pinned while presented, so ancestors stay hidden and the L17 patch is cooked and ready for the reverse swap.

**`RebuildNow` / `ClearScene` (`:319-376`).** Dispose all chunks and seals and reset presenter state. Records re-present asynchronously. Every spawn point is protected (Â§4.2).

### 3.7 Build, cook and commit (INV-1)

**Presenter tick.** The presenter runs **every frame** from `UVoyagerExcavationSubsystem::Tick` through `AVoyagerWorld::TickExcavationPresenter(Delta)`. `AVoyagerWorld` ticks only at 0.04 s (`:262`), which cannot hold per-frame budgets. Coverage, targets and forced sets update with `EvaluateLOD` every 0.24 s (`:298`), and immediately when records change.

**Column state.**
- Presented generation: `Lid`, or `Voxel{snapshot, chunk digests, wall digests}`.
- At most one pending build generation: `Lid` for a retire, or `Voxel`.

**Jobs.**
- A dirty targeted column with no pending build gets a job capturing only immutable values: `TSharedRef<const TArray<lc::ExcavationPrimitive>>` for its prism + M, System, Planet, column key, and the visual/collision flags (R10).
- The job surveys `Hs` min/max, lists layers with sign changes (surface layers âˆª layers meeting primitive AABBs Â± 1), samples density, meshes, and returns only chunks whose content digest changed.
- `MaxExcavationJobs = 3` run in a separate lane from the 4 patch jobs (`:36`).
- Results are consumed at the FIFO head in enqueue order, never in `IsReady` order as `:470-477` does.

**Install** (budget `InstallBudgetMs` from S0, placeholder 0.8 ms per frame). For each result chunk, create a component via `Component<T>` (`:127-136`), named `Vox_<chunkKey hex>_<digest hex>_<part>`, with:
- `BlockAll` profile, then object type `ECC_WorldStatic`;
- **`SetCollisionResponseToAllChannels(ECR_Ignore)`** and `SetCollisionEnabled(QueryAndPhysics)`;
- `SetGenerateOverlapEvents(false)` and `SetCanEverAffectNavigation(false)`;
- `bUseComplexAsSimpleCollision = true`, `bUseAsyncCooking = true`, Static mobility;
- `SetVisibility(false)`, material `GroundMaterials[planet]` (`:455`) and custom primitive data 0 (`:445-447`);
- `RegisterComponent()`; record `SetupBeforeUpload = ProcMeshBodySetup`; then `CreateMeshSection_LinearColor(..., bCreateCollision=true)`.

At most `MaxInFlightCooks` (from S0) components cook at once. That bounds how many engine `FinishPhysicsAsyncCook` â†’ `RecreatePhysicsState` calls (`ProceduralMeshComponent.cpp:1103-1104`) can land in one frame.

**Inert bodies are safe.** Every Voyager channel query ignores them. The only object-type query (`VoyagerShip.cpp:123-126`) already ignores every non-settlement actor, including `AVoyagerWorld`.

**Readiness** (chunks and seals):

```cpp
Pmc->ProcMeshBodySetup && Pmc->ProcMeshBodySetup != SetupBeforeUpload
  && Pmc->ProcMeshBodySetup->bCreatedPhysicsMeshes && Pmc->ProcMeshBodySetup->TriMeshGeometries.Num() > 0
  && Pmc->GetBodyInstance() && Pmc->GetBodyInstance()->IsValidBodyInstance()
```

(`BodySetup.h:228, 278`; `BodyInstance.h:1184`.)
- Timeout 5 s, then rebuild.
- After 3 failures the column is marked `Failed`: it stays a lid and never commits, `ERROR VOYAGER EXCAVATION COOK FAILED` is logged, and the audit fails.

**Planner** (once per frame, one group at most):

1. **Commit last frame's group.** If a group was pre-shown last frame, commit it now:
   - flip its new chunks and seals to `ECR_Block`;
   - flip replaced chunks and obsolete seals to `ECR_Ignore` and `SetVisibility(false)`, and queue them for disposal;
   - update presented state and call `UpdatePatchVisibility()`, which hides newly presented L17 patches and shows retired ones in the same frame;
   - broadcast `OnExcavationPresented(Planet, Bounds)`.
2. **Seed.** Choose the nearest column (to any view) whose pending build is fully cook-ready and whose forced chain is ready.
3. **Grow.** Breadth-first in distance order, add ready neighbours whose pending wall digest on the shared wall equals the seed side's. Stop before the group's flip count (new + replaced chunks + seal adds and removals) exceeds `CommitMaxFlips` (from S0).
   - A single column is never split. If one column alone exceeds the cap, it commits whole and is logged. In A1 this is bounded at about 45 chunks by the depth limit.
4. **Needed seals.** For every wall (g âˆˆ G, n âˆ‰ G), compare `digest(g pending)` with `digest(n presented)`. If they differ, the seal `(wall, dg, dn)` must exist and be cooked.
   - **Missing seal, neighbour close behind:** if n itself has a pending build with the same wall digest, less than `SealWaitMs = 150` old, skip G this frame.
   - **Missing seal otherwise:** enqueue a seal job (a tiny worker job) and skip G.
   - **All seals cooked:** **pre-show** G's visual chunks and seals (`SetVisibility(true)`, within `PreShowTriangleBudget`) and commit next frame.
   - **No visible components** (dedicated server, or remote-only columns on a listen server): commit in the same frame.
5. **Dispose.** Retire at most 4 queued components per frame (`Dispose`, `:137-150`).

**Retires use the same machinery.** A pending generation of `Lid` has wall digests of âˆ…, so walls toward still-presented carved neighbours get seals before the retire commits.

**Why the planner is live and bounded.**
- **Liveness.** Each column commits its *latest complete* build and then starts the next. Nothing cooked is discarded as stale, so a continuously dug face advances at least once per build cycle. Subtractive edits make every newer commit a superset.
- **Bounded commits.** Group size is capped by construction, and seals make any split safe.
- **Stable pre-show.** One group per frame means the neighbour state a seal was built against cannot change between pre-show and commit.
- **Pre-show cost.** For one frame, pre-shown chunks overlap the geometry they replace. Where content is unchanged the geometry is identical; elsewhere the old lid or chunk still covers the new hole. Proxy creation (`ProceduralMeshComponent.cpp:101-141`) therefore lands on the pre-show frame, not the commit frame.
- **Frame-delta gate.** The audit gates every presenter frame on frame delta against the median, so deferred proxy and cook-finish work is counted.

### 3.8 Streaming, caps and network modes

| Setting | Value |
|---|---|
| Views | Authority: all pawns (`GatherViews`, `:303-311`, up to 4, `VoyagerGameMode.cpp:126`). Client: the local pawn. |
| Stream in / out | 30,000 / 36,000 cm (3D distance from a view to the column's surface centre point or to any primitive AABB meeting the column) |
| Per-view cap | Nearest `MaxPresentedChunksPerView` (S0; placeholder 192) by distance, then key. Columns within 30 m of a pawn are **pinned**: if they alone exceed the cap, the cap grows for that view and the event is logged. |
| Totals | Client: per-view cap, `ClientChunkMiB` (placeholder 192). Server: per-view cap Ã— views, `ServerChunkMiB` (placeholder 384), counting measured section and collision bytes. The farthest unpinned columns are evicted. |
| Dedicated server | Collision data only (positions and indices); never visible |
| Listen server | Every chunk carries full vertex data, but only chunks within stream-in of the **local** view are ever made visible. Remote-only chunks stay hidden, so they have no scene proxy and cost no draw calls. |
| Client presentation superset | When records agree and the server memory cap does not bind, the server's presented set contains each client's, because both use the same nearest-N rule per view. Divergence is limited to boundaries far from that client's pawn. |

**Memory.** `FProcMeshVertex` stores about 150 B per vertex whatever fields are filled (`ProceduralMeshComponent.h:51-87`). So hiding does not save CPU memory; it saves proxies, GPU buffers and draw calls.

### 3.9 Presented-snapshot queries (`VoyagerExcavationField.h/.cpp`; `AVoyagerWorld` wrappers)

For a point, find its L17 column in doubles (`DominantFace`, `FaceUV`). If the column is presented, use its presented primitive list; otherwise use the analytic field. With no bucket entry within reach, every query returns today's analytic answer, so untouched wilderness costs nothing extra.

- **`double SolidDepthCm(Planet, FVector)`:** D at the point.
- **`bool GroundBelow(Planet, FVector From, double UpCm, double DownCm, FVector& Out)`:** radial march in T/2 steps, then 8 bisections.
- **`bool TopSurface(Planet, FVector Dir, FVector& Out)`:** from `Hs+1` down through carved space to the first solid point, i.e. the open-sky floor.
- **`bool IsCarvedAuthoritative(Planet, FVector)`:** the subsystem registry through `lc::ExcavationCarved`.
- **`bool IsExcavationHold(FVector PawnLocation)`:** true when the pawn is within 150 cm of a column that is targeted but not presented on this machine and holds primitives within 300 cm of the pawn.

### 3.10 Lighting underground (A1, code only)

The renderer has no GI, no Lumen and no virtual shadow maps (`Config/DefaultEngine.ini:11-13`), and runtime meshes have no distance fields (D-003). Darkness is therefore authored.

**Enclosure factor `E`**, in `AVoyagerWorld::UpdateAtmosphere` (`:623`).
- Placed **before** the early return at `:647`.
- `E = clamp((TopSurface(eyeDir) âˆ’ |eye| âˆ’ 300)/1200, 0, 1)`, smoothed over 0.4 s.
- Consumers:
  - **Skylight** (`:582-586`): intensity Ã— (1 âˆ’ 0.92E).
  - **`StellarAmbient` fill** (`:538-546`, promoted to a member): 0.12 Ã— (1 âˆ’ E).
  - **Ocean shell** (`:770-795`, stored as `OceanShells` per planet): the nearest planet's shell is hidden when `E > 0.5` or the eye is below `SeaRadius + 5,000` cm.
- The realism audit's single-SkyLight contract is unchanged (`VoyagerRealismAudit.cpp:117-118`).

**Headlamp.** A local-only, unshadowed `USpotLightComponent` on the explorer camera, created in the suit build (`VoyagerCharacter.cpp:77-95`) only for the locally controlled pawn. It turns on at `E > 0.3`. It is not replicated in A1.

**Sun.** Cascaded sun shadows (`:528-529`) already occlude through visible chunks.

---

## 4. Gameplay integration

### 4.1 Cut queue and triggers

**The queue.** All cuts enter one authority FIFO in `UVoyagerExcavationSubsystem::QueueCut(FVoyagerExcavationCutRequest)`.
- **Per frame:** at most 8 commits and at most 1.0 ms, measured.
- **Capacity:** 1,024 queued. Overflow is dropped with `ERROR` and fails the audit; at most about 25 cuts/s are possible against 480/s of drain *(est.)*.
- **Guards:** `State->bTransitioning`, active system, and not the city planet (`VoyagerDestruction.cpp:330` pattern).

**Applying a cut.**
1. Compute the protection shrink.
2. Compute `surfaceRadiusCm`.
3. Collect `nearby` from the L15 buckets.
4. Unpack the cell to a stack workspace and call `lc::ApplyExcavationCut`.
5. Pack into a new `TSharedRef<const TArray<int32>>`, bump the revision, and update the digest, bucket index and cell actor.
6. Broadcast `OnExcavationChanged(System, Planet, Bounds)`.
7. Undermine crystals and request a debounced save.

**Triggers:**

| Trigger | Hook | Cut |
|---|---|---|
| **Extraction tool** | `ServerMine_Implementation` (`VoyagerCharacter.cpp:340-361`). After the existing trace (`:355`) and victim handling (`:356-359`), with `!bWeaponMode`: if the trace hit nothing, or hit `AVoyagerWorld`, or hit anything beyond `dig_reach_cm = 450`, **march the authoritative density** (`IsCarvedAuthoritative` plus analytic) from the eye (`:352`, +64 cm up) in 10 cm steps up to `min(450, non-terrain hit distance)`. Using the first solid point means collision that is still cooking cannot stall digging. | Kind Tunnel, r = 110, centre = impact âˆ’ upÂ·42. The bore floor is at the feet (capsule 34/88 cm, `:63`; eye +64, `:276`) and its top is 220 cm up. Consecutive centres about 102 cm apart chain. |
| Tool work | Per character: `DigTarget`, `DigWork`, `LastDigTime`. Adds `dig_work_per_pulse = 20` per accepted pulse (server gate 0.19 s, `:343`). Resets when the target moves more than 55 cm or after 0.6 s idle. Commits at `dig_work_per_cut = 60` (about 0.66 s per cut, about 1.5 m/s tunnelling *(est.)*). At most 3 cuts/s per character. `UPROPERTY(Replicated, COND_OwnerOnly) uint16 DigProgressPermille` feeds the HUD. `MiningBeam(â€¦, Success)` reports accepted work. | No yield in A1 |
| **Sidearm and ship bolts** | `AVoyagerBlasterBolt::Detonate(const FVector& At, const FVector& Normal)` (`VoyagerGear.h:64`). Tick passes `Hit.ImpactNormal` (`VoyagerGear.cpp:117`). | r = `sidearm_blaster_crater_radius_cm` 140 or `ship_blaster_crater_radius_cm` 300, read by the `Bolt` loader (`:34-44`), clamped 0-2,000; 0 disables. |
| **Demolition charge** | `AVoyagerDemolitionCharge::Tick` (`VoyagerDestruction.cpp:286`) passes `GetActorUpVector()`, the placement normal (`VoyagerSurvival.cpp:131`). | r = `charge_crater_radius_cm` 440 from `destruction.json` |
| **All blasts** | `Explode(Center, Instigator, Profile, FVector ImpactNormal = ZeroVector)` (`VoyagerDestruction.h:126`). `FVoyagerBlastProfile` (`:32-39`) gains `float CraterRadius = 440`. Enqueue after the building loop (`VoyagerDestruction.cpp:490-498`) and before pawn damage (`:499`). | Kind Crater, centre = `Center âˆ’ NÂ·(0.35Â·CraterRadius + 10)`, where N is the normal or radial up. `NoSolid` is silent. Pawn damage is unchanged, so D-047 behaviour is untouched. |
| **Charge placement on terrain** | Case 7, `VoyagerSurvival.cpp:101-114`: accept a hit whose actor is `AVoyagerWorld` when it is not protected. At most 3 armed charges per controller, counted as `AVoyagerDemolitionCharge` actors whose `GetOwner()` is that controller (owner set at `:129`). Notices at `:108` and `:111` are updated. The item is preserved on refusal, which the existing transactional `Next` copy committed at `:135` already guarantees. | â€” |
| Sidearm pulse, ship laser | None | Never cut, which prevents strip-mining at range |

### 4.2 Protected volumes

The owner asked that weapons "destroy all", and D-047 removed damage ceilings. Buildings stay fully destructible. A1 still protects small slabs where the data model cannot yet represent a hole underneath:
- building frames and indices are pure seed functions of the analytic datum (`VoyagerSettlement.cpp:161-171`; `VoyagerCityPlanTests`);
- `lc::BuildingStructure` has no ground support;
- citizen routes are static;
- every spawn and recovery point uses these places (`NorthSite`, `VoyagerGameMode.cpp:60-61, 137, 198, 287, 339`; `RecoverExplorer`, `:462-466`).

| Volume | Extent |
|---|---|
| Asterion Prime | Whole planet (`Voyager::IsCityPlanet`, `VoyagerData.h:9`). New games start here (`VoyagerGameMode.cpp:105`); see owner decision O2. |
| Settlement sites | Square footprint in the site frame, half-width `CityHalfWidth` 23,700 + `protected_site_padding_cm` 3,000 (frame math as in `IsWithinSite`, `VoyagerSettlement.cpp:1154-1169`). Protected from the site's minimum sampled ground (9Ã—9 over the footprint, cached per site) âˆ’ 450 âˆ’ `protected_slab_depth_cm` 4,000 upward. Tunnels below the slab are allowed. |
| North-pole clearing | Arc radius `protected_pole_radius_cm` 8,000 around +Z, from R âˆ’ 4,000 upward. This covers the starts, ships, pad and archive (`VoyagerWorld.cpp:878-879, 918-944`). |

**Helper.** `AVoyagerSettlement::SiteProtectionDistanceCm(System, Planet, const FVector& PlanetRelative, double PaddingCm, double SlabDepthCm)` is a new static next to `IsWithinSite`. It returns a conservative lower bound on the distance from a point to the site slabs, minus 1 cm.

**Shrink and refuse.** `r' = min(r, floor(distance to nearest volume))`. If `r' < 25`, the cut is refused. Tool and charge placement notify `PROTECTED GROUND`; blasts refuse silently.

**Merges and chains.** `isProtected(primitive)` tests the conservative bounding sphere, so no cover can enter a volume (INV-6).

**Restore** re-checks protection. A violating primitive can come only from tampering or a future site retune; it is dropped and logged.

### 4.3 Safety replacements

**Rescue** (replaces `VoyagerCharacter.cpp:259-267`; authority only). Fire when any of these holds:
- **Embedded:** the capsule centre lies in a presented column, and `SolidDepthCm â‰¥ 30` at `Lâˆ’54Â·Up`, `L` and `L+54Â·Up` for 0.3 s.
- **Below the floor:** `|L| < R âˆ’ 297,000`.
- **Lid rule:** the column is not presented and `SurfaceAltitude < âˆ’300`. This is the old rule, still correct on lids.

The destination is `TopSurface(dir) + 150`, which is open by definition, so the rescue cannot ping-pong. A pawn in a tunnel is never moved.

**Movement hold** (client-side only). `UVoyagerMovementComponent::ScaleInputAcceleration` (`CharacterMovementComponent.h:2237`) returns zero, and jetpack input is cleared, while `IsExcavationHold(Location)` is true on this machine.
- The authority simulates the zero acceleration the client sends, so no server override is needed.
- `SYNCING TERRAIN` shows after 0.5 s. The hold releases after 10 s with a log line; an audit fails on that.
- Seals keep a released pawn safe.
- Edits to already-presented columns never hold, so digging does not stutter.

**Corrections.** A counter is added inside the existing `OnClientCorrectionReceived` override (`VoyagerMovement.h:37-40`).

**Debris** (`VoyagerDestruction.cpp:226`).
- Destroy when `SolidDepthCm > 250` for 1 s, or below the floor.
- `OnExcavationPresented` wakes sleeping pieces within its bounds with `SetSimulatePhysics(true)`, the pattern at `:507-511`.

**Bolt origin** (`VoyagerCharacter.cpp:153`). Trace eye â†’ eye + DirÂ·70 on `ECC_Visibility`. If blocked, launch from `eye + DirÂ·max(0, dâˆ’20)`, so the first sweep detonates at the wall.

**Landing.**
- `FindLanding` (`VoyagerLanding.cpp:35-74`) sets `groundIntact = false` when any L17 column under the footprint + 200 cm is covered in the authoritative registry. The notice reads "Ground is excavated here. Land on intact ground."
- `FindExit` (`:75-98`) also requires the candidate column to be presented or uncovered; its Â±100 cm band (`:90`) already rejects crater floors.
- `ConstrainFlightSegment` (`VoyagerShip.cpp:48-102`) is **unchanged** (Â§1.4 item 3). Ships never descend into craters. A landed ship over a new crater keeps its position (O5).

### 4.4 AI and world consumers

| Consumer | A1 change |
|---|---|
| Police on foot and cruisers (`VoyagerPolice.cpp:176-179`) | Keep the collision trace. The fallback at `:179` becomes `GroundBelow(Next, 120/200, 1,200) + 8/110`. With no ground, the unit stays where it is, so officers stop at rims and tunnel mouths. |
| Drone motion (`:205-206`) | Altitude is measured from `TopSurface`, so drones enter open craters but never tunnels. |
| Drone spawn (`VoyagerLaw.cpp:277-279`) | Accept the spawn only if `SolidDepthCm â‰¤ âˆ’100`; otherwise spawn at `TopSurface(dir(Known)) + UpÂ·1,800`. |
| Wildlife (`VoyagerWildlife.cpp:342-348`) | Ground is `GroundBelow(Candidate, 45, 1,200) + 3`, so the existing rise rule makes rims into cliffs. With no support within 30 cm, apply the swept drone fall (`VoyagerPolice.cpp:229-237`). Spawns (`VoyagerWildlife.cpp:483-489`) reject columns carved within 3 m of the surface. |
| Interest gates: citizens `VoyagerCitizen.cpp:708`, wildlife `VoyagerWildlife.cpp:511`, vegetation `VoyagerVegetation.cpp:173` | The lower bound becomes âˆ’(depth limit + 1,000 cm) when `IsCarvedAuthoritative(viewer)`; otherwise unchanged. |
| Vegetation (`GeneratePlacements`, `VoyagerVegetation.cpp:212-323`) | Skip base placements (`:238-240`) and satellites (`:310-313`) when `IsCarvedAuthoritative` holds at `Position âˆ’ UpÂ·50` or `Position âˆ’ UpÂ·10`. `InvalidateRegion(Planet, Bounds)` removes `CoarseCache` entries (`:325-329`) and live cells and trunks meeting the bounds, and the existing amortized queue rebuilds them. It is called from `OnExcavationChanged` on **every** peer. |
| Crystals (`VoyagerWorld.cpp:857-894`) | At spawn (`:881-882`), skip when `IsCarvedAuthoritative(Location âˆ’ UpÂ·180)`. On each applied cut (authority), crystals within the primitive's bounding sphere + 150 cm whose base is carved call the new `AVoyagerResource::Undermine()`. It follows `TakeDamage` (`:990-1000`) without the reward: `bHarvested`, `MarkResourceHarvested`, `OnRep_State`, `ForceNetUpdate`, `SetLifeSpan(.15f)`. Saved records re-filter after a load. |
| Citizens, settlements, ecumenopolis | Protected; no geometric change |

### 4.5 Law and HUD

**Law.**
- Wilderness excavation is not a crime.
- After commit, voxel chunks and seals block `ECC_Visibility`, so `AVoyagerLaw::HasSightline` treats rock as cover automatically. Tunnels become an escape route (O4).

**HUD.**
- **Altitude block** (`VoyagerHUD.cpp:32-38`): `UNDERGROUND / DEPTH n m` when on foot, `SurfaceAltitude < âˆ’200` and the viewer is carved.
- **Focus trace** (`:287`) on terrain: `DIG n%`, `PROTECTED GROUND`, `DEPTH LIMIT`, `EXCAVATION RECORD FULL` or `EXCAVATION RECORD UNREADABLE`.
- **Planet notice:** on Asterion Prime the HUD names the nearest wild planet.

---

## 5. Persistence and replication

### 5.1 Store (`UVoyagerExcavationSubsystem : UTickableWorldSubsystem`)

The subsystem is created for game worlds only.

**Owned on every peer:**
- **Registry.** `TMap<u64 dedupKey, FVoyagerExcavationCellData>` for the active system, where `FVoyagerExcavationCellData = {u32 Key; int32 Revision; u64 Digest; TSharedRef<const TArray<int32>> Fields; FBox Bounds; bool bStale}`.
- **Bucket index.** L15 buckets â†’ primitive references.
- The `OnExcavationChanged` delegate and the query functions.

**Owned on the authority only:**
- the cut FIFO, protection cache and settings;
- `Archived` (`TMap<int32 System, FVoyagerExcavationArchive>`), where other systems stay packed;
- cell actor spawn and flush;
- save capture, restore and debounce.

**System change** mirrors `AVoyagerDestruction::Tick` (`VoyagerDestruction.cpp:296-305`):
1. encode the active system into `Archived` on a worker, or synchronously within the transition;
2. destroy its cell actors;
3. decode the new system's archive, logging decode ms;
4. spawn its actors and broadcast.

**Caps and compaction:**
- **Cells.** 4,096 per system. A cut needing a new cell at the cap is refused with `EXCAVATION RECORD FULL`; the owner sees this only after about 88 kmÂ² of dug cells *(est.)*.
- **Primitives, soft cap.** 32,768 per system. After an `Applied` cut that exceeds it, merge once in the target cell if its count â‰¥ 2; otherwise merge once in the lowest-revision cell (lowest key on ties) with â‰¥ 2. That costs at most one extra merge per cut.
- **Primitives, restore hard cap.** 65,536 per system.

### 5.2 Cell actors (`AVoyagerExcavationCell`)

**Replicated properties:**
- `UPROPERTY(Replicated) int32 System`
- `UPROPERTY(Replicated) uint32 CellKey`
- `UPROPERTY(Replicated) uint64 Digest`
- `UPROPERTY(Replicated) TArray<int32> Fields` (at most 1,280)
- `UPROPERTY(ReplicatedUsing=OnRep_Cell) int32 Revision`

**Settings:**
- `bReplicates`, no movement replication.
- `NetDormancy = DORM_DormantAll`.
- `SetNetUpdateFrequency(10)`, `SetMinNetUpdateFrequency(1)`.
- Actor location is the record bounds centre, for priority.
- `IsNetRelevantFor` returns true when the viewer location lies within `relevancy_m` (45,000 cm) of `Bounds`. This is correct for deep tunnels, where the actor location is not.

**Edits.** The authority assigns fields and revision, adds the cell to `PendingFlush`, and calls `FlushNetDormancy()` on the subsystem tick at most once per 0.1 s per cell. The pending set guarantees the trailing flush.

**Legacy replication facts:**
- Only the <65,535-element array limit is enforced.
- A single actor update is capped at 64 KB (D-047). A saturated cell is about 7 KB.
- Changed array elements are sent per element, so a merge or chain costs about 15 elements.

### 5.3 Client apply, late join and relevancy

**`OnRep_Cell`** (also called from `BeginPlay`) runs `Subsystem->ApplyReplica(this)`:
1. `lc::RestoreExcavationCell` into a stack workspace.
2. Check that `ExcavationCellDigest == Digest`. On mismatch or invalid data, keep the previous copy and log `VOYAGER EXCAVATION REMOTE CELL REJECTED`. The next property update resends the latest state.
3. If `System != AVoyagerState::SystemSeed`, park the cell. The subsystem re-scans parked cells whenever `SystemSeed` changes. Cell actors that arrive before `AVoyagerState` wait the same way.
4. Update the registry and buckets, and broadcast `OnExcavationChanged`. Listeners only mark columns and vegetation dirty; **nothing meshes or cooks in an OnRep**, unlike `OnRep_DamageRevision` (`:291-295`).

**Relevancy.**
- **Client EndPlay** on a cell (relevancy close) keeps the registry copy with `bStale = true`. Stale copies feed vegetation filtering only: presentation stays within 360 m, inside the 450 m relevancy.
- **Returning to a cell's range** re-sends the cell in full (Â§1.4 item 12).

**Late join.**
1. The pawn spawns at the protected pole.
2. Cells arrive nearest first by engine priority.
3. Until a covered column is presented locally, the client hold and seals keep the pawn safe.

### 5.4 Bandwidth

The budget is 50,000 B/s per client (`GameNetworkManager.cpp:144`, `DefaultEngine.ini:25-27`).

| Item | Size |
|---|---|
| Primitive | 20 B raw; about 5.5 B per replicated element *(est.)* |
| Saturated cell, first send | About 7 KB *(est.)* |
| Edit (append, chain or merge) | About 100-150 B per relevant client *(est.)* |
| Straight tunnel | About 1 primitive per 3-16 m, so 1 km â‰ˆ 1.3-6.7 KB saved |
| Peak, 12 cuts/s | About 1.8 KB/s per relevant client (3.6%) *(est.)* |
| Join, typical | Tens of cells, a few hundred bytes each: well under 1 s |
| Join, worst case (every cell within 450 m saturated) | About 52 cells â‰ˆ 0.36 MB (7 s) at a face centre; about 248 cells â‰ˆ 1.7 MB (35 s) at a cube corner, nearest first |

### 5.5 Save schema 8

**Schema.**
- `UVoyagerSave::CurrentSchema = 8` (`VoyagerGameMode.h`), with the comment "8: planetary excavation archives". Schema 7 was taken by D-050 (broken world instances and scorches) on 2026-09-16.
- The zero-default `WrittenSchema` is already written by `StartSave` (`VoyagerGameMode.cpp:379`).

**New field.**
- `USTRUCT() struct FVoyagerExcavationArchive { UPROPERTY() int32 System=0; UPROPERTY() FString Packed; }` goes in the lean header `VoyagerExcavation.h`, included by `VoyagerGameMode.h`.
- `UPROPERTY() TArray<FVoyagerExcavationArchive> ExcavationArchives;` sits after `CityArchives` (`:76`).
- An absent field means no excavations, so schema ≤ 7 files load with none.
- The `LocalOpeningSaveVersion = 6` gate (`VoyagerDestruction.h:114`) is untouched.

**`VEX1` payload.** 8-byte header (`'VEX1'`, u32 format 1). Then `i32 system`, `u32 cellCount`, `u32 primitiveCount`, `u64 terrainSignature`, `u32 crc32`. Then per cell: `u32 key`, `u32 revision`, `u16 count`, and `i32 Ã— 5Â·count`.
- **Encoding.** zlib + Base64, following `EncodeCityArchive`/`DecodeCityArchive` (`VoyagerCityLife.cpp:28-81`). The decoded size is capped at 4 MiB per system, and mixed encodings are rejected. Never a reflected `TArray<int32>` (`VoyagerCityLife.h:96-97`).
- **Terrain signature.** FNV of `round(TerrainHeight)` at 26 fixed directions per planet (6 face centres, 12 edge midpoints, 8 corners). A mismatch logs a warning; records are absolute and kept.

**Restore** (`UVoyagerExcavationSubsystem::RestoreFrom(LoadedSave, State)`). Called in `AVoyagerGameMode::BeginPlay` **before** `AVoyagerWorld` spawns (insert before `VoyagerGameMode.cpp:107`), and it seeds `CapturedExcavation` (the `:104` pattern). Validation is all-or-nothing per cell:
1. Header, sizes and CRC.
2. Per cell: `RestoreExcavationCell`, unique keys, planet < 5, and the protection re-check.
3. Counts of rejected records are logged.

**Unreadable archives.** An unknown or newer format, or a corrupt blob, is **kept opaque and written back unchanged**. Excavation is disabled for that system this session (`EXCAVATION RECORD UNREADABLE`), so a bad file never erases digs.

### 5.6 Save pipeline, capture and debounce

**Pipeline.**
- **Encode future.** `SaveEncoding` (`VoyagerGameMode.h:123`) becomes `TFuture<FVoyagerEncodedSave>`, where `FVoyagerEncodedSave = {TArray<FVoyagerCityArchive> Cities; TArray<FVoyagerExcavationArchive> Excavations;}`.
- **Capture.** In `StartSave`, after the building-damage capture (`VoyagerGameMode.cpp:389-390`), `Excavation->CaptureSaveInput(CapturedExcavation)` copies shared references only: packed field refs for the active system and `TSharedRef<const FString>` archives, at microsecond cost. Without a subsystem, `CapturedExcavation` is used. `CapturedExcavation` sits next to `CapturedBuildingDamage` (`.h:135`).
- **Worker.** The encode lambda (`:412`) returns both payloads.
- **Consume.** `PumpSave` (`:421`) assigns both.
- **Measure.** The existing `VOYAGER SAVE SERIALIZE ... serialize_gt_ms` log (`:425`) gains `excavation_bytes`.

**Debounce.** Commits call `RequestSave()`, which calls `SaveExpedition(false)` at most every `save_debounce_seconds = 5`. An owed request is issued on the subsystem tick. Travel, `EndPlay` and `Logout` still save immediately (`:117`).

---

## 6. Performance budget

These are CLAUDE.md Â§4 frame caps: voxel chunk mesh apply â‰¤ 2.0 ms amortised, and no stream or remesh spike above 4 ms. Profiling uses the mid-range preset (R-07). Every *(est.)* figure is replaced by S0 or S8 measurements before D-049 is written.

| Cost centre | Thread | Estimate | Budget / enforcement |
|---|---|---|---|
| Cut apply: protection + `ApplyExcavationCut` (â‰¤ 729 samples, AABB-prefiltered) | Server GT | 0.02-0.2 ms each *(est.)* | â‰¤ 1.0 ms and â‰¤ 8 cuts per frame, timed FIFO |
| Full-cell merge (32,640-pair ranking, â‰¤ 64 covers) | Server GT | â‰¤ 0.4 ms *(est.)* | Inside the cut budget; at most 1 extra compaction merge per cut |
| Pack, digest, buckets, actor update | GT | â‰¤ 0.05 ms per cell *(est.)* | Dirty cells only |
| Coverage, targets, forced set | GT | â‰¤ 0.3 ms per 0.24 s *(est.)* | Incremental, with `EvaluateLOD` |
| Column job (35Â³ samples, 1,225 `TerrainHeight`, MC) | Worker | 1-4 ms per chunk *(est.)* | 3 jobs; FIFO consumption |
| Install (`CreateMeshSection` copy + cook start) | GT | 0.2-0.8 ms per 2-8k triangles *(est.)* | `InstallBudgetMs` (placeholder 0.8 per frame); `MaxComponentTriangles` so one install â‰¤ 0.8 ms |
| Async cook latency | Chaos worker | 10-100 ms *(est.)* | Not frame time; p95 reported |
| Cook finish (`RecreatePhysicsState`, inert) | GT, engine-scheduled | 0.05-0.3 ms each *(est.)* | `MaxInFlightCooks` Ã— p95 â‰¤ 0.4 ms |
| Pre-show (end-of-frame PMC proxy build) | GT/RT | Proportional to vertices *(est.)* | `PreShowTriangleBudget` â‰¤ 0.4 ms at p95 |
| Commit (filter flips, patch toggles) | GT | 10-50 Âµs per flip *(est.)* | `CommitMaxFlips` Ã— p95 â‰¤ 0.2 ms |
| Dispose | GT | â‰¤ 0.05 ms each *(est.)* | â‰¤ 4 per frame (0.2 ms) |
| **Presenter total per frame** | GT | â€” | **â‰¤ 2.0 ms amortised; audit fails any presenter frame > rolling 120-frame median + 4 ms** |
| Forced patch installs (async) | GT | Today's install minus the synchronous cook *(est.)* | Existing â‰¤ 4 installs per 0.04 s tick (`:476`), measured in S0 |
| Presented-snapshot queries (rescue 5 Hz per pawn, debris, police, wildlife at 20 Hz) | Server GT | 5-30 Âµs each *(est.)* | â‰¤ 0.3 ms per frame; bucket fast path |
| Enclosure probe (local, 4 Hz) | GT | â‰¤ 50 Âµs *(est.)* | â€” |
| Save capture | GT | Âµs (COW refs) | â€” |
| Save encode | Worker | 5-60 ms *(est.)* | Contends with city encode (78-95 ms); logged |
| Save serialize delta | GT | Grows with archive bytes, over the measured 1.94-4.12 ms baseline | Soft cap 32,768 primitives per system (â‰ˆ 656 KB raw); debounce 5 s; `excavation_bytes` logged |
| Chunk memory | CPU+GPU+physics | 0.5-1.0 MB per 4k-triangle chunk *(est.)*: about 150 B per vertex CPU (`ProceduralMeshComponent.h:51-87`) + GPU buffers + trimesh | Per view 192 chunks; client 192 MiB, server 384 MiB of measured bytes |
| Forced patches | CPU+GPU+physics | â‰¤ 600 Ã— ~0.3 MB â‰ˆ 180 MB *(est.)* | `MaxForcedPatchNodes` |
| Records | CPU | 20 B per primitive + ~100 B per cell + bucket refs; â‰¤ ~2 MB per system at soft cap *(est.)*, plus transient COW copies | Core and host caps |
| Draw calls | RT | +1 per visible chunk or seal per pass; âˆ’1 per hidden L17 patch | Benchmark against 1,339 (tier-2 wilderness) |
| Bandwidth | Net | Â§5.4 | Relevancy, dormancy, element deltas |

**R9 fallback ladder**, in order, if S0 or S8 break a budget:
1. Reduce `MaxComponentTriangles`, splitting chunks into octant parts.
2. Use L16 voxel columns (half lattice resolution).
3. Reduce the stream-in radius and the per-view cap.
4. Run the A2 D-004 sink comparison with DMC StaticDraw.

---

## 7. Verification plan

### 7.1 Pure and standalone

- **Core.** `Scripts/Build-Sim.ps1` (246 tests), `Scripts/Check-SimPurity.ps1`, zero steady-state allocations, and headless throughput unchanged (`PHASE_1.md` baseline).
- **Mesher harness.** `Scripts/ExcavationMesherHarness/Run.ps1` stages `VoyagerExcavationMesher.h` like `CityPlanHarness` and builds with `C:\BuildTools`.
  - Topology: `MC_TABLE_FACE_CONSISTENT` (256 cases Ã— 6 faces), `MC_LOOPS_CLOSED`, `CLOSED_FIELD_EDGE_MANIFOLD` (random sphere and capsule unions over 2Ã—2Ã—2 chunks).
  - Seams: `ANALYTIC_WALL_EQUALS_LATTICE_POLYLINE` (linear radial field), `ADJACENT_CHUNKS_SHARE_BOUNDARY`.
  - Output quality: `WINDING_FACES_AIR`, `NO_DEGENERATE_TRIANGLES`, `BITWISE_DETERMINISTIC` (two runs, reversed order).
  - Seals: `SEAL_COVERS_MASK`.
  - Metrics: `TRIANGLE_COUNTS_FLAT_CRATER_TUNNEL_SHAFT`, `CHUNK_TIMING`.
- **Automation test.** `Riftbound.Voyager.Excavation.UneditedMatchesPatch` checks wall vertices â‰¤ 0.01 cm and interior â‰¤ 1 cm against `GeneratePatch` for 4 planets Ã— face-centre, edge and corner columns.

### 7.2 Audit (`VoyagerExcavationAudit.cpp`, `-VoyagerExcavationAudit`)

**Harness.** Slot `Voyager-Automation-Excavation`: the flag is added at `VoyagerGameMode.cpp:25-27` and the slot at `:43`. The fixture is a non-city planet at least 2 km from the pole and from sites. Audits never load saves (`:95`), so fixtures dig inside the audit.

**Host: setup and record rules**
- `EXCAVATION_FIXTURE_READY`
- `CORE_CELL_MATCHES_HOST_FACEUV` (10,000 directions â‰¥ 1 cm from boundaries)
- `INVALID_CUTS_REJECTED_WITHOUT_MUTATION`
- `AIR_BURST_LEAVES_NO_CUT`
- `DEPTH_LIMIT_REFUSES_WITH_NOTICE`
- `FULL_CELL_MERGES_NEVER_RESTORE` (1,000 craters, lattice checks against authoritative density)
- `FULL_CELL_REFUSALS_ZERO`

**Host: protection**
- `PROTECTED_POLE_REFUSES_SURFACE_CUT`
- `PROTECTED_SITE_REFUSES_SURFACE_CUT_KEEPS_BUILDING_DAMAGE`
- `PROTECTED_SITE_ALLOWS_DEEP_TUNNEL`
- `CITY_PLANET_REFUSES_CUT`
- `MERGE_NEVER_ENTERS_PROTECTED_VOLUME`

**Host: presentation**
- `FORCED_CHAIN_SHOWS_ONLY_WHEN_COOKED`
- `CRATER_PRESENTED_AFTER_COOK`
- `NO_COLLISION_GAP_DURING_SWAP`: 200 cuts under a 3Ã—3 grid of idle characters. Per-frame down traces must hit within [old, new] Â± 60 cm, and no character may fall faster than 2,000 cm/s for more than 0.5 s.
- `NO_LID_AFTER_COMMIT`
- `SKIRTS_BURIED`: rays from open space never hit `SpherePatch_*`.
- `SEAM_WATERTIGHT`: 2,000 rays from inside a tunnel crossing 4 columns, including a cube-edge fixture.
- `UNEDITED_VOXEL_SURFACE_MATCHES_ANALYTIC` (â‰¤ 2 cm)
- `PARTIAL_PRESENTATION_IS_SEALED`: per-view cap forced to 24 chunks; a walk to the boundary is blocked and nothing falls.
- `SPLIT_COMMIT_IS_SEALED`: `CommitMaxFlips` forced to 8, with a 60-cut tunnel across 12 columns.
- `COOK_READINESS_GATES_COMMIT`
- `CONTINUOUS_DIG_NEVER_STARVES`: 20 s at the dig face, with the presented generation advancing at least every 1 s.
- `COLUMN_RETIRE_RESTORES_LID_SAME_FRAME`
- `VOXEL_APPLY_WITHIN_BUDGET`: presenter p99 â‰¤ 2.0 ms, max â‰¤ 4.0 ms, and frame delta â‰¤ median + 4 ms.
- `CHUNK_MEMORY_WITHIN_CAP`

**Host: safety and consumers**
- `PLAYER_WALKS_30M_TUNNEL_NO_RESCUE` (real input)
- `SHAFT_DESCENT_TO_100M`
- `RESCUE_ONLY_WHEN_EMBEDDED`
- `BOLT_FROM_INSIDE_ROCK_DETONATES_AT_WALL`
- `DEBRIS_FALLS_INTO_CRATER`
- `LANDING_REFUSED_OVER_EXCAVATION`, `EXIT_REFUSED_OVER_CRATER`
- `POLICE_GROUND_FOLLOWS_CRATER_FLOOR`, `DRONE_NEVER_SPAWNS_IN_ROCK`
- `ANIMAL_STOPS_AT_RIM`
- `VEGETATION_OVER_CRATER_REMOVED`
- `CRYSTAL_UNDERMINED_REMOVED_NO_REWARD`
- `INTEREST_GATES_HOLD_AT_50M_DEPTH`
- `DEPTH_HUD_READOUT`

**Host: triggers**
- `SIDEARM_BOLT_DIGS_CRATER`, `SHIP_BOLT_DIGS_CRATER`, `CHARGE_ON_TERRAIN_DIGS_CRATER`
- `ARMED_CHARGE_CAP`
- `DIG_TOOL_BORES_WALKABLE_TUNNEL`
- `PULSE_AND_LASER_NEVER_CUT`

**Host: persistence**
- `WRITTEN_TO_DISK_SCHEMA_7_VEX1`
- `RESTORE_HASH_EQUALS_SAVED_HASH` (I7)
- `DISK_RESTORE_REBUILDS_TUNNEL_COLLISION`
- `LEGACY_SCHEMA_6_LOADS_EMPTY`
- `CORRUPT_ARCHIVE_PRESERVED_NOT_LOADED`
- `TEARDOWN_SAVE_KEEPS_EXCAVATION`
- `SYSTEM_SWITCH_ARCHIVES_AND_RESTORES`
- `TERRAIN_SIGNATURE_MATCHES`
- `SAVE_DEBOUNCED_5S`

**Network peer checks**
- `REMOTE_CELLS_MATCH_SERVER_DIGESTS`
- `REMOTE_CRATER_PRESENTED_WITHIN_1S`
- `REMOTE_CRATER_COLLISION_MATCHES` (trace-grid hash Â± 2 cm)
- `REMOTE_WALKS_TUNNEL_CORRECTIONS_BOUNDED` (â‰¤ 3 per 30 m)
- `REMOTE_PAWN_BASE_ON_VOXEL_NO_NET_ERRORS`
- `LATE_JOIN_RECEIVES_DORMANT_CELLS`
- `RELEVANCY_RETURN_RESTORES_CELL` (walk 600 m away, edit, return)
- `REMOTE_HOLD_RELEASES`
- `REMOTE_VEGETATION_INVALIDATED`
- `REMOTE_EXCAVATION_AUTHORITY_GUARD`
- `SYNC_BANDWIDTH_REPORTED`

**Rendered**
- `UNDERGROUND_SKYLIGHT_FADES` (tunnel luminance < 0.35 Ã— surface)
- `HEADLAMP_ON_WHEN_ENCLOSED`
- `OCEAN_HIDDEN_UNDERGROUND`
- Captures `Crater`, `TunnelInterior`, `ShaftFromAbove` and `SeamCloseup`, inspected by eye.

### 7.3 Runs and regression

- **Script.** `Scripts/Test-VoyagerExcavation.ps1`, cloned from `Test-VoyagerDestruction.ps1:4-30`: `-Render`, `-Packaged` and `-Network`, the `NORMAL_SAVES_UNCHANGED` hash guard (`:21, :84`), and `Report.json`.
- **Matrix.** Headless, rendered, networked, packaged solo and packaged networked.
- **Regression.**
  - Audits: Surface, Realism, Gear, Destruction, Survival, Hunt, Police, Crime and CityNetwork. Blasts and tool shots in their fixtures can now cut terrain.
  - Tests: `VoyagerUrbanTests`, `VoyagerCityPlanTests` and `CityPlanHarness`.
  - The tier-2 benchmark.
- **Blocked runs.** Smart App Control blocks (D-014) are recorded as blocked, never faked, and security settings are never changed.

### 7.4 Profiling

- **Insights.** `-trace=cpu,frame,bookmark` over the gap stress and the 10-charge burst, with scopes `Excavation.Cut`, `.Job`, `.Install`, `.CookReady`, `.PreShow`, `.Commit`, `.Dispose` and `.Query`.
- **Benchmark.** `VoyagerBenchmark.cpp:27` gains the scene `Excavation` (a seeded 300 m tunnel network plus 16 craters). New JSON fields: `excavation_chunks`, `presenter_ms_p95/max`, `commit_flips_max`, `cook_latency_ms_p95`, `chunk_mib`, `forced_patch_nodes`, `draw_calls` and `sync_bytes_per_s`.
- **Presets.** Tier 2, plus the mid-range preset (`r.ScreenPercentage 67`, `t.MaxFPS 60`).
- **Build times.** UBT build times are reported (R11).

---

## 8. Milestones

Each step builds, passes Quick CI and the audits it names, and is committed with `git -c user.name=jayalabaez -c user.email=jayalabaez@gmail.com commit`. Only S8 qualifies and tags A1.

### A1 â€” "First crater, first tunnel" (one milestone)

#### S0 â€” Measure first (no behaviour change)

1. **Instrument patches.** `Source/Riftbound/VoyagerWorld.cpp`:
   - `InstallPatch` (`:432-461`): time `CreateMeshSection_LinearColor`, which includes today's synchronous cook. Log `VOYAGER TERRAIN INSTALL key level tris ms`, sampled 1 in 16 plus the per-second maximum.
   - `UpdatePatchVisibility` (`:510-514`): time it and count toggles.
2. **Probe audit.** New `Source/Riftbound/VoyagerExcavationAudit.cpp` with stage `PROBE`, which spawns a plain probe actor, **not** `AVoyagerWorld`. For 2k, 4k, 8k and 16k-triangle noise heightfields and a tube mesh, 20 samples each, using exactly the Â§3.7 component settings, measure:
   - install ms, cook latency in frames and ms, and readiness predicate truth;
   - frame delta on the cook-finish frame;
   - `SetCollisionResponseToAllChannels` ms with overlap events on and off;
   - pre-show end-of-frame delta and dispose ms;
   - `GetResourceSizeBytes(EResourceSizeMode::EstimatedTotal)`.

   Output goes to `Saved/Logs/VoyagerExcavationProbe.json`.
3. **Audit plumbing.** `VoyagerGameMode.cpp`: add `VoyagerExcavationAudit` to `Flags` (`:25-27`) and `Excavation` to `NewAudits` (`:43`).
4. **Script.** New `Scripts/Test-VoyagerExcavation.ps1`.
5. **Docs.** New `docs/phases/VOYAGER_EXCAVATION.md` holding the checklist and S0 table, with derived `InstallBudgetMs`, `MaxInFlightCooks`, `CommitMaxFlips`, `PreShowTriangleBudget`, `MaxComponentTriangles`, `MaxPresentedChunksPerView` and the MiB caps.
6. **Done when:** the probe runs headless, rendered and packaged; the Surface audit is unchanged; the constants are recorded.

#### S1 â€” Pure core

1. **Rules.** New `Sim/include/livingcity/world/Excavation.h` (Â§2.2-2.5).
2. **Tests.** New `Sim/tests/test_excavation.cpp` (tests 1-20).
3. **Landing.** `Sim/include/livingcity/world/Landing.h`: append `groundIntact` (`:14-21`), `Excavated` at the end of the enum (`:22`), and the check in `EvaluateLanding` (`:23-37`) after `Uneven`. `Sim/tests/test_landing.cpp` gains test 21.
4. **Done when:** `Build-Sim.ps1` reports 247/247, `Check-SimPurity.ps1` is clean, and no `UnrealEditor-LivingCitySim.dll` relink occurs because the change is header-only.

#### S2 â€” Standalone mesher

1. **Header.** New `Source/Riftbound/VoyagerExcavationMesher.h`: table generation, chunk MC, welding, normals, UVs, octant parts and `BuildWallSeal`. Plain C++20 with `<span>`, `<vector>` and `<array>` only.
2. **Harness.** New `Scripts/ExcavationMesherHarness/{Run.ps1, mesher_tests.cpp, README.md}` running the Â§7.1 checks.
3. **Unreal.** No Unreal file includes the header yet.
4. **Done when:** the harness exits 0 and its check counts and timings are recorded in `VOYAGER_EXCAVATION.md`.

#### S3 â€” Records, protection, save and replication (no presentation, no triggers)

1. **`VoyagerExcavation.h`** (new):
   - `FVoyagerExcavationArchive` (USTRUCT);
   - `FVoyagerExcavationCellData`, `FVoyagerExcavationSaveInput`, `FVoyagerEncodedSave` and `FVoyagerExcavationCutRequest`;
   - the `FOnVoyagerExcavationChanged` delegate;
   - `AVoyagerExcavationCell` and `UVoyagerExcavationSubsystem` declarations;
   - `VoyagerExcavation::Settings()`.
2. **`VoyagerExcavation.cpp`** (new):
   - subsystem lifecycle (`ShouldCreateSubsystem` for game worlds only), registry, L15 buckets, `QueueCut` FIFO and apply (Â§4.1);
   - `IsCarvedAuthoritative`, the protection cache and functor, and system archive swap;
   - VEX1 encode and decode, `CaptureSaveInput`, `RestoreFrom` with opaque preservation, and the debounce;
   - cell actor replication, `IsNetRelevantFor`, dormancy flush and `ApplyReplica` with parking and re-scan;
   - the JSON loader with clamps (pattern: `VoyagerGear.cpp:17-54`).
3. **`VoyagerSettlement.h/.cpp`:** add static `SiteProtectionDistanceCm` and `SiteFootprintMinGroundCm` next to `IsWithinSite` (`.cpp:1154-1169`).
4. **`VoyagerWorld.h/.cpp`:** add `AVoyagerResource::Undermine()` (declaration at `.h:107-128`, body modelled on `.cpp:990-1000`).
5. **`VoyagerGameMode.h`:** `CurrentSchema = 8`; `ExcavationArchives` after `:76`; `SaveEncoding` becomes `TFuture<FVoyagerEncodedSave>` (`:123`); `CapturedExcavation` after `:135`; include `VoyagerExcavation.h`.
6. **`VoyagerGameMode.cpp`:**
   - restore before `:107` and seed the capture at `:104`;
   - capture after `:389-390`; wrap the encode at `:412`; consume both payloads at `:421`;
   - add `excavation_bytes` to the log at `:425`.
7. **Data.** New `Content/CityData/excavation.json`, containing every key named in Â§3-Â§5 with defaults.
8. **Audit stages:** record rules, protection, persistence and network peer checks, driven by direct `QueueCut` calls from audit C++.
9. **Regression:** re-run the Destruction and CityLife audits, since the save pipeline changed.
10. **Done when:** those stages pass headless and networked; `NORMAL_SAVES_UNCHANGED` holds; no player-reachable code creates cuts.

#### S4 â€” Forced patches with async cooking (no voxels yet)

1. **`VoyagerWorld.h`:**
   - `FVoyagerTerrainChunk` (`:16-26`) gains `bool bCookPending` and `TWeakObjectPtr<UBodySetup> SetupBeforeUpload`;
   - new members `ForcedColumns`, `ForcedNodes`, `InjectForcedNodes()`, `IsPatchReady()`;
   - `bool InstallPatch(FVoyagerPatchMesh&&, bool bAsyncCook)`;
   - audit hook `SetAuditForcedColumns`.
2. **`VoyagerWorld.cpp`:**
   - constants: `MaxResidentPatches` 2,100 and `MaxForcedPatchNodes` 600 (`:34-39`);
   - `EvaluateLOD`: score 0 for forced columns (`:389-393`), `InjectForcedNodes()` after `:414`;
   - `InstallPatch` (`:432-461`): return value, async flag, setup snapshot;
   - `StreamPatches` (`:467-492`): pass the forced flag; the cap check at `:481` uses the new cap;
   - `ShowBranch` (`:497-499`): readiness.
3. **Audit stage:** `FORCED_CHAIN_SHOWS_ONLY_WHEN_COOKED`, forcing an audit column set at 300 m.
4. **Regression:** Surface, Realism and CityNetwork audits; the tier-2 benchmark within 5%.
5. **Done when:** existing audits are unchanged and forced installs measure within the S0 install budget.

#### S5 â€” Voxel presenter, seals and presented queries (driven by audit cuts only)

1. **Field.** New `Source/Riftbound/VoyagerExcavationField.h/.cpp`: shared cube-sphere helpers (`CubeDirection`, `FaceUV`, `DominantFace` and the L17 column of a point, identical expressions to `VoyagerWorld.cpp:61-94`), coverage (Â§3.2), density sampling (Â§3.3), wall and chunk digests, seal masks, the job function that produces `FVoyagerVoxelChunkMesh` via the mesher, and double queries (Â§3.9).
2. **`VoyagerWorld.h`:**
   - `IVoyagerChunkSink` and its PMC implementation;
   - `FVoyagerExcavationColumn` state, the job FIFO, components and seals maps, and planner state;
   - public `TickExcavationPresenter`, `ExcavationSolidDepth`, `ExcavationGroundBelow`, `ExcavationTopSurface`, `IsExcavationHold` and `static AVoyagerWorld* Find(const UWorld*)`;
   - `OnExcavationPresented`.
3. **Presenter.** New `Source/Riftbound/VoyagerWorldExcavation.cpp`: target and caps (Â§3.8), forced set feed, jobs, install inert, readiness and timeouts, planner, pre-show, commit, retire, dispose, measured memory, and the `VOYAGER EXCAVATION COST` logs.
4. **`VoyagerWorld.cpp`:**
   - `ShowBranch` hides presented L17 columns (`:493-509`);
   - `ClearScene` disposes chunks and seals and resets presenter state (`:361-376`);
   - `RebuildNow` resets the presenter (`:319-360`).
5. **Subsystem.** `VoyagerExcavation.cpp`: the subsystem `Tick` calls `AVoyagerWorld::Find(World)->TickExcavationPresenter(Delta)`, and `OnExcavationChanged` marks columns dirty.
6. **Automation test.** `Riftbound.Voyager.Excavation.UneditedMatchesPatch` in new `Source/Riftbound/VoyagerExcavationTests.cpp`.
7. **Audit stages:** all "presentation" checks, `REMOTE_CRATER_*` and `REMOTE_PAWN_BASE_ON_VOXEL_NO_NET_ERRORS`, driven by audit `QueueCut` under idle, audit-placed characters.
8. **Regression:** Surface, Realism and CityNetwork audits; the benchmark.
9. **Done when:** presentation checks pass headless, rendered and networked; presenter frames stay within Â§6.

#### S6 â€” Safety and ground consumers (still no player triggers)

1. **`VoyagerCharacter.cpp`:** bolt origin (`:153`); rescue replacement (`:259-267`); local headlamp in the suit build (`:77-95`).
2. **`VoyagerMovement.h/.cpp`:** a `ScaleInputAcceleration` override for the hold; a correction counter inside the existing override (`.h:37-40`).
3. **`VoyagerDestruction.cpp`:** kill rule (`:226`); bind `OnExcavationPresented` to wake debris (pattern `:507-511`).
4. **`VoyagerLanding.cpp`:** `groundIntact` in `FindLanding` (`:35-74`); column check in `FindExit` (`:84-95`).
5. **AI:**
   - `VoyagerPolice.cpp`: fallback (`:179`) and drone altitude (`:205-206`);
   - `VoyagerLaw.cpp`: drone spawn (`:277-279`);
   - `VoyagerWildlife.cpp`: ground and fall (`:342-348`), spawn (`:483-489`), gate (`:510-511`);
   - `VoyagerCitizen.cpp`: gate (`:708`).
6. **`VoyagerVegetation.h/.cpp`:** gate (`:172-173`); placement filters (`:238-240`, `:310-313`); `InvalidateRegion` bound to `OnExcavationChanged` on every peer.
7. **`VoyagerWorld.cpp`:**
   - crystal spawn filter (`:881-882`) and undermine fan-out;
   - `Fill` member (`:538-546`);
   - enclosure, skylight and fill modulation in `UpdateAtmosphere` before `:647`;
   - `OceanShells` member and hide (`:770-795`).
8. **`VoyagerHUD.cpp`:** depth readout (`:32-38`).
9. **Audit stages:** safety and consumers, the hold, and `REMOTE_VEGETATION_INVALIDATED`.
10. **Regression:** Hunt, Police, Crime and Realism audits.
11. **Done when:** every consumer check passes and still no player input creates cuts (INV-7).

#### S7 â€” Triggers

1. **`VoyagerDestruction.h`:** `CraterRadius` (`:32-39`); the `Explode` normal parameter (`:126`).
2. **`VoyagerDestruction.cpp`:** charge detonation passes its up vector (`:286`); crater enqueue after the building loop (`:498`); `charge_crater_radius_cm` in the `Settings()` loader. **Data:** `Content/CityData/destruction.json`.
3. **`VoyagerGear.h`:** `Detonate(At, Normal)` (`:64`).
4. **`VoyagerGear.cpp`:** loader keys (`:40-43`); `Tick` passes `Hit.ImpactNormal` (`:117`); `Detonate` forwards the normal (`:121-128`). **Data:** `Content/CityData/explorer_gear.json`.
5. **`VoyagerSurvival.cpp`:** terrain placement, protection notice and armed cap (`:101-114`).
6. **`VoyagerCharacter.h/.cpp`:** dig fields and `DigProgressPermille` (COND_OwnerOnly); terrain branch in `ServerMine` (`:340-361`).
7. **`VoyagerHUD.cpp`:** focus text (`:287`).
8. **Audit stages:** triggers, stress (`BURST_OF_TEN_CHARGES_DRAINS`, `CONTINUOUS_DIG_NEVER_STARVES`) and `ARMED_CHARGE_CAP`.
9. **Regression:** Gear, Destruction, Survival and CityNetwork audits.
10. **Done when:** all trigger checks pass headless, rendered and networked.

#### S8 â€” Qualification

1. **Runs.** The full Â§7.3 matrix plus regression suites; the benchmark at tier 2 and mid-range; Insights captures; the packaged networked run.
2. **Numbers.** Replace every Â§6 *(est.)* with measurements. Apply the R9 ladder if a budget fails.
3. **`DECISIONS.md` D-049:** the architecture, the S0 and S8 numbers, Â§9.2 decisions and Â§9.3 owner defaults. Mark D-048 A1 done, with A2 and A3 open.
4. **`docs/phases/VOYAGER_EXCAVATION.md`:** the evidence.
5. **`CLAUDE.md` Â§9:** craters and tunnels exist to 400 m below the local surface; settlement slabs, the pole and Asterion Prime are protected; the core, flooding, undermining and far-field craters are not done.
6. **Close.** Commit, then tag `voyager-excavation-a1`.

### A2 (outline)

- **Depth.** Banded vertical presentation with lateral seals; raise the depth limit to the R âˆ’ 2.9 km floor. No record migration is needed, because validity already reaches R âˆ’ 2.95 km.
- **Distance.** Far-field dents: regenerate L12-L16 patches from `TopSurface` for height-representable craters within about 2 km, re-cooked through the same readiness gate.
- **Look.** Cave material (rock mask, baked occlusion from a coarse per-chunk occupancy grid, snow mask) via the `bootstrap_voyager_nature.py` commandlet.
- **Economy.** Yield from new solid volume by stratum; blasts yield 0.
- **Prediction.** Client-predicted dig presentation.
- **Ships.** Settling into craters, with an excavation-aware predicted flight floor and landing changed together.
- **Combat.** Rock-occluded blast damage.
- **Engine.** Async cooking for ordinary patches, and the D-004 PMC-versus-DMC comparison on identical chunk data.
- **Presentation.** Replicated headlamps for remote players.

### A3 (outline)

- **Cities.** Ground support in `lc::BuildingStructure`, then relaxed settlement slabs.
- **Navigation.** Citizen street-graph edge blocking.
- **Pursuit.** A tunnel graph built from capsules, for police and drones.
- **Home planet.** Authored Asterion Prime excavation districts.
- **Water and building.** Flooding; additive building, which breaks INV-6 and needs full-density placement everywhere.

---

## 9. Risks, decisions and what is not done

### 9.1 Risks

| Risk | Mitigation |
|---|---|
| PMC install, cook-finish, proxy and memory costs break the 2 ms / 4 ms caps. | S0 measures before any constant is fixed; frame-delta audits; the R9 ladder; the sink interface keeps the D-004 swap local. |
| Planner complexity: seals, retires and liveness. | Uniform generations (Lid or Voxel); one group per frame; seal audits under forced tiny caps; `CONTINUOUS_DIG_NEVER_STARVES`. |
| A single deep column exceeds `CommitMaxFlips`. | The A1 depth limit bounds it at about 45 chunks; the event is logged; A2 bands split columns vertically. |
| Forced patch allowance exhausted with 4 players among many craters. | Farthest columns stay lids (safe, logged); allowance tunable. |
| Dormancy and relevancy behave differently in practice. | `LATE_JOIN_RECEIVES_DORMANT_CELLS` and `RELEVANCY_RETURN_RESTORES_CELL`; fallback to awake actors at 1 Hz. |
| Rubber-banding at the dig face: client presentation trails the server by RTT plus cook. | Seals and hold; `REMOTE_WALKS_TUNNEL_CORRECTIONS_BOUNDED`; prediction in A2. |
| Thread-pool contention with the 78-95 ms city save encode. | Separate job lanes; logged latency; debounce. |
| Save serialize time grows with archive size. | Soft primitive cap, logged `excavation_bytes`, 5 s debounce. |
| Existing audits now cut terrain with blasts and tool shots. | S3, S6 and S7 regression runs; fixtures avoid protected-zone assumptions; audit slots isolated. |
| Float Perlin differs across builds or CPUs. | Same-binary assumption recorded; VEX1 terrain signature. |
| Smart App Control (D-014) blocks editor or packaged runs, or the harness exe. | Header-only core; runs recorded as blocked; security settings never changed. |
| The RX 7900 XT hides GPU cost (R-07). | Mid-range preset; draw-call counts. |
| Line-number drift in files under active edit. | Every S-step re-reads the cited lines before editing. |

### 9.2 Decisions taken and why

1. **Base: risk design.** It is the only design with cross-column collision atomicity, liveness, measure-first budgets, and analytic ship flight.
2. **Seals as separate components, not cap slabs in chunk content.** Chunk content stays peer-independent (INV-4, deterministic names). Commit groups can be split by construction, which bounds commit spikes. Streaming changes never remesh neighbours.
3. **Dormant per-cell actors, not reliable-RPC interest sync.** Engine-native late join, relevancy and resend, verified against `NetDriver.cpp`. This removes epochs, acks, token buckets and server-side hold logic.
4. **L13 record cells with 256 capsules of 5 fields.** Few actors, a small worst-case join, a fixed merge cost, and far below the replication and actor-update limits.
5. **Chaining from stored data only, and merge filters for protection, floor and anchor cell.** Restore-then-continue determinism, and I7 with no restored rock.
6. **Whole-column presentation with a 400 m A1 depth limit.** Exact and simple for A1; bands and lateral seals are deferred to A2 without record migration.
7. **Async cooking for forced patch nodes only.** Removes the synchronous-cook multiplication the judges flagged, while ordinary LOD, and its regression surface, stay unchanged.
8. **Stream-in 300 m, relevancy 450 m, per-view nearest-N with pinning.** Presents craters at typical weapon ranges, keeps the server's set a superset of each client's, and bounds memory.
9. **Listen server presents remote-only columns as hidden collision.** No proxies or draw calls for views that are not rendered.
10. **Inert collision with overlap events off, pre-show one frame early, frame-delta gates.** Every engine cost hidden behind a timer is either moved off the commit frame or counted.
11. **Dig target by authoritative density march.** Collision that is still cooking can never stall digging.
12. **Consumers (S6) before triggers (S7), with a standalone mesher harness (S2).** No intermediate commit exposes unsafe digging, and the riskiest geometry iterates without UBT (R11).
13. **No blast occlusion, pulse or laser digging, or yield in A1.** Keeps D-047 weapon behaviour, prevents strip-mining and mineral loops, and keeps A1 one milestone.
14. **Store in a `UTickableWorldSubsystem` plus a captured cache, restore before the world spawns.** Survives actor teardown order, and startup collision sees records.

### 9.3 Owner decisions still open

The autonomous instruction applies: the recommended default ships in A1 and is recorded in D-049. The owner can override any of these.

| # | Decision | Options and costs | Recommendation |
|---|---|---|---|
| **O1** | Ground under settlements and the pole | **(a)** Depth-aware protected slabs, 40 m below foundations and the pole; tunnels allowed beneath. No extra cost. **(b)** Full destruction under cities: ground support in `BuildingStructure`, nav edge blocking, relocated respawns, city-plan test changes; about 2-3 milestones (A3). **(c)** Protect spawn points only: floating roads and buildings; rejected. | **(a)** |
| **O2** | Asterion Prime, where new games start (`VoyagerGameMode.cpp:105`) | **(a)** Fully protected in A1, with a HUD notice naming the nearest wild planet; no cost, but the owner's first test on the home planet cannot dig. **(b)** Deep-only digging: towers with collision every 73-110 m leave no entrances; needs authored shafts (A3, about 1 milestone). **(c)** Craters in plaza and gap cells: skyline cell rules plus settlement exclusions (about 1 milestone). | **(a)** now, **(b)** in A3 |
| **O3** | Depth | **(a)** A1: 400 m below local ground; A2: the R âˆ’ 2.9 km floor (0.7-5.1 km below local ground). No migration. **(b)** 2.9 km in A1: adds banded presentation and lateral seals, roughly +30% presenter work, delaying A1 *(est.)*. **(c)** Deeper than R âˆ’ 2.9 km: atmosphere floor rework (`VoyagerWorld.cpp:651`) and sky requalification. | **(a)** |
| **O4** | Tunnels as escape from pursuit | **(a)** Accept: officers stop at mouths, drones stay in open sky, the search expires. **(b)** Seismic tracking (small, JSON toggle, A2). **(c)** Officers and drones enter tunnels: 3D pathing (A3). | **(a)** |
| **O5** | Ships and excavations | **(a)** Refuse landing over excavations; landed ships over new craters keep their position; flight analytic. **(b)** Ships settle into craters: replicated excavation-aware predicted flight floor with FlightState correction risk (A2). | **(a)** |
| **O6** | Craters beyond 360 m | **(a)** They vanish at distance in A1. **(b)** Far-field dents (A2; patch regeneration and re-cooks). | **(a)** |
| **O7** | Mining yield | **(a)** None in A1; A2 pays per mÂ³ of new solid by stratum, with blasts at 0. **(b)** Yield in A1: balance and exploit audits, extra scope. | **(a)** |
| **O8** | Below sea level | **(a)** Dry basins; ocean shell hidden underground; a rim view may show water over a dry crater below sea level. **(b)** Flooding (A3+). **(c)** Refuse cuts below sea level: a new ceiling, against D-047. | **(a)** |

### 9.4 Not done in A1

**Scale and terrain**
- Digging to the core, planet destruction (D-048 C), or additive terrain.
- Depth beyond 400 m below the local surface (A2).
- Craters beyond 360 m (A2).
- Voxel terrain in the standalone Living City mode (`lc::Terrain` and its frozen hash are untouched).

**Cities**
- Excavating under settlement slabs, the pole clearing or Asterion Prime.
- Undermining buildings.

**Gameplay**
- Mining yield, strata and ore.
- Client-predicted digging.
- Ships landing in or settling into craters.
- 3D pursuit or wildlife pathing in tunnels.
- Blast damage occluded by rock.
- Pulse or laser digging.
- Fixing the ship laser's false `ConfirmHit` on rock (`VoyagerShip.cpp:665`).

**Presentation**
- Cave material, baked occlusion, GI, Lumen and distance fields.
- Remote players' headlamps.
- Water flow.
- Crater rock debris and Geometry Collection terrain fracture.

**Invariant:** no change to `SurfacePoint`, `SurfaceAltitude` or `TerrainHeight`.

---

## Appendix: completeness review of this plan (apply in the step named)

I checked every claim below against the working tree at `d8a591c`, which is clean, and against the UE 5.8.2 source. The main problems are:

- **Seams:** when a column switches to voxels its patch skirt disappears, so cracks open wherever the neighbouring patch is coarser.
- **Listen server:** the host sees holes where columns are presented only for other players.
- **Presentation queue:** chunks waiting for disposal keep their names, so a new chunk with the same name can crash `NewObject`.
- **Callers the plan does not cover:** off-city police spawns, drones entering tunnels, and carcasses left floating after a blast.
- **Landing:** landing is refused over any tunnel at any depth, including under the shared pole pad.
- **Ocean:** the ocean disappears on beaches and during low flight.
- **Headlamp:** the headlamp is never created.
- **Stale references:** every `VoyagerDestruction.*` line reference is out of date.

---

## 1. Callers that still assume single-valued terrain and are not handled

| # | Sev | Site | Why it breaks | Fix and step |
|---|---|---|---|---|
| 1.1 | High | `VoyagerLaw.cpp:310` (`DispatchGround`, spawn outside the city) | Officers and cruisers spawn at `SurfacePoint(dir(pawn + tangentÃ‚Â·6,500/12,500)) + 10/110`. A wanted player is usually next to their own craters, so the unit can spawn in mid-air above a crater or shaft. Under the plan's new fallback ("no ground, the unit stays where it is") it hovers there until the search ends. This line is missing from both Ã‚Â§4.4 and S6. | Spawn at `TopSurface(dir) + clearance`. Reject candidates in covered columns, or where TopSurface is more than 100 cm below `Hs`, and try the next offset. Add audit `GROUND_DISPATCH_NEVER_SPAWNS_OVER_EXCAVATION`. S6. |
| 1.2 | High | `VoyagerPolice.cpp:189`, `:197-203`, `:205-206` (`MoveAerial`) | `Desired = Known + ring + UpÃ‚Â·650`. When `Known` is in a tunnel, that point is inside rock. A crater wall with a bore of r = 110 cm admits the drone's 85 cm sweep sphere. Once inside, `TopSurface(dir)` is the intact ground above, so `Alt` goes very negative and the push at `:206` drives the drone up through the ceiling with `SetActorLocation`, which does not sweep. The claim "drones never enter tunnels" is therefore false. | Reject any `Next` where `TopSurface(dir(Next)) Ã¢Ë†â€™ \|Next\| > Ã¢Ë†â€™100`, i.e. anywhere under cover. Make the upward correction a swept move. Clamp `Desired` to at least `TopSurface + 650`. Add audit `DRONE_NEVER_ENTERS_TUNNEL_FROM_CRATER`. S6. |
| 1.3 | Med | `VoyagerPolice.cpp:177-178` (collision-first trace kept) | The trace runs from +120 down to Ã¢Ë†â€™1,200. An officer at a rim therefore teleports straight onto any crater floor up to about 11 m below, and walks into tunnel mouths. "Officers stop at rims" is not what this code does. The `:179` fallback `GroundBelow(Next, 120, 1,200)` is undefined when `Next+UpÃ‚Â·120` is inside the rim rock, which is exactly the case when walking back out. | Limit the per-step drop to a step height, or use the swept fall pattern from `:229-237`. Define `GroundBelow` to return false when it starts in solid. S6. |
| 1.4 | High | `VoyagerWildlife.cpp:281` (`SimulateBehavior` returns when `!IsAlive()`), `:116` (`SetLifeSpan(180)`) | `Explode` kills animals (pawn damage at `VoyagerDestruction.cpp:588-593`) and, under the plan, digs a crater in the same call. The carcass never simulates, so it floats over the new crater for 180 s. The dead-drone fall at `VoyagerPolice.cpp:274` has the same 15 s version. | On `OnExcavationChanged` or `Presented`, drop dead animals and units within the bounds using the swept fall. Add audit `CARCASS_FALLS_INTO_BLAST_CRATER`. S6. |
| 1.5 | Med | `VoyagerGear.cpp:117` (`Detonate(Hit.ImpactPoint+Hit.ImpactNormal*10)` for any Visibility hit) | Pawn capsules block Visibility (`VoyagerCharacter.cpp:62`), and so do animals, police and debris. A bolt that hits a standing target gives a horizontal normal. The crater centre becomes `Center Ã¢Ë†â€™ NÃ‚Â·(0.35R+10)` about 100 cm up, and the r = 140 sphere bites about 40-50 cm into the ground under the target. That undermines carcasses (1.4). | Crater only when `Hit.Component` is a terrain or voxel component, or otherwise use radial-down only. Add a negative audit `BOLT_ON_PAWN_NO_GROUND_BITE`, or record the choice in D-049. S7. |
| 1.6 | High | `VoyagerLanding.cpp:35-74` (planned `groundIntact` = "any L17 column under the footprint is covered") | Coverage spans the whole radial prism. A tunnel 41 m under the pole pad is allowed, because the slab is only 40 m deep, yet it makes the shared landing pad refuse all landings. `FindExit` would also require the column to be presented. Any tunnel under intact wilderness blocks landing above it. This also lets one player grief the shared pad. | Set `groundIntact = false` only if `IsCarvedAuthoritative` holds at points 0-500 cm below the 9 support samples (or `TopSurface` differs from `Hs` by more than 50 cm). Add audits `LANDING_ALLOWED_OVER_DEEP_TUNNEL` and `POLE_PAD_LANDING_WITH_TUNNEL_BELOW_SLAB`. S6. |
| 1.7 | High | `VoyagerWorld.cpp:780` (ocean shell at `SeaRadius = R Ã¢Ë†â€™ 45,000`), planned hide rule "eye below `SeaRadius + 5,000`" | That test is `\|eye\| < R Ã¢Ë†â€™ 40,000`. It is true on any shore within 50 m of sea level, and for ships skimming the water, so the planet's ocean disappears on beaches. | Hide the shell only when `E > 0.5`, or when the eye is below `SeaRadius` and `IsCarved(eye)` holds. Add a negative audit `OCEAN_VISIBLE_ON_SHORE_AND_LOW_FLIGHT`. S6. |
| 1.8 | High | `VoyagerWorld.cpp:505` / `ShowBranch` for columns presented only for remote views on the listen server | Ã‚Â§3.8 keeps remote-only chunks hidden, but Ã‚Â§3.6 hides the L17 patch whenever a column is presented. The host's L17 patches near a remote player are still rendered (LOD uses the minimum distance over all views), so the host sees see-through holes at their dig site from any distance. Later, when the host walks up, a whole group becomes visible in one frame, bypassing pre-show. | For remote-only columns, turn off the patch's collision but keep it visible. When the local view enters range, pre-show the chunks first, then hide the patch. Add a rendered network capture from the host at 500 m. S5. |
| 1.9 | High | `VoyagerWorld.cpp:127-136` (`NewObject<T>(Owner, FName(Name))`), `:137-150` (`Dispose` renames only when it runs) | Chunk and seal names are deterministic (`Vox_<key>_<digest>_<part>`, `Seal_Ã¢â‚¬Â¦_<dA^dB>`), and disposal is throttled to 4 per frame. A retire followed by re-targeting at the 300/360 m boundary, cap eviction, or a seal removed and re-added can create a same-named object while the old one is still live and registered. `NewObject` then replaces or asserts. | At retire time, rename immediately to the transient package using the existing `Rename(..., REN_SkipComponentRegWork)` step. Queue only `DestroyComponent`. Add audit `RETIRE_RETARGET_SAME_FRAME_NO_NAME_COLLISION`. S5. |
| 1.10 | High | `VoyagerCharacter.cpp:67-95` (headlamp "in the suit build only for the locally controlled pawn") | `BeginPlay` runs inside `SpawnActor`, before `Possess`: see `LeaveShip` at `VoyagerGameMode.cpp:222-223` and `RestartPlayer`. On clients the pawn also arrives before its controller. `IsLocallyControlled()` is false in every path, so no headlamp is ever created. | Create the headlamp lazily in `Tick`, `NotifyControllerChanged` or `PawnClientRestart` when locally controlled. Run `HEADLAMP_ON_WHEN_ENCLOSED` on a network client and after `LeaveShip`. S6. |
| 1.11 | Med | `VoyagerGameMode.cpp:273-274` (`FinishTravel` bumps `Revision` and calls `RebuildNow()` synchronously) | The plan swaps archives on the subsystem's tick, as `AVoyagerDestruction::Tick:379-388` does. Pending column jobs, and the registry, still belong to the old system for up to a frame. `PlanetCenter` is nearly identical across systems (`VoyagerData.h:39-44`), so old records can present holes in the new system. Clients keep `bStale` copies because EndPlay cannot tell a relevancy close from destruction. `IsCarvedAuthoritative(Planet, FVector)` takes no System parameter. | Drive the subsystem swap synchronously from `FinishTravel` before `RebuildNow`. Drop job results whose `System != BuiltSystem`. On a client `SystemSeed` change, purge registry entries whose System differs. Add a System argument, or filter, in every query. Add audit `REMOTE_SYSTEM_SWITCH_PURGES_CELLS`. S3 and S5. |
| 1.12 | Med | `VoyagerLaw.cpp:167-171` (patrol `SearchLight`: 90,000 cm range, `SetCastShadows(false)`) | It shines while searching (`bSearching`), which is exactly when the suspect has gone underground. It lights tunnel walls through rock and undoes the Ã‚Â§3.10 darkness. The plan neither handles nor excludes it. | Scale searchlight intensity by the local viewer's enclosure factor E, or list it explicitly in Ã‚Â§9.4. S6. |
| 1.13 | Low | `VoyagerSurvival.cpp:24-33` (`AtCookingStation` uses 2D `FindBuildingAt`) | A player in a tunnel 40 m or more below a cafe or residence can cook. This is a small exploit. | Also require `SurfaceAltitude > Ã¢Ë†â€™500`, or list it in Ã‚Â§9.4. |

---

## 2. Wrong or unverified claims

1. **Ã‚Â§3.5 "Voxel Ã¢â€ â€ L18 or coarser patchÃ¢â‚¬Â¦ skirts close it."** This is wrong for half of all T-junctions.
   - A skirt only covers a crack when it hangs from the higher edge. The fine side is higher on convex terrain, and until now the L17 patch's own skirt covered that case (`VoyagerWorld.cpp:233-252`, "preventing daylight through LOD seams").
   - Voxel columns have no skirts. `ForcedNodes` forces only siblings inside the column's own ancestor chain on its own face, so neighbours across an ancestor or cube-face boundary can be L11 or coarser at 300 m.
   - Chord error is about 0.4 cm at L12, 1.5 cm at L11 and 6 cm at L10 *(est. from the noise cells in `VoyagerData.h:53-57`)*.
   - **Fix:** emit skirts on voxel walls that face uncovered columns. INV-2 keeps them buried, since carved space stays at least M from the wall. Alternatively, force the one-ring of neighbours, including across faces, to L17.

2. **Ã‚Â§1.4 item 3 and Ã‚Â§4.3 "officers stop at rims" / "drones never enter tunnels".** Both are false; see 1.2 and 1.3.

3. **Ã‚Â§3.8 "server presented set Ã¢Å â€¡ each client's".**
   - With 4 players, `ServerChunkMiB` 384 is less than 4 Ãƒâ€” `ClientChunkMiB` 192, so the server cap binds first.
   - Even when the caps do not bind, the listen host installs for 4 views within one 0.8 ms/frame budget. For stream-in (arriving at an existing network) the server trails the client, not the reverse.
   - The hold is client-side only (Ã‚Â§4.3), so server-side lids and seals cause corrections.
   - **Fix:** size the server cap as views Ãƒâ€” client cap. Add a server-side hold, replicated `COND_OwnerOnly`, when the server's own pinned column is not ready.

4. **Ã‚Â§5.3 "Until a covered column is presented locally, the client hold and seals keep the pawn safe."** This only holds for records the client already has. A late joiner, or a returning player, sees lids over server tunnels until the cells arrive, which can take up to 35 s at a cube corner (Ã‚Â§5.4). The hold cannot fire for records the client does not have.

5. **Ã‚Â§5.3 relevancy 450 m "inside presentation".**
   - Stream-in is measured to the column's surface centre, but primitives can sit 400 m below.
   - A column can be presented at Ã¢Ë†Å¡(360Ã‚Â² + 400Ã‚Â²) Ã¢â€°Ë† 538 m from the viewer to its cell bounds, so the client presents without that cell.
   - **Fix:** set relevancy to at least 560 m, or stream-in only by distance to the primitive AABB.

6. **Ã‚Â§3.7 liveness: "each column commits its latest complete build".**
   - Jobs snapshot only their own prism when they start, and there are 3 lanes.
   - Under continuous edits, two columns sharing a wall never have equal wall digests. Each needs a seal against the other's presented digest, and that digest changes as soon as the other commits. The result is seal-chasing at a dig face that straddles a column wall.
   - **Fix:** build every column dirtied by one registry revision from that revision's snapshot. Add audit `DIG_ALONG_COLUMN_WALL_NEVER_STARVES`.

7. **Ã‚Â§3.9 memory "measured section and collision bytes" via `GetResourceSizeBytes(EstimatedTotal)` (S0).** PMC does not override it. `UPrimitiveComponent::GetResourceSizeEx` (`PrimitiveComponent.cpp:5132-5143`) adds only the body instance and `sizeof(proxy)` (`ProceduralMeshComponent.cpp:410-417`). It misses:
   - the `ProcMeshSections` CPU arrays;
   - the GPU buffers;
   - the `UBodySetup` trimesh, whose own accounting serializes the whole trimesh on every call (`BodySetup.cpp:1718-1727`).

   The caps would be enforced on numbers that are far too small. **Fix:** account from the uploaded counts: vertices Ãƒâ€” `sizeof(FProcMeshVertex)` + indices, with GPU and trimesh factors calibrated once in S0.

8. **Ã‚Â§3.10 enclosure factor E.** `TopSurface(eyeDir)` descends through carved space, so at the bottom of a 400 m, 2.2 m-wide shaft or a deep crater E = 0. The result is full skylight and no headlamp. `UNDERGROUND_SKYLIGHT_FADES` does not say whether luminance is measured before or after auto-exposure (`VoyagerWorld.cpp:597-600`, minimum brightness 0.08).

9. **Ã‚Â§5.5 "restore before AVoyagerWorld spawns Ã¢â€ â€™ startup collision sees records".** Startup collision is still the analytic lid. The only effect is that `ForcedColumns` is known earlier, which may push forced nodes into the synchronous arrival build at `:353`. No audit can exercise this, because `IsVoyagerTest()` blocks `LoadGameFromSlot` (`VoyagerGameMode.cpp:95`); see 4.3.

10. **Ã‚Â§2.4 "never pass the depth limit".** `ValidExcavationPrimitive` checks only the record floor (R Ã¢Ë†â€™ 2,950 m). Merged covers of up to 60 m radius and chain growth can reach below 400 m under the local surface. That breaks "A1 whole-column presentation is exact" and the 45-chunk bound. **Fix:** add the host's `surface Ã¢Ë†â€™ maxDepth` floor to the `isProtected` functor.

11. **Chunk names containing the content digest (INV-4).** If the digest is computed over the float mesh output, names diverge between different builds (editor host with packaged client). **Fix:** specify the digest over the integer inputs, meaning the chunk key plus the packed primitives.

---

## 3. Budget holes

1. **Whole-column commits at 400 m.**
   - A shaft column is 30-45 chunks, each up to 8 octant parts, so up to 360 components.
   - Pre-show (proxy copies) and commit (flips plus patch body creation) cannot be split, and Ã‚Â§3.7 only logs the event. At 10-50 Ã‚Âµs per flip that is 3.6-18 ms, which breaks the 4 ms spike cap.
   - **Fix:** amortize pre-show over several frames. This is safe for subtractive edits, because new surfaces always lie behind old ones as seen from existing air. Cap the parts per commit.

2. **Patch collision at commit.** For retires, `ShowBranch` calls `SetCollisionEnabled(QueryAndPhysics)` (`:505`), which creates a trimesh body synchronously. That is not a filter flip, and it is missing from the S0 probe list and from `CommitMaxFlips Ãƒâ€” p95`.

3. **Shared cook limiter.** Async cooks of forced patches (S4) also finish through `RecreatePhysicsState`, but they are not counted in `MaxInFlightCooks`. Use one in-flight limiter for patches and chunks.

4. **Forced patch allowance.** `MaxForcedPatchNodes = 600` is global, not per view. There is no fairness or pin priority in `InjectForcedNodes`, so with 4 players one player's pinned column can be starved. **Fix:** allow at least 150 per view and inject pinned columns first.

5. **Save spikes during digging.** The measured game-thread serialize is 1.94-4.12 ms before excavation bytes (`VOYAGER_CITY_LIFE.md:100-105`). A debounced save every 5 s while digging collides with the "frame delta Ã¢â€°Â¤ median + 4 ms" gate. **Fix:** bookmark save frames and budget them separately.

6. **Garbage collection.** Every edit creates new PMC components (names change with the digest) plus a `UBodySetup` per async cook, and retired components accumulate until GC runs about every 61 s. The 20 s stress windows can miss a GC cycle. **Fix:** run stress for at least 2 GC cycles, and gate GC frame time.

7. **Server net CPU.** An actor leaves `ActiveNetworkObjects` only once it is dormant on every connection (`NetworkObjectList.cpp:348`). Cells never relevant to some connection stay active. That means up to 4,096 cells Ãƒâ€” 4 connections evaluating `IsNetRelevantFor` at 10 Hz, with `ServerReplicateActors` cost unmeasured. **Fix:** spawn cell actors only near players, or measure the cost with 4,096 cells.

8. **Load time.** The "< 5 s save/load" target has no excavation measurement: decode, restore, forced arrival installs and first presentation for an archive at the soft cap.

9. **Probe fidelity.** The S0 probe uses a plain actor. `AVoyagerWorld` holds 2,000+ instance components (`AddInstanceComponent` is O(n)), and patch cooks contend with chunk cooks. Run the probe at production component counts.

---

## 4. Audit gaps

1. **Depth.** The deepest audit is `SHAFT_DESCENT_TO_100M`, but A1's limit is 400 m. Nothing measures 45-chunk columns, whole-column commit spikes or their memory. Add `SHAFT_400M_BUDGET`.
2. **Four players.** Nothing tests 4 views, even though D-048 gates on "holds its budget with four players": the forced allowance, `ServerChunkMiB`, and install latency multiplied by 4. Add an audit hook for extra views, or a 4-client packaged run.
3. **Restore ordering.** Excavation audits cannot load at `InitGame` (`VoyagerGameMode.cpp:95`), so restore ordering, startup presentation and `LEGACY_SCHEMA_6_LOADS_EMPTY` would be in-process `RestoreFrom` calls, as `VoyagerDestructionAudit.cpp:432-449` does. Add a second launch that loads the audit slot.
4. **Missing seam and seal fixtures:**
   - cube corner (three 60Ã‚Â° columns meet), not just a cube edge;
   - a diagonal neighbour that is not presented;
   - cross-face and corner lattices in the standalone harness, whose checks are flat-lattice only.
5. **Missing negative and consumer audits:**
   - ocean on shore and in low flight (1.7);
   - landing over a deep tunnel (1.6);
   - drone entry from a crater wall (1.2);
   - off-city dispatch (1.1);
   - carcass fall (1.4);
   - bolt hitting a pawn (1.5);
   - lighting at the bottom of a shaft (2.8);
   - headlamp on a client (1.10);
   - host view of a remote dig from far away (1.8).
6. **Other network cases:** server presentation behind the client when arriving at an existing network; client purge on system switch; a late joiner walking toward server tunnels before its cells arrive.
7. **Chunk material.** No chunk material contract is checked. `VoyagerRealismAudit.cpp:197` filters to `SpherePatch_`, so extend it to `Vox_` and `Seal_` (`M_NatureTerrain`, custom primitive data in [0,1)).
8. **Regression list omissions:**
   - S3: `Test-VoyagerDamageReplication.ps1`, because the save pipeline changes and new replicated actors arrive.
   - S6: `Test-VoyagerSurface.ps1` (rescue replaced, yet S6 lists only Hunt/Police/Crime/Realism), `Test-Voyager.ps1` (walk, land and exit probe plus NetTest after the movement and landing changes), `Test-VoyagerAtmosphere.ps1` and `Test-VoyagerCosmos.ps1` (skylight, fill and ocean changes).
   - S8: `Test-VoyagerProduction.ps1` (Safety plus preset benchmark) and `Test-VoyagerHome.ps1` (city-planet refusal).

---

## 5. Migration and process gaps

1. **Stale references after `d8a591c`.** Re-verify these in S3 and S7:

   | Plan cites | Actual location |
   |---|---|
   | `FVoyagerBlastProfile` at `VoyagerDestruction.h:32-39` | h:58-65 |
   | `Explode` at h:126 | h:159 |
   | `LocalOpeningSaveVersion` at h:114 | h:140 |
   | Building loop at cpp:490-498 | cpp:579-587 |
   | Pawn damage at cpp:499 | cpp:588-593 |
   | Debris wake at cpp:507-511 | cpp:596-601 |
   | System swap at cpp:296-305 | cpp:379-388 |
   | "`:330` pattern" | now `ShardCount`; the guard is at cpp:419 |
   | `OnRep_DamageRevision` at cpp:291-295 | no longer exists; replaced by `AVoyagerDamageShard::OnRep_Records` Ã¢â€ â€™ `NotifyReplicatedDamage` (cpp:323-354) |

   The new always-relevant, bounded 2 Hz shard design is a direct precedent. D-049 should explain why cells use dormant distance-relevant actors instead.

2. **Downgrade loses digs.** A pre-schema-8 build loading a schema-8 file skips `ExcavationArchives`, and its next save drops them silently. At minimum, add a guard now that refuses to save when `WrittenSchema > CurrentSchema`, so schema 9+ is protected.

3. **Protection retune erases digs.** "Restore drops protection violators" deletes digs after a site retune, which contradicts the "a bad file never erases digs" rule. Keep them opaque or skip presenting them instead.

4. **No cross-system archive cap.** Save size and serialize time grow with systems visited (the city-archive precedent). Define a global cap and document what happens at it.

5. **Hidden ceiling.** The 4,096-cell-per-system refusal ("EXCAVATION RECORD FULL") is a hard ceiling under D-047. Record it in D-049 as an owner-visible limit, or make it merge-based.

6. **Process.**
   - The tag `voyager-excavation-a1` does not follow the CLAUDE.md Ã‚Â§8 `phase-N-mM` convention; record the exception or align it.
   - S8 should also move the CLAUDE.md Ã‚Â§9 "Current work" pointer from VOYAGER_PRODUCTION to VOYAGER_EXCAVATION.
   - Put `FVoyagerExcavationArchive` in its own tiny header, so the UCLASS header is not included everywhere through `VoyagerGameMode.h` (R11).
