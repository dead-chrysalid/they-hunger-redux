"""Dog: split-headed hound. Keeps the good clips of the source model, everything else is built from its poses."""
import numpy as np

import meshops as mo
import rig as rg
from asset import Asset, canonical, one_hot, fit_hitbox
from legacy import Library, blend_local, turn

S = .85
RENAME = {"bip01_pelvis": "Bip01 Pelvis", "bip01_spine": "Bip01 Spine", "bip01_spine1": "Bip01 Spine1",
          "bip01_spine2": "Bip01 Spine2", "bip01_tail": "tail", "bip01_tail1": "tail1", "slow_bone_tongue": "tongue",
          "slow_bone_crap_left": "head_R", "slow_bone_crap_right": "head_L"}
for _s, _n in (("l", "L"), ("r", "R")):
    RENAME.update({f"bip01_{_s}_thigh": f"Bip01 {_n} Leg", f"bip01_{_s}_calf": f"Bip01 {_n} Leg1",
                   f"bip01_{_s}_horselink": f"Bip01 {_n} Leg2", f"bip01_{_s}_foot": f"Bip01 {_n} Foot",
                   f"bip01_{_s}_toe0": f"Bip01 {_n} Toe0", f"bip01_{_s}_clavicle": f"Bip01 {_n} Arm",
                   f"bip01_{_s}_upperarm": f"Bip01 {_n} Arm1", f"bip01_{_s}_forearm": f"Bip01 {_n} Arm2",
                   f"bip01_{_s}_hand": f"Bip01 {_n} Hand", f"bip01_{_s}_finger0": f"Bip01 {_n} Finger0",
                   f"bip01_{_s}_finger01": f"Bip01 {_n} Finger01"})


def build():
    a = Asset("dog", S)
    src, v = canonical("dog.mdl", "+y")
    low = v[..., 2].min()
    v[..., 2] -= low
    v = v * S
    a.textures = [("hide", src.textures[0]), ("flesh", src.textures[1])]
    r = a.rig
    B = src.world()
    C = rg.rz(-90)
    for i, n in enumerate(src.bones):
        r.add(RENAME[n], None if src.parents[i] < 0 else RENAME[src.bones[src.parents[i]]],
              (C @ B[i][:3, 3] - (0, 0, low)) * S, basis=C @ B[i][:3, :3])
    a.lib = Library(src, r, list(range(len(src.bones))), S, 36.8, shift=-19)

    pts, idx = mo.weld(v)
    w = np.zeros((len(pts), len(r.names)))
    np.add.at(w, (idx.ravel(), src.cbone), 1.0)
    w /= w.sum(1, keepdims=True)
    # loose claws and teeth stay on their bone, the hide gets soft joints
    isl = mo.islands(idx, len(pts))
    small = np.bincount(isl)[isl] < 60
    w = mo.smooth_weights(w, idx, 5, frozen=small)
    # The hide is low poly: whole triangles tilt away from the lamp their smooth normals face, and
    # ray traced shadows then paint them dark. Round it; the weights ride along as extra coordinates.
    fine = ~small[idx[:, 0]]
    uvw = np.concatenate([src.uv, w[idx]], 2)
    p1, u1, t1 = v[fine], uvw[fine], src.tex[fine]
    for longest in (3.0, 2.5):
        p1, u1, t1 = mo.subdivide(p1, u1, t1, longest=longest)
    v, uvw = np.concatenate([p1, v[~fine]]), np.concatenate([u1, uvw[~fine]])
    tex = np.concatenate([t1, src.tex[~fine]])
    lw = mo.limit_weights(uvw[..., 2:].reshape(-1, len(r.names))).reshape(uvw.shape[0], 3, -1)
    print(f"  dog: hide {fine.sum()} -> {len(p1)} tris")
    a.mesh = mo.Mesh(v, uvw[..., :2], tex, lw)

    for h in ("head_L", "head_R"):
        fit_hitbox(a, h, 1, [h] + (["tongue"] if h == "head_L" else []), trim=4)
    fit_hitbox(a, "Bip01 Spine2", 2, ["Bip01 Spine2", "Bip01 Spine1"], trim=5)
    fit_hitbox(a, "Bip01 Pelvis", 3, ["Bip01 Pelvis", "Bip01 Spine"], trim=6)
    for s, ga, gl in (("L", 4, 6), ("R", 5, 7)):
        for j, m, g in (("Arm1", ["Arm1", "Arm"], ga), ("Arm2", ["Arm2"], ga), ("Hand", ["Hand", "Finger0", "Finger01"], ga),
                        ("Leg", ["Leg"], gl), ("Leg1", ["Leg1"], gl), ("Leg2", ["Leg2"], gl), ("Foot", ["Foot", "Toe0"], gl)):
            fit_hitbox(a, f"Bip01 {s} {j}", g, [f"Bip01 {s} {x}" for x in m])
    return a


