"""Measures the generated citizen clips the way a player sees them: skinned, on the ground.

python Scripts/check_voyager_character_joints.py [Art/Characters/Generated/CitizenMale.gltf ...]

Needs numpy and scipy, nothing from Unreal. With no arguments it checks every generated
variant. It prints one report per clip and exits non-zero if any gate fails:

  hinges   every elbow and knee flexes the anatomical way (elbows to the front, knees to the
           back), never folds past 150 degrees, and carries no more than 10 degrees of roll
           relative to the bone above it (a larger roll twists the skin like a candy wrapper).
  floor    no skinned vertex - body, clothes, shoes - drops below the 2 cm contact height.
  standing Idle, Talk and Aim keep both soles on the floor and the feet still.
  gait     Walk and Run: the planted foot moves back with the ground and does not slide, the
           stance knee is soft but not crouched at mid-stance, the swinging knee folds about as
           far as a person's does, and the arms swing against the legs (right arm forward with
           the left foot).
  death    the shoes keep touching the floor without sliding while the knees give (a heel may
           peel up over its toe), and the body ends lying flat with its back, lower legs and
           hands resting on the floor rather than hanging in the air.
"""
import json, math, sys
from pathlib import Path
import numpy as np
from scipy.spatial.transform import Rotation

ROOT = Path(__file__).resolve().parents[1]
GENERATED = ROOT / 'Art' / 'Characters' / 'Generated'
CONTACT = .02
STRIDE = {'Walk': 1.24, 'Run': 2.10}          # VoyagerCitizenVisuals.cpp: cm of travel per cycle / 100
MID_STANCE_KNEE = {'Walk': (3., 22.), 'Run': (20., 50.)}
SWING_KNEE = {'Walk': (45., 70.), 'Run': (80., 125.)}   # peak flexion while the foot is in the air


class Clip:
    def __init__(self, citizen, anim):
        self.citizen = citizen
        self.name = anim['name'].split('_')[-1]
        self.tracks = {}
        for channel in anim['channels']:
            sampler = anim['samplers'][channel['sampler']]
            self.tracks[(channel['target']['node'], channel['target']['path'])] = (
                citizen.read(sampler['input']), citizen.read(sampler['output']))
        self.times = next(iter(self.tracks.values()))[0]

    def world(self, frame):
        c = self.citizen
        out = {}
        for i in c.order:
            node = c.nodes[i]
            m = np.eye(4)
            t = np.asarray(node.get('translation', [0, 0, 0]), float)
            r = node.get('rotation', [0, 0, 0, 1])
            if (i, 'translation') in self.tracks:
                t = np.asarray(self.tracks[(i, 'translation')][1][frame], float)
            if (i, 'rotation') in self.tracks:
                r = self.tracks[(i, 'rotation')][1][frame]
            m[:3, :3] = Rotation.from_quat(r).as_matrix()
            m[:3, 3] = t
            out[i] = out[c.parent[i]] @ m if i in c.parent else m
        return out

    def skinned(self, frame):
        c = self.citizen
        g = self.world(frame)
        skin = np.asarray([g[j] for j in c.joints]) @ c.inverse_bind
        blend = np.einsum('nk,nkij->nij', c.weights, skin[c.joint_ids])
        return np.einsum('nij,nj->ni', blend[:, :3, :3], c.points) + blend[:, :3, 3], g


