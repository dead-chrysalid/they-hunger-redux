"""Executioner: hooded butcher with a two-handed axe. Runs at a moderate pace, swings wide."""
import numpy as np

import meshops as mo
import rig as rg
from asset import Asset, canonical, chain_assign, one_hot, fit_hitbox, rigid_islands
from humanoid import Humanoid, Gait, L, R

S = 1.2
# the handle runs along +X in the bind pose (T-pose, axe in the right fist, head forward, blade to the right)
AXE = np.array([1.3, -33.6, 53.8]) * S
GRIP = np.array([0, 3.4, -.6]) * S        # wrist -> middle of the fist, left hand (mirror for the right)
HOLD_R, HOLD_L = 7.0 * S, -5.5 * S        # where along the handle the fists sit, measured from AXE


def build():
    a = Asset("executioner", S)
    src, v = canonical("executioner_zombie.mdl", "-y")
    v = v * S
    v[..., 2] -= v[..., 2].min()
    a.textures = [("pants", src.textures[0]), ("arms_apron", src.textures[1]), ("hood_hooks", src.textures[2]),
                  ("torso", src.textures[3]), ("axe", src.textures[4])]
    r = a.rig
    P = lambda x, y, z: np.array([x, y, z]) * S
    r.add("Bip01 Pelvis", None, P(0, .3, 37), basis=np.eye(3))
    r.add("Bip01 Spine", "Bip01 Pelvis", P(0, .3, 40.5), P(.2, .4, 46), up=rg.EX)
    r.add("Bip01 Spine1", "Bip01 Spine", P(.2, .4, 46), P(.2, .5, 51.5), up=rg.EX)
    r.add("Bip01 Spine2", "Bip01 Spine1", P(.2, .5, 51.5), P(.3, .5, 57.5), up=rg.EX)
    r.add("Bip01 Neck", "Bip01 Spine2", P(.3, .5, 57.5), P(.8, .6, 60.5), up=rg.EX)
    r.add("Bip01 Head", "Bip01 Neck", P(.8, .6, 60.5), P(1.2, .6, 68), up=rg.EX)
    for s, y in ((L, 1), (R, -1)):
        r.add(f"Bip01 {s} Arm", "Bip01 Spine2", P(.5, 3 * y, 56), P(1, 9.5 * y, 55))
        r.add(f"Bip01 {s} Arm1", f"Bip01 {s} Arm", P(1, 9.5 * y, 55), P(1.1, 19.8 * y, 54.4))
        r.add(f"Bip01 {s} Arm2", f"Bip01 {s} Arm1", P(1.1, 19.8 * y, 54.4), P(1.3, 30.3 * y, 54.4))
        r.add(f"Bip01 {s} Hand", f"Bip01 {s} Arm2", P(1.3, 30.3 * y, 54.4), P(1.5, 35.5 * y, 53.8))
        r.add(f"Bip01 {s} Leg", "Bip01 Pelvis", P(.8, 5 * y, 35), P(1.4, 6.2 * y, 20.5))
        r.add(f"Bip01 {s} Leg1", f"Bip01 {s} Leg", P(1.4, 6.2 * y, 20.5), P(0, 8.1 * y, 5))
        r.add(f"Bip01 {s} Foot", f"Bip01 {s} Leg1", P(0, 8.1 * y, 5), P(7, 8.3 * y, 1.2))
        r.add(f"apron_{s}", "Bip01 Pelvis", P(7.5, 5 * y, 36), P(9.5, 6 * y, 22), up=rg.EX)
        r.add(f"apron_{s}1", f"apron_{s}", P(9.5, 6 * y, 22), P(9.8, 7 * y, 6), up=rg.EX)
    r.add("axe", "Bip01 R Hand", AXE, AXE + (10, 0, 0))

    # the body skin gets rounded off; needles, hooks and the axe keep their hard shapes
    pts, idx = mo.weld(v)
    isl = mo.islands(idx, len(pts))[idx[:, 0]]
    big = np.argmax(np.bincount(isl))
    body = isl == big
    tri_id = np.arange(len(v))
    vb, ub, tb = mo.subdivide(v[body], src.uv[body], tri_id[body])
    rest = ~body
    v = np.concatenate([vb, v[rest]])
    uv = np.concatenate([ub, src.uv[rest]])
    tid = np.concatenate([tb, tri_id[rest]])
    bone = np.array([src.bones[b][6:] for b in src.cbone]).reshape(-1, 3)[tid]
    tex, part = src.tex[tid], src.part[tid]

    pts, idx = mo.weld(v)
    u = pts / S

    def mark(tri_mask):
        m = np.zeros(len(pts), bool)
        m[idx[tri_mask]] = True
        return m
    is_axe = mark(part == 1)
    arm = mark(np.isin(bone, ["L UpperArm", "L Forearm", "L Hand", "R UpperArm", "R Forearm", "R Hand"]).all(1)) & (np.abs(u[:, 1]) > 8.6) & (u[:, 2] > 48) & ~is_axe
    apron = mark((tex == 1) & np.isin(bone, ["Pelvis", "Spine", "L Thigh", "R Thigh", "L Calf", "R Calf"]).any(1)) & (u[:, 2] < 41) & ~arm
    pants = mark(tex == 0)
    name = np.empty(len(pts), object)
    name[:] = chain_assign(r, pts, ["Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2", "Bip01 Neck", "Bip01 Head"])
    for s, y in ((L, 1), (R, -1)):
        side = u[:, 1] * y > 0
        m = arm & side
        name[m] = chain_assign(r, pts[m], [f"Bip01 {s} {j}" for j in ("Arm1", "Arm2", "Hand")])
        name[~arm & side & (np.abs(u[:, 1]) > 6) & (u[:, 2] > 52.5) & (u[:, 2] < 58.5)] = f"Bip01 {s} Arm"
        m = pants & side & (u[:, 2] < 34.5)
        name[m] = chain_assign(r, pts[m], [f"Bip01 {s} {j}" for j in ("Leg", "Leg1", "Foot")])
        m = apron & ~pants & side & (u[:, 2] < 35.5)
        name[m] = chain_assign(r, pts[m], [f"apron_{s}", f"apron_{s}1"])
    name[is_axe] = "axe"
    w = mo.smooth_weights(one_hot(r, name), idx, 6)
    # fists hold still
    for s in (L, R):
        h = np.where(name == f"Bip01 {s} Hand")[0]
        far = np.abs(u[h, 1]) > 31.5
        w[h[far]] = one_hot(r, [f"Bip01 {s} Hand"])[0]
    w = rigid_islands(pts, idx, w, 200)
    # both boots are loose islands of ~120 points
    for s, y in ((L, 1), (R, -1)):
        m = (u[:, 2] < 4.3) & (u[:, 1] * y > 0) & ~apron
        w[m] = one_hot(r, [f"Bip01 {s} Foot"])[0]
    w[is_axe] = one_hot(r, ["axe"])[0]
    a.mesh = mo.Mesh(v, uv, tex, mo.limit_weights(w)[idx])
    a.axe_tris = part == 1

    fit_hitbox(a, "Bip01 Head", 1, ["Bip01 Head", "Bip01 Neck"])
    fit_hitbox(a, "Bip01 Spine2", 2, ["Bip01 Spine2", "Bip01 L Arm", "Bip01 R Arm"])
    fit_hitbox(a, "Bip01 Spine", 3, ["Bip01 Spine", "Bip01 Spine1"], trim=6)
    fit_hitbox(a, "Bip01 Pelvis", 3, ["Bip01 Pelvis"], trim=12)
    for s, ga, gl in ((L, 4, 6), (R, 5, 7)):
        for j, grp in (("Arm1", ga), ("Arm2", ga), ("Hand", ga), ("Leg", gl), ("Leg1", gl), ("Foot", gl)):
            fit_hitbox(a, f"Bip01 {s} {j}", grp, [f"Bip01 {s} {j}"])
    a.human = Humanoid(r)
    a.human.mesh = a.mesh.pick(~a.axe_tris)
    return a


