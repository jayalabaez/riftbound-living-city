# Citizen and officer motion — hinges, grounded gait, collapse

The owner's 2026-09-23 report: walking humans bend their elbows 180 degrees the wrong way, and
the death animations are wrong. D-065 records the decision; this page is the evidence.

Everything here is authored offline by `Scripts/bootstrap_voyager_characters.py` from the
CC0 MakeHuman sources and checked on the exported glTF by
`Scripts/check_voyager_character_joints.py` (new) and
`Scripts/check_voyager_character_geometry.py` (motion gates updated). Neither needs Unreal.
The runtime contract is unchanged: six clips per variant, `AnimationSingleNode`, Walk and
Run phased from replicated gait distance at 124 cm and 210 cm per cycle, Death clamped at
its last frame from the replicated `DeathTime`.

## What was wrong

Measured on the previous `CitizenMale` and `CitizenGuard` clips (39 gate failures):

| Clip | Defect |
|---|---|
| Walk | Both elbows flexed backwards in 31/31 frames. Stance knee 55.7 degrees at mid-stance and pelvis 7-10 cm below standing: a crouch. Planted foot slid up to 8.2 mm a frame. Arms a quarter cycle out of step with the legs (correlation -0.25). |
| Run | Elbows backwards 23/23 frames with 24 degrees of forearm roll. Stance knee 55.8 degrees, pelvis 8-15 cm low, arms out of step (+0.34). |
| Talk | The gesturing elbow backwards 91/91 frames. |
| Death | A rigid backwards topple: knees folding backwards, shoes sliding up to 28 mm a frame and lifting 7 cm, the body ending with its head and feet raised and the hands in the air. |
| Idle, Talk, Aim | Soles bobbing between 2.2 and 2.8 cm (breathing on the root) and sinking to 1.87 cm on the guard; bind-pose stance 39 cm wide; flat splayed hands. |
| Aim | Both arms straight out at shoulder height, hands about 30 cm from the carbine the runtime places. |
| Police officers | Vest, badge and carbine fixed to the actor, so they stayed at chest height over a fallen officer and did not lean with the run. |

The elbow cause: the forearm was flexed with a raw rotation about the upper arm's local X
axis after the rest rotation from the bind A-pose to hanging had already turned that axis,
so "bend forward" bent backwards.

## What changed

- **Hinges by construction.** Every limb bone is posed by carrying its bind front along
  (`frame_rotation`). Elbows flex towards the arm's own front; knees are two-bone IK with a
  pole. Measured roll across every elbow and knee is at most 5 degrees.
- **Standing.** Feet under the hips (24 cm apart), knees 5 degrees, toes out 8 degrees,
  soles exactly on the 2 cm contact height; breathing moved from the root to the spine.
- **Walk.** The shoe's own sole rolls heel strike, foot flat, heel rise: each substep turns
  the foot about its lowest vertex while the ground carries that vertex back, then each
  planted shoe is settled on the floor as actually skinned. 60 % stance, 18 cm step width,
  pelvis highest at mid-stance, 4 degree pelvic turn and 3.5 degree drop, chest
  counter-rotation, level head, arms in step with the opposite leg. The knee follows a
  human curve: about 12 degrees at mid-stance, 38 at toe-off, a 52-56 degree peak early in
  the swing.
- **Run.** 38 % stance with a real flight phase (a 9 mm ballistic hop), 44-46 degrees of
  stance knee, 104-106 degree swing peak, 6 degree forward lean, arms pumping at 90 degrees.
- **Hands.** A relaxed curl in every clip, loose fists running, a grip when aiming.
- **Aim.** Two-bone arm IK puts the right hand on the carbine's pistol grip and the left
  under the receiver, where `VoyagerCitizenVisuals.cpp` places the weapon.
- **Death (1.4 s).** A flinch; the knees give with the shoes planted and the body already
  tipping back; the heels peel up over the toes once a shin leans more than 28 degrees
  over the foot; it sits down hard, rolls onto its back, rebounds and lies flat with the
  head turned and the arms resting on the floor. Each frame aims the pelvis through the
  floor and lifts the skinned body back onto it, so hips, back or head land exactly; the
  leg IK keeps the shoes and calves on the floor as the legs slide out. Male, Female and
  Guard fall to different sides.
- **Police gear** rides the `spine02` bone, converted from the mesh's reference pose, so it
  leans with the run and goes down with the officer (`VoyagerPolice.cpp`).

## Evidence

`python Scripts/check_voyager_character_joints.py` — ALL CHARACTER CLIPS PASS for all three
variants and six clips. The same command on the previous assets reports 39 failures.
`python Scripts/check_voyager_character_geometry.py` — PASS. Generation is deterministic
(two runs byte-identical); outputs from two NumPy/SciPy versions differ only by float noise
near 1e-16 and give identical reports.

| | Walk (M / F / G) | Run (M / F / G) |
|---|---|---|
| Elbows or knees flexing backwards | 0 | 0 |
| Mid-stance knee, degrees | 11.6 / 18.7 / 5.6 | 43.6 / 45.9 / 44.0 |
| Swing knee peak, degrees | 55.5 / 52.3 / 55.4 | 104-106 |
| Planted-foot slip, mm per frame | at most 3.4 | at most 5.0 (the ground moves 95 mm a frame) |
| Pelvis from standing, cm | -0.6 to -5.6 | -2.8 to -5.9 |
| Arms against legs | +0.98, 3 % lag | +0.99 to +1.00, 0 % lag |

Death: shoes slip at most 1.1 mm a frame while the knees give; at rest the spine lies within
5 degrees of level with back and lower legs on the floor and the hands within 5.4 cm of it.

Renders of both versions, driven by the same skinning the checker uses, are kept under
`Saved/CharacterAnimationAudit/` (not tracked): the before/after contact sheet and GIF, the
female and guard variants, the guard's aim and the hands.

## Importing

The clips reach Unreal only through the character import:

    "C:\Program Files\Epic Games\UE_5.8\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" Riftbound.uproject -unattended -NullRHI "-ExecutePythonScript=Scripts/bootstrap_voyager_characters.py" -RiftCharacterClipsOnly -NoSplash

or the full `Scripts/Build.ps1`, which also compiles the police change. Not yet run from
this session: it has no access to the engine. Verify in play that walking citizens,
running guards, a shot officer and a guard's aim look as the renders do.

## Limits

- Still six fixed clips in single-node mode: switching Idle to Walk or dying mid-stride
  snaps to the new clip's pose, there is no blending, and every citizen shares one gait.
- Fingers are posed per clip, not animated within one.
- The Aim targets duplicate the carbine's placement from `VoyagerCitizenVisuals.cpp`; move
  both together. The police carbine is a different box set and only approximately in hand.