class Citizen:
    def __init__(self, path):
        path = Path(path)
        self.path = path
        self.data = json.loads(path.read_text())
        self.blob = (path.parent / self.data['buffers'][0]['uri']).read_bytes()
        self.nodes = self.data['nodes']
        self.parent = {c: i for i, n in enumerate(self.nodes) for c in n.get('children', [])}
        self.index = {n.get('name', ''): i for i, n in enumerate(self.nodes)}
        self.order = []
        pending = [i for i in range(len(self.nodes)) if i not in self.parent]
        while pending:
            i = pending.pop(0)
            self.order.append(i)
            pending.extend(self.nodes[i].get('children', []))
        skin = self.data['skins'][0]
        self.joints = skin['joints']
        self.inverse_bind = self.read(skin['inverseBindMatrices']).reshape(-1, 4, 4).transpose(0, 2, 1)
        points, ids, weights = [], [], []
        for primitive in self.data['meshes'][0]['primitives']:
            a = primitive['attributes']
            points.append(self.read(a['POSITION']).astype(float))
            ids.append(self.read(a['JOINTS_0']).astype(int))
            weights.append(self.read(a['WEIGHTS_0']).astype(float))
        self.points = np.concatenate(points)
        self.joint_ids = np.concatenate(ids)
        self.weights = np.concatenate(weights)
        dominant = self.joint_ids[np.arange(len(self.joint_ids)), np.argmax(self.weights, axis=1)]
        joint_of = {node: k for k, node in enumerate(self.joints)}
        self.foot = {s: dominant == joint_of[self.index['foot_' + s]] for s in 'LR'}
        self.lower_leg = {s: np.isin(dominant, [joint_of[self.index[n + '_' + s]] for n in ('lowerleg01', 'lowerleg02', 'foot')])
                          for s in 'LR'}
        self.hand = {s: np.isin(dominant, [joint_of[i] for n, i in self.index.items()
                                           if n.endswith('_' + s) and n.startswith(('wrist', 'finger', 'metacarpal'))])
                     for s in 'LR'}
        self.clips = {c.name: c for c in (Clip(self, a) for a in self.data['animations'])}

    def read(self, i):
        a = self.data['accessors'][i]
        view = self.data['bufferViews'][a['bufferView']]
        width = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}[a['type']]
        array = np.frombuffer(self.blob, dtype={5126: '<f4', 5123: '<u2', 5125: '<u4'}[a['componentType']],
                              count=a['count'] * width, offset=view['byteOffset'] + a.get('byteOffset', 0))
        return array.reshape(a['count'], width) if width > 1 else array

    def position(self, g, name):
        return g[self.index[name]][:3, 3]

    def frame_of(self, g, name):
        return Rotation.from_matrix(g[self.index[name]][:3, :3])


def hinge(citizen, g, upper, lower, end, front_sign):
    """Flex (degrees), side (+1 anatomical, -1 backwards) and roll (degrees) of one hinge."""
    pu, pl, pe = (citizen.position(g, n) for n in (upper, lower, end))
    a = (pl - pu) / np.linalg.norm(pl - pu)
    b = (pe - pl) / np.linalg.norm(pe - pl)
    flex = math.degrees(math.acos(float(np.clip(a @ b, -1, 1))))
    front_upper = citizen.frame_of(g, upper).apply([0, 0, 1.])
    bend = b - (b @ a) * a
    side = float(np.sign(bend @ front_upper)) * front_sign if np.linalg.norm(bend) > 1e-3 else 1.
    # Carry the upper bone's front through the pure swing a->b and compare it with the lower
    # bone's front: a clean hinge leaves nothing, what remains is roll.
    carried = front_upper
    axis = np.cross(a, b)
    sine = float(np.linalg.norm(axis))
    if sine > 1e-9:
        carried = Rotation.from_rotvec(axis / sine * math.atan2(sine, float(a @ b))).apply(front_upper)
    front_lower = citizen.frame_of(g, lower).apply([0, 0, 1.])
    carried = carried - (carried @ b) * b
    front_lower = front_lower - (front_lower @ b) * b
    roll = 0.
    if np.linalg.norm(carried) > 1e-6 and np.linalg.norm(front_lower) > 1e-6:
        roll = math.degrees(math.acos(float(np.clip(
            carried @ front_lower / np.linalg.norm(carried) / np.linalg.norm(front_lower), -1, 1))))
    return flex, side, roll


LIMBS = {'elbow L': ('upperarm01_L', 'lowerarm01_L', 'wrist_L', 1.),
         'elbow R': ('upperarm01_R', 'lowerarm01_R', 'wrist_R', 1.),
         'knee L': ('upperleg01_L', 'lowerleg01_L', 'foot_L', -1.),
         'knee R': ('upperleg01_R', 'lowerleg01_R', 'foot_R', -1.)}