def front(human, y, z, fist=7.0):
    """how far forward (chest space) a fist at this side and height has to be to clear the torso"""
    if not hasattr(human, "torso"):
        ids = [human.rig.index(f"Bip01 {n}") for n in ("Pelvis", "Spine", "Spine1", "Spine2")]
        m = human.mesh
        q = m.pos.reshape(-1, 3)[m.w.reshape(-1, m.w.shape[-1])[:, ids].sum(1) > .6]
        zs = np.arange(36, 72, 3.0) * 1.0
        rows = [q[np.abs(q[:, 2] - k) < 3] for k in zs]
        human.torso = zs, [np.percentile(k[:, 0], 97) for k in rows], [np.percentile(np.abs(k[:, 1]), 97) for k in rows]
    zs, xs, ys = human.torso
    x, w = np.interp(z, zs, xs), np.interp(z, zs, ys) + fist
    return (x + fist) * np.sqrt(max(1 - (y / w) ** 4, 0)) - 1e3 * (abs(y) >= w)


def hold(human, p, grip, O, elbow, space="chest", both=True, hr=HOLD_R, hl=HOLD_L):
    """Puts the axe at `grip` (middle of the right fist) with orientation O, then closes both hands on it.
    O maps the bind pose axe to where it should be: O[:,0] handle towards the head, -O[:,1] blade."""
    r = human.rig
    if space == "chest":
        Dc, Pc = p.delta("Bip01 Spine2")
        grip = np.array(grip, float)
        if both:
            # the lower fist stays in front of the belly: push the axe out and slide that hand up a little
            f = grip + O[:, 0] * (hl - hr)
            need = max(front(human, f[1], f[2]) - f[0], 0.0)
            grip[0] += .85 * need
            hl += min(.15 * need / max(O[0, 0], .3), 5.0)
        g = Pc + Dc @ (grip - r.head("Bip01 Spine2"))
        O = Dc @ O
        elbow = {s: Dc @ np.asarray(e, float) for s, e in elbow.items()}
    else:
        g = np.asarray(grip, float)
    h = O[:, 0]
    miss = 0.0
    for s, at in ((R, 0.0), (L, hl - hr)) if both else ((R, 0.0),):
        sg = 1 if s == L else -1
        names = (f"Bip01 {s} Arm1", f"Bip01 {s} Arm2", f"Bip01 {s} Hand")
        fist = g + h * at
        off = GRIP * (1, sg, 1)
        wrist = fist
        for _ in range(5):
            p.ik(*names, wrist, elbow[s], human.elbow_bind)
            _, E = p.delta(names[1])
            f = rg.unit(wrist - E)
            flat = rg.unit(f - h * np.dot(f, h))             # straight wrist, square to the handle
            ang = np.arccos(np.clip(np.dot(f, flat), -1, 1))
            hd = rg.slerp(np.eye(3), rg.between(flat, f), min(ang, np.radians(35)) / max(ang, 1e-6)) @ flat
            D = rg.frame(hd * sg, h)                          # columns: Y axis, X axis, -Z axis
            D = np.stack([D[:, 1], D[:, 0], np.cross(D[:, 1], D[:, 0])], 1)
            wrist = fist - D @ off
        m = p.ik(*names, wrist, elbow[s], human.elbow_bind, D)
        miss = max(miss, m)
    j = r.index("axe")
    p.D[j], p.P[j] = O, g - h * hr
    human.miss = max(human.miss, miss)
    return p


