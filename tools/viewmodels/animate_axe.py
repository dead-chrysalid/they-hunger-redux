"""Hand-keyed first-person animations for a two-handed axe view model.

    python tools/viewmodels/animate_axe.py <converted v_fireaxe.mdl> <out dir> <studiomdl> [--name v_fireaxe.mdl]

The input is the view model as tools/viewmodels/build.py makes it (axe mesh on
CSO_hammer, arms_* bones). Its idle pose gives the grip: where each hand holds
the handle and how the fingers wrap it. The output keeps only the axe bone and
the arms rig (arms_* hierarchy as in v_arms.mdl), and every sequence is
generated here from a few keyed poses of the axe:

  * the axe pose is a grip-centre position, a handle direction and the
    direction the blade edge faces, all in view space (+X forward, +Y left,
    +Z up, origin at the eye);
  * both hands stay locked to the handle (a hand may slide along it);
  * each forearm points from the wrist back towards a shoulder point below and
    behind the camera, so the arm ends (and the sleeve tube behind the elbow)
    stay out of frame even at 21:9.

Sequence order and names match the converted model: idle, draw, slash_windup,
slash_swing, chop_windup, chop_swing. Wind-ups end on the pose the server holds
while the button is down; swings hit early and settle back into the idle.
"""

from __future__ import annotations

import argparse
import json
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import goldsrc_mdl as g  # noqa: E402
import rig_arms  # noqa: E402

AXE = "CSO_hammer"
SIDES = ("L", "R")
# view-space points the forearms reach back to (below and behind the eye)
SHOULDER = {"L": np.array([-7.0, 8.5, -15.0]), "R": np.array([-7.0, -9.0, -15.0])}
UPPER_ARM = 13.0
POLE = {"L": np.array([0.0, 0.7, -1.0]), "R": np.array([0.0, -0.7, -1.0])}  # which way the elbows bend


# --- maths ----------------------------------------------------------------------

def norm(v):
    v = np.asarray(v, float)
    return v / np.linalg.norm(v)


def frame(d, edge):
    """Axe rotation: local +Z along the handle (towards the head), the blade edge on local -X."""
    z = norm(d)
    e = np.asarray(edge, float)
    e = e - z * (e @ z)
    x = -norm(e)
    y = np.cross(z, x)
    return np.column_stack([x, y, z])


def quat(R):
    t = np.trace(R)
    if t > 0:
        s = math.sqrt(t + 1.0) * 2
        q = [0.25 * s, (R[2, 1] - R[1, 2]) / s, (R[0, 2] - R[2, 0]) / s, (R[1, 0] - R[0, 1]) / s]
    elif R[0, 0] > R[1, 1] and R[0, 0] > R[2, 2]:
        s = math.sqrt(1.0 + R[0, 0] - R[1, 1] - R[2, 2]) * 2
        q = [(R[2, 1] - R[1, 2]) / s, 0.25 * s, (R[0, 1] + R[1, 0]) / s, (R[0, 2] + R[2, 0]) / s]
    elif R[1, 1] > R[2, 2]:
        s = math.sqrt(1.0 + R[1, 1] - R[0, 0] - R[2, 2]) * 2
        q = [(R[0, 2] - R[2, 0]) / s, (R[0, 1] + R[1, 0]) / s, 0.25 * s, (R[1, 2] + R[2, 1]) / s]
    else:
        s = math.sqrt(1.0 + R[2, 2] - R[0, 0] - R[1, 1]) * 2
        q = [(R[1, 0] - R[0, 1]) / s, (R[0, 2] + R[2, 0]) / s, (R[1, 2] + R[2, 1]) / s, 0.25 * s]
    return norm(q)


