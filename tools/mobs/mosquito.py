"""Mosquito: small, twitchy, spits blood. Body poses come from the source clips, the wings are re-done."""
import numpy as np

import meshops as mo
import rig as rg
from asset import Asset, canonical, fit_hitbox
from legacy import Library, blend_local, turn

S = .55
HOVER = 15.0         # height of the thorax above the entity origin
LEGS = [f"{s}_leg_{p}" for s in "LR" for p in ("front", "middle", "back")]


def rename(n):
    n = n.replace("Bip01 ", "")
    return {"Bip01": "Bip01", "chest": "Bip01 Spine", "Neck": "Bip01 Neck", "Head": "Bip01 Head", "mouse": "proboscis",
            "mouse02": "proboscis02", "R_thing": "R_feeler", "R_thing02": "R_feeler02", "Xtra01": "L_feeler",
            "Xtra0102": "L_feeler02", "body": "abdomen", "body02": "abdomen02", "body03": "abdomen03"}.get(n, n)


def build():
    a = Asset("mosquito", S)
    src, v = canonical("mosquito.mdl", "-y")
    B = src.world()
    C = rg.rz(90)
    at = np.array([0, 0, HOVER]) - (C @ B[1][:3, 3]) * S       # thorax over the origin
    v = v * S + at
    a.textures = [("mosquito", src.textures[0])]
    r = a.rig
    for i, n in enumerate(src.bones):
        p = src.parents[i]
        parent = None if i == 0 else rename(src.bones[p]) if p >= 0 else "Bip01 Spine"
        r.add(rename(n), parent, (C @ B[i][:3, 3]) * S + at, basis=C @ B[i][:3, :3])
    a.lib = Library(src, r, list(range(len(src.bones))), S, 0)

    pts, idx = mo.weld(v)
    w = np.zeros((len(pts), len(r.names)))
    np.add.at(w, (idx.ravel(), src.cbone), 1.0)
    w /= w.sum(1, keepdims=True)
    w = mo.smooth_weights(w, idx, 1, .4)
    a.mesh = mo.Mesh(v, src.uv, src.tex, mo.limit_weights(w)[idx])

    fit_hitbox(a, "Bip01 Head", 1, ["Bip01 Head", "Bip01 Neck"], pad=.6)
    fit_hitbox(a, "Bip01 Spine", 2, ["Bip01 Spine"], pad=.4, trim=8)
    fit_hitbox(a, "abdomen02", 3, ["abdomen", "abdomen02", "abdomen03"], pad=.5)
    for s, gw, gl in (("L", 4, 6), ("R", 5, 7)):
        fit_hitbox(a, f"{s}_wing02", gw, [f"{s}_wing", f"{s}_wing02"], pad=.4)
        for p in ("front", "middle", "back"):
            fit_hitbox(a, f"{s}_leg_{p}03", gl, [f"{s}_leg_{p}03", f"{s}_leg_{p}04"], pad=.5, trim=8)
    return a