def aim(h, b):
    """axe orientation from handle direction and blade direction"""
    return rg.frame(h, -np.asarray(b, float))


FLAT = lambda h: aim(h, np.cross(rg.EZ, h))      # blade leads a right-to-left sweep
CHOP = lambda h: aim(h, np.cross(rg.EY, h))      # blade leads a downward chop
ELB = {L: (-.35, 1, -.75), R: (-.5, -1, -.6)}

G = lambda x, y, z: np.array([x, y, z], float)
# One hold for everything outside a swing: shouldered, both fists clear of his chest. A second one (the
# head hanging by his boot, say) would make every flinch or pause in a fight flip between the two.
HIGH = (G(15, -7, 69), aim((-.10, -.50, .86), (.75, -.6, -.2)))

PORT = (G(16, -6, 69), aim((-.02, -.60, .80), (.75, -.6, -.2)))    # same, held flatter for running

BASE = dict(pelvis=(-1, 0, -2.5), hips=(0, 3, 0), spine=(0, 12, 0), neck=(0, 6, 0), head=(0, -10, 0),
            feet={L: (4, .5, 0), R: (-4, -.5, 0)}, foot_rot={L: (0, 0, 6), R: (0, 0, -16)},
            clav={L: (0, 16), R: (0, 12)})


