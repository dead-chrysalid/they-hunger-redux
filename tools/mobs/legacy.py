"""Salvaging animation from the original .mdl clips: pick poses, blend them, retime them."""
import numpy as np

import rig as rg


def blend_local(A, B, t):
    """joint-local 4x4 arrays"""
    out = A.copy()
    for j in range(len(A)):
        out[j, :3, :3] = rg.slerp(A[j, :3, :3], B[j, :3, :3], t)
        out[j, :3, 3] = A[j, :3, 3] * (1 - t) + B[j, :3, 3] * t
    return out


class Library:
    """Poses of the source model as joint-local transforms on the new rig (same joint axes, new scale)."""

    def __init__(self, src, rig, order, scale, lift, shift=0.0):
        """order: source bone index of each rig joint"""
        self.src, self.rig, self.order, self.scale, self.lift = src, rig, order, scale, lift
        self.shift = shift
        self.cache = {}

    def pose(self, seq, frame):
        """frame may be fractional"""
        f0 = int(np.floor(frame))
        if frame - f0 > 1e-4:
            return blend_local(self.pose(seq, f0), self.pose(seq, f0 + 1), frame - f0)
        key = (seq, f0)
        if key not in self.cache:
            names = [q.name for q in self.src.model.sequences]
            W = self.src.world(names.index(seq), f0)[self.order].copy()
            W[:, 2, 3] += self.lift
            W[:, 0, 3] += self.shift
            W[:, :3, 3] *= self.scale
            self.cache[key] = rg.world_to_local(self.rig, W)
        return self.cache[key].copy()

    def path(self, keys):
        """keys {time: local pose}: smooth pose-to-pose motion"""
        t = sorted(keys)
        pos = rg.Curve({k: tuple(keys[k][:, :3, 3].ravel()) for k in t})
        rots = [rg.RotCurve({k: keys[k][j, :3, :3] for k in t}) for j in range(len(self.rig.names))]

        def fn(x):
            L = keys[t[0]].copy()
            L[:, :3, 3] = pos(x).reshape(-1, 3)
            for j, c in enumerate(rots):
                L[j, :3, :3] = c(x)
            return L
        return fn


def turn(rig, W, name, R, pivot=None):
    """rotate a joint and everything below it about its head (or pivot) by R, in model axes"""
    ids = rig.descendants(name)
    p = W[ids[0]][:3, 3].copy() if pivot is None else np.asarray(pivot, float)
    for i in ids:
        W[i, :3, :3] = R @ W[i, :3, :3]
        W[i, :3, 3] = p + R @ (W[i, :3, 3] - p)
    return W
