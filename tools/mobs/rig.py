"""Skeleton, posing and clip sampling used to author the new enemies.

Poses are written as rotations about MODEL axes (X forward, Y left, Z up), applied on top of the
bind pose: "pitch the thigh 20 degrees" means the same thing whatever the joint's own axes are.
The solver turns that into joint-local transforms for export.

    delta(j)  = delta(parent) * R[j]                 world rotation applied to the bind orientation
    head(j)   = head(parent) + delta(parent) * (bind_offset + T[j])
"""
import math

import numpy as np

EX, EY, EZ = np.eye(3)


def rx(a):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])


def ry(a):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]])


def rz(a):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])


def rot(roll=0, pitch=0, yaw=0):
    """roll: left side up. pitch: forward/nose down. yaw: turn left."""
    return rz(yaw) @ ry(pitch) @ rx(roll)


def unit(v):
    v = np.asarray(v, float)
    return v / max(np.linalg.norm(v), 1e-9)


def axis_angle(axis, a):
    x, y, z = unit(axis)
    c, s = math.cos(a), math.sin(a)
    C = 1 - c
    return np.array([[c + x * x * C, x * y * C - z * s, x * z * C + y * s],
                     [y * x * C + z * s, c + y * y * C, y * z * C - x * s],
                     [z * x * C - y * s, z * y * C + x * s, c + z * z * C]])


def frame(d, h):
    """orthonormal basis (columns) with first axis d and second axis as close to h as possible"""
    d = unit(d)
    h = unit(np.asarray(h) - d * np.dot(d, h))
    return np.stack([d, h, np.cross(d, h)], 1)


def between(a, b):
    a, b = unit(a), unit(b)
    c = np.cross(a, b)
    s, d = np.linalg.norm(c), float(np.dot(a, b))
    if s < 1e-7:
        return np.eye(3) if d > 0 else axis_angle(np.cross(a, EX if abs(a[0]) < .9 else EY), math.pi)
    return axis_angle(c, math.atan2(s, d))


def twist_about(R, axis):
    """signed angle (radians) of the rotation of R around `axis`"""
    q = to_quat(R)
    return 2 * math.atan2(float(np.dot(q[:3], axis)), q[3])


def to_quat(R):
    """3x3 -> x,y,z,w"""
    t = np.trace(R)
    if t > 0:
        s = math.sqrt(t + 1) * 2
        q = [(R[2, 1] - R[1, 2]) / s, (R[0, 2] - R[2, 0]) / s, (R[1, 0] - R[0, 1]) / s, s / 4]
    else:
        i = int(np.argmax(np.diag(R)))
        j, k = (i + 1) % 3, (i + 2) % 3
        s = math.sqrt(max(1 + R[i, i] - R[j, j] - R[k, k], 1e-12)) * 2
        q = [0, 0, 0, (R[k, j] - R[j, k]) / s]
        q[i], q[j], q[k] = s / 4, (R[j, i] + R[i, j]) / s, (R[k, i] + R[i, k]) / s
    q = np.array(q)
    return q / np.linalg.norm(q)


def from_quat(q):
    x, y, z, w = unit(q)
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def slerp(A, B, t):
    """rotation matrices"""
    R = A.T @ B
    q = to_quat(R)
    if q[3] < 0:
        q = -q
    a = 2 * math.atan2(np.linalg.norm(q[:3]), q[3])
    return A if a < 1e-7 else A @ axis_angle(q[:3], a * t)


