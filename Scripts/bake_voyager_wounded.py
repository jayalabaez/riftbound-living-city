"""Author grounded, in-place wound reactions on the shipped citizen skeletons.

Run with Python, NumPy and SciPy, add --check for a reproducibility check.
WND1 stores model and clip counts, then a table of fixed 32-byte bone names.
Each clip contains a frame count, duration in seconds and frames with absolute
root xyz in cm followed by xyzw local quaternions. The final loop sample is
the first sample again. Position and rotation are in UE skeletal mesh space.
The glTF math below uses cm with +x left, +y up and +z forward.
"""
import argparse
import math
import struct
from pathlib import Path

import numpy as np
from scipy.spatial.transform import Rotation

from check_voyager_character_joints import Citizen, GENERATED, LIMBS, hinge


TARGET = Path(__file__).resolve().parents[1]/'Content/CityData/wounded_motion.bin'
MODELS = ('Guard', 'Male', 'Female')
CLIPS = (('Fall', .65, 20), ('Crawl', 1.35, 32), ('ProneAid', 2.4, 32),
         ('Aid', 2.4, 32), ('Prone', 2.8, 24), ('ArmAid', 2.4, 32))
BONES = ['root', 'spine05', 'spine03', 'spine01', 'neck01', 'head'] + [
    f'{joint}_{side}' for side in 'LR'
    for joint in ('upperarm01', 'lowerarm01', 'wrist', 'upperleg01', 'lowerleg01', 'foot')]
IDENTITY = Rotation.identity()
FRONT = np.array([0., 0., 1.])


def turn(axis, angle):
    return Rotation.from_euler(axis, angle, degrees=True)


def ease(t, a, b):
    u = min(1., max(0., (t-a)/(b-a)))
    return u*u*(3.-2.*u)


def keyed(u, *keys):
    # Smooth angular trajectories through a small number of choreographed beats.
    for (t, x), (end, y) in zip(keys, keys[1:]):
        if u <= end:
            return x+(y-x)*ease(u, t, end)
    return keys[-1][1]


def blend(a, b, w):
    return a*Rotation.from_rotvec((a.inv()*b).as_rotvec()*w)


def unit(v):
    return np.asarray(v)/np.linalg.norm(v)


def frame(d, normal):
    x = unit(d)
    y = unit(normal-x*(x@normal))
    return np.column_stack((x, y, np.cross(x, y)))


def carry(a, b, normal):
    return Rotation.from_matrix(frame(b, normal)@frame(a, FRONT).T)


