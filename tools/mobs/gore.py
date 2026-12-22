"""Cuts a finished enemy into a body and removable parts.

Each part gives the main model a bodygroup with two submodels, `attached` and `stump`, and a loose
piece for the <name>_parts model. All three are generated from the same mesh and the same cutting
plane, so they always fit.
"""
import numpy as np

import meshops as mo
import rig as rg

ORDER = ("dm_head", "dm_left_arm", "dm_right_arm", "dm_left_leg", "dm_right_leg")
HITGROUP = dict(zip(ORDER, (1, 4, 5, 6, 7)))


def flesh_texture(n=128, bone=True, tint=(1, 1, 1)):
    """Procedural cross-section: bone, marrow, muscle strands, a rim of fat and skin."""
    rng = np.random.default_rng(7)
    y, x = np.mgrid[0:n, 0:n] / (n - 1) * 2 - 1
    r, a = np.hypot(x, y), np.arctan2(y, x)

    def noise(freq):
        g = rng.random((freq, freq))
        g = np.pad(g, ((0, 1), (0, 1)), mode="wrap")
        u, v = np.meshgrid(np.linspace(0, freq, n, endpoint=False), np.linspace(0, freq, n, endpoint=False))
        i, j = u.astype(int), v.astype(int)
        fu, fv = u - i, v - j
        fu, fv = fu * fu * (3 - 2 * fu), fv * fv * (3 - 2 * fv)
        return (g[j, i] * (1 - fu) + g[j, i + 1] * fu) * (1 - fv) + (g[j + 1, i] * (1 - fu) + g[j + 1, i + 1] * fu) * fv
    f = .5 * noise(6) + .3 * noise(13) + .2 * noise(31)
    wob = r + .10 * (noise(7) - .5)
    strands = .5 + .5 * np.sin(a * 11 + 9 * noise(5)) * np.sin(r * 26 + 6 * noise(8))
    c = np.stack([.13 + .22 * f + .10 * strands, .02 + .05 * f * strands, .018 + .04 * f], -1)
    fat = np.clip((wob - .86) / .05, 0, 1)[..., None]
    c = c * (1 - fat) + np.array([.42, .27, .16]) * (.5 + .5 * f[..., None]) * fat
    skin = np.clip((wob - .93) / .03, 0, 1)[..., None]
    c = c * (1 - skin) + np.array([.28, .10, .08]) * skin
    if bone:
        b = np.clip((.24 - wob) / .03, 0, 1)[..., None]
        c = c * (1 - b) + np.array([.58, .49, .36]) * (.65 + .4 * f[..., None]) * b
        m = np.clip((.13 - wob) / .04, 0, 1)[..., None]
        c = c * (1 - m) + np.array([.33, .07, .05]) * (.7 + .5 * f[..., None]) * m
    wet = noise(23) > .84
    c[wet] *= .55
    return (np.clip(c * np.array(tint), 0, 1) * 255).astype(np.uint8)


def cap(loops, normal, tex, J, joint, bulge=.10):
    """closes cut loops. normal points out of the solid."""
    n = rg.unit(normal)
    u = rg.unit(np.cross(n, rg.EZ if abs(n[2]) < .9 else rg.EX))
    v = np.cross(n, u)
    P, U = [], []
    for loop in loops:
        c = loop.mean(0)
        rad = np.linalg.norm(loop - c, axis=1)
        if rad.max() < .25:
            continue
        ang = np.unwrap(np.arctan2((loop - c) @ v, (loop - c) @ u))
        if ang[-1] < ang[0]:
            loop, rad, ang = loop[::-1], rad[::-1], ang[::-1]
        uv = np.stack([.5 + .49 * np.cos(ang), .5 + .49 * np.sin(ang)], 1)
        star = (np.diff(ang) > -.05).all()
        if star:
            mid = c + n * bulge * rad.mean()
            for i in range(len(loop)):
                k = (i + 1) % len(loop)
                P.append((mid, loop[i], loop[k])); U.append(((.5, .5), uv[i], uv[k]))
        else:
            q = np.stack([(loop - c) @ u, (loop - c) @ v], 1)
            s = .49 / rad.max()
            for t in mo.triangulate([tuple(x) for x in q]):
                P.append([loop[i] for i in t]); U.append([(.5 + q[i, 0] * s, .5 + q[i, 1] * s) for i in t])
    if not P:
        return None
    P, U = np.array(P), np.array(U)
    flip = np.einsum("ij,j->i", np.cross(P[:, 1] - P[:, 0], P[:, 2] - P[:, 0]), n) < 0
    P[flip], U[flip] = P[flip][:, ::-1], U[flip][:, ::-1]
    w = np.zeros((len(P), 3, J))
    w[..., joint] = 1
    return mo.Mesh(P, U, np.full(len(P), tex), w)