class Curve:
    """Keyed value: {time: scalar | tuple}. Monotone cubic, so holds stay held and nothing overshoots.
    period: loop length (first key is repeated at the end)."""

    def __init__(self, keys, period=None):
        t = sorted(keys)
        v = np.array([np.atleast_1d(np.asarray(keys[k], float)) for k in t])
        self.scalar = np.ndim(keys[t[0]]) == 0
        t = np.array(t, float)
        self.period = period
        if period:
            t = np.concatenate([t - period, t, t + period])
            v = np.concatenate([v, v, v])
        self.t, self.v = t, v
        n = len(t)
        self.m = np.zeros_like(v)
        if n > 2:
            h = np.diff(t)[:, None]
            d = np.diff(v, axis=0) / h
            w1, w2 = 2 * h[1:] + h[:-1], h[1:] + 2 * h[:-1]
            same = d[:-1] * d[1:] > 0
            with np.errstate(divide="ignore", invalid="ignore"):
                m = (w1 + w2) / (w1 / d[:-1] + w2 / d[1:])
            self.m[1:-1] = np.where(same, m, 0)

    def __call__(self, t):
        if self.period:
            t = t % self.period
        t = min(max(t, self.t[0]), self.t[-1])
        i = int(np.clip(np.searchsorted(self.t, t, side="right") - 1, 0, max(len(self.t) - 2, 0)))
        if len(self.t) == 1:
            r = self.v[0]
        else:
            h = self.t[i + 1] - self.t[i]
            s = (t - self.t[i]) / h
            r = ((1 + 2 * s) * (1 - s) ** 2 * self.v[i] + s * (1 - s) ** 2 * h * self.m[i]
                 + s * s * (3 - 2 * s) * self.v[i + 1] + s * s * (s - 1) * h * self.m[i + 1])
        return float(r[0]) if self.scalar else r.copy()


class RotCurve:
    """Keyed rotation matrices through the quaternion Curve (keys are sign-aligned first)."""

    def __init__(self, keys, period=None):
        t = sorted(keys)
        q = {}
        last = None
        for k in t:
            c = to_quat(keys[k])
            if last is not None and np.dot(c, last) < 0:
                c = -c
            q[k] = last = c
        self.c = Curve(q, period)

    def __call__(self, t):
        return from_quat(self.c(t))


class Rig:
    def __init__(self):
        self.names, self.parent, self.bind = [], [], []   # bind: 4x4 world

    def index(self, name):
        return self.names.index(name)

    def add(self, name, parent, head, tail=None, up=EZ, basis=None):
        """X axis of the joint points at `tail`; `up` fixes the roll."""
        M = np.eye(4)
        M[:3, 3] = head
        if basis is not None:
            M[:3, :3] = basis
        elif tail is not None:
            d = unit(np.asarray(tail, float) - head)
            if abs(np.dot(d, up)) > .95:
                up = EX
            z = unit(up - d * np.dot(d, up))
            M[:3, :3] = np.stack([d, np.cross(z, d), z], 1)
        self.names.append(name)
        self.parent.append(self.index(parent) if parent is not None else -1)
        self.bind.append(M)
        return len(self.names) - 1

    def head(self, name):
        return self.bind[self.index(name)][:3, 3]

    def children(self, j):
        return [i for i, p in enumerate(self.parent) if p == j]

    def descendants(self, name):
        out = [self.index(name)]
        for i in range(len(self.names)):
            if self.parent[i] in out and i not in out:
                out.append(i)
        return out

    def bind_local(self):
        return [self.bind[i] if p < 0 else np.linalg.inv(self.bind[p]) @ self.bind[i]
                for i, p in enumerate(self.parent)]