def check(path):
    citizen = Citizen(path)
    failures = []
    lines = [f'### {citizen.path.name}']

    def gate(ok, message):
        if not ok:
            failures.append(f'{citizen.path.name}: {message}')
        return '' if ok else '  <-- FAIL'

    for name, clip in citizen.clips.items():
        frames = len(clip.times)
        skins, worlds = zip(*(clip.skinned(f) for f in range(frames)))
        lows = np.asarray([float(s[:, 1].min()) for s in skins])
        lines.append(f'  {name} ({frames} frames, {float(clip.times[-1]):.2f} s)')
        worst = {}
        for label, (u, l, e, sign) in LIMBS.items():
            rows = [hinge(citizen, g, u, l, e, sign) for g in worlds]
            wrong = sum(1 for flex, side, roll in rows if side < 0 and flex > 3.)
            flex = max(r[0] for r in rows)
            roll = max(r[2] for r in rows)
            worst[label] = (min(r[0] for r in rows), flex)
            lines.append(f'    {label}: flex {worst[label][0]:5.1f}..{flex:5.1f}  backwards {wrong}/{frames}  roll <= {roll:4.1f}'
                         + gate(wrong == 0 and flex <= 150. and roll <= 10., f'{name} {label} hinge'))
        lines.append(f'    floor: lowest vertex {100 * lows.min():.2f} cm (contact {100 * CONTACT:.0f} cm)'
                     + gate(lows.min() >= CONTACT - .001, f'{name} sinks through the floor'))
        if name in ('Idle', 'Talk', 'Aim'):
            feet = [np.concatenate([s[citizen.foot['L']], s[citizen.foot['R']]]) for s in skins]
            drift = max(float(np.abs(f - feet[0]).max()) for f in feet)
            lines.append(f'    standing: soles {100 * lows.min():.2f}..{100 * lows.max():.2f} cm, feet drift {1000 * drift:.1f} mm'
                         + gate(lows.max() <= CONTACT + .001 and drift <= .002, f'{name} feet not planted'))
        if name == 'Sit':
            heights = [s[np.abs(s[:, 2]) < .185, 1].min() for s in skins[48:]]
            lines.append(f'    seat contact {min(heights):.3f}..{max(heights):.3f} m'
                         + gate(.45 <= min(heights) <= max(heights) <= .53 and lows.max() <= .026, 'seat or feet off support'))
        if name == 'Sleep':
            reach = np.max(np.abs(skins[60:]), axis=(0,1))
            lines.append(f'    mattress reach {reach[0]:.3f} by {reach[2]:.3f} m'
                         + gate(reach[0] < .52 and reach[2] < 1.03 and reach[1] < .85, 'bunk clearance'))
        if name in ('Eat','Drink'):
            hand = np.array([citizen.position(g, 'finger3-1_R') for g in worlds])
            face = np.array([citizen.position(g, 'head') for g in worlds])
            closest = np.linalg.norm(hand - face, axis=1).min()
            lines.append(f'    hand to head {closest:.3f} m'
                         + gate(.10 < closest < .24 and hand[:, 1].max() - hand[0, 1] > .45, 'hand fails to reach mouth'))
        if name in STRIDE:
            lines.extend(gait(citizen, clip, skins, worlds, gate))
        if name == 'Death':
            lines.extend(death(citizen, clip, skins, worlds, gate))
    return lines, failures


