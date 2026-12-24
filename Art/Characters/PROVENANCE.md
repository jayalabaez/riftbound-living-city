# Riftbound humanoid characters

Prepared on 2026-09-13 for the public Riftbound repository. These are actual
skinned humanoid meshes with authored anatomy, fitted clothing, shoes, hair,
eyes and detailed skin maps. They replace the assembled primitive NPC bodies.

## CC0 source assets

The MakeHuman Community explicitly releases its core graphical assets under
CC0 1.0, including the base mesh, targets, textures, clothes and poses. This
permission covers the original files and scripted derivatives, so these source
assets and the imported Unreal packages may be redistributed with this project.

- Official license: <https://static.makehumancommunity.org/about/license.html>
- Repository asset policy: <https://github.com/makehumancommunity/makehuman/blob/master/LICENSE.md>
- Core asset pack and per-asset CC0 listing: <https://static.makehumancommunity.org/assets/assetpacks/makehuman_system_assets.html>
- CC0 legal text: <https://creativecommons.org/publicdomain/zero/1.0/>

Source assets include the hm08 base mesh; default rig and skin weights; adult
shape targets; high-poly eyes with a brown iris map; three adult skin maps;
male_casualsuit03, female_casualsuit01 and male_worksuit01 outfits; shoes01;
and short01/bob01 hair. The files credit the MakeHuman Team, Data Collection AB,
Joel Palmius and Jonas Hauquier; original credit headers are retained.

`sources.json` records the exact upstream revision, direct source URLs, archive
member names, CRC values, byte counts and SHA256 hashes. The selected archive
members are read from the official pack with HTTP Range requests; the complete
267 MB pack is not required or distributed.

MakeHuman's application code uses AGPL, but no MakeHuman program logic is copied
into the game or pipeline. The accompanying Python code is project-authored.
No Epic mannequin, MetaHuman, Fab, Mixamo, paid marketplace or restricted raw
character content is included.

## Project-authored conversion and animation

`Scripts/bootstrap_voyager_characters.py` fits the CC0 clothes/body parts to
three adult shapes through their published vertex correspondences. Covered
body faces are removed. Skin weights transfer through the same correspondence;
small facial and toe bones merge to retained parents, leaving 77 crowd bones
and four influences per vertex. Models use a 178 cm height and a ground pivot.

The Idle, Walk, Run, Talk, Aim and Death clips are newly authored by this project.
The Death clip remains the fallback when a local Chaos rig is unavailable.
Each collapse keyframe uses the actual skinned body, clothing and shoes to keep
2 cm of ground clearance, with lowered resting shoulders.
No downloaded animation or motion-capture performance is used.

Version 0.9 regenerates eye placement/pupils and the walk/run foot targets with pelvis
motion to reduce sliding and preserve planted feet. The Aim clip supplies a weapon-ready
guard pose. These remain scripted derivatives of the same credited meshes and rig; no new
third-party character source or animation pack is introduced. The read-only geometry audit
is `Scripts/check_voyager_character_geometry.py`.

The 2026-09-23 revision (D-065) re-authors all six clips in the same script: limbs are
posed as anatomical hinges, the gait rolls each shoe's sole over the ground, standing keeps
the feet under the hips, hands curl, the aim reaches the carbine by arm IK and the collapse
settles the skinned body on the floor. It is still procedural, project-authored motion on
the same CC0 meshes and rig; no motion capture, animation pack or third-party code is
added. `Scripts/check_voyager_character_joints.py` audits hinges, gait and ground contact.

Unreal imports the generated glTF/bin files as skeletal meshes and animation
sequences. Native skeletal reduction creates three LODs. Materials provide
streamed skin/cloth textures, subtle skin scattering, normal-mapped clothing,
masked hair and separate eye shading, with runtime tint controls for variety.

## Reproduction

1. Run `python Scripts/bootstrap_voyager_characters.py --prepare` with NumPy and
   SciPy available to fetch the selected sources and regenerate the models.
2. Run the same script through Unreal Editor's `-ExecutePythonScript` option.
3. Inspect `Saved/VoyagerCharactersReport.json` for imported mesh/animation
   paths, actual assigned material and texture paths, dimensions and LOD vertex
   counts. Assets keep their stable Interchange import paths to make reimports
   repeatable without redirector collisions.

`--fetch` refreshes source data only; `--geometry` regenerates meshes and clips
from the existing local sources without network access. Runtime play is offline.

Passing `-RiftCharacterMaterialsOnly` to the Unreal invocation repairs the saved
mesh material assignments without reimporting geometry, textures or animations.
Passing `-RiftCharacterAudit` performs a read-only reload and verifies the saved
material assignments and on-disk texture dependencies. It only updates the
report under `Saved/` and does not modify content packages.
`-RiftCharacterClipsOnly` updates generated motion through Interchange while
reusing existing textures and master materials, regenerates the same mesh LODs
and rebinds the real materials. It also removes the known early unused character
output only after AssetRegistry confirms that no assets reference it.

## Household actions (2026-12-19)

Sit, Sleep, Eat and Drink are original animations for the three existing CC0
rigs. The local geometry pass authors 30 Hz joint tracks and the clips-only
import produces the twelve new Unreal animation sequences. No downloaded
animations, likenesses or motion capture were used. The explorer uses the
existing clothed male civilian mesh during apartment actions. Run both
check_voyager_character scripts to measure joint and support clearances.

## Wounded motion

The project authors the six additional motions procedurally in
`Scripts/bake_voyager_wounded.py` using the existing CC0 character rigs.
Run `python Scripts/bake_voyager_wounded.py --check` to regenerate in memory
and check joint limits, hand contact, crawl reach, ground clearance, loop
continuity and an exact match to `Content/CityData/wounded_motion.bin`.
This file contains only visual motion tracks. The WND1 header lists the
three models, six clips and animated joints. Each little-endian frame
stores root translation in centimetres and local unit quaternions in
Unreal coordinates. The runtime mirrors the authored left-side reactions
for right-side wounds. No external animation library or motion capture
was used.

## Voyager explorer and conversation overlays

The explorer reuses the CitizenGuard skeletal mesh and existing idle, walk,
run, aim and household clips from this pipeline. The helmet, harness, tanks
and exhaust are original runtime geometry in VoyagerExplorerView.cpp using
the existing ship finishes. Carried equipment reuses the game's own gear.
VoyagerAttention.cpp adds procedural head, eye and jaw motion to existing
joints. No new character likenesses, motion captures or voice recordings
were imported. The separate NVIDIA CPU text index has its own license and
revision in Plugins/RiftboundACE/ThirdParty/GameAgentSDK.
