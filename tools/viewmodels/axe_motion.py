"""Blender motion rig for the two-handed axe view model.

    blender -b -P tools/viewmodels/axe_motion.py -- <out motion.json>

The roster's v_fireaxe entry reads the baked file ("motion": "fireaxe_motion.json"):
re-run this after changing a key, then build.py --only v_fireaxe.mdl.

Builds a small control rig in view space (+X forward, +Y left, +Z up, eye at
the origin), keys every sequence on Bezier curves and bakes it at 60 fps:

    torso   twist / lean of the body; the shoulders ride on it
      shoulder_L, shoulder_R   where the upper arms start (arm IK targets)
      pivot   the swing centre in the chest; yaw/pitch/roll put the hands on arcs
        grip  the axe itself, between the hands (local +Z up the handle, blade edge on -X)

Every pose is relative: the grip turns with the pivot, the pivot with the torso,
so a swing is an arc around the body with the head trailing and whipping
through, rather than a straight line between poses. Keys use per-key
interpolation (QUAD/CUBIC/EXPO in or out, BACK for overshoot and settle).

The baked result (grip matrix, shoulder points and right-hand slide per frame)
is written to JSON for animate_axe.py, which fits hands, fingers and arms to it.
"""

import json
import math
import sys

import bpy
from mathutils import Euler, Matrix, Vector

argv = sys.argv[sys.argv.index("--") + 1:]
OUT = argv[0]
FPS = 60


# --- rig --------------------------------------------------------------------------

def empty(name, parent=None, loc=(0, 0, 0), rot_mode="XYZ"):
    o = bpy.data.objects.new(name, None)
    bpy.context.scene.collection.objects.link(o)
    o.parent = parent
    o.location = loc
    o.rotation_mode = rot_mode
    o.empty_display_size = 2
    return o


bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.render.fps = FPS

TORSO = empty("torso", loc=(-5.0, 0.0, -16.0))
SH = {"L": empty("shoulder_L", TORSO, (-2.0, 8.5, 1.0)), "R": empty("shoulder_R", TORSO, (-2.0, -9.0, 1.0))}
PIVOT = empty("pivot", TORSO, (6.0, -1.0, 6.0))
GRIP = empty("grip", PIVOT, (12.0, -1.0, 3.0), rot_mode="QUATERNION")
GRIP["slide"] = 0.0


def axe_quat(d, e):
    """Rotation with local +Z along d (the handle) and the blade edge (local -X) facing e."""
    z = Vector(d).normalized()
    ev = Vector(e)
    ev = (ev - z * ev.dot(z)).normalized()
    x = -ev
    y = z.cross(x)
    return Matrix((x, y, z)).transposed().to_quaternion()


# --- keying -------------------------------------------------------------------------

_last_q = [None]


def key(t, interp="BEZIER", ease="AUTO", torso=None, pivot=None, loc=None, d=None, e=None, slide=None):
    """One key at t seconds; channels left out are not keyed. interp/ease shape the curve after this key.

    torso / pivot: (roll, pitch, yaw) in degrees (X, Y, Z); loc: grip position in the pivot frame;
    d, e: handle and blade-edge directions in the pivot frame; slide: right hand along the handle.
    """
    f = t * FPS
    keyed = []
    if torso is not None:
        TORSO.rotation_euler = Euler([math.radians(a) for a in torso])
        TORSO.keyframe_insert("rotation_euler", frame=f)
        keyed.append(TORSO)
    if pivot is not None:
        PIVOT.rotation_euler = Euler([math.radians(a) for a in pivot])
        PIVOT.keyframe_insert("rotation_euler", frame=f)
        keyed.append(PIVOT)
    if loc is not None:
        GRIP.location = loc
        GRIP.keyframe_insert("location", frame=f)
        keyed.append(GRIP)
    if d is not None:
        q = axe_quat(d, e)
        if _last_q[0] is not None and q.dot(_last_q[0]) < 0:
            q.negate()  # stay in the same hemisphere so the channels interpolate the short way
        _last_q[0] = q
        GRIP.rotation_quaternion = q
        GRIP.keyframe_insert("rotation_quaternion", frame=f)
        keyed.append(GRIP)
    if slide is not None:
        GRIP["slide"] = slide
        GRIP.keyframe_insert('["slide"]', frame=f)
        keyed.append(GRIP)
    for o in set(keyed):
        for fc in fcurves(o):
            for kp in fc.keyframe_points:
                if abs(kp.co[0] - f) < 1e-3:
                    kp.interpolation = interp
                    kp.easing = ease
                    if interp == "BACK":
                        kp.back = 1.2
                    kp.handle_left_type = kp.handle_right_type = "AUTO_CLAMPED"