def quat_matrix(q):
    w, x, y, z = q
    return np.array([
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def slerp(a, b, t):
    d = a @ b
    if d < 0:
        b, d = -b, -d
    if d > 0.9995:
        return norm(a + (b - a) * t)
    th = math.acos(d)
    return (math.sin((1 - t) * th) * a + math.sin(t * th) * b) / math.sin(th)


def rotation_between(a, b):
    """Smallest rotation taking unit vector a onto unit vector b."""
    v = np.cross(a, b)
    c = float(a @ b)
    if c < -0.9999:
        return -np.eye(3)
    k = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return np.eye(3) + k + k @ k / (1 + c)


def matrix(R, p):
    m = np.eye(4)
    m[:3, :3] = R
    m[:3, 3] = p
    return m


# --- easing ---------------------------------------------------------------------

EASE = {
    "lin": lambda t: t,
    "in": lambda t: t * t,
    "in3": lambda t: t * t * t,
    "out": lambda t: 1 - (1 - t) ** 2,
    "out3": lambda t: 1 - (1 - t) ** 3,
    "io": lambda t: t * t * (3 - 2 * t),
    "io5": lambda t: t * t * t * (t * (6 * t - 15) + 10),
}


class Key:
    """An axe pose at a time; ease shapes the way into this key."""

    def __init__(self, t, p, d, e, ease="io", slide=0.0):
        self.t, self.p, self.R, self.ease = t, np.asarray(p, float), frame(d, e), ease
        self.q = quat(self.R)
        self.slide = slide  # right hand along the handle (axe local z)


def sample(keys, t):
    if t <= keys[0].t:
        k = keys[0]
        return k.p, k.R, k.slide
    for a, b in zip(keys, keys[1:]):
        if t <= b.t:
            u = EASE[b.ease]((t - a.t) / max(b.t - a.t, 1e-6))
            return a.p + (b.p - a.p) * u, quat_matrix(slerp(a.q, b.q, u)), a.slide + (b.slide - a.slide) * u
    k = keys[-1]
    return k.p, k.R, k.slide


# --- the rig ----------------------------------------------------------------------

class Rig:
    def __init__(self, m: g.StudioModel):
        self.m = m
        idle = m.sequences[0].frames[0][0]  # the grip comes from the source idle
        w = m.world_transforms(idle)
        idx = {b.name: i for i, b in enumerate(m.bones)}
        self.idx = idx
        A = w[idx[AXE]]
        # grip: hand frame in axe space; grip centre between the wrists, on the handle axis
        self.grip = {s: np.linalg.inv(A) @ w[idx[f"arms_{s}_hand"]] for s in SIDES}
        cz = 0.5 * (self.grip["L"][2, 3] + self.grip["R"][2, 3])
        self.centre = np.array([0.0, 0.0, cz])
        # constant locals below the hand (palm, fingers), re-parented to the v_arms hierarchy
        self.names = [n for n in (b.name for b in m.bones) if n.startswith("arms_")]
        self.parent = {}
        for s in SIDES:
            self.parent[f"arms_{s}_elbow"] = None
            self.parent[f"arms_{s}_forearm"] = f"arms_{s}_elbow"
            self.parent[f"arms_{s}_hand"] = f"arms_{s}_forearm"
            self.parent[f"arms_{s}_palm"] = f"arms_{s}_hand"
            for f in rig_arms.FINGERS:
                for k in (1, 2, 3):
                    self.parent[f"arms_{s}_{f}{k}"] = f"arms_{s}_palm" if k == 1 else f"arms_{s}_{f}{k - 1}"
        self.const = {}
        for n, par in self.parent.items():
            if par and not n.endswith(("_forearm", "_hand")):
                self.const[n] = np.linalg.inv(w[idx[par]]) @ w[idx[n]]
        # forearm length: elbow -> wrist in the converted rig
        self.forearm = {s: np.linalg.norm(w[idx[f"arms_{s}_hand"]][:3, 3] - w[idx[f"arms_{s}_elbow"]][:3, 3])
                        for s in SIDES}
        # the elbow -> forearm offset (twist bone) as built
        self.twist = {s: np.linalg.inv(w[idx[f"arms_{s}_elbow"]]) @ w[idx[f"arms_{s}_forearm"]] for s in SIDES}

    def ik(self, s, wrist, shoulder):
        """Two-bone arm: shoulder -> elbow (UPPER_ARM) -> wrist (forearm), elbow bent down and out."""
        lf = self.forearm[s]
        v = wrist - shoulder
        d = np.linalg.norm(v)
        u = v / d
        if d >= UPPER_ARM + lf - 1e-3:
            return wrist - u * lf
        d = max(d, abs(UPPER_ARM - lf) + 1e-3)
        a = (UPPER_ARM ** 2 - lf ** 2 + d * d) / (2 * d)
        h = math.sqrt(max(UPPER_ARM ** 2 - a * a, 0.0))
        pole = POLE[s] - u * (POLE[s] @ u)
        return shoulder + u * a + norm(pole) * h

    def bones(self):
        """New bone list: the axe first, then the arms in v_arms order."""
        order = [AXE] + [n for n in self.parent]
        return order

    def pose(self, p, R, slide, shoulders=None):
        """World matrices for one frame."""
        A = matrix(R, p - R @ self.centre)
        world = {AXE: A}
        for s in SIDES:
            G = self.grip[s].copy()
            if s == "R":
                G[2, 3] += slide
            H = A @ G
            wrist = H[:3, 3]
            sh = SHOULDER[s] if shoulders is None else np.asarray(shoulders[s], float)
            elbow = self.ik(s, wrist, sh)
            fz = norm(wrist - elbow)
            Rf = rotation_between(H[:3, 2], fz) @ H[:3, :3]
            F = matrix(Rf, wrist)
            # the elbow bone carries the sleeve behind the elbow: aim it at the shoulder (the upper arm)
            uz = norm(elbow - sh)
            E = matrix(rotation_between(fz, uz) @ Rf, elbow)
            world[f"arms_{s}_elbow"] = E
            world[f"arms_{s}_forearm"] = F
            world[f"arms_{s}_hand"] = H
            for n in self.parent:
                if n.startswith(f"arms_{s}_") and n in self.const:
                    world[n] = world[self.parent[n]] @ self.const[n]
        return world

    def locals(self, world):
        out = []
        for n in self.bones():
            par = self.parent.get(n)
            L = world[n] if par is None else np.linalg.inv(world[par]) @ world[n]
            pos, ang = g.split_transform(L)
            out.append((*pos, *ang))
        return out


# --- the animations ---------------------------------------------------------------
# p: grip centre, d: handle (towards the head), e: way the blade edge faces.

IDLE = dict(p=(13.5, -3.0, -5.0), d=(0.30, -0.78, 0.55), e=(0.8, 0.3, 0.2))


def idle_keys():
    return [Key(0, **IDLE)]


def idle_frame(t, period=4.0):
    """Breathing on top of the idle pose."""
    a = 2 * math.pi * t / period
    p = np.array(IDLE["p"]) + np.array([0.15 * math.sin(a * 2), 0.25 * math.sin(a), 0.4 * math.sin(a + 0.6)])
    R = frame(IDLE["d"], IDLE["e"])
    tilt = 0.025 * math.sin(a + 1.1)
    c, s_ = math.cos(tilt), math.sin(tilt)
    roll = np.array([[1, 0, 0], [0, c, -s_], [0, s_, c]])
    return p, roll @ R, 0.0


SLASH_UP = dict(p=(9.0, -10.5, -3.0), d=(-0.55, -0.55, 0.63), e=(0.35, 0.85, 0.3))
CHOP_UP = dict(p=(9.5, -6.0, -1.5), d=(-0.55, -0.35, 0.76), e=(0.6, 0.2, 0.75), slide=-3.0)

SEQS = {
    "draw": (60, [
        Key(0.00, p=(7.0, -6.0, -24.0), d=(0.15, -0.90, 0.40), e=(0.3, 0.3, 1.0)),
        Key(0.30, p=(13.0, -2.5, -9.5), d=(0.24, -0.55, 0.80), e=(0.8, 0.5, 0.2), ease="out3"),
        Key(0.45, p=(13.7, -1.8, -7.2), d=(0.21, -0.63, 0.74), e=(0.8, 0.45, 0.1), ease="io"),
        Key(0.60, **IDLE, ease="io"),
    ]),
    # sideways sweep, right to left: wind up over the right shoulder
    "slash_windup": (60, [
        Key(0.00, **IDLE),
        Key(0.12, p=(11.5, -6.5, -5.0), d=(-0.10, -0.70, 0.70), e=(0.7, 0.5, 0.4), ease="io"),
        Key(0.30, **SLASH_UP, ease="out"),
    ]),
    "slash_swing": (60, [
        Key(0.00, **SLASH_UP),
        Key(0.06, p=(12.0, -6.0, -6.0), d=(0.40, -0.85, 0.30), e=(0.9, 0.4, 0.0), ease="in"),
        Key(0.11, p=(14.0, 1.5, -7.0), d=(0.85, 0.45, 0.22), e=(-0.4, 0.9, 0.0), ease="lin"),
        Key(0.18, p=(12.0, 6.0, -8.5), d=(0.20, 0.97, -0.10), e=(-0.95, 0.25, 0.0), ease="out"),
        Key(0.32, p=(10.5, 8.0, -11.0), d=(-0.15, 0.95, -0.20), e=(-0.9, -0.2, -0.3), ease="out3"),
        Key(0.62, p=(12.5, 1.0, -10.0), d=(0.45, -0.30, 0.84), e=(0.8, 0.5, 0.0), ease="io"),
        Key(0.85, **IDLE, ease="io"),
    ]),
    # overhead chop: lift it above the head, bring it straight down
    "chop_windup": (60, [
        Key(0.00, **IDLE),
        Key(0.15, p=(12.0, -4.0, -3.5), d=(0.0, -0.45, 0.89), e=(0.9, 0.2, 0.3), ease="io", slide=-1.5),
        Key(0.40, **CHOP_UP, ease="out"),
    ]),
    "chop_swing": (60, [
        Key(0.00, **CHOP_UP),
        Key(0.045, p=(12.0, -5.0, -4.5), d=(0.55, 0.05, 0.83), e=(0.8, 0.1, -0.55), ease="in", slide=-3.0),
        Key(0.08, p=(13.0, -3.0, -9.5), d=(0.80, 0.55, 0.12), e=(0.12, 0.05, -1.0), ease="lin", slide=-3.0),
        Key(0.16, p=(12.5, -1.5, -10.0), d=(0.72, 0.58, -0.38), e=(-0.35, -0.2, -0.9), ease="out", slide=-3.0),
        Key(0.30, p=(12.0, -1.2, -10.5), d=(0.70, 0.58, -0.42), e=(-0.4, -0.2, -0.9), ease="out3", slide=-2.0),
        Key(0.65, p=(13.0, -2.0, -9.0), d=(0.45, -0.55, 0.70), e=(0.8, 0.4, 0.2), ease="io", slide=0.0),
        Key(0.95, **IDLE, ease="io"),
    ]),
}

ORDER = ["idle", "draw", "slash_windup", "slash_swing", "chop_windup", "chop_swing"]


def build(src: str, outdir: str, studiomdl: str, name: str, motion: str | None = None):
    m = g.read_mdl(src)
    rig = Rig(m)
    names = rig.bones()
    old = {b.name: i for i, b in enumerate(m.bones)}
    new_index = {n: i for i, n in enumerate(names)}

    sequences = []
    for sname in ORDER:
        if motion:
            mo = json.load(open(motion))[sname]
            fps, n = mo["fps"], len(mo["frames"])
            frames = []
            for fr in mo["frames"]:
                M = np.array(fr["grip"])
                frames.append(rig.locals(rig.pose(M[:3, 3], M[:3, :3], fr["slide"],
                                                  {"L": fr["shoulder_L"], "R": fr["shoulder_R"]})))
        elif sname == "idle":
            fps, period = 30, 4.0
            n = int(period * fps) + 1
            frames = [rig.locals(rig.pose(*idle_frame(i / fps, period))) for i in range(n)]
        else:
            fps, keys = SEQS[sname]
            n = int(round(keys[-1].t * fps)) + 1
            frames = [rig.locals(rig.pose(*sample(keys, i / fps))) for i in range(n)]
        sequences.append(g.Sequence(sname, float(fps), g.STUDIO_LOOPING if sname == "idle" else 0, 0, 0,
                                    [], n, 0, 0, (0.0, 0.0, 0.0), 1, [frames]))

    bind = sequences[0].frames[0][0]
    bones = []
    for i, n in enumerate(names):
        par = rig.parent.get(n)
        bones.append(g.Bone(n, -1 if par is None else new_index[par], 0, [-1] * 6, list(bind[i]), [1.0] * 6))

    bodyparts = []
    for bp in m.bodyparts:
        models = []
        for sm in bp.models:
            meshes = []
            for me in sm.meshes:
                tris = [tuple(g.Vertex(new_index[m.bones[v.bone].name], v.pos, new_index[m.bones[v.normal_bone].name],
                                       v.normal, v.s, v.t) for v in t)
                        for t in me.triangles if all(m.bones[v.bone].name in new_index for v in t)]
                meshes.append(g.Mesh(me.skinref, tris))
            models.append(g.SubModel(sm.name, meshes))
        bodyparts.append(g.BodyPart(bp.name, bp.base, models))
    # every arms bone keeps an anchor triangle so studiomdl keeps it
    anchored = {v.bone for bp in bodyparts for sm in bp.models for me in sm.meshes for t in me.triangles for v in t}
    first = bodyparts[0].models[0].meshes[0]
    for i in range(len(names)):
        if i not in anchored:
            first.triangles.append(tuple(g.Vertex(i, p, i, (0.0, 0.0, 1.0), 0, 0)
                                         for p in ((0, 0, 0), (0.01, 0, 0), (0, 0.01, 0))))
    attachments = [g.Attachment(a.name, a.type, new_index[m.bones[a.bone].name], a.org) for a in m.attachments
                   if m.bones[a.bone].name in new_index]

    out = g.StudioModel(name, m.eyeposition, m.flags, bones, [], [], sequences, m.textures, m.skinfamilies,
                        bodyparts, attachments)
    rig_arms._write_and_compile(out, outdir, name, studiomdl)
    for q in sequences:
        print(f"{q.name}: {q.numframes} frames @ {q.fps:g} = {(q.numframes - 1) / q.fps:.3f}s")
    return os.path.join(outdir, name)


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("src")
    ap.add_argument("outdir")
    ap.add_argument("studiomdl")
    ap.add_argument("--name", default="v_fireaxe.mdl")
    ap.add_argument("--motion", help="baked motion from axe_motion.py (otherwise the keys below)")
    a = ap.parse_args()
    print(build(a.src, a.outdir, a.studiomdl, a.name, a.motion))
