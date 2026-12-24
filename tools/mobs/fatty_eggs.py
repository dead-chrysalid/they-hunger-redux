"""The fatty that was locked in the shed of the swamp: pale and greenish, with mosquito eggs in his back.
The rest is the fatty. The eggs are a body part of their own ("eggs"): full, or empty once they have hatched."""
import os

import numpy as np
from PIL import Image

import fatty
import meshops as mo
import rig as rg
from source import CONTENT

PICTURE = os.path.join(CONTENT, ".workspace", "mapsrc", "ep1swamp", "pictures", "sw_egg.png")
animate = fatty.animate


def sick(picture):
    """bloodless skin, mould on the cloth"""
    p = picture[..., :3].astype(float); grey = p.mean(-1, keepdims=True)
    red = np.clip((p[..., :1] - p[..., 1:2]) / 60, 0, 1)                   # skin and blood
    c = p * .7 + grey * .3
    c = c * (np.array([.90, 1.0, .80]) * (1 - red) + np.array([.97, 1.0, .82]) * red)
    n = np.random.default_rng(5).random((p.shape[0] // 4 + 1, p.shape[1] // 4 + 1)).repeat(4, 0).repeat(4, 1)[:p.shape[0], :p.shape[1], None]
    c = np.where(n > .86, c * np.array([.68, .80, .52]), c)
    r = picture.copy(); r[..., :3] = np.clip(c, 0, 255).astype(np.uint8)
    return r


def build():
    a = fatty.build()
    a.name = "fatty_eggs"
    a.textures[0] = ("fatty_eggs", sick(a.textures[0][1]))
    return a


def egg(at, out, size, rng):
    """six sides, pointed, as those in the hollow tree"""
    out = rg.unit(out); u = rg.unit(np.cross(out, (.3, .5, .8))); v = np.cross(out, u); T, U = [], []
    m = [at + out * size * .5 + (u * np.cos(t) + v * np.sin(t)) * size * rng.uniform(.85, 1.1) for t in np.arange(6) * np.pi / 3]
    for i in range(6):
        for tip, flip in ((at + out * size * 1.75, False), (at - out * size * .5, True)):
            t = [m[i], m[(i + 1) % 6], tip]; c = [(.1, .9), (.9, .9), (.5, .05)]
            if flip: t, c = t[::-1], c[::-1]
            T.append(t); U.append(c)
    return np.array(T), np.array(U)


def finish(a):
    whole = a.mesh
    fatty.finish(a)
    rng = np.random.default_rng(23); S = fatty.S
    c = whole.pos.mean(1); n = np.cross(whole.pos[:, 1] - whole.pos[:, 0], whole.pos[:, 2] - whole.pos[:, 0]); n /= np.linalg.norm(n, axis=1)[:, None] + 1e-9
    ids = [a.rig.index(f"Bip01 {j}") for j in ("Spine", "Spine1", "Spine2")]
    good = np.where((n[:, 0] < -.45) & (np.abs(c[:, 1]) < 9.5 * S) & (c[:, 2] > 45 * S) & (c[:, 2] < 65 * S) & (whole.w[:, :, ids].sum((1, 2)) > 2.4))[0]
    picked, T, U, W = [], [], [], []
    for k in rng.permutation(good):
        size = rng.uniform(1.7, 4.4)
        if any(np.linalg.norm(c[k] - p) < (size + s) * .62 for p, s in picked): continue
        picked.append((c[k], size)); t, u = egg(c[k], n[k] + rng.normal(0, .22, 3), size, rng)
        T.append(t); U.append(u); W.append(np.repeat(np.repeat(whole.w[k].mean(0)[None, None], 3, 1), len(t), 0))
        if len(picked) == 26: break
    print(f"  {len(picked)} eggs on {len(good)} triangles of the back")
    a.textures.append(("fatty_egg", np.asarray(Image.open(PICTURE).convert("RGB"))))
    T, U, W = map(np.concatenate, (T, U, W))
    a.groups["eggs"] = [("full", mo.Mesh(T, U, np.full(len(T), len(a.textures) - 1), W)), ("empty", None)]
