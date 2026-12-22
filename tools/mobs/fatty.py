"""Fatty: slow, heavy, tired. Fists only."""
import numpy as np

import meshops as mo
import rig as rg
from asset import Asset, canonical, chain_assign, one_hot, fit_hitbox
from humanoid import Humanoid, Gait, SIDE, L, R

S = 1.1


def hand_points(side):
    """knuckles, middle joints, fingertips, thumb root and thumb tip in the space of a hand joint. The two hands
    mirror each other, but the right one was modelled a little further out from its wrist."""
    p = np.array([(2.3, 0, 1.2), (5.0, 0, .8), (7.9, 0, .4), (-1.2, -2.3, -1.2), (2.4, -4.8, -3.2)])
    return p * (1, side, 1) + (0 if side > 0 else 1.2, 0, 0)



def build():
    a = Asset("fatty", S)
    src, v = canonical("Fatty.mdl", "-y")
    keep = src.tex == 0          # texture 1 is the text stuck under his foot
    v, uv = v[keep] * S, src.uv[keep]
    v[..., 2] -= v[..., 2].min()
    v, uv, _ = mo.subdivide(v, uv, np.where(keep)[0])
    a.textures = [("fatty", src.textures[0])]

    r = a.rig
    P = lambda x, y, z: np.array([x, y, z]) * S
    r.add("Bip01 Pelvis", None, P(0, 0, 36), basis=np.eye(3))
    r.add("Bip01 Spine", "Bip01 Pelvis", P(-.5, 0, 41), P(-1, 0, 48), up=rg.EX)
    r.add("Bip01 Spine1", "Bip01 Spine", P(-1, 0, 48), P(-1.2, 0, 55), up=rg.EX)
    r.add("Bip01 Spine2", "Bip01 Spine1", P(-1.2, 0, 55), P(-.8, 0, 65), up=rg.EX)
    r.add("Bip01 Neck", "Bip01 Spine2", P(-.8, 0, 65), P(-.5, 0, 69), up=rg.EX)
    r.add("Bip01 Head", "Bip01 Neck", P(-.5, 0, 69), P(-.5, 0, 77), up=rg.EX)
    r.add("belly", "Bip01 Spine", P(1.5, 0, 45), P(10, 0, 43))
    for s, y in ((L, 1), (R, -1)):
        r.add(f"Bip01 {s} Arm", "Bip01 Spine2", P(-.8, 4.5 * y, 61), P(-.8, 12.5 * y, 57.8))
        r.add(f"Bip01 {s} Arm1", f"Bip01 {s} Arm", P(-.8, 12.5 * y, 57.8), P(2.4, 22.5 * y, 51.8))
        r.add(f"Bip01 {s} Arm2", f"Bip01 {s} Arm1", P(2.4, 22.5 * y, 51.8), P(7, 30.2 * y, 44.6))
        r.add(f"Bip01 {s} Hand", f"Bip01 {s} Arm2", P(7, 30.2 * y, 44.6), P(8, 33 * y, 38.5))
        r.add(f"Bip01 {s} Leg", "Bip01 Pelvis", P(.3, 6, 34) * (1, y, 1), P(.6, 7.7, 20) * (1, y, 1))
        r.add(f"Bip01 {s} Leg1", f"Bip01 {s} Leg", P(.6, 7.7, 20) * (1, y, 1), P(-2.2, 9.7, 5.5) * (1, y, 1))
        r.add(f"Bip01 {s} Foot", f"Bip01 {s} Leg1", P(-2.2, 9.7, 5.5) * (1, y, 1), P(5, 10.7, 1.5) * (1, y, 1))

    a.human = Humanoid(r)
    for s, y in ((L, 1), (R, -1)):
        a.human.add_fingers(s, *hand_points(y))

    pts, idx = mo.weld(v)
    u = pts / S
    # sleeves and hands have their own areas in the texture, so their seam is the exact border of the arm
    mu, mv = uv.mean(1).T
    sleeve = (mu > .655) & (mv > .375) & (mv < .63)
    hand = (np.abs(v[..., 1]).min(1) / S > 20)
    arm_pt = np.zeros(len(pts), bool)
    arm_pt[idx[sleeve | hand]] = True
    arm_pt &= np.abs(u[:, 1]) > 9.0
    coat_pt = np.zeros(len(pts), bool)
    coat_pt[idx[~(sleeve | hand)]] = True
    name = np.empty(len(pts), object)
    torso = ["Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2", "Bip01 Neck", "Bip01 Head"]
    name[:] = chain_assign(r, pts, torso)
    for s, y in ((L, 1), (R, -1)):
        m = arm_pt & (u[:, 1] * y > 0)
        name[m] = chain_assign(r, pts[m], [f"Bip01 {s} {j}" for j in ("Arm1", "Arm2", "Hand")])
        m = ~arm_pt & (u[:, 1] * y > 7) & (u[:, 2] > 56) & (u[:, 2] < 65)
        name[m] = f"Bip01 {s} Arm"
        m = (u[:, 2] < 33 + 0 * u[:, 1]) & (u[:, 1] * y > 0)
        name[m] = chain_assign(r, pts[m], [f"Bip01 {s} {j}" for j in ("Leg", "Leg1", "Foot")])
    w = one_hot(r, name)
    # belly: soft bulge at the front of the coat
    g = np.exp(-(((u[:, 1]) / 8.5) ** 2 + ((u[:, 2] - 44.5) / 8) ** 2)) * np.clip((u[:, 0] - 1) / 6, 0, 1)
    g[arm_pt] = 0
    w = mo.smooth_weights(w, idx, 5)
    # The side of the coat hangs from the shoulders and must not follow the arm: it would be dragged out
    # through the sleeve. Below the armpit nothing of it moves with the arm.
    hold = one_hot(r, chain_assign(r, pts, ["Bip01 Pelvis", "Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2"]))
    hold = mo.smooth_weights(hold, idx, 5)
    for s in (L, R):
        ids = [r.index(f"Bip01 {s} {j}") for j in ("Arm", "Arm1", "Arm2", "Hand")]
        free = np.clip((u[:, 2] - 50) / 9, 0, 1) * np.where(arm_pt, .8, .55)     # what the coat lets go
        free = np.where(coat_pt, free, 1.0)
        gone = w[:, ids].sum(1) * (1 - free)
        w[:, ids] *= free[:, None]
        w += hold * gone[:, None]
    # the turned-up collar ends are loose pieces, stiff on the chest
    isl = mo.islands(idx, len(pts))
    small = np.bincount(isl)[isl] < 200
    w[small] = one_hot(r, ["Bip01 Spine2"])
    b = r.index("belly")
    w *= (1 - .85 * g)[:, None]
    w[:, b] += .85 * g
    for s, y in ((L, 1), (R, -1)):
        w = a.human.finger_weights(s, w, pts, *hand_points(y))
    a.mesh = mo.Mesh(v, uv, np.zeros(len(v), int), mo.limit_weights(w)[idx])

    fit_hitbox(a, "Bip01 Head", 1, ["Bip01 Head", "Bip01 Neck"])
    fit_hitbox(a, "Bip01 Spine2", 2, ["Bip01 Spine2", "Bip01 L Arm", "Bip01 R Arm"])
    fit_hitbox(a, "Bip01 Spine", 3, ["Bip01 Spine", "Bip01 Spine1", "belly"])
    fit_hitbox(a, "Bip01 Pelvis", 3, ["Bip01 Pelvis"])
    for s, ga, gl in ((L, 4, 6), (R, 5, 7)):
        for j, grp in (("Arm1", ga), ("Arm2", ga), ("Hand", ga), ("Leg", gl), ("Leg1", gl), ("Foot", gl)):
            fit_hitbox(a, f"Bip01 {s} {j}", grp, [f"Bip01 {s} {j}"] + ([f"Bip01 {s} Finger{k}" for k in ("0", "01", "1")] if j == "Hand" else []))
    return a