def animate(a):
    from humanoid import keyed, add
    H, r = a.human, a.rig
    sin = lambda t, T, ph=0.0: np.sin(2 * np.pi * (t / T + ph))
    H.worst = 0

    def swingclip(name, dur, keys, axe, base=BASE, post=None, elbow=None, loop=False, **kw):
        """axe: {time: (grip, orientation)}"""
        g = rg.Curve({t: k[0] for t, k in axe.items()}, dur if loop else None)
        o = rg.RotCurve({t: k[1] for t, k in axe.items()}, dur if loop else None)
        e = {s: rg.Curve(c) for s, c in (elbow or {}).items()}
        nudge = {}

        def wrapped(t, p):
            nudge.clear()
            if post:
                post(t, p, nudge)
        body = keyed(H, base, keys, wrapped)

        def fn(t):
            q = body(t)
            el = {s: (e[s](t) if s in e else ELB[s]) for s in (L, R)}
            hold(H, q, g(t) + nudge.get("grip", 0), nudge.get("turn", np.eye(3)) @ o(t), el)
            drape(q)
            H.worst = max(H.worst, H.miss)
            H.log.append((round(H.miss, 1), name, round(t, 2)))
            return q
        a.clips.append(rg.sample(r, name, dur, fn, loop=loop, **kw))

    H.log = []

    def drape(q):
        """The apron hangs free but is pushed out by the thighs behind it."""
        Dp, _ = q.delta("Bip01 Pelvis")
        for s, o in ((L, R), (R, L)):
            def lift(sd):
                D, _ = q.delta(f"Bip01 {sd} Leg")
                d = Dp.T @ D @ (r.head(f"Bip01 {sd} Leg1") - r.head(f"Bip01 {sd} Leg"))
                return np.degrees(np.arctan2(d[0], -d[2]))
            hang = np.degrees(np.arctan2(-Dp[2, 0], Dp[0, 0])) * -1.0      # cancels the pelvis pitch
            own, other = lift(s), lift(o)
            push = max(own - 1, .45 * other, -hang * 0 - 4)
            push = 0.5 * (push + np.sqrt((push + 2) ** 2 + 36))             # smooth max(push, 0)
            q.rotate(f"apron_{s}", rg.ry(-push * .95))
            q.rotate(f"apron_{s}1", rg.ry(push * .55))
            # kneeling or lying down: the lower half folds up instead of sinking into the floor
            j = f"apron_{s}1"
            D, P = q.delta(j)
            tip = r.head(j) + (0, 0, -17 * S)
            for k in range(1, 30):
                if (P + D @ (tip - r.head(j)))[2] > .8:
                    break
                q.R[r.index(j)] = rg.ry(5) @ q.R[r.index(j)]
                D, P = q.delta(j)

    def breathe(t, p, T, k=1.0):
        b = sin(t, T)
        add(p, "spine", (0, -1.6 * k * b, 0)); add(p, "head", (0, 1.2 * k * b, 0))
        p["clav"] = {s: np.asarray(p["clav"][s], float) + (3 * k * b, 0) for s in (L, R)}

    # --- idle: he shifts his weight under the shouldered axe
    T = 4.0

    def idle(t, p, n):
        s = sin(t, T)
        add(p, "pelvis", (0, 1.4 * s, -.3 * abs(s))); add(p, "hips", (-1.2 * s, 0, 2 * s))
        add(p, "spine", (1.5 * s, 0, -3 * s)); add(p, "head", (5 * sin(t, T, -.1), 0, 4 * sin(t, T, .15)))
        breathe(t, p, T / 2)
        n["turn"] = rg.rot(1.5 * sin(t, T, -.2), 1.5 * sin(t, T / 2, -.2), 0)
        n["grip"] = G(0, 0, .5 * sin(t, T / 2, -.1))
    swingclip("idle", T, {}, {0: HIGH}, post=idle, loop=True, activity="ACT_IDLE", weight=4)
    HEFT = (G(17, -6, 67), aim((.22, -.66, .62), (.85, .1, .3)))

    def idle2(t, p, n):
        breathe(t, p, 3.0)
    swingclip("idle_heft", 6.0, {
        "head": {0: (0, -10, 0), 1.4: (14, 2, -22), 2.6: (16, 4, -26), 3.6: (-16, -8, 12), 4.8: (-10, -8, 8), 6.0: (0, -10, 0)},
        "spine": {0: (0, 12, 0), 1.4: (0, 8, -10), 2.8: (0, 7, -12), 3.8: (0, 14, 4), 6.0: (0, 12, 0)},
        "pelvis": {0: (-1, 0, -2.5), 1.4: (-1, -1.6, -2.6), 2.8: (-1, -1.6, -2.6), 4.0: (-1, 1.2, -2.8), 6.0: (-1, 0, -2.5)},
    }, {0: HIGH, 1.3: HEFT, 1.7: (HEFT[0] + (0, 0, 1.5), aim((.20, -.64, .70), (.85, .1, .2))), 2.8: HEFT, 4.0: HIGH},
        post=idle2, loop=True, activity="ACT_IDLE", weight=1)

    # --- walk and run
    def gait(name, act, T, v, stance, lift, bob, lean, carry, heel, toe, width, sway, twist, drop, arm):
        g = Gait(T, v, stance=stance, lift=lift, centre=1.0 + lean * .1, width=width, heel=heel, toe=toe)
        g.foot_len = 7.5

        def post(t, p, n):
            fl, rl = g.foot(t, 0, L); fr, rr = g.foot(t, .5, R)
            p["feet"], p["foot_rot"] = {L: fl, R: fr}, {L: (0, rl[1], 4), R: (0, rr[1], -6)}
            s, c = sin(t, T, -.04), np.cos(2 * np.pi * t / T)
            b2 = sin(t, T / 2, -.22 if stance > .5 else -.25)
            add(p, "pelvis", (0, sway * s, drop + bob * b2)); add(p, "hips", (3 * s, lean * .35, -twist * c))
            add(p, "spine", (-5 * s, lean * .65 - 2 * b2, twist * 1.5 * c)); add(p, "head", (3 * s, -lean * .7 + 2.5 * sin(t, T / 2, -.35), -twist * .4 * c))
            if act == "ACT_RUN":
                p["clav"] = {L: (0, 34), R: (0, 6)}
            n["grip"] = G(1.0 * sin(t, T / 2, -.4), 1.5 * arm * c, 1.4 * arm * sin(t, T / 2, -.38))
            n["turn"] = rg.rot(3 * arm * sin(t, T, -.1), 4 * arm * sin(t, T / 2, -.40), 4 * arm * c)
        ev = [(.02, 2011, ""), (T / 2 + .02, 2011, "")]
        swingclip(name, T, {}, {0: carry}, post=post, loop=True, activity=act, speed=v, events=ev, fade_in=.25)
    gait("walk", "ACT_WALK", 1.1, 55.0, .62, 3.5, 1.0, 5, HIGH, 14, 30, -1.2, 2.0, 6, -1.8, 1.0)
    gait("run", "ACT_RUN", .68, 165.0, .37, 9.0, 2.0, 15, PORT, 6, 42, -1.8, 1.4, 10, -3.2, .8)

    for name, act, d in (("turn_left", "ACT_TURN_LEFT", 1), ("turn_right", "ACT_TURN_RIGHT", -1)):
        lead, trail = (L, R) if d > 0 else (R, L)
        b = {s: np.array(BASE["feet"][s], float) for s in (L, R)}
        swingclip(name, .8, {
            f"feet.{lead}": {0: b[lead], .18: b[lead] + (0, 0, 3.5), .34: b[lead], .8: b[lead]},
            f"feet.{trail}": {0: b[trail], .4: b[trail], .58: b[trail] + (0, 0, 3.5), .74: b[trail], .8: b[trail]},
            "spine": {0: (0, 12, 0), .25: (0, 13, 14 * d), .6: (0, 13, 8 * d), .8: (0, 12, 0)},
            "head": {0: (0, -10, 0), .2: (0, -10, 18 * d), .6: (0, -10, 8 * d), .8: (0, -10, 0)},
        }, {0: HIGH}, activity=act)

    # --- attacks
    F = BASE["feet"]
    # wide sweep: wound up behind the right shoulder, whole body unwinds, blade leading, ends past the left hip
    swingclip("attack_sweep", 1.65, {
        "hips": {0: (0, 3, 0), .45: (0, 2, -22), .68: (0, 8, 10), .85: (0, 8, 26), 1.05: (0, 7, 28), 1.65: (0, 3, 0)},
        "spine": {0: (0, 12, 0), .45: (4, 6, -48), .6: (2, 12, -26), .72: (-4, 20, 26), .86: (-8, 22, 52), 1.08: (-8, 24, 56), 1.65: (0, 12, 0)},
        "head": {0: (0, -10, 0), .45: (0, -8, 44), .62: (0, -12, 24), .74: (0, -14, -16), .9: (0, -12, -44), 1.1: (0, -12, -46), 1.65: (0, -10, 0)},
        "pelvis": {0: (-1, 0, -2.5), .45: (-6, -2.5, -4.5), .72: (6, 1, -6.5), .9: (8, 2, -6), 1.1: (8, 2, -5.5), 1.65: (-1, 0, -2.5)},
        "feet.L": {0: F[L], .3: F[L], .5: (12, 1, 4), .66: (18, 1, 0), 1.2: (18, 1, 0), 1.42: (10, 0, 4), 1.6: F[L], 1.65: F[L]},
        "foot_rot.R": {0: (0, 0, -16), .55: (0, 0, -20), .8: (0, 24, 6), 1.15: (0, 22, 8), 1.55: (0, 0, -16)},
        "clav.L": {0: (0, 16), .45: (2, 32), .8: (0, 6), 1.65: (0, 16)},
        "clav.R": {0: (0, 12), .45: (4, -12), .8: (0, 30), 1.65: (0, 12)},
    }, {0: HIGH, .22: (G(15, -11, 69), aim((-.45, -.6, .66), (.6, -.75, -.1))),
        .45: (G(12, -12, 68), FLAT((-.55, -.80, .24))), .60: (G(17, -9, 65), FLAT((.45, -.88, .05))),
        .70: (G(21, -4, 62), FLAT((.97, -.22, -.10))), .80: (G(20, 3, 60), FLAT((.72, .68, -.14))),
        .95: (G(16, 7, 61), FLAT((.12, .98, -.08))), 1.10: (G(15, 7, 62), FLAT((.02, .99, .02))),
        1.38: (G(17, -3, 65), aim((.35, -.05, .93), (.7, .7, -.2))), 1.65: HIGH},
        elbow={L: {0: ELB[L], .45: (-.1, .6, -.9), .8: (-.5, 1, -.2), 1.65: ELB[L]}, R: {0: ELB[R], .45: (-.6, -.8, -.5), .8: (0, -.8, -.8), 1.65: ELB[R]}},
        activity="ACT_MELEE_ATTACK1", weight=3, events=[(.42, 3, ""), (.70, 1, "")], fade_in=.2, fade_out=.3)

    # back swing with the hammer side, left to right and rising
    swingclip("attack_backswing", 1.75, {
        "hips": {0: (0, 3, 0), .5: (0, 4, 24), .74: (0, 6, -8), .92: (0, 6, -24), 1.12: (0, 6, -26), 1.75: (0, 3, 0)},
        "spine": {0: (0, 12, 0), .5: (-4, 16, 50), .64: (-2, 16, 28), .76: (4, 14, -22), .92: (8, 10, -46), 1.12: (8, 10, -50), 1.75: (0, 12, 0)},
        "head": {0: (0, -10, 0), .5: (0, -10, -42), .66: (0, -12, -22), .78: (0, -12, 14), .94: (0, -10, 38), 1.12: (0, -10, 40), 1.75: (0, -10, 0)},
        "pelvis": {0: (-1, 0, -2.5), .5: (-5, 2, -5), .76: (5, -1, -6), .95: (7, -2, -5), 1.75: (-1, 0, -2.5)},
        "feet.R": {0: F[R], .32: F[R], .54: (10, -1, 4), .7: (17, -1, 0), 1.25: (17, -1, 0), 1.48: (6, 0, 4), 1.66: F[R], 1.75: F[R]},
        "foot_rot.R": {0: (0, 0, -16), .7: (0, 0, -8), 1.25: (0, 0, -8), 1.66: (0, 0, -16)},
        "foot_rot.L": {0: (0, 0, 6), .6: (0, 0, 12), .85: (0, 22, -8), 1.2: (0, 20, -8), 1.6: (0, 0, 6)},
        "clav.L": {0: (0, 16), .5: (0, -6), .85: (0, 32), 1.75: (0, 16)},
        "clav.R": {0: (0, 12), .5: (0, 32), .85: (2, -8), 1.75: (0, 12)},
    }, {0: HIGH, .26: (G(18, -1, 66), aim((.35, .25, .9), (.7, .7, -.3))),
        .50: (G(14, 8, 61), FLAT((.0, .99, -.14))), .64: (G(18, 4, 61), FLAT((.72, .68, -.12))),
        .75: (G(21, -4, 63), FLAT((.98, -.2, .02))), .86: (G(17, -10, 66), FLAT((.45, -.87, .18))),
        1.0: (G(12, -13, 69), FLAT((-.35, -.88, .32))), 1.14: (G(12, -13, 69), FLAT((-.42, -.84, .34))),
        1.45: (G(15, -11, 69), aim((-.35, -.6, .7), (.7, -.7, -.1))), 1.75: HIGH},
        elbow={L: {0: ELB[L], .5: (-.6, 1, -.1), .9: (.1, .5, -1), 1.75: ELB[L]}, R: {0: ELB[R], .5: (.1, -.8, -.8), .9: (-.7, -.8, -.4), 1.75: ELB[R]}},
        activity="ACT_MELEE_ATTACK1", weight=2, events=[(.48, 3, ""), (.75, 2, "")], fade_in=.2, fade_out=.3)

    # overhead chop, the axe bites into the floor and has to be pulled free
    swingclip("attack_chop", 2.3, {
        "hips": {0: (0, 3, 0), .7: (0, -8, -6), .95: (0, 12, 4), 1.1: (0, 15, 4), 1.5: (0, 14, 4), 2.3: (0, 3, 0)},
        "spine": {0: (0, 12, 0), .7: (0, -20, -8), .86: (0, 6, 0), .97: (0, 28, 4), 1.1: (0, 33, 4), 1.5: (0, 31, 2), 1.72: (0, 20, -4), 2.3: (0, 12, 0)},
        "head": {0: (0, -10, 0), .7: (0, 10, 4), .97: (0, -26, 0), 1.5: (0, -28, 0), 2.3: (0, -10, 0)},
        "pelvis": {0: (-1, 0, -2.5), .5: (-4, 0, -5), .74: (-3, 0, -.6), .97: (7, 0, -10), 1.12: (8, 0, -12), 1.5: (7, 0, -11), 1.75: (3, 0, -6), 2.3: (-1, 0, -2.5)},
        "feet.L": {0: F[L], .6: F[L], .8: (14, 0, 6), .95: (22, 0, 0), 1.7: (22, 0, 0), 1.95: (12, 0, 4), 2.15: F[L], 2.3: F[L]},
        "foot_rot.R": {0: (0, 0, -16), .7: (0, 0, -16), 1.0: (0, 30, -6), 1.6: (0, 28, -6), 2.0: (0, 0, -16)},
        "clav.L": {0: (0, 16), .7: (30, 14), 1.0: (0, 26), 2.3: (0, 16)},
        "clav.R": {0: (0, 12), .7: (30, 12), 1.0: (0, 26), 2.3: (0, 12)},
    }, {0: HIGH, .35: (G(16, -6, 72), aim((-.15, -.25, .95), (1, -.1, .1))), .70: (G(5, -3, 88), CHOP((-.86, -.12, .28))),
        .84: (G(12, -2, 86), CHOP((-.10, -.03, .99))), .92: (G(21, -1, 72), CHOP((.90, 0, .42))),
        1.0: (G(21, -1, 58), CHOP((.80, 0, .52))), 1.1: (G(20, -1, 56), CHOP((.81, 0, .59))), 1.5: (G(20, -1, 57), CHOP((.82, 0, .57))),
        1.66: (G(18, -3, 61), CHOP((.80, -.05, .60))), 1.95: (G(17, -8, 64), aim((.45, -.35, .8), (.8, -.2, -.5))), 2.3: HIGH},
        elbow={L: {0: ELB[L], .7: (.3, 1, .1), 1.0: (-.4, 1, -.4), 2.3: ELB[L]}, R: {0: ELB[R], .7: (.3, -1, .1), 1.0: (-.4, -1, -.4), 2.3: ELB[R]}},
        activity="ACT_MELEE_ATTACK2", events=[(.66, 3, ""), (.97, 4, "")], fade_in=.22, fade_out=.35)

    # --- reactions
    swingclip("flinch", .7, {
        "spine": {0: (0, 12, 0), .1: (6, -4, 16), .3: (2, 6, 7), .7: (0, 12, 0)},
        "head": {0: (0, -10, 0), .1: (-14, -20, 18), .3: (-4, -6, 6), .7: (0, -10, 0)},
        "pelvis": {0: (-1, 0, -2.5), .12: (-4, .5, -4), .7: (-1, 0, -2.5)},
    }, {0: HIGH, .12: (HIGH[0] + (-1, 1, 2), aim((-.22, -.36, .90), (.75, -.6, -.1))), .7: HIGH}, activity="ACT_SMALL_FLINCH", fade_in=.06)
    swingclip("flinch_heavy", 1.3, {
        "spine": {0: (0, 12, 0), .14: (-6, -20, -18), .5: (2, 22, -4), .75: (2, 24, 2), 1.3: (0, 12, 0)},
        "head": {0: (0, -10, 0), .14: (10, -26, -14), .5: (-4, 14, 6), 1.3: (0, -10, 0)},
        "pelvis": {0: (-1, 0, -2.5), .2: (-9, 0, -4.5), .5: (-12, 0, -7), .75: (-9, 0, -5), 1.3: (-1, 0, -2.5)},
        "feet.R": {0: F[R], .08: F[R], .26: (-14, -1, 5), .4: (-22, -1, 0), .85: (-22, -1, 0), 1.05: (-12, 0, 4), 1.22: F[R], 1.3: F[R]},
        "foot_rot.R": {0: (0, 0, -16), .4: (0, 14, -18), .85: (0, 20, -18), 1.22: (0, 0, -16)},
    }, {0: HIGH, .18: (G(16, -7, 72), aim((-.30, -.48, .82), (.8, -.5, 0))), .55: (G(17, -6, 65), aim((.18, -.60, .78), (.8, -.3, 0))), 1.3: HIGH},
        activity="ACT_BIG_FLINCH", fade_in=.08)

    # --- alert: plants his feet and shows the axe
    swingclip("alert", 1.9, {
        "spine": {0: (0, 12, 0), .5: (0, 0, 0), .8: (0, -10, 0), 1.3: (0, -10, 0), 1.9: (0, 12, 0)},
        "head": {0: (0, -10, 0), .5: (6, 2, 0), .85: (-6, -18, 0), 1.0: (4, -20, 4), 1.15: (-4, -20, -4), 1.35: (0, -16, 0), 1.9: (0, -10, 0)},
        "pelvis": {0: (-1, 0, -2.5), .5: (-1, 0, -4), .85: (0, 0, -1.2), 1.4: (0, 0, -1.4), 1.9: (-1, 0, -2.5)},
        "clav.L": {0: (0, 16), .85: (10, 18), 1.4: (10, 18), 1.9: (0, 16)}, "clav.R": {0: (0, 12), .85: (10, 16), 1.4: (10, 16), 1.9: (0, 12)},
    }, {0: HIGH, .5: (G(18, -7, 66), aim((.25, -.66, .62), (.85, .1, .2))), .85: (G(18, -7, 72), aim((.1, -.75, .62), (.9, .1, .1))),
        1.4: (G(18, -7, 72), aim((.1, -.72, .65), (.9, .1, .1))), 1.9: HIGH}, activity="ACT_THREAT_DISPLAY", events=[(.6, 5, "")])

    # --- deaths (ragdolls off). The game takes the axe out of his hands first.
    hands0 = {L: (13, -26, 4), R: (13, 24, -2)}
    dead = dict(BASE, hands=hands0, elbow={L: (-.4, 1, -.6), R: (-.4, -1, -.6)})

    def die(name, dur, keys, **kw):
        fn = keyed(H, dead, keys)

        def full(t):
            q = fn(t)
            drape(q)
            return q
        a.clips.append(rg.sample(r, name, dur, full, **kw))
    die("die_forward", 2.1, {
        "pelvis": {0: (-1, 0, -2.5), .3: (-3, 0, -5), .7: (2, 0, -22), .92: (3, 0, -22.5), 1.15: (12, 0, -24), 1.42: (26, 0, -34), 1.54: (26, 0, -33.4), 1.66: (26, 0, -34), 2.1: (26, 0, -34)},
        "hips": {0: (0, 3, 0), .3: (0, -6, 0), .7: (0, 4, 0), .95: (0, 12, 0), 1.42: (0, 84, 0), 2.1: (0, 86, 0)},
        "spine": {0: (0, 12, 0), .3: (4, -12, 6), .75: (0, 26, 0), 1.0: (0, 20, 0), 1.42: (0, -4, 0), 2.1: (0, -2, 0)},
        "head": {0: (0, -10, 0), .3: (0, -24, 0), .78: (0, 24, 0), 1.1: (0, -10, 0), 1.46: (4, -8, 36), 2.1: (4, -4, 46)},
        "hands.L": {0: hands0[L], .4: (10, -24, -10), .85: (10, -20, -14), 1.3: (6, -8, 8), 1.46: (3, -8, 16), 2.1: (3, -8, 16)},
        "hands.R": {0: hands0[R], .4: (10, 22, -10), .85: (10, 18, -14), 1.3: (2, 12, -14), 1.46: (1, 13, -16), 2.1: (1, 13, -16)},
        "feet.L": {0: F[L], .4: (0, 0, 0), .72: (-17, 0, 2), .95: (-17, 0, 2), 1.42: (-18, 1, 1), 2.1: (-18, 1, 1)},
        "feet.R": {0: F[R], .4: (-6, 0, 0), .72: (-20, 0, 2), .95: (-20, 0, 2), 1.42: (-20, -3, 1), 2.1: (-20, -3, 1)},
        "foot_rot.L": {0: (0, 0, 6), .4: (0, 20, 6), .72: (0, 80, 0), 2.1: (0, 82, 12)},
        "foot_rot.R": {0: (0, 0, -16), .4: (0, 20, -10), .72: (0, 80, 0), 2.1: (0, 82, -16)},
        "knee.L": {0: (1, .12, 0), .72: (1, .1, -.5), 1.4: (.3, .1, -1), 2.1: (.3, .1, -1)},
        "knee.R": {0: (1, -.12, 0), .72: (1, -.1, -.5), 1.4: (.3, -.1, -1), 2.1: (.3, -.1, -1)},
    }, activity="ACT_DIEFORWARD", events=[(.72, 6, ""), (1.42, 6, "")], fade_in=.1)
    die("die_backward", 1.8, {
        "pelvis": {0: (-1, 0, -2.5), .25: (-7, 0, -5), .55: (-16, 0, -15), .9: (-24, 0, -35), 1.02: (-24, 0, -34), 1.16: (-24, 0, -35), 1.8: (-24, 0, -35)},
        "hips": {0: (0, 3, 0), .25: (0, -12, 0), .55: (0, -44, 0), .9: (0, -87, 0), 1.8: (0, -88, 0)},
        "spine": {0: (0, 12, 0), .2: (6, -18, 10), .55: (0, 22, 0), .93: (0, 4, 0), 1.06: (0, 8, 0), 1.24: (0, 0, 0), 1.8: (0, 0, 0)},
        "head": {0: (0, -10, 0), .15: (0, -30, 0), .55: (0, 26, 0), .95: (0, -4, 0), 1.06: (0, 6, 10), 1.35: (0, 0, 26), 1.8: (0, 0, 30)},
        "hands.L": {0: hands0[L], .25: (20, -10, 8), .55: (18, -2, 14), .95: (0, -4, -14), 1.8: (-2, -5, -15)},
        "hands.R": {0: hands0[R], .25: (20, 10, 6), .55: (18, 2, 14), .95: (0, 0, 8), 1.8: (-2, 0, 7)},
        "elbow.L": {0: (-.4, 1, -.6), .6: (-1, .7, -.4), 1.8: (-.6, .5, -.6)}, "elbow.R": {0: (-.4, -1, -.6), .6: (-1, -.7, -.4), 1.8: (-.6, -.5, .2)},
        "feet.L": {0: F[L], .55: (6, 0, 0), .9: (12, 1, 9), 1.1: (15, 2, 1), 1.8: (15, 2, 1)},
        "feet.R": {0: F[R], .12: F[R], .28: (-12, 0, 4), .4: (-17, 0, 0), .65: (-13, 0, 0), .92: (2, 0, 9), 1.15: (6, -2, 0), 1.8: (6, -2, 0)},
        "foot_rot.L": {0: (0, 0, 6), .55: (0, -20, 8), .9: (0, -80, 10), 1.8: (0, -74, 22)},
        "foot_rot.R": {0: (0, 0, -16), .55: (0, -10, -10), .9: (0, -70, -10), 1.8: (0, -46, -22)},
        "knee.L": {0: (1, .12, 0), .85: (.4, .2, 1), 1.8: (.2, .3, 1)}, "knee.R": {0: (1, -.12, 0), .85: (.4, -.2, 1), 1.8: (.2, -.3, 1)},
    }, activity="ACT_DIEBACKWARD", events=[(.9, 6, "")], fade_in=.1)
    return a