class Rig:
    def __init__(self, name):
        self.mesh = m = Citizen(GENERATED/f'Citizen{name}.gltf')
        self.p = {m.nodes[j]['name']: -inv[:3, 3].astype(float)*100
                  for j, inv in zip(m.joints, m.inverse_bind)}
        self.local = {j: np.array(m.nodes[j].get('translation', [0, 0, 0]))*100 for j in m.order}
        self.points = m.points*100
        self.idle = {m.nodes[j]['name']: Rotation.from_quat(track[0])
                     for (j, path), (_, track) in m.clips['Idle'].tracks.items() if path == 'rotation'}
        self.hand = {}
        for side, sign in zip('LR', (1, -1)):
            across = self.p['finger5-1_'+side]-self.p['finger2-1_'+side]
            fingers = self.p['finger3-3_'+side]-self.p['wrist_'+side]
            palm = np.cross(across, fingers)
            self.hand[side] = frame(fingers, palm if palm[0]*sign < 0 else -palm)
        self.bias = {'Guard': .5, 'Male': 1., 'Female': -.85}[name]

    def evaluate(self, pose, root):
        m = self.mesh
        g = {}
        for j in m.order:
            key = m.nodes[j]['name']
            transform = np.eye(4)
            transform[:3, :3] = pose.get(key, IDENTITY).as_matrix()
            transform[:3, 3] = root if key == 'root' else self.local[j]
            g[j] = g[m.parent[j]]@transform if j in m.parent else transform
        skin = np.asarray([g[j] for j in m.joints])
        skin[:, :3, 3] += np.einsum('nij,nj->ni', skin[:, :3, :3], m.inverse_bind[:, :3, 3]*100)
        mat = np.einsum('nk,nkij->nij', m.weights, skin[m.joint_ids])
        xyz = np.einsum('nij,nj->ni', mat[:, :3, :3], self.points)+mat[:, :3, 3]
        return xyz, g

    def limb(self, pose, parent, side, arm, a, b):
        # Hinge planes follow each limb through the turn. Elbows flex towards
        # the arm's front, knees away from the thigh's front.
        first, second, end = LIMBS[('elbow ' if arm else 'knee ')+side][:3]
        a, b = unit(a), unit(b)
        c = float(np.clip(a@b, -1, 1))
        sign = 1 if arm else -1
        normal = unit(b-c*a)*sign
        one = carry(self.p[second]-self.p[first], a, normal)
        two = carry(self.p[end]-self.p[second], b, normal*c-a*sign*math.sqrt(max(0, 1-c*c)))
        pose[first], pose[second] = parent.inv()*one, one.inv()*two
        return two

    def arm(self, pose, chest, side, a, b, fingers, palm):
        forearm = self.limb(pose, chest, side, True, a, b)
        hand = Rotation.from_matrix(frame(fingers, palm)@self.hand[side].T)
        pose['wrist_'+side] = forearm.inv()*hand

    def first_aid(self, side, sign, pose, chest, pulse, injured_arm):
        # Bring the palms together at the abdomen. The elbows carry the
        # shoulders forward on the pressure beat and relax with the breath.
        arm, fore, wrist = (v+'_'+side for v in ('upperarm01', 'lowerarm01', 'wrist'))
        a = np.linalg.norm(self.p[fore]-self.p[arm])
        b = np.linalg.norm(self.p[wrist]-self.p[fore])
        dest = np.array([sign*10., -25.+sign*4.2-pulse, 17.-pulse*1.4])
        if injured_arm:
            # Cradle the injured left forearm and reach over with the
            # opposite palm to compress it between elbow and wrist.
            dest = (np.array([-4., -19.+pulse, 17.]) if sign > 0 else
                    np.array([-3., -15.+pulse, 19.-pulse*1.8]))
        dest[0] -= self.p[arm][0]
        d = unit(dest)
        t = (a*a-b*b+dest@dest)/(2*np.linalg.norm(dest))
        pole = np.array([sign*.72, -1., -.5])
        elbow = d*t+unit(pole-d*(d@pole))*math.sqrt(a*a-t*t)
        fingers = [-sign, -.2, -.1]
        palm = -FRONT
        if injured_arm:
            fingers = [-1., .34, 0.] if sign > 0 else [1., -.27, -.55]
            palm = [0., .7, -.8] if sign > 0 else [0., -.7, -1.]
        self.arm(pose, chest, side, chest.apply(elbow), chest.apply(dest-elbow),
                 chest.apply(fingers), chest.apply(palm))

    def sample(self, clip, u):
        prone = clip not in ('Aid', 'ArmAid')
        drop = clip == 'Fall'
        crawl = clip == 'Crawl'
        w = math.tau*u
        breath = 0. if drop else math.sin(w)
        pulse = .5-.5*math.cos(w*2)
        roll = self.bias
        t = u if drop else float(prone)
        pelvis = keyed(t, (0, 0), (.18, 7), (.5, 29), (.86, 94), (1, 90)) if prone else 8.+pulse*4.
        lean = keyed(t, (0, 0), (.38, 19), (.58, 10), (.85, -5), (1, -13)) if prone else 15.+pulse*5.
        look = keyed(t, (0, 0), (.29, 14), (.62, -20), (.86, -12), (1, -38)) if prone else 12.
        low = ease(t, .58, 1.)
        if clip == 'ProneAid':
            lean -= 4.
            look += 19.+5.*pulse
            roll += 5.
        sway = (4.*breath if crawl else 0.)+roll*low
        if crawl:
            lean += math.cos(w*2)*2.8
            look += 6.
        if not drop:
            lean += 1.1*breath
            look += 3.*breath

        base = turn('x', pelvis)*turn('y', sway)
        spine = turn('x', lean/3.)*turn('y', -sway*.46)
        chest = base*spine*spine*spine
        pose = {'root': base, 'spine05': spine, 'spine03': spine, 'spine01': spine,
                'neck01': turn('x', look*.38),
                'head': turn('x', look*.62)*turn('y', 6.*breath+roll*low)}
        hip = self.p['root'].copy()
        hip[0] += (2.5*breath if crawl else 0.)+roll*low
        hip[2] += keyed(t, (0, 0.), (.35, -3.), (.67, 10.), (.85, 12.), (1, 6.5))
        for side, s in zip('LR', (1, -1)):
            # Heel release, knee contact, then a low trailing shin with one
            # knee slightly splayed to stabilize the pelvis during the pull.
            phase = w+(0 if side == 'L' else math.pi)
            wave = math.cos(phase) if crawl else 0.
            sweep = math.sin(phase) if crawl else 0.
            angle = keyed(t, (0, -2), (.37, -37), (.55, -7), (.87, 79), (1, 83))
            shin = keyed(t, (0, 3), (.37, 31), (.55, 85), (.83, 92), (1, 92))
            toe = keyed(t, (0, 0), (.37, 16), (.55, 69), (.83, 108), (1, 137))
            flare = low*(.14+s*.04+.08*sweep)
            thigh_dir = turn('x', angle+.4*wave).apply([s*flare, -1., 0.])
            calf_dir = turn('x', shin+.65*wave).apply([s*flare, -1., 0.])
            calf = self.limb(pose, base, side, False, thigh_dir, calf_dir)
            pose['foot_'+side] = calf.inv()*turn('y', s*8.)*turn('x', toe+wave*2.)
            if not prone:
                self.first_aid(side, s, pose, chest, pulse, clip == 'ArmAid')
                continue
            if clip == 'ProneAid' and side == 'L':
                # One arm stays planted, the opposite hand reaches down the
                # outside of the thigh. Press twice without lifting the hips.
                self.arm(pose, chest, side, [8., -8.+1.5*pulse, -22.],
                         [.2-pulse*1.4, -3.+1.2*pulse, -24.],
                         [-.38, .19+.08*pulse, -1.], [-.75, 1., .14])
                continue
            brace = ease(t, .08, .57)
            down = ease(t, .65, .95)
            # A softened triangle wave keeps the support wrist close to
            # planted over half the 75 cm cycle. Its partner lifts clear.
            contact = max(0., -sweep)
            reach = (1.-2.*math.acos(.985*wave)/math.pi)*20. if crawl else 0.
            upper = [s*(.1+.36*brace+.31*down-.006*abs(reach)), -1.+.38*down+.22*contact,
                     .06+.72*brace-.78*down+reach*.051]
            forearm = [s*(.05-.12*brace-.25*down-.011*min(0., reach)), -.96+.72*brace+.26*down+.16*contact-.007*abs(reach),
                       .25+.75*brace]
            palm = [-s*(1.-brace), -brace, 0.]
            self.arm(pose, chest, side, upper, forearm, forearm, palm)
        if t < .175 and prone:
            # Blend into the same stance used by the regular locomotion clips.
            for key in BONES:
                pose[key] = blend(self.idle.get(key, IDENTITY), pose[key], ease(t, 0, .175))
        xyz, g = self.evaluate(pose, hip)
        adjust = 2.-xyz[:, 1].min()
        hip[1] += adjust
        xyz[:, 1] += adjust
        for chain in LIMBS.values():
            flex, orientation, twist = hinge(self.mesh, g, *chain)
            if orientation < 0 or flex > 151 or twist > 11:
                raise ValueError((clip, u, chain, flex, orientation, twist))
        return pose, hip, xyz


