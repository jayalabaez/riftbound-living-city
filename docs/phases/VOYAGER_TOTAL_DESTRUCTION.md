# Voyager total destruction: everything breaks, and it stays broken

The owner's instruction of 2026-09-16: focus on destruction, everything is to be destroyable, the
planet included, and every destruction scale and fidelity problem is to be fixed. This page is
the inventory, the scale contract and the evidence. Decisions are D-050 (this page's rules) and
D-048/D-049 (the planet, tracked in [VOYAGER_EXCAVATION.md](VOYAGER_EXCAVATION.md)).

## Inventory

What exists in a Voyager world, whether it breaks, by what, and what stays.

| Object | Breaks by | Decision rule | What stays | Presentation | Since |
|---|---|---|---|---|---|
| Building walls, glass, trim, slabs, doors, furniture, roof plant | shots, bolts, charges | `lc::BuildingStructure`: local openings, wall-loss and blast-load support failure | openings and fallen storeys in the save; **rubble pile with collision** | cell fragments, Chaos chunks, falling sections, then a lasting heap | D-046, D-047, **D-050** |
| Trees (broadleaf, conifer) | bolts, charges, the sidearm, the tool | `lc::BreakThreshold(Tree, height)`; blast damage falls off over half the blast radius | broken key; **felled trunk lying where it stood** | instance hidden, trunk collision removed, a wood body carrying the tree mesh topples, then the lying trunk | **D-050** |
| Boulders | as trees | `BreakThreshold(Boulder, extent)` | broken key | instance hidden, five stone chunks | **D-050** |
| Shrubs (canopy-level) | as trees | `BreakThreshold(Shrub)` | broken key | hidden, one light body | **D-050** |
| Grass, ferns, ground shrubs | blasts | inside a scorch disc (half the blast radius) | scorch record per planet | instances hidden; a dark disc on the ground | **D-050** |
| Street lamps and posts, street sign blades, plaza navigation lights | bolts, charges, the sidearm | `BreakThreshold(Fixture, extent)` | broken key | hidden with lettering; street light off; a metal body | **D-050** |
| Landing pad, landing lights, the archive at the pole | bolts, charges, the sidearm | `BreakThreshold(Landmark, extent)` | broken key | hidden, collision off; slab shatters, pillars and lights thrown | **D-050** |
| Mineral crystals | shots, tool | health 30 | harvested key | shards vanish, minerals credited | 0.8 |
| Citizens, animals, officers, drones, cruisers, patrol ships, pirates, the player | weapons, blasts | per-actor health | deaths are session state; citizens' records live in the city core | existing | 0.9 |
| The player's ship | weapons, blasts | hull and shield | recovers at the pole | existing | 0.8 |
| Terrain | bolts, charges, the tool (S7) | `lc` `world/Excavation.h`: integer capsules per level-13 cell, merged when full, protected volumes | capsule records, saved as VEX1 archives (schema 8) and replicated as dormant cells | face-consistent marching-cubes chunks per level-17 column with wall seals, committed only when cooked (S5); rescue, hold, debris, landing, police, wildlife, vegetation, crystals, HUD and darkness follow the presented ground (S6) | D-048 A1, S0–S6 done; S7 triggers in progress |
| Roads, sidewalks, plazas, skybridges | — | not yet: these are ground and belong to no building | — | — | open: craters (A1 S7) are the intended way to break ground |
| Asterion Prime's towers (ecumenopolis) | — | not yet: 60–420 m parts with no storey model | — | — | open |
| Debris itself | blasts shove it | — | expires after 45 s | — | by design |

## Scale contract

Every destruction presentation is sized from the same numbers, so what the player sees matches
what the rules decided.

| Quantity | Value | Source |
|---|---|---|
| Blast radius: sidearm bolt / ship bolt / charge | 7 m / 15 m / 22 m | `explorer_gear.json`, `FVoyagerBlastProfile` |
| Structural reach (supports, trees, fixtures, landmarks) | half the blast radius | `blast_structural_reach_fraction` |
| Scorch radius (ground cover) | half the blast radius, 1–30 m | `scorch_reach_fraction` |
| Blast damage at distance d | damage × (1 − d/reach)² | `lc::BlastDamageAt`, the support rule |
| Break thresholds | tree 60 + 12/m of height (98–197); boulder 90 + 25/m (135–350); shrub 25; fixture 30 + 10/m; landmark 200 + 10/m | `lc::BreakLimits`, `destruction.json` |
| Sidearm pulse / tool pulse | 34 / 20 per hit, 0.19 s cadence | `ServerMine` |
| Opening from a shot / bolt / ship bolt / charge | 46 cm (+14 per hit to 260) / 160 / 300 / 240 | `destruction.json`, gear |
| Fragment cells | 18–60 cm | D-046 |
| Concrete chunk | ≥ 8 kg, real density 2,300 kg/m³ | `destruction.json` |
| Wood body | tree trunk box (2r × 2r × h), 620 kg/m³, carrying the tree mesh | **D-050** |
| Metal body | fixture box, 2,700 kg/m³ | **D-050** |
| Debris pool | 160 bodies (was 96); full simulation within 30 m, settle by 120 m, none past 250 m | `maximum_debris_bodies`, physics LOD |
| Rubble pile | volume = fallen storeys × (perimeter × 4.8 m × 0.36 m + area × 0.24 m) × 1.6 bulking; 12–96 boxes of 0.6–2.4 m; spill 2.5 m + 0.6 m per storey; height 0.9 m + 0.55 m per storey, at most 6 m | `RubbleBoxes`, `rubble_max_boxes` |
| Rubble timing | 8 s after a fresh collapse; at once when restored, joined or rebuilt | `rubble_delay_seconds` |
| Felled trunk timing | after the debris lifetime (45 s) for a fresh fall; at once otherwise | `debris_lifetime_seconds` |
| Records | 4,096 keys per (planet, kind, slice) × 8 slices; 2,048 scorches per planet, merging the closest pair when full | `lc` `world/Breakage.h` |

## Milestones

| Step | Content | Status |
|---|---|---|
| TD1 | Pure breakage rules; broken-instance and scorch records, saved (schema 7) and replicated in slices; trees, boulders, shrubs, ground cover, street fixtures and landmarks break; felled trunks and rubble piles persist; larger debris pool; audits | **Done** 2026-09-16: headless, rendered, networked, packaged solo and packaged networked |
| TD2 | Roads, sidewalks and plazas break through craters (A1 S7); undermined buildings (A3 ground support) | Not started |
| TD3 | Asterion Prime's towers: a storey model for ecumenopolis parts, local openings and collapse | Not started |
| A1 S2–S8 | The planet: mesher, records, forced patches, presenter, consumers, triggers, qualification | S0–S6 done 2026-09-16: craters and tunnels present as voxel geometry with seals, every consumer follows the presented ground; S7 (player triggers) in progress |
| C | Planet-destruction event (D-048 C) | Not started |

## TD1 — what was built (2026-09-16)

- **Pure rule** `Sim/include/livingcity/world/Breakage.h`, 8 tests: thresholds, blast falloff,
  sorted key records with a hard capacity, scorches that merge when full without unburning,
  and an allocation-free check. Quick CI: 255/255.
- **`AVoyagerBreakage`** (`VoyagerBreakage.h/.cpp`): records for every visited system, transient
  partial damage, `AVoyagerBreakageShard` slices with a packed wire format, schema-7 save fields
  (`UVoyagerSave::Broken`), validated restore, client diffing that presents only unseen keys.
- **Presenters.** `AVoyagerVegetation` (trees, boulders, shrubs, ground cover, scorch marks, felled
  trunks), `AVoyagerSettlement` (lamps, sign blades, plaza lights; rubble piles), `AVoyagerWorld`
  (pad, landing lights, archive). Each implements `IVoyagerBreakableSource`.
- **Debris.** `FVoyagerDebrisSpec`, riding visual meshes, wood and metal materials, angular
  velocity per spec, pool cap 160 (`maximum_debris_bodies`, clamp 12–256).
- **Weapons.** `AVoyagerDestruction::Explode` applies breakage after buildings and before pawns;
  `ServerMine` sends unresolved tool and sidearm hits to breakage. Trunk capsules block
  `ECC_Visibility`.
- **Audit.** `Scripts/Test-VoyagerBreakage.ps1` (`-Render`, `-Network`, `-Packaged`) and
  `VoyagerBreakageAudit.cpp`; the destruction audit gains the rubble-pile check and uses the
  configured pool cap.

## TD1 evidence

All on 2026-09-16 with Windows security settings unchanged and normal expedition saves
unchanged in every run.

### Headless, editor

Breakage audit: **24 checks in 17.2 s** on a forest planet (seed 1, planet 3).

| Event | Reach | Candidates | Broken | Bodies | Breakage ms |
|---|---|---|---|---|---|
| charge at a tree trunk | 11 m | 2 | 1 tree | 1 wood body with the tree mesh | 1.36 |
| charge at a boulder | 11 m | 1 | 1 | 5 stone chunks | 1.58 |
| charge under a street lamp | 11 m | 3 | 3 fixtures | 3 metal bodies | 1.25 |
| charge on the landing pad | 11 m | 12 | pad + 3 lights | 6 slab pieces + 3 | 2.25 |

The tool felled a second tree at exactly its threshold after the expected number of 20-point
pulses and not one earlier; a broken instance took no more damage; the scorch hid ground cover
that had stood within 11 m of the tree and drew its mark; records survived save, clear and
restore identically, malformed records were refused, and the disk save carried schema 7 with the
felled tree's key. The felled tree left a lying trunk. The pad lost its collision.

Destruction audit: the wall-loss collapse (6 → 4 storeys, 42 sections) and the ground blast
(4 → 0, 48 sections) both ran with the pool at its new cap of 160 bodies. The rubble-pile check
is below.

### Where a blast spends its time

The audit logs each blast's breakage cost split into collecting candidates from the presenters,
applying the rule and presenting the breaks with their bodies, and the scorch. Rendered editor,
forest planet, one charge each:

| Blast | Candidates | Broken | Bodies | Collect | Apply | Scorch | Total ms |
|---|---|---|---|---|---|---|---|
| at a tree trunk | 2 | 1 | 1 | 0.43 | 0.64 | 0.40 | 1.46 |
| at a boulder | 1 | 1 | 5 | 0.26 | 1.29 | 0.29 | 1.84 |
| under a street lamp | 3 | 3 | 3 | 0.03 | 0.90 | 0.20 | 1.12 |
| at the archive | 12 | 9 | 19 | 0.43 | 3.86 | 0.20 | 4.50 |
| on the landing pad | 13 | 1 (+3 lights) | 6 | 0.47 | 1.27 | 0.07 | 1.80 |

Apply is almost entirely body spawning: about 0.2 ms per body while the debris pool is still
filling, since a pool slot that has never been used is a fresh actor spawn. The rules and the
records are microseconds. The archive blast, nine stone parts thrown as nineteen bodies, is
the densest single breakage in the game and the worst case measured; in the packaged build the
same blast cost 1.9 ms. The audit gate is the frame's 5.6 ms spike headroom (`CLAUDE.md` §4),
the same gate the destruction audit applies to a building's first hit, and every blast is under
it. A pool that is pre-warmed at world start would take spawning out of every blast and
collapse; it is the next optimisation, not a fidelity problem.

### Rendered, editor

`Test-VoyagerBreakage.ps1 -Render`: 31 script checks, 24 audit checks in 24.6 s, worst blast
4.50 ms (the archive, above). Captures, inspected by eye: `TreeStanding` (the target tree by the
city), `TreeFalling` (the tree mesh riding its wood body, tilting away from the blast, ground
cover under it already gone), `TreeDown` (the body lying, scorch mark drawn), `FallenTrunk`
(after the debris lifetime: a felled trunk lying on dark scorched ground with the city behind),
`BrokenLamp` (the plaza with the lamp gone and its street light out) and `BrokenPad` (the pole
with the pad dark and its nearest lights gone).

A first rendered run captured `BrokenPad` from the city instead of the pole: the audit had
healed the explorer by writing the pawn's health, but the city core owns the player's health
and wrote its own value back on the next sync, so the lamp and archive blasts accumulated and
the pad blast killed the explorer, whose rescue teleported them to the city before the capture.
The audit now heals through the core's recovery call, as the game's own rescue does. No
gameplay code changed.

### Networked, editor

`Test-VoyagerBreakage.ps1 -Network`: 33 script checks. Host: 24 audit checks in 47.6 s, worst
blast 3.51 ms. Peer: it refuses damage (`REMOTE_BREAKAGE_AUTHORITY_GUARD`), receives the tree
and scorch records (`REMOTE_RECORDS_ARRIVE`), hides the tree and draws the scorch mark
(`REMOTE_TREE_HIDDEN`, `REMOTE_SCORCH_MARK_DRAWN`), lays the trunk (`REMOTE_FALLEN_TRUNK_LIES`)
and hides every landmark key its records carry (`REMOTE_LANDMARK_HIDDEN`: the count of hidden
landmarks equals the count of broken landmark keys, since the nearest-landmark lookup skips
hidden ones and cannot name what must be hidden). The peer ran with `-NullRHI`.

### Packaged

`Package.ps1` archived 8 updated files with 0 errors and 0 warnings. `Test-VoyagerBreakage.ps1
-Packaged`: 25 script checks, 24 audit checks in 24.6 s, worst blast 1.86 ms. `-Packaged
-Network`: 33 script checks, host worst blast 1.77 ms, every peer check passed. The packaged
audit binary predates the audit-only heal change above; the gameplay code is the same.

`Test-VoyagerDestruction.ps1 -Packaged`: 51 script checks, 48 audit checks in 29.0 s. The
ground-blast collapse (4 → 0 storeys, 48 sections) presented in 2.38 ms with 1.43 ms of emission
and the pool at 160; `COLLAPSE_LEAVES_A_RUBBLE_PILE_WITH_COLLISION` passed, with the heap's box
overlap found inside the building's footprint after the 8 s delay.

### Regressions

Headless editor: Realism, Gear, Hunt and Police audits passed; the destruction audit passed
headless, rendered and networked earlier in the day and packaged above. Quick CI: green in 44 s
(purity clean, 255/255 tests, determinism and replay unchanged). Normal expedition saves were
hashed before and after every run and never changed. Windows security settings were not
changed.