# ---------------------------------------------------------------------------------------------- animation

REST = dict(pelvis=(-1, 0, -2.2), hips=(0, 4, 0), spine=(0, 14, 0), neck=(0, 8, 0), head=(0, -12, 0),
            hands={L: (3, -11.5, -9.5), R: (3, 11.5, -9.5)}, elbow={L: (-1, .7, 0), R: (-1, -.7, 0)},
            feet={L: (1.5, 0, 0), R: (-1.5, 0, 0)}, foot_rot={L: (0, 0, 8), R: (0, 0, -10)}, grip={L: .22, R: .28})


def animate(a):
    from humanoid import keyed, add
    H, r = a.human, a.rig
    sin = lambda t, T, ph=0.0: np.sin(2 * np.pi * (t / T + ph))
    clip = lambda name, dur, fn, **kw: a.clips.append(rg.sample(r, name, dur, fn, **kw))

    def breathe(t, p, T, k=1.0):
        """laboured breathing: shoulders and chest heave, belly follows"""
        b = sin(t, T)
        add(p, "spine", (0, -2.2 * k * b, 0))
        add(p, "head", (0, 1.6 * k * b, 0))
        add(p, "hands.L", (0, 0, 1.0 * k * b)); add(p, "hands.R", (0, 0, 1.0 * k * b))
        p["clav"] = {s: np.asarray(p.get("clav", {}).get(s, (0, 0)), float) + (4 * k * b, 0) for s in (L, R)}
        add(p, "extra", 0) if False else p.setdefault("extra", {}).update(belly=(0, 5 * k * sin(t, T, -.12), 0))

    # --- idle: swaying on tired legs
    T = 4.0

    def idle(t, p):
        s = sin(t, T)
        add(p, "pelvis", (0, 1.8 * s, -.4 * abs(s)))
        add(p, "hips", (-1.5 * s, 0, 1.5 * s)); add(p, "spine", (2.5 * s, 0, -2 * s))
        add(p, "head", (3 * sin(t, T, -.1), 0, 3 * sin(t, T, .2)))
        breathe(t, p, T / 2)
    clip("idle", T, keyed(H, REST, {}, idle), loop=True, activity="ACT_IDLE", weight=4)

    def idle2(t, p):
        breathe(t, p, 2.5, 1.2)
    clip("idle_slump", 7.5, keyed(H, REST, {
        "spine": {0: (0, 14, 0), 1.6: (4, 26, 4), 3.4: (4, 27, 6), 4.6: (-3, 6, -6), 6.0: (-2, 9, -4), 7.5: (0, 14, 0)},
        "head": {0: (0, -12, 0), 1.6: (8, 10, 6), 3.3: (9, 12, 8), 4.4: (-10, -26, -24), 5.9: (-6, -20, -18), 7.5: (0, -12, 0)},
        "pelvis": {0: (-1, 0, -2.2), 1.6: (-2, 1.6, -4.2), 3.4: (-2, 1.8, -4.4), 4.7: (-1, -1.6, -1.8), 7.5: (-1, 0, -2.2)},
        "hands.L": {0: (3, -11.5, -9.5), 1.6: (8, -11, -10), 3.4: (8, -11, -10), 7.5: (3, -11.5, -9.5)},
        # drags a hand over his open belly
        "hands.R": {0: (3, 11.5, -9.5), 1.5: (7, 14, -6), 2.4: (9.5, 21, -3), 3.2: (9.5, 24, -7), 3.9: (7, 15, -8), 7.5: (3, 11.5, -9.5)},
        "elbow.R": {0: (-1, -.7, 0), 1.6: (-.4, -1, -.2), 3.4: (-.4, -1, -.2), 7.5: (-1, -.7, 0)},
    }, idle2), loop=True, activity="ACT_IDLE", weight=1)

    # --- walk: rolls his weight from leg to leg, arms hang and lag behind
    T, v = 1.25, 34.0
    G = Gait(T, v, stance=.63, lift=3.0, centre=1.5, width=-1.0, heel=9, toe=24)

    def walk(t, p):
        fl, rl = G.foot(t, 0, L); fr, rr = G.foot(t, .5, R)
        p["feet"], p["foot_rot"] = {L: fl, R: fr}, {L: (0, rl[1], 6), R: (0, rr[1], -8)}
        s = sin(t, T, -.06)                       # +1 while the left leg carries him
        s2 = sin(t, T / 2, -.20)                  # drops onto each step
        c = np.cos(2 * np.pi * t / T)             # left leg in front
        add(p, "pelvis", (0, 3.4 * s, -1.6 + 1.1 * s2))
        add(p, "hips", (4.5 * s, 2 + 1.0 * s2, -7 * c))
        add(p, "spine", (-9.0 * s, 4 - 1.5 * s2, 13 * c))
        add(p, "neck", (2 * sin(t, T, -.16), 2.5 * sin(t, T / 2, -.30), -4 * c))
        add(p, "head", (4 * sin(t, T, -.20), 2.5 * sin(t, T / 2, -.36), -2 * c))
        lag = np.cos(2 * np.pi * (t / T - .07))
        for sd, k in ((L, -1), (R, 1)):
            add(p, f"hands.{sd}", (2 + 7.5 * k * lag, 0, 1 + 1.2 * k * lag))
        p["clav"] = {L: (3 * s, -3 * c), R: (-3 * s, 3 * c)}
        p["extra"] = {"belly": (5 * sin(t, T, -.18), 6 * sin(t, T / 2, -.42), 0)}
    H.foot_len = 7
    clip("walk", T, keyed(H, REST, {}, walk), loop=True, activity="ACT_WALK", speed=v,
         events=[(0.02, 2010, ""), (T / 2 + .02, 2010, "")], fade_in=.3)

    # --- turning on the spot: two shuffling steps
    for name, act, d in (("turn_left", "ACT_TURN_LEFT", 1), ("turn_right", "ACT_TURN_RIGHT", -1)):
        lead, trail = (L, R) if d > 0 else (R, L)
        b = {s: np.array(REST["feet"][s], float) for s in (L, R)}
        up = lambda s, z: b[s] + (0, 0, z)
        clip(name, 1.0, keyed(H, REST, {
            f"feet.{lead}": {0: b[lead], .22: up(lead, 3), .42: b[lead], 1.0: b[lead]},
            f"feet.{trail}": {0: b[trail], .5: b[trail], .72: up(trail, 3), .92: b[trail], 1.0: b[trail]},
            "pelvis": {0: (-1, 0, -2.2), .22: (-1, -3 * d, -3), .5: (-1, 0, -2.8), .72: (-1, 3 * d, -3), 1: (-1, 0, -2.2)},
            "spine": {0: (0, 14, 0), .3: (3 * d, 15, 16 * d), .7: (-3 * d, 16, 8 * d), 1: (0, 14, 0)},
            "head": {0: (0, -12, 0), .25: (0, -12, 18 * d), .7: (0, -12, 8 * d), 1: (0, -12, 0)},
        }, lambda t, p: breathe(t, p, 1.0)), activity=act)

    # --- attacks. He throws his whole weight in and needs a moment to get it back.
    def swing(name, s, weight):
        o = R if s == L else L
        k = 1 if s == R else -1                    # +1: right hand, body unwinds to the left
        y = lambda v3: (v3[0], v3[1] * k, v3[2])
        clip(name, 1.7, keyed(H, REST, {
            "pelvis": {0: (-1, 0, -2.2), .5: (-4, -3 * k, -4.5), .72: (6, 2.5 * k, -5), .95: (7, 3 * k, -6), 1.7: (-1, 0, -2.2)},
            "hips": {0: (0, 4, 0), .5: (0, 0, -16 * k), .72: (0, 8, 14 * k), .95: (0, 9, 18 * k), 1.7: (0, 4, 0)},
            "spine": {0: (0, 14, 0), .3: (3 * k, 8, -22 * k), .52: (6 * k, 4, -38 * k), .74: (-6 * k, 24, 40 * k), .95: (-8 * k, 32, 48 * k), 1.7: (0, 14, 0)},
            "head": {0: (0, -12, 0), .5: (0, -8, 34 * k), .74: (0, -18, -30 * k), 1.0: (4 * k, -14, -34 * k), 1.7: (0, -12, 0)},
            f"feet.{s}": {0: REST["feet"][s], .4: REST["feet"][s], .58: (6, 0, 3), .74: (13, -1.5 * k, 0), 1.1: (13, -1.5 * k, 0), 1.4: (4, 0, 3), 1.6: REST["feet"][s], 1.7: REST["feet"][s]},
            f"feet.{o}": {0: REST["feet"][o], 1.7: REST["feet"][o]},
            f"foot_rot.{o}": {0: REST["foot_rot"][o], .5: REST["foot_rot"][o], .8: (0, 14, 6 * k), 1.2: (0, 12, 6 * k), 1.6: REST["foot_rot"][o]},
            # arm goes out and back, then a long flat arc across the front
            f"hands.{s}": {0: y((3, 11.5, -9.5)), .28: y((-8, 0, 6)), .52: y((-16, -1, 17)), .64: y((12, 0, 15)), .74: y((22, 18, 9)), .92: y((14, 38, -2)), 1.15: y((9, 32, -9)), 1.7: y((3, 11.5, -9.5))},
            f"elbow.{s}": {0: y((-1, -.7, 0)), .5: y((-.6, -1, .1)), .74: y((-.5, -1, .3)), 1.0: y((-.2, -1, .2)), 1.7: y((-1, -.7, 0))},
            f"hands.{o}": {0: y((3, -11.5, -9.5)), .5: y((12, -13, -2)), .74: y((-6, -9, -5)), 1.0: y((-8, -9, -5)), 1.7: y((3, -11.5, -9.5))},
            f"grip.{s}": {0: .25, .35: 1, 1.1: 1, 1.5: .25, 1.7: .25},
            f"clav.{s}": {0: (0, 0), .5: (12, -14), .74: (8, 16), 1.0: (2, 16), 1.7: (0, 0)},
            "extra.belly": {0: (0, 0, 0), .5: (0, -3, 10 * k), .8: (0, 8, -14 * k), 1.0: (0, -4, 6 * k), 1.3: (0, 3, -3 * k), 1.7: (0, 0, 0)},
        }), activity="ACT_MELEE_ATTACK1", weight=weight,
            events=[(.45, 3, ""), (.72, 1 if s == R else 2, "")], fade_in=.18, fade_out=.3)
    swing("attack_right", R, 3)
    swing("attack_left", L, 2)

    ov = {L: (-2, -20, 38), R: (-2, 20, 38)}
    dn = {L: (24, -23, -10), R: (24, 23, -10)}
    clip("attack_slam", 2.2, keyed(H, REST, {
        "pelvis": {0: (-1, 0, -2.2), .55: (-4, 0, -4.5), .85: (-5, 0, -.8), 1.04: (5, 0, -7), 1.2: (5, 0, -9.5), 1.6: (3, 0, -7), 2.2: (-1, 0, -2.2)},
        "hips": {0: (0, 4, 0), .85: (0, -8, 0), 1.06: (0, 16, 0), 1.25: (0, 20, 0), 2.2: (0, 4, 0)},
        "spine": {0: (0, 14, 0), .5: (0, 20, 0), .9: (0, -22, 0), 1.06: (0, 34, 0), 1.22: (0, 46, 0), 1.6: (0, 40, 0), 2.2: (0, 14, 0)},
        "head": {0: (0, -12, 0), .9: (0, 14, 0), 1.06: (0, -26, 0), 1.3: (0, -30, 0), 2.2: (0, -12, 0)},
        "hands.L": {0: REST["hands"][L], .5: (12, -21, 4), .88: ov[L], .97: (14, -21, 30), 1.06: dn[L], 1.22: (17, -21, -19), 1.6: (14, -19, -16), 2.2: REST["hands"][L]},
        "hands.R": {0: REST["hands"][R], .5: (12, 21, 4), .88: ov[R], .97: (14, 21, 30), 1.06: dn[R], 1.22: (17, 21, -19), 1.6: (14, 19, -16), 2.2: REST["hands"][R]},
        "elbow.L": {0: (-1, .7, 0), .5: (-.3, 1, -.3), .9: (-.1, 1, .4), 1.06: (-.3, 1, .1), 2.2: (-1, .7, 0)},
        "elbow.R": {0: (-1, -.7, 0), .5: (-.3, -1, -.3), .9: (-.1, -1, .4), 1.06: (-.3, -1, .1), 2.2: (-1, -.7, 0)},
        "grip.L": {0: .22, .5: 1, 1.5: 1, 2.0: .22, 2.2: .22}, "grip.R": {0: .28, .5: 1, 1.5: 1, 2.0: .28, 2.2: .28},
        "clav.L": {0: (0, 0), .88: (26, 0), 1.1: (2, 14), 2.2: (0, 0)},
        "clav.R": {0: (0, 0), .88: (26, 0), 1.1: (2, 14), 2.2: (0, 0)},
        "feet.L": {0: (1.5, 0, 0), .7: (1.5, 0, 0), .9: (6, 1, 3), 1.04: (10, 1, 0), 1.7: (10, 1, 0), 1.9: (5, 0, 2.5), 2.1: (1.5, 0, 0)},
        "extra.belly": {0: (0, 0, 0), .9: (0, -8, 0), 1.12: (0, 14, 0), 1.3: (0, -6, 0), 1.5: (0, 4, 0), 2.2: (0, 0, 0)},
    }), activity="ACT_MELEE_ATTACK2", events=[(.75, 3, ""), (1.05, 4, "")], fade_in=.2, fade_out=.35)

    # --- the charge: rears up and screams, drops his head, thunders off
    LOWERED = dict(REST, pelvis=(4, 0, -5.5), hips=(0, 12, 0), spine=(0, 34, 0), neck=(0, -8, 0), head=(0, -30, 0),
                   hands={L: (3, -15.5, 6), R: (3, 15.5, 6)}, elbow={L: (-1, .75, -.25), R: (-1, -.75, -.25)}, grip={L: 1, R: 1})
    low = lambda k: LOWERED[k]
    clip("charge_windup", 1.5, keyed(H, REST, {
        "pelvis": {0: (-1, 0, -2.2), .25: (-3, 0, -4), .5: (-3, 0, -.6), .9: (-4, -3, -1.2), 1.12: (-2, 1, -4.5), 1.5: low("pelvis")},
        "hips": {0: (0, 4, 0), .5: (0, -6, 0), .95: (0, -4, 4), 1.5: low("hips")},
        "spine": {0: (0, 14, 0), .22: (0, 28, 0), .5: (0, -20, 0), .9: (3, -24, -6), 1.12: (0, 16, 0), 1.3: (0, 38, 0), 1.5: low("spine")},
        "neck": {0: (0, 8, 0), .5: (0, -6, 0), 1.5: low("neck")},
        "head": {0: (0, -12, 0), .22: (0, 4, 0), .5: (0, -24, 0), .62: (6, -26, 8), .74: (-6, -26, -8), .86: (5, -26, 6), 1.0: (0, -24, 0), 1.5: low("head")},
        "hands.L": {0: REST["hands"][L], .22: (10, -14, -4), .52: (-10, -1, 13), .9: (-12, 1, 15), 1.15: (6, -8, 8), 1.5: low("hands")[L]},
        "hands.R": {0: REST["hands"][R], .22: (10, 14, -4), .52: (-10, 1, 13), .9: (-12, -1, 15), 1.15: (6, 8, 8), 1.5: low("hands")[R]},
        "elbow.L": {0: (-1, .7, 0), .5: (-.6, .5, -.7), .95: (-.6, .5, -.7), 1.5: low("elbow")[L]},
        "elbow.R": {0: (-1, -.7, 0), .5: (-.6, -.5, -.7), .95: (-.6, -.5, -.7), 1.5: low("elbow")[R]},
        "clav.L": {0: (0, 0), .5: (14, -12), .95: (14, -14), 1.5: (4, 4)},
        "clav.R": {0: (0, 0), .5: (14, -12), .95: (14, -14), 1.5: (4, 4)},
        # claws spread for the scream, then fists
        "grip.L": {0: .22, .3: .05, .95: .1, 1.15: 1, 1.5: 1}, "grip.R": {0: .28, .3: .05, .95: .1, 1.15: 1, 1.5: 1},
        # one stamp before he goes
        "feet.R": {0: (-1.5, 0, 0), .7: (-1.5, 0, 0), .92: (2, 0, 9), 1.08: (-6, 0, 0), 1.5: (-6, 0, 0)},
        "foot_rot.R": {0: (0, 0, -10), .7: (0, 0, -10), .9: (0, 16, -10), 1.08: (0, 0, -8), 1.5: (0, 0, -8)},
        "extra.belly": {0: (0, 0, 0), .5: (0, -10, 0), .62: (0, -4, 0), .74: (0, -10, 0), 1.1: (0, 12, 0), 1.25: (0, -6, 0), 1.5: (0, 0, 0)},
    }), activity="ACT_RANGE_ATTACK1", events=[(.4, 8, ""), (1.08, 2010, "")], fade_in=.2)

    T, v = .46, 285.0
    G = Gait(T, v, stance=.27, lift=8.0, centre=1.0, width=-1.5, heel=10, toe=38)

    def charge(t, p):
        fl, rl = G.foot(t, 0, L); fr, rr = G.foot(t, .5, R)
        p["feet"], p["foot_rot"] = {L: fl, R: fr}, {L: (0, rl[1], 4), R: (0, rr[1], -5)}
        s = sin(t, T, .115)                       # +1 on the left leg
        s2 = sin(t, T / 2, .02)                   # down on each landing, up in the air between
        c = np.cos(2 * np.pi * (t / T - .13))     # left leg in front
        add(p, "pelvis", (0, 2.2 * s, -1.2 - 1.9 * s2))
        add(p, "hips", (4 * s, 2 * s2, -12 * c))
        add(p, "spine", (-8 * s, 4 * s2, 24 * c))
        add(p, "head", (3 * s, -4 * s2, -10 * c))
        for sd, k in ((L, -1), (R, 1)):
            f = k * c                             # +1: fist in front of the chest, -1: elbow behind him
            y = SIDE[sd]
            add(p, f"hands.{sd}", (2 + 9.5 * f, y * (-1.5 - 3 * f), 3 + 6.5 * f))
            add(p, f"elbow.{sd}", (0, y * -.15 * f, -.35 * f))
        p["clav"] = {L: (5 - 3 * s2, 4 - 9 * c), R: (5 - 3 * s2, 4 + 9 * c)}
        p["extra"] = {"belly": (6 * sin(t, T, -.1), 10 * sin(t, T / 2, -.3), 0)}
    clip("charge", T, keyed(H, LOWERED, {}, charge), loop=True, activity="ACT_SPECIAL_ATTACK1", speed=v,
         events=[(.02, 2010, ""), (T / 2 + .02, 2010, "")], fade_in=.16)

    # missed or rammed through: digs his heels in, nearly topples, catches his breath
    clip("charge_stop", 1.7, keyed(H, REST, {
        "pelvis": {0: low("pelvis"), .16: (-5, 0, -8), .45: (-3, 0, -7), .7: (4, 0, -5), 1.0: (2, 0, -4.4), 1.7: (-1, 0, -2.2)},
        "hips": {0: low("hips"), .16: (0, -16, 0), .45: (0, -8, 0), .7: (0, 10, 0), 1.7: (0, 4, 0)},
        "spine": {0: low("spine"), .18: (0, -4, 0), .45: (0, 8, 4), .72: (0, 38, 0), 1.05: (0, 34, 0), 1.7: (0, 14, 0)},
        "head": {0: low("head"), .2: (0, 4, 0), .7: (0, -16, 0), 1.05: (0, 8, 0), 1.7: (0, -12, 0)},
        "hands.L": {0: low("hands")[L], .2: (14, -4, 10), .45: (12, -2, 8), .75: (16, -14, -2), 1.1: (12, -14, -8), 1.7: REST["hands"][L]},
        "hands.R": {0: low("hands")[R], .2: (14, 4, 12), .45: (12, 2, 6), .75: (16, 14, -2), 1.1: (12, 14, -8), 1.7: REST["hands"][R]},
        "grip.L": {0: 1, .15: 0, .6: 0, 1.2: .22, 1.7: .22}, "grip.R": {0: 1, .15: 0, .6: 0, 1.2: .28, 1.7: .28},
        "elbow.L": {0: low("elbow")[L], .3: (-.4, 1, -.4), 1.7: REST["elbow"][L]},
        "elbow.R": {0: low("elbow")[R], .3: (-.4, -1, -.4), 1.7: REST["elbow"][R]},
        "feet.L": {0: (4, 0, 2), .1: (15, 1, 0), .6: (15, 1, 0), .8: (9, 1, 3), .95: (1.5, 0, 0), 1.7: (1.5, 0, 0)},
        "feet.R": {0: (-6, 0, 3), .14: (6, -1, 0), .5: (6, -1, 0), .66: (10, -1, 3), .8: (12, -1, 0), 1.15: (12, -1, 0), 1.35: (4, 0, 3), 1.5: (-1.5, 0, 0)},
        "foot_rot.L": {0: (0, 0, 6), .12: (0, -18, 8), .5: (0, -4, 8), .7: (0, 0, 8), 1.7: (0, 0, 8)},
        "foot_rot.R": {0: (0, 20, -8), .16: (0, -14, -10), .5: (0, 0, -10), 1.7: (0, 0, -10)},
        "extra.belly": {0: (0, 0, 0), .16: (0, 18, 0), .34: (0, -10, 0), .52: (0, 8, 0), .75: (0, -6, 0), 1.0: (0, 3, 0), 1.7: (0, 0, 0)},
    }, lambda t, p: breathe(t, p, .85, 1.3 * min(t / .8, 1))), activity="ACT_LAND", events=[(.1, 2010, ""), (.8, 2010, "")], fade_in=.08)

    # a wall: bounces off, reels, holds his head
    clip("charge_crash", 3.2, keyed(H, REST, {
        "pelvis": {0: (8, 0, -5), .08: (9, 0, -7), .3: (-7, 0, -5), .55: (-13, 3, -9), 1.0: (-12, -3, -8), 1.6: (-9, 3, -6), 2.2: (-5, -2, -4.5), 3.2: (-1, 0, -2.2)},
        "hips": {0: (0, 8, 0), .3: (0, -16, 0), .6: (4, -8, 6), 1.1: (-5, 6, -6), 1.7: (4, 4, 5), 2.3: (-2, 4, -2), 3.2: (0, 4, 0)},
        "spine": {0: (0, 26, 8), .07: (0, 6, 12), .3: (0, -24, -6), .65: (8, 10, 10), 1.1: (-10, 30, -10), 1.7: (9, 28, 8), 2.3: (-4, 22, -4), 3.2: (0, 14, 0)},
        "neck": {0: (0, -4, 0), .3: (0, -10, 0), .7: (0, 12, 0), 2.4: (0, 12, 0), 3.2: (0, 8, 0)},
        "head": {0: (0, -30, 20), .07: (0, -6, 26), .3: (10, -30, -10), .65: (-12, 14, 12), 1.1: (14, 20, -14), 1.7: (-14, 18, 14), 2.2: (10, 10, -10), 2.6: (-6, 0, 6), 3.2: (0, -12, 0)},
        "hands.L": {0: (18, -18, 14), .1: (18, -16, 16), .35: (14, 2, 12), .8: (10, -20, 24), 1.9: (10, -21, 23), 2.5: (10, -14, 0), 3.2: REST["hands"][L]},
        "hands.R": {0: (18, 18, 12), .1: (18, 16, 14), .35: (14, -2, 14), .8: (8, 6, -6), 1.3: (10, 4, 2), 1.9: (6, 10, -8), 3.2: REST["hands"][R]},
        "grip.L": {0: .1, .5: .1, .9: .45, 2.0: .45, 3.2: .22}, "grip.R": {0: .1, .5: .1, 1.2: .28, 3.2: .28},
        "elbow.L": {0: (-.4, 1, .2), .8: (-.1, 1, -.5), 1.9: (-.1, 1, -.5), 3.2: REST["elbow"][L]},
        "elbow.R": {0: (-.4, -1, .2), .8: (-.8, -.8, 0), 3.2: REST["elbow"][R]},
        "clav.L": {0: (10, 12), .3: (8, -8), .8: (14, 6), 1.9: (14, 6), 3.2: (0, 0)},
        "clav.R": {0: (10, 12), .3: (8, -8), .8: (0, 0), 3.2: (0, 0)},
        "feet.L": {0: (6, 0, 0), .16: (6, 0, 0), .32: (-6, 1, 5), .46: (-15, 2, 0), 1.0: (-15, 2, 0), 1.18: (-12, 5, 3), 1.34: (-10, 5, 0), 2.0: (-10, 5, 0), 2.2: (-3, 2, 3), 2.38: (1.5, 0, 0), 3.2: (1.5, 0, 0)},
        "feet.R": {0: (-4, 0, 0), .42: (-4, 0, 0), .58: (-14, -2, 5), .72: (-20, -3, 0), 1.5: (-20, -3, 0), 1.68: (-14, -4, 3), 1.84: (-9, -3, 0), 2.6: (-9, -3, 0), 2.8: (-4, 0, 2.5), 2.95: (-1.5, 0, 0), 3.2: (-1.5, 0, 0)},
        "foot_rot.L": {0: (0, 22, 8), .32: (0, 10, 8), .46: (0, 0, 14), 3.2: (0, 0, 8)},
        "foot_rot.R": {0: (0, 34, -8), .5: (0, 20, -10), .72: (0, 0, -16), 3.2: (0, 0, -10)},
        "extra.belly": {0: (0, 0, 0), .07: (0, 26, 0), .22: (0, -14, 0), .38: (0, 12, 0), .56: (0, -8, 6), .8: (0, 5, -4), 1.2: (0, 0, 4), 1.8: (0, 0, -3), 3.2: (0, 0, 0)},
    }), activity="ACT_SPECIAL_ATTACK2", events=[(.44, 2010, ""), (.72, 2010, ""), (1.34, 2010, ""), (1.84, 2010, "")], fade_in=.04, fade_out=.35)

    # --- reactions
    clip("flinch", .8, keyed(H, REST, {
        "spine": {0: (0, 14, 0), .1: (6, -2, 14), .3: (3, 4, 8), .8: (0, 14, 0)},
        "head": {0: (0, -12, 0), .1: (-12, -20, 16), .3: (-4, -6, 6), .8: (0, -12, 0)},
        "pelvis": {0: (-1, 0, -2.2), .12: (-3, 1, -3.4), .8: (-1, 0, -2.2)},
        "hands.L": {0: REST["hands"][L], .14: (9, -13, -2), .8: REST["hands"][L]},
        "hands.R": {0: REST["hands"][R], .14: (5, 13, -5), .8: REST["hands"][R]},
        "extra.belly": {0: (0, 0, 0), .1: (0, 9, 6), .24: (0, -6, -4), .4: (0, 3, 0), .8: (0, 0, 0)},
    }), activity="ACT_SMALL_FLINCH", fade_in=.06)
    clip("flinch_heavy", 1.5, keyed(H, REST, {
        "spine": {0: (0, 14, 0), .14: (-6, -18, -16), .5: (2, 20, -4), .8: (3, 26, 4), 1.5: (0, 14, 0)},
        "head": {0: (0, -12, 0), .14: (10, -24, -12), .5: (-4, 12, 6), 1.5: (0, -12, 0)},
        "pelvis": {0: (-1, 0, -2.2), .2: (-7, 1, -4), .5: (-9, 0, -6), .8: (-7, 0, -5), 1.5: (-1, 0, -2.2)},
        "feet.R": {0: (-1.5, 0, 0), .1: (-1.5, 0, 0), .28: (-11, 0, 4), .42: (-17, -1, 0), 1.0: (-17, -1, 0), 1.2: (-8, 0, 3), 1.38: (-1.5, 0, 0)},
        "foot_rot.R": {0: (0, 0, -10), .42: (0, 8, -14), 1.0: (0, 14, -14), 1.38: (0, 0, -10)},
        "hands.L": {0: REST["hands"][L], .2: (10, -6, 6), .6: (12, -18, -6), 1.5: REST["hands"][L]},
        "hands.R": {0: REST["hands"][R], .2: (10, 6, 8), .6: (12, 18, -6), 1.5: REST["hands"][R]},
        "extra.belly": {0: (0, 0, 0), .14: (0, 14, 6), .32: (0, -9, -4), .5: (0, 6, 0), 1.0: (0, 0, 0), 1.5: (0, 0, 0)},
    }), activity="ACT_BIG_FLINCH", fade_in=.08)

    # --- alert: straightens up, groans at the ceiling, drops back into his slouch
    clip("alert", 2.0, keyed(H, REST, {
        "spine": {0: (0, 14, 0), .6: (0, -10, 0), 1.3: (0, -14, 4), 2.0: (0, 14, 0)},
        "head": {0: (0, -12, 0), .6: (4, -26, 0), 1.0: (-8, -30, 8), 1.4: (6, -28, -6), 2.0: (0, -12, 0)},
        "pelvis": {0: (-1, 0, -2.2), .6: (1, 0, -.8), 1.4: (1, 0, -1), 2.0: (-1, 0, -2.2)},
        "hands.L": {0: REST["hands"][L], .7: (-3, -4, -3), 1.4: (-4, -2, 0), 2.0: REST["hands"][L]},
        "hands.R": {0: REST["hands"][R], .7: (-3, 4, -3), 1.4: (-4, 2, 0), 2.0: REST["hands"][R]},
    }, lambda t, p: breathe(t, p, 1.0, .6)), activity="ACT_THREAT_DISPLAY", events=[(.3, 5, "")])

    # --- deaths (used when ragdolls are off)
    clip("die_forward", 2.3, keyed(H, REST, {
        "pelvis": {0: (-1, 0, -2.2), .35: (-3, 0, -5), .8: (2, 0, -20.5), 1.0: (3, 0, -20.5), 1.25: (12, 0, -21), 1.55: (22, 0, -28.6), 1.66: (22, 0, -27.8), 1.8: (22, 0, -28.6), 2.3: (22, 0, -28.6)},
        "hips": {0: (0, 4, 0), .35: (0, -6, 0), .8: (0, 6, 0), 1.0: (0, 12, 0), 1.55: (0, 84, 0), 2.3: (0, 85, 0)},
        "spine": {0: (0, 14, 0), .35: (4, -10, 6), .8: (0, 26, 0), 1.05: (0, 22, 0), 1.55: (0, -4, 0), 2.3: (0, -3, 0)},
        "head": {0: (0, -12, 0), .35: (0, -24, 0), .85: (0, 22, 0), 1.2: (0, -10, 0), 1.6: (4, -14, 40), 2.3: (4, -10, 48)},
        "hands.L": {0: REST["hands"][L], .35: (4, -6, 0), .9: (8, -10, -8), 1.4: (4, -4, 4), 1.55: (-3, -2, 9), 2.3: (-3, -2, 9)},
        "hands.R": {0: REST["hands"][R], .35: (4, 14, -2), .9: (8, 14, -8), 1.4: (4, 6, -9), 1.6: (2, 6, -10), 2.3: (2, 6, -10)},
        "feet.L": {0: (1.5, 0, 0), .5: (-2, 0, 0), .8: (-15, 0, 1), 1.0: (-15, 0, 1), 1.55: (-17, 1, 1.5), 2.3: (-17, 1, 1.5)},
        "feet.R": {0: (-1.5, 0, 0), .5: (-5, 0, 0), .8: (-18, 0, 1), 1.0: (-18, 0, 1), 1.55: (-18, -2, 1.5), 2.3: (-18, -2, 1.5)},
        "foot_rot.L": {0: (0, 0, 8), .5: (0, 20, 8), .8: (0, 80, 0), 2.3: (0, 84, 10)},
        "foot_rot.R": {0: (0, 0, -10), .5: (0, 20, -10), .8: (0, 80, 0), 2.3: (0, 84, -14)},
        "knee.L": {0: (1, .12, 0), .8: (1, .1, -.5), 1.5: (.3, .1, -1), 2.3: (.3, .1, -1)},
        "knee.R": {0: (1, -.12, 0), .8: (1, -.1, -.5), 1.5: (.3, -.1, -1), 2.3: (.3, -.1, -1)},
        "extra.belly": {0: (0, 0, 0), .85: (0, 12, 0), 1.0: (0, -6, 0), 1.58: (0, -24, 0), 1.72: (0, -10, 0), 1.9: (0, -16, 0), 2.3: (0, -16, 0)},
    }), activity="ACT_DIEFORWARD", events=[(.8, 6, ""), (1.54, 6, "")], fade_in=.1)
    clip("die_backward", 1.9, keyed(H, REST, {
        "pelvis": {0: (-1, 0, -2.2), .25: (-6, 0, -5), .6: (-15, 0, -14), .95: (-22, 0, -28.6), 1.08: (-22, 0, -27.6), 1.22: (-22, 0, -28.6), 1.9: (-22, 0, -28.6)},
        "hips": {0: (0, 4, 0), .25: (0, -12, 0), .6: (0, -44, 0), .95: (0, -86, 0), 1.9: (0, -87, 0)},
        "spine": {0: (0, 14, 0), .2: (6, -16, 10), .6: (0, 22, 0), .98: (0, 4, 0), 1.12: (0, 8, 0), 1.3: (0, 0, 0), 1.9: (0, 0, 0)},
        "head": {0: (0, -12, 0), .15: (0, -30, 0), .6: (0, 26, 0), 1.0: (0, -6, 0), 1.12: (0, 6, 10), 1.4: (0, -4, 26), 1.9: (0, -4, 30)},
        "hands.L": {0: REST["hands"][L], .25: (14, -8, 8), .6: (14, 0, 12), 1.0: (-2, 2, -4), 1.9: (-5, 2, -5)},
        "hands.R": {0: REST["hands"][R], .25: (14, 8, 6), .6: (14, 0, 14), 1.0: (-2, -2, 2), 1.9: (-5, -2, 1)},
        "elbow.L": {0: (-1, .7, 0), .6: (-1, .7, -.4), 1.9: (-.6, .5, -.6)},
        "elbow.R": {0: (-1, -.7, 0), .6: (-1, -.7, -.4), 1.9: (-.6, -.5, -.6)},
        "feet.L": {0: (1.5, 0, 0), .6: (4, 0, 0), .95: (8, 1, 7), 1.15: (11, 2, .5), 1.9: (11, 2, .5)},
        "feet.R": {0: (-1.5, 0, 0), .15: (-1.5, 0, 0), .3: (-8, 0, 3), .42: (-13, 0, 0), .7: (-11, 0, 0), .95: (0, 0, 9), 1.2: (6, -2, 0), 1.9: (6, -2, 0)},
        "foot_rot.L": {0: (0, 0, 8), .6: (0, -20, 8), .95: (0, -80, 10), 1.9: (0, -74, 24)},
        "foot_rot.R": {0: (0, 0, -10), .6: (0, -10, -10), .95: (0, -70, -10), 1.9: (0, -50, -26)},
        "knee.L": {0: (1, .12, 0), .9: (.4, .2, 1), 1.9: (.2, .3, 1)},
        "knee.R": {0: (1, -.12, 0), .9: (.4, -.2, 1), 1.9: (.2, -.3, 1)},
        "extra.belly": {0: (0, 0, 0), .2: (0, 10, 0), .97: (0, 26, 0), 1.1: (0, 4, 0), 1.25: (0, 14, 0), 1.5: (0, 9, 0), 1.9: (0, 9, 0)},
    }), activity="ACT_DIEBACKWARD", events=[(.95, 6, "")], fade_in=.1)
    return a