def jaws(r, W, open_, up=0.0):
    """open the two half heads by `open_` degrees each (negative closes), and lift them"""
    turn(r, W, "head_L", rg.rot(0, -up, open_))
    turn(r, W, "head_R", rg.rot(0, -up, -open_))
    return W


def plant(a, W):
    """drop or raise the whole body so the lowest paw is on the floor"""
    m = a.mesh
    if not hasattr(a, "soles"):
        z = m.pos.reshape(-1, 3)[:, 2] < 1.2
        a.soles = m.pos.reshape(-1, 3)[z], m.w.reshape(-1, m.w.shape[-1])[z]
    W[:, 2, 3] -= rg.skin(a.rig, *a.soles, W)[:, 2].min()
    return W


def animate(a):
    r, lib = a.rig, a.lib
    P = lib.pose
    G = lambda L: rg.local_to_world(r, L)
    sin = lambda t, T, ph=0.0: np.sin(2 * np.pi * (t / T + ph))

    def clip(name, dur, fn, **kw):
        a.clips.append(rg.sample(r, name, dur, fn, **kw))

    def source(seq, f0, f1, loop):
        """time 0..1 through a frame range; loops are closed by blending the leftover error away"""
        A, Z = P(seq, f0), P(seq, f1)

        def at(u):
            L = P(seq, f0 + u * (f1 - f0))
            if loop:   # remove the drift between both ends linearly
                D = blend_local(Z, A, 1.0)
                fix = np.linalg.inv(Z) @ D
                L = L @ np.array([blend_local(np.eye(4)[None], fix[j:j + 1], u)[0] for j in range(len(L))])
            return L
        return at

    idle0 = P("Idle1", 35)
    # --- kept from the source
    at = source("Idle1", 35, 67, True)
    clip("idle", 2.0, lambda t: jaws(r, G(at(t / 2.0)), 3 * sin(t, 2.0, .1), 2 * sin(t, 1.0)), loop=True, activity="ACT_IDLE", weight=4)
    bow = source("head", 31, 90, True)
    clip("idle_bow", 3.2, lambda t: jaws(r, G(bow(t / 3.2)), 10 * np.sin(np.pi * t / 3.2) ** 2 + 2 * sin(t, .4)), loop=True, activity="ACT_IDLE", weight=1)

    run = source("walk", 31, 50, True)
    T = .5
    clip("run", T, lambda t: jaws(r, G(run(t / T)), -14 + 5 * sin(t, T, .2), 4 * sin(t, T, .4)), loop=True, activity="ACT_RUN",
         speed=stride(a, run, T), events=[(.03, 2012, ""), (.06, 7, ""), (.22, 2012, "")], fade_in=.18)
    walk = source("crouchrun", 31, 60, True)
    Tw = .85
    clip("walk", Tw, lambda t: jaws(r, G(walk(t / Tw)), -4 + 2 * sin(t, Tw)), loop=True, activity="ACT_WALK",
         speed=stride(a, walk, Tw), events=[(.05, 2012, ""), (.47, 2012, "")], fade_in=.2)
    for name, act, d in (("turn_left", "ACT_TURN_LEFT", 1), ("turn_right", "ACT_TURN_RIGHT", -1)):
        def fn(t, d=d):
            k = np.sin(np.pi * t / .6)
            W = G(blend_local(idle0, walk(t / .6), .6 * k))
            turn(r, W, "head_L", rg.rz(14 * d * k)); turn(r, W, "head_R", rg.rz(14 * d * k))
            return plant(a, W)
        clip(name, .6, fn, activity=act)

    # bite: the source lunge, played faster, with the head halves snapping together on contact
    bite = source("crouch_shoot_knife", 31, 70, True)
    warp = rg.Curve({0: 0, .22: .25, .36: .50, .50: .62, .95: 1.0})
    snap = rg.Curve({0: 0, .24: 26, .34: 24, .42: -30, .54: -26, .95: 0})
    clip("attack_bite", .95, lambda t: jaws(r, G(bite(warp(t))), snap(t)), activity="ACT_MELEE_ATTACK1", weight=3,
         events=[(.12, 3, ""), (.38, 1, "")], fade_in=.12, fade_out=.2)
    claw = source("fall", 31, 75, True)
    warp2 = rg.Curve({0: 0, .30: .34, .46: .52, .62: .64, 1.05: 1.0})
    clip("attack_claw", 1.05, lambda t: jaws(r, G(claw(warp2(t))), 14 * np.sin(np.pi * t / 1.05)), activity="ACT_MELEE_ATTACK1", weight=1,
         events=[(.14, 3, ""), (.45, 2, "")], fade_in=.12, fade_out=.2)

    # --- built from source poses
    low, stretch, reach = P("head", 52), P("walk", 37), P("fall", 46)
    crouched = P("head", 45)
    leap = lib.path({0: idle0, .14: crouched, .30: low, .36: low, .48: stretch, .8: blend_local(stretch, reach, .35), 1.2: blend_local(stretch, reach, .6)})
    pitch = rg.Curve({0: 0, .30: -4, .48: -26, .8: -8, 1.2: 6})
    lift = rg.Curve({0: 0, .34: 0, .48: 6, .8: 10, 1.2: 10})
    grounded = rg.Curve({0: 1, .38: 1, .50: 0, 1.2: 0})
    gape = rg.Curve({0: 0, .3: -18, .5: 22, 1.2: 30})

    def leap_fn(t):
        W = G(leap(t))
        turn(r, W, "Bip01 Pelvis", rg.ry(pitch(t)))
        g = plant(a, W.copy())
        W[:, 2, 3] = g[:, 2, 3] * grounded(t) + (W[:, 2, 3] + lift(t)) * (1 - grounded(t))
        return jaws(r, W, gape(t) + 4 * sin(t, .16) * (t > .5))
    clip("leap", 1.2, leap_fn, activity="ACT_RANGE_ATTACK1", events=[(.10, 3, ""), (.42, 4, "")], fade_in=.12, fade_out=.12)
    land = lib.path({0: blend_local(stretch, reach, .6), .10: P("fall", 52), .22: P("fall", 57), .55: idle0})
    lp = rg.Curve({0: 10, .12: 6, .3: 0, .55: 0})

    def land_fn(t):
        W = G(land(t))
        turn(r, W, "Bip01 Pelvis", rg.ry(lp(t)))
        return jaws(r, plant(a, W), rg.Curve({0: 28, .12: -16, .3: -6, .55: 0})(t))
    clip("land", .55, land_fn, activity="ACT_LAND", events=[(.02, 6, "")], fade_in=.08, fade_out=.2)

    # alert: rears its chest, tears the two halves of its head apart and shakes
    base = lib.path({0: idle0, .35: P("head", 38), .7: P("crouch_shoot_knife", 40), 1.25: P("crouch_shoot_knife", 41), 1.7: idle0})
    ju = rg.Curve({0: 0, .35: -20, .62: 24, 1.2: 26, 1.4: -10, 1.7: 0})
    jl = rg.Curve({0: 0, .35: -14, .65: 26, 1.2: 24, 1.7: 0})
    clip("alert", 1.7, lambda t: jaws(r, plant(a, G(base(t))), ju(t) + 5 * sin(t, .11) * np.clip(1 - abs(t - .92) / .32, 0, 1), jl(t)),
         activity="ACT_THREAT_DISPLAY", events=[(.55, 5, "")], fade_in=.15)

    # flinches
    for name, act, dur, k, seq, f in (("flinch", "ACT_SMALL_FLINCH", .5, .55, "crouch_shoot_knife", 35),
                                      ("flinch_heavy", "ACT_BIG_FLINCH", .8, 1.0, "head", 48)):
        hit = lib.path({0: idle0, dur * .2: blend_local(idle0, P(seq, f), k), dur * .45: blend_local(idle0, P(seq, f), k * .8), dur: idle0})
        amp = rg.Curve({0: 0, dur * .15: 1, dur * .35: -.6, dur * .55: .3, dur: 0})

        def fl(t, hit=hit, amp=amp, k=k):
            W = plant(a, G(hit(t)))
            for h in ("head_L", "head_R"):
                turn(r, W, h, rg.rot(8 * k * amp(t), 10 * k * amp(t), 26 * k * amp(t)))
            return W
        clip(name, dur, fl, activity=act, fade_in=.05)

    # deaths: over onto one side
    for name, act, d, dur in (("die_side", "ACT_DIESIMPLE", 1, 1.2), ("die_backward", "ACT_DIEBACKWARD", -1, 1.35)):
        fall = lib.path({0: idle0, .25: P("crouch_shoot_knife", 47), .6: P("walk", 45), .85: P("crouchrun", 41), dur: P("crouchrun", 44)})
        roll = rg.Curve({0: 0, .2: 8, .62: 80, .74: 92, .9: 86, dur: 86})
        body = 8.5 * S

        def dead(t, fall=fall, roll=roll, d=d):
            W = plant(a, G(fall(t)))
            k = np.clip(roll(t) / 86, 0, 1)
            # the half head that ends up underneath folds flat against the floor
            turn(r, W, "head_R" if d > 0 else "head_L", rg.rot(0, 8 * k, (62 if d > 0 else -62) * k))
            p = W[r.index("Bip01 Pelvis")][:3, 3].copy()
            turn(r, W, "Bip01 Pelvis", rg.rx(roll(t) * d))
            W[:, 2, 3] += (body - p[2]) * k * k * (1 + .06 * np.sin(np.pi * np.clip((t - .62) / .25, 0, 1)))
            # rest the paws of the upper side instead of leaving them in the air
            for s, lim in (("L", 1), ("R", -1)):
                if lim == -d:
                    turn(r, W, f"Bip01 {s} Leg", rg.rx(16 * d * k)); turn(r, W, f"Bip01 {s} Arm1", rg.rx(16 * d * k))
            up = "head_R" if d > 0 else "head_L"
            turn(r, W, up, rg.rx(24 * d * k))
            return W
        clip(name, dur, dead, activity=act, events=[(.64, 6, "")], fade_in=.08)
    return a


