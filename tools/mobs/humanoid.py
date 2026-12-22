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

    def pose(self, pelvis=(0, 0, 0), hips=(0, 0, 0), spine=(0, 0, 0), chest=(0, 0, 0), neck=(0, 0, 0), head=(0, 0, 0),
             feet=None, foot_rot=None, knee=None, hands=None, hand_rot=None, elbow=None, clav=None, space="chest",
             extra=None):
        """Angles are (roll, pitch, yaw) in degrees. spine is spread over the three spine joints, chest adds to the
        top one. feet/hands: {L: offset, R: offset}; feet are offsets of the ankle from its bind place in the world,
        hands are offsets of the wrist from its bind place in chest space (or world with space='world').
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