SCRAP = .15       # pieces smaller than this part of the biggest one do not belong to a cut limb


def mainland(region, body, limb):
    """Drops patches of `limb` that hang on the body but not on the limb itself (a coat's side panel under an
    arm). Things that are loose in the whole model as well, such as needles, stay with the limb."""
    P, idx = mo.weld(np.concatenate([region.pos, body.pos]))
    ri, bi = idx[:len(region)], idx[len(region):]
    whole = np.bincount(mo.islands(bi, len(P))[bi[:, 0]], minlength=len(P))
    size_of = whole[mo.islands(bi, len(P))[ri[:, 0]]]                  # triangles of the piece in the whole model
    patch = mo.islands(ri[limb], len(P))[ri[limb][:, 0]]
    n = np.bincount(patch)
    out = limb.copy()
    out[limb] = (n[patch] > SCRAP * n.max()) | (size_of[limb] < .5 * len(body))
    return out


def crumble(far, loops):
    """Cloth that pokes through the cutting plane beside the limb stays on the body, uncapped.
    Returns (limb, crumbs, loops of the limb)."""
    rim = [np.asarray(l) for l in loops]
    if len(rim) < 2:
        return far, far.pick(np.zeros(len(far), bool)), loops
    P, idx = mo.weld(np.concatenate([far.pos.reshape(-1, 3)] + rim))
    tri = idx[:3 * len(far)].reshape(-1, 3)
    isl = mo.islands(tri, len(P))
    size = np.bincount(isl[tri[:, 0]], minlength=len(P))
    own, at = [], 3 * len(far)
    for l in rim:
        own.append(isl[idx[at]]); at += len(l)
    crumb = np.isin(isl[tri[:, 0]], [k for k in own if size[k] < SCRAP * size.max()])
    return far.pick(~crumb), far.pick(crumb), [l for l, k in zip(loops, own) if size[k] >= SCRAP * size.max()]


def cut(asset, specs, tint=(1, 1, 1), bone=True):
    """specs: [(group name, first severed joints, stump joint, point, normal)]; the plane normal points
    away from the body, everything of those joints beyond it comes off."""
    r, m = asset.rig, asset.mesh
    J = len(r.names)
    asset.textures.append(("flesh_cut", flesh_texture(tint=tint, bone=bone)))
    flesh = len(asset.textures) - 1
    share = []
    for _, joints, *_ in specs:
        ids = sorted({i for j in joints for i in r.descendants(j)})
        share.append(m.w[:, :, ids].sum(2))
    share = np.array(share)                              # (parts, T, 3)
    owner = np.where(share.max((0, 2)) > 1e-6, share.sum(2).argmax(0), -1)
    asset.groups = {"body": [("body", m.pick(owner < 0))]}
    out = {}
    for k, (name, joints, stump_joint, point, normal) in enumerate(specs):
        ids = sorted({i for j in joints for i in r.descendants(j)})
        region = m.pick(owner == k)
        g = share[k][owner == k]
        n = rg.unit(normal)
        d = (region.pos - point) @ n
        # only what really belongs to the limb is cut; a bit of belly in front of the plane is not
        limb = mainland(region, m, g.mean(1) > .3)
        whole, rest = region.pick(limb), region.pick(~limb)
        far, near, segs = mo.clip(whole, point, n)
        far, crumbs, loops = crumble(far, mo.loops_from_segments(segs))
        near = near + crumbs + rest
        si = r.index(stump_joint)
        nw = near.w.copy()
        nw[..., si] += nw[..., ids].sum(-1)
        nw[..., ids] = 0
        near.w = nw
        near_cap = cap(loops, n, flesh, J, si)
        far_cap = cap(loops, -n, flesh, J, ids[0])
        stump = near + near_cap if near_cap else near
        piece = far + far_cap if far_cap else far
        centre = np.average(piece.pos.reshape(-1, 3), axis=0)
        rim = np.concatenate(loops).mean(0) if loops else np.asarray(point)
        out[name] = dict(name=name, group=HITGROUP[name], joints=[r.names[i] for i in ids], joint=joints[0],
                         stump=stump_joint, point=rim, normal=n, piece=piece, region=region, near=stump,
                         centre=centre)
        print(f"  {asset.name:12s} {name:13s} limb {len(whole):5d} tris  piece {len(piece):5d}  stump {len(stump):5d}  loops {[len(l) for l in loops]}")
    for name in ORDER:
        p = out[name]
        asset.groups[name] = [("attached", p["region"]), ("stump", p["near"])]
        asset.parts.append(p)
    return asset