def fcurves(o):
    ad = o.animation_data
    if not ad or not ad.action:
        return []
    act = ad.action
    if hasattr(act, "fcurves") and len(getattr(act, "fcurves", [])):
        return list(act.fcurves)
    out = []  # Blender 4.4+ layered actions
    for layer in getattr(act, "layers", []):
        for strip in layer.strips:
            for bag in strip.channelbags:
                out.extend(bag.fcurves)
    return out


def clear():
    for o in (TORSO, PIVOT, GRIP):
        o.animation_data_clear()
    _last_q[0] = None


# --- poses --------------------------------------------------------------------------
# pivot frame: same axes as view space when the torso and pivot are straight.

REST = dict(torso=(0, 0, 0), pivot=(0, 0, 0), loc=(12.0, -1.0, 5.0),
            d=(0.30, -0.75, 0.60), e=(0.80, 0.30, 0.20), slide=0.0)


def rest(**over):
    p = dict(REST)
    p.update(over)
    return p


# sweep, cocked over the right shoulder
SLASH_COCK = dict(torso=(0, -2, -8), pivot=(-6, -16, -26), loc=(12.5, -1.5, 4.0),
                  d=(-0.45, -0.55, 0.70), e=(0.35, 0.90, 0.20), slide=-7.0)
# chop, raised over the right shoulder
CHOP_RAISE = dict(torso=(0, -5, -6), pivot=(-10, -42, -14), loc=(14.0, -1.5, 1.0),
                  d=(-0.55, -0.25, 0.80), e=(0.60, 0.10, 0.80), slide=-7.0)


def seq_idle():
    """Loop: breathing and a slow weight shift, no two layers on the same period."""
    T = 4.0
    n = 9
    for i in range(n):
        t = T * i / (n - 1)
        a = 2 * math.pi * t / T
        key(t, torso=(0.6 * math.sin(a), 0.8 * math.sin(a + 0.7), 1.2 * math.sin(a * 0.5 * 2)),
            pivot=(0.8 * math.sin(a + 1.9), 1.6 * math.sin(a), 0.6 * math.sin(a * 2 + 0.3)),
            loc=(12.0 + 0.15 * math.sin(a * 2), -1.0, 5.0 + 0.25 * math.sin(a + 0.4)),
            d=REST["d"], e=REST["e"], slide=0.0)
    return T


def seq_draw():
    key(0.00, "QUART", "EASE_OUT", torso=(0, 4, -6), pivot=(14, 60, -30), loc=(8.0, -3.0, -4.0),
        d=(0.25, -0.90, 0.35), e=(0.30, 0.20, 0.95), slide=0.0)
    key(0.30, "BACK", "EASE_OUT", **rest(torso=(0, 1, 1), pivot=(-2, 4, 3)))
    key(0.46, "SINE", "EASE_IN_OUT", **rest(pivot=(0.5, -1.2, -0.5)))
    key(0.62, **rest())
    return 0.62


def seq_slash_windup():
    key(0.00, "SINE", "EASE_IN_OUT", **rest())
    # anticipation: a small dip and counter-turn before the lift
    key(0.06, "CUBIC", "EASE_OUT", **rest(torso=(0, 1, 2), pivot=(2, 4, 5), loc=(12.5, -0.5, 2.5)))
    key(0.30, **SLASH_COCK)
    return 0.30


