"""Poses a two-legged rig from a handful of readable parameters."""
import numpy as np

import rig as rg

L, R = "L", "R"
SIDE = {L: 1.0, R: -1.0}


class Humanoid:
    """Joint names follow the Half-Life biped so ragdolls, gore and tools recognise them."""
    toe_len = 7.0         # ankle to ball of the foot
    SPINE = ("Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2")

    def __init__(self, rig, knee_pole=(1, 0, 0), elbow_pole=(-1, 0, 0)):
        self.rig = rig
        self.knee_bind, self.elbow_bind = knee_pole, elbow_pole
        self.miss = 0.0

    fingers = {}          # {side: [(joint, axis at the bind pose, degrees when closed)]}

    def add_fingers(self, side, knuckle, middle, tip, thumb, thumb_tip):
        """Joints that close a hand modelled flat: all fingers together in two rows, and the thumb.
        Points in the hand's joint space; the palm faces -Z there and the thumb is on the side of `thumb`."""
        r, hand = self.rig, f"Bip01 {side} Hand"
        B = r.bind[r.index(hand)]
        at = lambda p: B[:3, :3] @ np.asarray(p, float) + B[:3, 3]
        way = np.sign(thumb[1])
        r.add(f"Bip01 {side} Finger0", hand, at(knuckle), at(middle), up=B[:3, 2])
        r.add(f"Bip01 {side} Finger01", f"Bip01 {side} Finger0", at(middle), at(tip), up=B[:3, 2])
        r.add(f"Bip01 {side} Finger1", hand, at(thumb), at(thumb_tip), up=B[:3, 2])
        curl = B[:3, 1]
        self.fingers = dict(self.fingers)
        self.fingers[side] = [(f"Bip01 {side} Finger0", curl, 82), (f"Bip01 {side} Finger01", curl, 98),
                              (f"Bip01 {side} Finger1", rg.unit(B[:3, :3] @ np.array([-.55 * way, .12, -.83 * way])), 62)]

    def finger_weights(self, side, w, pts, knuckle, middle, tip, thumb_from, thumb_to, blend=.7):
        """moves weight from the hand to its fingers"""
        r, h = self.rig, self.rig.index(f"Bip01 {side} Hand")
        M = np.linalg.inv(r.bind[h])
        q = pts @ M[:3, :3].T + M[:3, 3]
        up = lambda x, a: np.clip((x - a) / (2 * blend) + .5, 0, 1)
        a, b = np.asarray(thumb_from, float), np.asarray(thumb_to, float)
        f = ((q - a) @ (b - a)) / ((b - a) @ (b - a))
        off = np.linalg.norm(q - a - np.clip(f, 0, 1.2)[:, None] * (b - a), axis=1)
        thumb = np.clip((f + .1) / .35, 0, 1) * (off < 1.7) * (q[:, 0] < b[0] + 1)
        first, second = up(q[:, 0], knuckle[0]) * (1 - thumb), up(q[:, 0], middle[0]) * (1 - thumb)
        own = w[:, h].copy()
        w[:, h] = own * (1 - first - thumb)
        w[:, r.index(f"Bip01 {side} Finger0")] = own * (first - second)
        w[:, r.index(f"Bip01 {side} Finger01")] = own * second
        w[:, r.index(f"Bip01 {side} Finger1")] = own * thumb
        return w

    def pose(self, pelvis=(0, 0, 0), hips=(0, 0, 0), spine=(0, 0, 0), chest=(0, 0, 0), neck=(0, 0, 0), head=(0, 0, 0),
             feet=None, foot_rot=None, knee=None, hands=None, hand_rot=None, elbow=None, clav=None, space="chest",
             extra=None, grip=None):
        """Angles are (roll, pitch, yaw) in degrees. spine is spread over the three spine joints, chest adds to the
        top one. feet/hands: {L: offset, R: offset}; feet are offsets of the ankle from its bind place in the world,
        hands are offsets of the wrist from its bind place in chest space (or world with space='world').
        grip: {side: 0 open .. 1 fist}, see add_fingers.
        clav: {side: (raise, forward)}. elbow/knee: {side: pole direction} in chest / hip space."""
        r = self.rig
        p = rg.Pose(r)
        p.move("Bip01 Pelvis", pelvis).rotate("Bip01 Pelvis", rg.rot(*hips))
        third = np.asarray(spine, float) / 3
        for n in self.SPINE:
            p.rotate(n, rg.rot(*third))
        p.rotate(self.SPINE[2], rg.rot(*chest))
        p.rotate("Bip01 Neck", rg.rot(*neck)).rotate("Bip01 Head", rg.rot(*head))
        for s in (L, R):
            if clav and s in clav:
                up, fwd = clav[s]
                p.rotate(f"Bip01 {s} Arm", rg.rot(roll=up * SIDE[s], yaw=-fwd * SIDE[s]))
        self.miss = 0.0
        Dh, _ = p.delta("Bip01 Pelvis")
        for s in (L, R):
            names = (f"Bip01 {s} Leg", f"Bip01 {s} Leg1", f"Bip01 {s} Foot")
            off = (feet or {}).get(s, (0, 0, 0))
            fr = (foot_rot or {}).get(s, (0, 0, 0))
            off = np.array(off, float)
            off[2] = max(off[2], self.toe_len * np.sin(np.radians(min(max(fr[1], 0), 90))))   # stand on the toes
            pole = np.array((knee or {}).get(s, (1, SIDE[s] * .12, 0)), float)
            yaw = np.arctan2(Dh[1, 0], Dh[0, 0])
            pole = rg.rz(np.degrees(yaw)) @ pole
            self.miss = max(self.miss, p.ik(*names, r.head(names[2]) + np.asarray(off, float), pole, self.knee_bind,
                                            rg.rot(*fr)))
        Dc, Pc = p.delta(self.SPINE[2])
        base = r.head(self.SPINE[2])
        for s in (L, R):
            if not hands or s not in hands:
                continue
            names = (f"Bip01 {s} Arm1", f"Bip01 {s} Arm2", f"Bip01 {s} Hand")
            t = r.head(names[2]) + np.asarray(hands[s], float)
            pole = np.array((elbow or {}).get(s, (-1, SIDE[s] * .4, -.3)), float)
            if space == "chest":
                t = Pc + Dc @ (t - base)
                pole = Dc @ pole
            hr = (hand_rot or {}).get(s)
            if hr is not None:
                hr = hr if np.ndim(hr) == 2 else rg.rot(*hr)
                if space == "chest":
                    hr = Dc @ hr
            self.miss = max(self.miss, p.ik(*names, t, pole, self.elbow_bind, hr))
        for s, g in (grip or {}).items():
            for n, axis, full in self.fingers.get(s, ()):
                p.rotate(n, rg.axis_angle(axis, np.radians(full * float(np.ravel(g)[0]))))
        for n, v in (extra or {}).items():
            p.rotate(n, rg.rot(*v))
        return p


