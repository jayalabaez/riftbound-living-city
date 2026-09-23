# Debris rests on something

The owner's 2026-09-23 report: after buildings are destroyed, particles stay stuck in the air.
D-066 records the decision; this page is the evidence.

## What was wrong

Four separate things left debris in the air. The first three were measured on a Python port of
the shipped presentation code (the same random stream, integrator and placement rules) against
a building with a flat or a 12 % sloping plot; the fourth is read from the code and reproduced
by the audit below.

| What | Measured before | Cause |
|---|---|---|
| Masonry from a blast that did not collapse a storey | 90 of 90 fragments at rest in the air, at the opening's height: 0.6 m, 5.4 m or 15 m up | the blast shower's ground datum was the impact point itself |
| Fragments of a collapse | 84-90 of 168 (50-54 %) at rest in mid-air, at the ruin's roof height beside it | rest height chosen from where a fragment started, not where it landed, in a frame not turned with the building |
| The lasting rubble heap (boxes with collision) | 113, 327, 156 and 400 of 768 boxes over eight seeds each (15-52 %) standing on nothing; worst heap 61 of 96 | boxes placed at random heights through the heap's volume |
| Chaos chunks | frozen on a ruin top, a tree or a heap, they stayed when it went | a body froze after one slow frame with no look at what was under it, and nothing woke it |

An old heap also stayed on top of a ruin that had just fallen further, until the new heap was
due eight seconds later, and fragments lying on a ruin top stayed when it fell.

## What changed

- **`FVoyagerRuinGround`** (`Source/Riftbound/VoyagerRuinGround.h`): where rubble lies around a
  building, by rule: the top of the standing storeys inside its walls, the floor of the storey
  something is already inside, the 225 cm foundation apron, and beyond it the analytic ground
  the city's roads are laid on, bilinear over a 9 x 9 lattice. The same on every machine.
- **Fragment showers** (`AVoyagerRubbleBurst`) are sent as one `FVoyagerRubbleShower` in the
  building's own frame. Each fragment falls to the rule's surface under where it is now; where it
  first lands, one line trace against static geometry confirms what is there, and that surface
  stands in for the rule near that spot: a hole in a slab or a drop lets it fall on, a kerb it
  sits on. It glances off the ruin's walls below the top and off steps over 40 cm. Masonry from
  an opening leaves along the face's normal. When the ruin falls further, what lay on its top
  falls with it. Long frames are flown in 1/30 s steps; anything still flying after 8 s is laid
  on what a trace finds.
- **The heap** (`RubbleBoxes`) stacks: a 40 cm height field of the standing storeys, apron,
  ground and the openings through those floors (from the building's damage record, so every
  machine builds the same heap); each box rests on the highest point under its tilted bottom
  face, 5-12 cm sunk in, and raises the field under its top face. An old heap goes as soon as
  the ruin falls further or a restore stands storeys back up.
- **Chaos bodies** freeze only after 0.6 s still (`debris_rest_hold_seconds`) and when a slimmer
  box swept down finds static geometry under them. A frozen body within the far range looks
  again every second or so (`debris_support_check_seconds`, phased), and building damage, a
  broken tree or fixture and presented excavation wake the frozen bodies in their volume.

## Evidence

`Scripts/Test-VoyagerDestruction.ps1`, editor, 2026-09-23, with six new checks. Each resting
fragment must have static geometry within 15 cm under its centre or one of four points around
it; each frozen body under a 5 x 5 grid over its lowest face, within 20 cm, or touching static
geometry; each heap box under a 13 x 13 grid over its underside, within 10 cm of the ground,
the ruin or another box.

| Check | Solo | Host and client |
|---|---|---|
| `COLLAPSE_FRAGMENTS_REST_ON_SURFACES` | 112 resting, 0 in the air, settled 5.7 s after the collapse, 134 landing traces | 112, 0, 5.6 s, 135 |
| `BLAST_FRAGMENTS_REST_ON_SURFACES` (blast on the second storey, then a partial collapse) | 3 showers, 628 resting, 0 in the air, 706 traces | same |
| `RESTING_DEBRIS_IS_SUPPORTED` | 153 frozen bodies, 0 in the air | 159, 0 |
| `FROZEN_DEBRIS_WAKES_WHEN_ITS_SUPPORT_FALLS` | three blocks frozen on the ruin's top slab all simulate again in the frame of the ground blast | pass |
| `WOKEN_DEBRIS_FALLS_WITH_THE_RUIN` | 3 s later each is more than 1.5 m below where the slab was | pass |
| `RUBBLE_HEAP_BOXES_REST_ON_SUPPORT` | 96 boxes, 0 in the air | 96, 0 |
| Whole audit | `COMPLETE PASS` 57 of 57 report checks | 71 of 71, client 12 of 12 |

The first runs of these checks found what the design missed, each fixed before the passing run:
a fragment bouncing forever between a kerb and the lower ground the rule knew; a fragment that
sank more than a step below its surface in a long frame and was treated as hitting a wall; slab
sections lying across the holes that stage 7's openings cut in the ruin's top slab, which a
five-point probe under the body could not see; heap boxes placed from their centre's footprint
rather than their tilted faces' (two boxes about 25 cm up); and two boxes over the hole the
ground blast cut in the foundation, where the ground lies 32 cm lower.

Cost in the same runs: the wall-loss collapse presents in 1.1 ms (2.0 ms worst) and emits in
3.0 ms, the ground blast 2.5 ms and 3.1 ms, inside the frame's 5.6 ms spike headroom. Landing
traces are about one per fragment, at most 48 a shower in a frame.

`Scripts/Test-VoyagerBreakage.ps1`, where felled trees and broken fixtures ride the same bodies,
passes 25 of 25. `Scripts/Test-VoyagerExcavation.ps1`, whose `DEBRIS_FALLS_INTO_CRATER` covers
debris settling in a crater, stops earlier at `VOXEL_APPLY_WITHIN_BUDGET`: one whole frame of
about 34 ms against a 17 ms median, while the presenter's own p99 is 0.64 ms. The committed code
without this change, built and run the same way on the same machine minutes apart, fails the
same check with 34.7 ms, so that spike predates D-066 and is still to be found; the crater
check is not reached in either run.

## Limits

- Fragments lying on a ruin top that a later opening holes stay for their 13 seconds.
- The heap does not see neighbouring buildings or street furniture inside its spill, and on the
  ground it follows the analytic surface, as the roads do.
- A body wedged between two walls with nothing under it keeps simulating rather than freezing.