def finish(a):
    import gore
    r = a.rig
    def along(j, k, f):
        A, B = r.head(j), r.head(k)
        return A + (B - A) * f, B - A
    specs = [("dm_head", ["Bip01 Neck"], "Bip01 Spine2", np.array([-.6, 0, 66.3]) * S, (0.05, 0, 1))]
    for s, n in ((L, "left"), (R, "right")):
        specs.append((f"dm_{n}_arm", [f"Bip01 {s} Arm1"], f"Bip01 {s} Arm", *along(f"Bip01 {s} Arm1", f"Bip01 {s} Arm2", .22)))
    for s, n in ((L, "left"), (R, "right")):
        specs.append((f"dm_{n}_leg", [f"Bip01 {s} Leg"], "Bip01 Pelvis", *along(f"Bip01 {s} Leg", f"Bip01 {s} Leg1", .36)))
    gore.cut(a, specs)
    a.eye = (4, 0, 78)
    a.hull = ((-18, -18, 0), (18, 18, 84))
    a.springs = [dict(joint="belly", stiffness=120, damping=9, gravity=0, limit=14, length=9)]
    a.controllers = [dict(name="head_yaw", joint="Bip01 Head", axis=[0, 0, 1], start=-50, end=50),
                     dict(name="head_pitch", joint="Bip01 Head", axis=[0, 1, 0], start=-30, end=30)]
    a.masks = {"upper": ["Bip01 Spine"]}
    a.attachments = [("left_hand", "Bip01 L Hand", (4, 0, 0)), ("right_hand", "Bip01 R Hand", (4, 0, 0)), ("mouth", "Bip01 Head", (3, 0, 6))]