def finish(a):
    import gore
    r = a.rig
    axe = a.mesh.pick(a.axe_tris)
    a.mesh = a.mesh.pick(~a.axe_tris)
    def along(j, k, f):
        A, B = r.head(j), r.head(k)
        return A + (B - A) * f, B - A
    specs = [("dm_head", ["Bip01 Neck"], "Bip01 Spine2", np.array([.6, .5, 59.2]) * S, (0.12, 0, 1))]
    for s, n in ((L, "left"), (R, "right")):
        specs.append((f"dm_{n}_arm", [f"Bip01 {s} Arm1"], f"Bip01 {s} Arm", *along(f"Bip01 {s} Arm1", f"Bip01 {s} Arm2", .30)))
    for s, n in ((L, "left"), (R, "right")):
        specs.append((f"dm_{n}_leg", [f"Bip01 {s} Leg"], "Bip01 Pelvis", *along(f"Bip01 {s} Leg", f"Bip01 {s} Leg1", .34)))
    gore.cut(a, specs)
    a.groups["axe"] = [("held", axe), ("blank", None)]
    a.weapon = axe                      # also exported as a loose prop
    a.weapon_origin = AXE + np.array([20, 0, 0]) * S
    a.eye = (5, 0, 74)
    a.hull = ((-18, -18, 0), (18, 18, 82))
    a.springs = [dict(joint="apron_L1", stiffness=45, damping=6, gravity=60, limit=22, length=18),
                 dict(joint="apron_R1", stiffness=45, damping=6, gravity=60, limit=22, length=18)]
    a.controllers = [dict(name="head_yaw", joint="Bip01 Head", axis=[0, 0, 1], start=-50, end=50),
                     dict(name="head_pitch", joint="Bip01 Head", axis=[0, 1, 0], start=-30, end=30)]
    a.masks = {"upper": ["Bip01 Spine"]}
    a.attachments = [("axe_head", "axe", (38 * S, 0, 0)), ("axe_blade", "axe", (38 * S, -18 * S, 0)), ("mouth", "Bip01 Head", (3, 0, 6))]