def stride(a, at, T, n=60):
    """ground speed of a cycle: how fast the paws travel back while they are down"""
    r = a.rig
    W = np.array([rg.local_to_world(r, at(k / n)) for k in range(n + 1)])
    v = []
    for p in ("Bip01 L Finger01", "Bip01 R Finger01", "Bip01 L Toe0", "Bip01 R Toe0"):
        q = W[:, r.index(p), :3, 3]
        dx, z = -np.diff(q[:, 0]) * n / T, q[:-1, 2]
        down = (z < z.min() + 1.5 * a.scale) & (dx > 0)
        v.append(np.median(dx[down]))
    print(a.name, "paw speeds", np.round(v, 1))
    return float(np.median(v))


def finish(a):
    import gore
    r = a.rig
    def along(j, k, f):
        A, B = r.head(j), r.head(k)
        return A + (B - A) * f, B - A
    neck = (r.head("head_L") + r.head("head_R")) / 2
    specs = [("dm_head", ["head_L", "head_R"], "Bip01 Spine2", neck + (.6, 0, 0), (1, 0, -.1))]
    for s, n in (("L", "left"), ("R", "right")):
        specs.append((f"dm_{n}_arm", [f"Bip01 {s} Arm1"], f"Bip01 {s} Arm", *along(f"Bip01 {s} Arm1", f"Bip01 {s} Arm2", .55)))
    for s, n in (("L", "left"), ("R", "right")):
        specs.append((f"dm_{n}_leg", [f"Bip01 {s} Leg"], "Bip01 Pelvis", *along(f"Bip01 {s} Leg", f"Bip01 {s} Leg1", .62)))
    gore.cut(a, specs)
    a.eye = (30, 0, 40)
    a.hull = ((-16, -16, 0), (16, 16, 42))
    a.springs = [dict(joint="tail", stiffness=60, damping=5, gravity=30, limit=35, length=6),
                 dict(joint="tail1", stiffness=45, damping=4, gravity=30, limit=40, length=7),
                 dict(joint="tongue", stiffness=35, damping=3, gravity=90, limit=45, length=7)]
    a.controllers = [dict(name="head_yaw", joint="Bip01 Spine2", axis=[0, 0, 1], start=-25, end=25)]
    a.masks = {"upper": ["Bip01 Spine1"]}
    a.attachments = [("mouth", "Bip01 Spine2", (16, 0, 0))]