def animate(a):
    r, lib = a.rig, a.lib
    G = lambda L: rg.local_to_world(r, L)
    sin = lambda t, T, ph=0.0: np.sin(2 * np.pi * (t / T + ph))
    FPS, FLAP = 72, 1 / 12          # wing beat: 6 samples per stroke
    seq = "Made by Zombie-rus^_-"
    names = [q.name for q in lib.src.model.sequences]
    seq = next(n for n in names if n.startswith("Made by"))
    wings = [i for s in "LR" for i in r.descendants(f"{s}_wing")]
    spread = lib.pose(seq, 13)
    chest = r.index("Bip01 Spine")

    def body(L, pos=(0, 0, 0), tilt=(0, 0, 0)):
        """world pose with the thorax placed over the origin and its overall tilt set by us"""
        L = L.copy()
        L[wings] = spread[wings]
        W = G(L)
        home = r.bind[chest][:3, 3]
        W[:, :3, 3] += home + pos - W[chest, :3, 3]
        if any(tilt):
            turn(r, W, "Bip01", rg.rot(*tilt), pivot=home + pos)
        return W

    def flap(W, t, amp=52, beat=FLAP, fold=0.0):
        """beats the wings about the body's own long axis"""
        Dc = W[chest, :3, :3] @ r.bind[chest][:3, :3].T
        for s, k in (("L", 1), ("R", -1)):
            up = amp * sin(t, beat) * (1 - fold) + 24
            feather = 22 * sin(t, beat, .25) * (1 - fold)
            turn(r, W, f"{s}_wing", Dc @ rg.rot(k * up, feather, k * (55 * fold)) @ Dc.T)
            turn(r, W, f"{s}_wing02", Dc @ rg.rot(-k * 14 * sin(t, beat, .2) * (1 - fold), 0, 0) @ Dc.T)
        return W

    def clip(name, dur, fn, fps=FPS, **kw):
        a.clips.append(rg.sample(r, name, dur, fn, fps=fps, **kw))

    # the source clips differ in how the body hangs: slow hover, nose-down cruise, fast flight
    def base(q, period, frames):
        def at(t):
            u = (t / period) % 1 * frames
            f = lib.pose(q, u)
            return f
        return at
    hov, cruise, fast = base(seq, 2.0, 60), base("walk", 2.0, 60), base("run", 1.5, 47)

    def level(q, f):
        """tilt that is already in the clip, so ours replaces it"""
        return lib.pose(q, f)
    clip("hover", 2.0, lambda t: flap(body(hov(t), (.6 * sin(t, 2, .3), 1.0 * sin(t, 1), 1.4 * sin(t, 2) + .35 * sin(t, .5))), t),
         loop=True, activity="ACT_IDLE", weight=1, events=[], fade_in=.25)
    clip("cruise", 2.0, lambda t: flap(body(cruise(t), (0, .8 * sin(t, 1), 1.2 * sin(t, 1, .2)), (3 * sin(t, 1), 0, 0)), t, 56),
         loop=True, activity="ACT_WALK", speed=90, fade_in=.25)
    # three banks of the same flight, blended by the game from its turn rate
    for name, bank in (("fly", 0), ("fly_bank_left", -38), ("fly_bank_right", 38)):
        clip(name, 1.5, lambda t, b=bank: flap(body(fast(t), (0, .8 * sin(t, .75), 1.0 * sin(t, .75, .2)), (5 * sin(t, .75) + b, 6, -b * .3)), t, 60, FLAP * .9),
             loop=True, activity="ACT_RUN" if not bank else None, speed=200, fade_in=.2,
             extra=None if bank else dict(blend=dict(param=0, start=-45, end=45, clips=["fly_bank_left", "fly", "fly_bank_right"])))

    # spit: pulls back, abdomen pumps, then the whole body jerks forward behind the needle
    ps = rg.Curve({0: (0, 0, 0), .30: (-7, 0, 4), .40: (-7.5, 0, 4.2), .47: (7, 0, -1), .60: (4, 0, 0), .9: (0, 0, 0)})
    pt = rg.Curve({0: 0, .30: -30, .40: -34, .47: 16, .60: 6, .9: 0})
    pump = rg.Curve({0: 0, .30: 26, .38: 34, .47: -26, .58: -8, .9: 0})
    lick = rg.Curve({0: 0, .30: 18, .47: -24, .62: -16, .9: 0})

    def spit(t):
        W = body(hov(t), ps(t), (0, pt(t), 0))
        for j, k in (("abdomen", .5), ("abdomen02", .35), ("abdomen03", .3)):
            turn(r, W, j, rg.ry(-pump(t) * k))
        turn(r, W, "proboscis", rg.ry(lick(t)))
        for l in LEGS:
            turn(r, W, l, rg.ry(-.35 * pt(t)))
        return flap(W, t, 58, FLAP * (.8 if t > .2 else 1))
    clip("attack_spit", .9, spit, activity="ACT_RANGE_ATTACK1", events=[(.18, 3, ""), (.46, 1, "")], fade_in=.12, fade_out=.2)

    kick = rg.Curve({0: 0, .07: 1, .18: -.45, .30: .2, .45: 0})
    clip("flinch", .45, lambda t: flap(body(hov(t), (-6 * abs(kick(t)), 3 * kick(t), 2 * kick(t)), (34 * kick(t), -22 * kick(t), 24 * kick(t))), t, 40),
         activity="ACT_SMALL_FLINCH", fade_in=.04, fade_out=.15)

    # shot down: spins with useless wings, then the source clip's crash on its back
    dead = next(n for n in names if n.lower().startswith("death1"))
    rest_z = lambda W: rg.skin(r, a.mesh.pos, a.mesh.w, W)[..., 2].min()

    def falling(t):
        W = body(lib.pose(dead, 6), (0, 0, 0), (0, 0, 360 * t / .6))
        return flap(W, t, 20, .2, .5)
    clip("fall", .6, falling, loop=True, activity="ACT_FALL", fade_in=.1)
    warp = rg.Curve({0: 13, .18: 20, .5: 30, 1.1: 48, 1.6: 60})

    def crash(t):
        L = lib.pose(dead, warp(t))
        W = G(L)
        W[:, :3, 3] += r.bind[chest][:3, 3] * (1, 1, 0) - W[chest, :3, 3] * (1, 1, 0)
        W[:, 2, 3] -= rest_z(W) - 1.5 * np.sin(np.pi * np.clip((t - .1) / .2, 0, 1))
        for l in LEGS:                         # last twitches
            turn(r, W, l, rg.rx(9 * sin(t, .13, hash_phase(l)) * max(0, 1 - t / 1.3)))
        return W
    clip("die", 1.6, crash, fps=30, activity="ACT_DIESIMPLE", events=[(.02, 6, "")], fade_in=.08)
    return a


def hash_phase(name):
    return (sum(map(ord, name)) % 17) / 17


def finish(a):
    import gore
    r = a.rig
    n = r.head("Bip01 Neck")
    specs = [("dm_head", ["Bip01 Neck"], "Bip01 Spine", n + rg.unit(np.array([1, 0, -.1])) * .3, (1, 0, -.1))]
    for s, nm, y in (("L", "left", 1), ("R", "right", -1)):
        A, B = r.head(f"{s}_wing"), r.head(f"{s}_wing02")
        specs.append((f"dm_{nm}_arm", [f"{s}_wing"], "Bip01 Spine", A + (B - A) * .08, B - A))
    for s, nm, y in (("L", "left", 1), ("R", "right", -1)):
        specs.append((f"dm_{nm}_leg", [f"{s}_leg_{p}" for p in ("front", "middle", "back")], "Bip01 Spine",
                      np.array([0, 1.4 * S * y, 0]), (0, y, 0)))
    gore.cut(a, specs, bone=False, tint=(.8, .9, .7))
    a.eye = (8, 0, 14)
    a.hull = ((-12, -12, 0), (12, 12, 24))
    a.springs = [dict(joint=f"{s}_leg_{p}{k}", stiffness=70 - 10 * i, damping=4, gravity=20, limit=25, length=8)
                 for s in "LR" for p in ("front", "middle", "back") for i, k in enumerate(("03", "04"))]
    a.attachments = [("needle", "proboscis02", tuple(np.linalg.inv(r.bind[r.index("proboscis02")])[:3, :3] @
                      np.array([4, 0, -3.])))]