class Pose:
    """One frame being posed. Set R/T by joint name, or solve limbs with ik(); then world()."""

    def __init__(self, rig):
        self.rig = rig
        n = len(rig.names)
        self.R = [np.eye(3) for _ in range(n)]
        self.T = [np.zeros(3) for _ in range(n)]
        self.D = [None] * n    # forced world deltas (from ik)
        self.P = [None] * n    # forced world heads

    def rotate(self, name, R):
        j = self.rig.index(name)
        self.R[j] = R @ self.R[j]
        return self

    def move(self, name, v):
        self.T[self.rig.index(name)] = self.T[self.rig.index(name)] + np.asarray(v, float)
        return self

    def delta(self, name):
        """world rotation delta and head position of a joint"""
        return self._solve(self.rig.index(name))

    def _solve(self, j):
        p = self.rig.parent[j]
        h = self.rig.bind[j][:3, 3]
        if p < 0:
            D, P = self.R[j], h + self.T[j]
        else:
            Dp, Pp = self._solve(p)
            D, P = Dp @ self.R[j], Pp + Dp @ (h - self.rig.bind[p][:3, 3] + self.T[j])
        if self.D[j] is not None:
            D = self.D[j]
        if self.P[j] is not None:
            P = self.P[j]
        return D, P

    def ik(self, a, b, c, target, pole, pole_bind, end_delta=None, twist_share=0.5):
        """Two-bone IK: joints a-b-c, c's head goes to `target`, the middle joint bends towards `pole`.
        end_delta: world rotation delta for c. Returns how far short of the target the limb fell."""
        r = self.rig
        ia, ib, ic = r.index(a), r.index(b), r.index(c)
        ha, hb, hc = (r.bind[i][:3, 3] for i in (ia, ib, ic))
        l1, l2 = np.linalg.norm(hb - ha), np.linalg.norm(hc - hb)
        _, A = self._solve(ia)
        v = np.asarray(target, float) - A
        dist = np.linalg.norm(v)
        d = np.clip(dist, abs(l1 - l2) + 1e-2, (l1 + l2) * 0.9995)
        v = unit(v)
        side = unit(np.asarray(pole, float) - v * np.dot(v, pole))
        ca = (l1 * l1 + d * d - l2 * l2) / (2 * l1 * d)
        B = A + v * (l1 * ca) + side * (l1 * math.sqrt(max(1 - ca * ca, 0)))
        C = A + v * d
        hinge = np.cross(side, v)
        hinge_b = np.cross(unit(np.asarray(pole_bind, float)), unit(hc - ha))
        self.D[ia] = frame(B - A, hinge) @ frame(hb - ha, hinge_b).T
        Db = frame(C - B, hinge) @ frame(hc - hb, hinge_b).T
        if end_delta is not None:
            axis = unit(hc - hb)
            tw = twist_about(Db.T @ end_delta, axis)
            tw = (tw + math.pi) % (2 * math.pi) - math.pi
            Db = Db @ axis_angle(axis, tw * twist_share)
            self.D[ic] = end_delta
        self.D[ib] = Db
        return max(dist - d, 0.0)

    def world(self):
        out = np.zeros((len(self.rig.names), 4, 4))
        for j in range(len(out)):
            D, P = self._solve(j)
            out[j] = np.eye(4)
            out[j, :3, :3] = D @ self.rig.bind[j][:3, :3]
            out[j, :3, 3] = P
        return out


def world_to_local(rig, W):
    return np.stack([W[i] if p < 0 else np.linalg.inv(W[p]) @ W[i] for i, p in enumerate(rig.parent)])


def skin(rig, pos, w, W):
    """linear blend skinning. pos (...,3), w (...,J), W world matrices"""
    S = np.einsum("jab,jbc->jac", W, np.linalg.inv(np.array(rig.bind)))
    p = pos.reshape(-1, 3)
    ww = w.reshape(-1, w.shape[-1])
    M = np.einsum("nj,jab->nab", ww, S)
    return (np.einsum("nab,nb->na", M[:, :3, :3], p) + M[:, :3, 3]).reshape(pos.shape)


class Clip:
    """A sampled animation: local 4x4 per frame and joint, plus what the game needs to know about it."""

    def __init__(self, name, frames, fps, loop=False, activity=None, weight=1, speed=0.0, events=(),
                 fade_in=0.2, fade_out=0.2, additive=False, extra=None):
        self.name, self.local, self.fps, self.loop = name, np.asarray(frames), fps, loop
        self.activity, self.weight, self.speed = activity, weight, speed
        self.events, self.fade_in, self.fade_out = list(events), fade_in, fade_out
        self.additive, self.extra = additive, extra or {}

    @property
    def duration(self):
        return (len(self.local) - 1) / self.fps


def sample(rig, name, duration, fn, fps=30, loop=False, **kw):
    """fn(t) -> Pose or world matrices, called for every frame (last frame of a loop equals the first)"""
    n = max(int(round(duration * fps)), 1)
    frames = []
    for i in range(n + 1):
        W = fn(0.0 if loop and i == n else i * duration / n)
        frames.append(world_to_local(rig, W.world() if isinstance(W, Pose) else W))
    return Clip(name, frames, n / duration, loop, **kw)


def local_to_world(rig, L):
    W = np.zeros_like(L)
    for i, p in enumerate(rig.parent):
        W[i] = L[i] if p < 0 else W[p] @ L[i]
    return W
