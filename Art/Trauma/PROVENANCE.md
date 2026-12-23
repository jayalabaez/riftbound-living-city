# Voyager impact presentation

`Scripts/bake_voyager_fragments.py` derives the cosmetic head, arms and legs
of CitizenGuard, CitizenMale and CitizenFemale from the tracked glTF and
binary pairs under `Art/Characters/Generated`. The [character provenance
record](../Characters/PROVENANCE.md) documents the underlying CC0 assets,
including clothing, footwear, eyes and hair. No external body part meshes
or textures were added.

The generator selects triangles by the combined skin weight of each branch,
clips them at its root joint and fits the open edge to the runtime cap. It
keeps the original UV islands and surface normals, interpolating at new
vertices. The parts use the original bind pose and move as rigid pieces.
The cut faces and helmet details are authored separately in
`Source/Riftbound/VoyagerTraumaFX.cpp` with the project mesh builder.

Run `python Scripts/bake_voyager_fragments.py` with NumPy and the character
Git LFS files present to rebuild `Content/CityData/trauma_fragments.bin`.
Use `--check` for a byte-for-byte comparison. The little-endian TRF1 file
contains 15 pieces ordered by model, then head, left arm, right arm, left
leg and right leg. Each has Skin, Cloth, Boots, Hair and Eyes sections,
with local indices and positions in centimetres. The cut is at X = 0.

Blood drops and stains instance Unreal's built-in sphere and cylinder with
the project's surface material. No third-party model, gore texture or plugin
was acquired. The presentation pool has no replicated state, collision
responses or authority over hit classification.

The full setting tracks up to 12 recent wounds on the moving skeleton and
reuses the same droplet pool for a short, diminishing trickle. These visual
events are independent of the server's wound timer and health drain.

## Local ragdolls

VoyagerRagdollRig.cpp derives capsule dimensions and joint frames directly
from the reference skeletons of the same three shipped characters. The
physics shapes, joint limits and impulse response are original runtime
code. The engine's built-in Chaos solver runs them locally. No additional
character asset, motion capture or plugin was imported.

## Pulse sidearm

`Source/Riftbound/VoyagerSidearmView.cpp` defines an original first-person
sidearm and pressure glove. The receiver, recoil carriage, emitter, sight,
grip and charge readout use the project's [Kestrel finishes](../Ships/PROVENANCE.md)
and plate builder. The charge indicator reflects the actual magazine count.
All meshes are generated locally for the owning player. No external firearm
model, animation, font or image was used.