def seq_slash_swing():
    key(0.00, "SINE", "EASE_IN", **SLASH_COCK)
    # loading: the last bit of pull before the release
    key(0.035, "QUAD", "EASE_IN", **dict(SLASH_COCK, pivot=(-7, -18, -32), torso=(0, -2, -9)))
    # impact: in front, the head whipped through ahead of the hands
    key(0.11, "LINEAR", torso=(0, 2, 3), pivot=(4, -4, 4), loc=(13.0, -0.5, 1.0),
        d=(0.92, 0.35, 0.15), e=(-0.25, 0.97, 0.0), slide=-6.0)
    key(0.17, "CUBIC", "EASE_OUT", torso=(0, 2, 8), pivot=(8, -2, 22), loc=(13.0, 0.0, 1.5),
        d=(0.45, 0.88, -0.15), e=(-0.88, 0.45, -0.1), slide=-4.0)
    # momentum carries it round and down
    key(0.34, "CUBIC", "EASE_IN_OUT", torso=(0, 3, 10), pivot=(10, 4, 28), loc=(12.0, 0.0, 1.0),
        d=(0.15, 0.92, -0.35), e=(-0.92, 0.10, -0.35), slide=-2.0)
    # recovery, landing with a small overshoot
    key(0.62, "BACK", "EASE_OUT", **rest(torso=(0, 1, 3), pivot=(3, 2, 8), loc=(11.5, -1.0, 2.0),
                                         d=(0.45, -0.55, 0.70)))
    key(0.85, **rest())
    return 0.85


def seq_chop_windup():
    key(0.00, "SINE", "EASE_IN_OUT", **rest())
    key(0.07, "CUBIC", "EASE_OUT", **rest(torso=(0, 3, 2), pivot=(2, 6, 2), loc=(12.5, -1.0, 2.0)))
    key(0.40, **CHOP_RAISE)
    return 0.40


def seq_chop_swing():
    key(0.00, "SINE", "EASE_IN", **CHOP_RAISE)
    key(0.03, "QUAD", "EASE_IN", **dict(CHOP_RAISE, pivot=(-11, -45, -16), torso=(0, -6, -7)))
    # impact: hands at chest height, handle level, the edge biting downwards
    key(0.08, "LINEAR", torso=(0, 4, 2), pivot=(-4, 0, 3), loc=(13.0, -1.0, 3.0),
        d=(0.80, 0.50, 0.35), e=(0.30, 0.10, -1.0), slide=-7.0)
    key(0.14, "EXPO", "EASE_OUT", torso=(0, 5, 3), pivot=(-3, 7, 5), loc=(12.5, -1.0, 2.5),
        d=(0.72, 0.58, -0.10), e=(-0.10, -0.10, -1.0), slide=-7.0)
    # stuck for a moment, then pulled free
    key(0.30, "SINE", "EASE_IN_OUT", torso=(0, 5, 3), pivot=(-3, 8, 5), loc=(12.3, -1.0, 2.3),
        d=(0.70, 0.58, -0.14), e=(-0.14, -0.10, -1.0), slide=-6.0)
    key(0.66, "BACK", "EASE_OUT", **rest(torso=(0, 2, 2), pivot=(2, 6, 4), loc=(11.5, -1.0, 2.0),
                                         d=(0.45, -0.55, 0.70)))
    key(0.95, **rest())
    return 0.95


SEQUENCES = [("idle", seq_idle, 30), ("draw", seq_draw, 60), ("slash_windup", seq_slash_windup, 60),
             ("slash_swing", seq_slash_swing, 60), ("chop_windup", seq_chop_windup, 60),
             ("chop_swing", seq_chop_swing, 60)]


def bake(length, fps):
    frames = []
    n = int(round(length * fps)) + 1
    for i in range(n):
        f = i * FPS / fps
        scene.frame_set(int(math.floor(f)), subframe=f - math.floor(f))
        bpy.context.view_layer.update()
        M = GRIP.matrix_world
        frames.append({
            "grip": [list(r) for r in M],
            "shoulder_L": list(SH["L"].matrix_world.translation),
            "shoulder_R": list(SH["R"].matrix_world.translation),
            "slide": float(GRIP["slide"]),
        })
    return frames


out = {}
for name, fn, fps in SEQUENCES:
    clear()
    length = fn()
    out[name] = {"fps": fps, "frames": bake(length, fps)}

json.dump(out, open(OUT, "w"), indent=0)
print(f"wrote {OUT}: " + ", ".join(f"{k} {len(v['frames'])}" for k, v in out.items()))