def encode():
    data = bytearray(struct.pack('<4sIII', b'WND1', len(MODELS), len(CLIPS), len(BONES)))
    for key in BONES:
        data.extend(struct.pack('<32s', key.encode('ascii')))
    for variant in MODELS:
        rig = Rig(variant)
        for clip, duration, count in CLIPS:
            data.extend(struct.pack('<If', count+1, duration))
            frames = []
            wrists = []
            for i in range(count+1):
                pose, hip, vertices = rig.sample(clip, i/count)
                q = np.array([pose[k].as_quat() for k in BONES])
                if vertices[:, 1].min() < 1.99 or not np.isfinite(vertices).all():
                    raise ValueError(f'{variant} {clip} invalid body contact')
                if clip in ('Crawl', 'Prone', 'ProneAid') and vertices[:, 1].max() > 56.:
                    raise ValueError(f'{variant} {clip} prone body too high')
                if clip == 'Crawl':
                    hands = [vertices[rig.mesh.hand[side]] for side in 'LR']
                    if min(hand[:, 1].min() for hand in hands) > 5.:
                        raise ValueError(f'{variant} {clip} no grounded hand')
                    wrists.append([hand[:, 2].mean() for hand in hands])
                q = q[:, [0, 2, 1, 3]]*[-1., -1., -1., 1.]
                frames.append(np.r_[hip[[0, 2, 1]], q.ravel()])
            rotations = np.asarray(frames)[:, 3:].reshape(count+1, len(BONES), 4)
            if np.min(abs(np.sum(rotations[:-1]*rotations[1:], axis=2))) < math.cos(math.radians(15)):
                raise ValueError(f'{variant} {clip} discontinuous joint')
            if wrists:
                span = np.ptp(wrists, axis=0)
                if min(span) < 30 or np.corrcoef(np.asarray(wrists).T)[0, 1] > -.9:
                    raise ValueError(f'{variant} crawl must alternate the arms')
            if clip != 'Fall':
                if not np.allclose(frames[0], frames[-1], atol=1.e-6):
                    raise ValueError(f'{variant} {clip} loop mismatch')
                frames[-1] = frames[0]
            data.extend(np.asarray(frames, dtype='<f4').tobytes())
            print(variant, clip, 'final height %.1f cm' % vertices[:, 1].max(), flush=True)
    return data


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true')
    args = parser.parse_args()
    result = encode()
    if args.check:
        if result != TARGET.read_bytes():
            raise SystemExit('Stale wound animations')
    else:
        TARGET.write_bytes(result)
    print(f'{len(result)} bytes, {len(BONES)} bones, {len(CLIPS)} clips, {len(MODELS)} models')