def gait(citizen, clip, skins, worlds, gate):
    lines = []
    frames = len(skins) - 1                      # the last frame repeats the first
    ground = STRIDE[clip.name] / frames          # how far the ground moves back per frame
    slips, knees = [], []
    for side in 'LR':
        mask = citizen.foot[side]
        for f in range(frames):
            a, b = skins[f][mask], skins[f + 1][mask]
            touching = (a[:, 1] < CONTACT + .003) & (b[:, 1] < CONTACT + .003)
            if touching.sum() >= 3:
                moved = b[touching] - a[touching]
                slips.append(float(np.hypot(np.median(moved[:, 0]), np.median(moved[:, 2]) + ground)))
        # Mid-stance: foot on the ground, ankle under the hip.
        best = None
        for f in range(frames):
            if skins[f][mask][:, 1].min() > CONTACT + .003:
                continue
            g = worlds[f]
            offset = abs(float(citizen.position(g, 'foot_' + side)[2] - citizen.position(g, 'upperleg01_' + side)[2]))
            if best is None or offset < best[0]:
                best = (offset, hinge(citizen, g, 'upperleg01_' + side, 'lowerleg01_' + side, 'foot_' + side, -1.)[0])
        if best:
            knees.append(best[1])
    swing = []
    for side in 'LR':
        mask = citizen.foot[side]
        swing.append(max((hinge(citizen, worlds[f], 'upperleg01_' + side, 'lowerleg01_' + side, 'foot_' + side, -1.)[0]
                          for f in range(frames) if skins[f][mask][:, 1].min() > CONTACT + .003), default=0.))
    slip = max(slips) if slips else 0.
    lines.append(f'    planted foot slip <= {1000 * slip:.1f} mm per frame over {len(slips)} contact frames'
                 + gate(bool(slips) and slip <= .006, f'{clip.name} foot slides'))
    low, high = MID_STANCE_KNEE[clip.name]
    lines.append(f'    mid-stance knee {", ".join(f"{k:.1f}" for k in knees)} deg (expected {low:.0f}..{high:.0f})'
                 + gate(len(knees) == 2 and all(low <= k <= high for k in knees), f'{clip.name} stance knee'))
    low, high = SWING_KNEE[clip.name]
    lines.append(f'    swing knee peak {", ".join(f"{k:.1f}" for k in swing)} deg (expected {low:.0f}..{high:.0f})'
                 + gate(all(low <= k <= high for k in swing), f'{clip.name} swing knee'))
    pelvis = np.asarray([citizen.position(g, 'root')[1] for g in worlds])
    standing = citizen.position(citizen.clips['Idle'].world(0), 'root')[1]
    lines.append(f'    pelvis {100 * (pelvis.min() - standing):+.1f}..{100 * (pelvis.max() - standing):+.1f} cm from standing')
    feet = np.asarray([citizen.position(g, 'foot_L')[2] - citizen.position(g, 'foot_R')[2] for g in worlds[:-1]])
    hands = np.asarray([citizen.position(g, 'wrist_R')[2] - citizen.position(g, 'wrist_L')[2] for g in worlds[:-1]])
    f = feet - feet.mean()
    h = hands - hands.mean()
    correlation = float(f @ h / max(1e-9, np.linalg.norm(f) * np.linalg.norm(h)))
    lag = int(np.argmax([np.roll(h, k) @ f for k in range(frames)]))
    lag = (lag if lag <= frames // 2 else lag - frames) / frames
    lines.append(f'    arms against legs: correlation {correlation:+.2f}, lag {100 * lag:+.0f}% of the cycle'
                 + gate(correlation >= .8 and abs(lag) <= .08, f'{clip.name} arm swing out of phase'))
    return lines


def death(citizen, clip, skins, worlds, gate):
    lines = []
    frames = len(skins)
    times = np.asarray(clip.times, float) / float(clip.times[-1])
    # While the knees give, each shoe keeps touching the floor and whatever touches does not
    # slide (a heel may peel up and roll the foot over its toe).
    slip, lifted = 0., 0.
    for side in 'LR':
        mask = citizen.foot[side]
        for f in range(frames - 1):
            if times[f + 1] > .40:
                break
            a, b = skins[f][mask], skins[f + 1][mask]
            lifted = max(lifted, float(b[:, 1].min()) - CONTACT)
            touching = (a[:, 1] < CONTACT + .003) & (b[:, 1] < CONTACT + .003)
            if touching.any():
                slip = max(slip, float(np.hypot(*np.median((b - a)[touching][:, [0, 2]], axis=0))))
    lines.append(f'    feet while the knees give: slip <= {1000 * slip:.1f} mm per frame, lowest sole {1000 * lifted:+.1f} mm'
                 + gate(slip <= .003 and lifted <= .003, 'Death feet leave or slide on the floor while buckling'))
    g, final = worlds[-1], skins[-1]
    spine = citizen.position(g, 'neck01') - citizen.position(g, 'root')
    tilt = math.degrees(math.asin(abs(float(spine[1])) / float(np.linalg.norm(spine))))
    legs = [float(final[citizen.lower_leg[s]][:, 1].min()) for s in 'LR']
    hands = [float(final[citizen.hand[s]][:, 1].min()) for s in 'LR']
    body = float(final[:, 1].min())
    lines.append(f'    at rest: spine {tilt:.0f} deg from level, lowest point {100 * body:.1f} cm, lower legs '
                 f'{100 * legs[0]:.1f}/{100 * legs[1]:.1f} cm, hands {100 * hands[0]:.1f}/{100 * hands[1]:.1f} cm'
                 + gate(tilt <= 15. and body <= CONTACT + .002 and max(legs) <= CONTACT + .01
                        and max(hands) <= CONTACT + .06, 'Death does not come to rest on the floor'))
    return lines


def main(paths):
    paths = paths or sorted(str(p) for p in GENERATED.glob('Citizen*.gltf'))
    failures = []
    for path in paths:
        lines, failed = check(path)
        print('\n'.join(lines))
        failures.extend(failed)
    if failures:
        print('\nFAILED', len(failures))
        for failure in failures:
            print('  ' + failure)
        return 1
    print('\nALL CHARACTER CLIPS PASS')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