class Gait:
    """Foot placement of a walk or run on the spot: planted feet slide back at exactly `speed`."""

    def __init__(self, period, speed, stance, lift, centre=0.0, width=0.0, heel=18, toe=30, lead=0.0):
        self.T, self.v, self.stance, self.lift = period, speed, stance, lift
        self.centre, self.width, self.heel, self.toe, self.lead = centre, width, heel, toe, lead

    def foot(self, t, phase, side):
        """-> offset, (roll, pitch, yaw)"""
        u = (t / self.T + phase) % 1.0
        reach = self.v * self.stance * self.T
        y = self.width * SIDE[side]
        if u < self.stance:
            s = u / self.stance
            x = reach * (0.5 - s)
            z, pitch = 0.0, 0.0
            if s < .16:                      # heel strike rolls onto the sole
                pitch = -self.heel * (1 - s / .16)
            elif s > .6:                     # heel peels off
                k = (s - .6) / .4
                pitch = self.toe * k * k
                z = self.peel(pitch)
        else:
            s = (u - self.stance) / (1 - self.stance)
            e = s * s * (3 - 2 * s)
            # leaves and lands with the ground's velocity so there is no hitch at contact
            back = -self.v * (1 - self.stance) * self.T
            x = -reach / 2 + e * reach + back * (s * (1 - s) ** 2 - s * s * (1 - s))
            z = self.lift * np.sin(np.pi * s) ** 1.3 + self.peel(self.toe) * (1 - s) ** 2
            pitch = self.toe * (1 - s) ** 1.5 * 1.0 - self.heel * s ** 3
        return np.array([self.centre + x, y, z]), (0, pitch, 0)

    foot_len = 7.0

    def peel(self, pitch):
        """ankle height gained when the foot pivots about its ball"""
        return self.foot_len * np.sin(np.radians(max(pitch, 0)))


def keyed(human, base, keys, post=None):
    """Clip function from keyed pose parameters. base: parameters that never change. keys: {name: {time: value}},
    'hands.L' addresses one side. post(t, params) can add procedural motion before solving."""
    curves = {k: rg.Curve(v) for k, v in keys.items()}

    def fn(t):
        p = {k: (dict(v) if isinstance(v, dict) else v) for k, v in base.items()}
        for k, c in curves.items():
            if "." in k:
                a, b = k.split(".", 1)
                p.setdefault(a, {})[b] = c(t)
            else:
                p[k] = c(t)
        if post:
            post(t, p)
        q = human.pose(**p)
        human.worst = max(getattr(human, "worst", 0), human.miss)
        return q
    return fn


def add(p, key, v):
    """accumulate onto a pose parameter; key may be 'hands.L'"""
    if "." in key:
        a, b = key.split(".", 1)
        d = p.setdefault(a, {})
        d[b] = np.asarray(d.get(b, (0, 0, 0)), float) + np.asarray(v, float)
    else:
        p[key] = np.asarray(p.get(key, (0, 0, 0)), float) + np.asarray(v, float)
