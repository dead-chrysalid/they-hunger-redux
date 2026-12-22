"""What a finished enemy is made of, and the shared steps to get there from the raw source mesh."""
import numpy as np

import meshops as mo
import rig as rg
from source import Source


class Asset:
    def __init__(self, name, scale=1.0):
        self.name, self.scale = name, scale
        self.rig = rg.Rig()
        self.mesh = None
        self.textures = []        # [(name, HxWx3|4 uint8)]
        self.groups = {}          # bodygroup name -> [(submodel name, Mesh or None)]; filled by gore/finish
        self.hitboxes = []        # (joint, group, min, max) in joint space
        self.attachments = []     # (name, joint, local position)
        self.controllers = []     # dict(name, joint, type, start, end)
        self.springs = []         # dict, see docs
        self.masks = {}           # layer mask name -> joint names
        self.parts = []           # gore parts, see gore.py
        self.clips = []
        self.eye = (0, 0, 60)
        self.hull = ((-16, -16, 0), (16, 16, 72))
        self.flags = {}


def canonical(filename, facing):
    """Source triangles in canonical space (forward +X). facing: '-y' or '+y', the way the source looks."""
    s = Source(filename)
    v = s.verts(s.world())
    v = np.stack([-v[:, 1], v[:, 0], v[:, 2]], 1) if facing == "-y" else np.stack([v[:, 1], -v[:, 0], v[:, 2]], 1)
    return s, v.reshape(-1, 3, 3)


def one_hot(rig, names):
    w = np.zeros((len(names), len(rig.names)))
    for i, n in enumerate(names):
        w[i, rig.index(n)] = 1
    return w


def chain_assign(rig, pts, chain):
    """Rigid assignment along a limb: a point belongs to the last joint whose bisecting plane it has passed."""
    heads = [rig.head(n) for n in chain]
    out = np.full(len(pts), chain[0], dtype=object)
    for i in range(1, len(chain)):
        prev = rg.unit(heads[i] - heads[i - 1])
        nxt = rg.unit(heads[i + 1] - heads[i]) if i + 1 < len(chain) else prev
        past = (pts - heads[i]) @ rg.unit(prev + nxt) > 0
        out[past] = chain[i]
    return out


def rigid_islands(pts, idx, w, max_size, keep=()):
    """Loose bits (needles, buckles, stitches) must not bend: each takes the weights found at its root,
    the big-surface point closest to it."""
    isl = mo.islands(idx, len(pts))
    size = np.bincount(isl)
    big = np.where(size[isl] > max_size)[0]
    for i in np.where(size <= max_size)[0]:
        if i in keep:
            continue
        m = np.where(isl == i)[0]
        d = np.linalg.norm(pts[m][:, None] - pts[big][None], axis=2)
        w[m] = w[big[np.unravel_index(d.argmin(), d.shape)[1]]]
    return w


def fit_hitbox(asset, joint, group, members, pad=0.0, trim=3.0):
    """Box in joint space around the points mostly driven by `members` (percentile-trimmed)."""
    r = asset.rig
    m = asset.mesh
    ids = [r.index(n) for n in members]
    p = m.pos.reshape(-1, 3)[m.w.reshape(-1, m.w.shape[-1])[:, ids].sum(1) > 0.5]
    inv = np.linalg.inv(r.bind[r.index(joint)])
    q = p @ inv[:3, :3].T + inv[:3, 3]
    lo, hi = np.percentile(q, trim, axis=0) - pad, np.percentile(q, 100 - trim, axis=0) + pad
    asset.hitboxes.append((joint, group, lo, hi))
