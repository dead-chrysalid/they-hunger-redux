"""Roster steps applied to a source view model before the arms conversion.

A roster weapon may carry:
  "edits":       [{"fn": "<name in edits.py>", ...params}]   geometry/texture changes
  "drop_events": [5001, ...]                                 studio events to remove
  "events":      {"seq": [[frame, event, "options"], ...]}    events to add
  "attachments": [{"bone": "joint37", "org": [x, y, z]}]     replace the attachment list
  "sequences":   [{"name": "chop_windup", "from": "stab", "frames": [0, 29], "fps": 40,
                   "loop": false, "blend_in": ["idle", 0, 6], "blend_out": ["idle", 0, 8]}]
                 rebuilds the sequence list in this order. "frames" is inclusive and
                 may run backwards; "blend_in"/"blend_out" add frames that ease from /
                 to a pose (sequence, frame, count) so cut sequences don't pop.
                 Events of the source range are kept, re-based ("events": false drops them).
"""

from __future__ import annotations

import copy
import math

import numpy as np

import goldsrc_mdl as g


def apply(model: g.StudioModel, spec: dict) -> g.StudioModel:
    m = copy.deepcopy(model)
    for e in spec.get("edits", []):
        import edits
        params = {k: v for k, v in e.items() if k != "fn"}
        m = getattr(edits, e["fn"])(m, **params)
    drop = set(spec.get("drop_events", []))
    if drop:
        for seq in m.sequences:
            seq.events = [ev for ev in seq.events if ev.event not in drop]
    if "attachments" in spec:
        m.attachments = [g.Attachment("", 0, m.bone_index(a["bone"]), tuple(a["org"])) for a in spec["attachments"]]
    if "sequences" in spec:
        m.sequences = [_build_sequence(m, s) for s in spec["sequences"]]
    for name, evs in spec.get("events", {}).items():
        seq = next(q for q in m.sequences if q.name == name)
        seq.events += [g.Event(int(f), int(ev), 0, str(opt)) for f, ev, opt in evs]
        seq.events.sort(key=lambda ev: ev.frame)
    return m


# --- poses ---------------------------------------------------------------------

def _quat(R):
    w = math.sqrt(max(0.0, 1 + R[0, 0] + R[1, 1] + R[2, 2])) / 2
    x = math.sqrt(max(0.0, 1 + R[0, 0] - R[1, 1] - R[2, 2])) / 2
    y = math.sqrt(max(0.0, 1 - R[0, 0] + R[1, 1] - R[2, 2])) / 2
    z = math.sqrt(max(0.0, 1 - R[0, 0] - R[1, 1] + R[2, 2])) / 2
    x = math.copysign(x, R[2, 1] - R[1, 2])
    y = math.copysign(y, R[0, 2] - R[2, 0])
    z = math.copysign(z, R[1, 0] - R[0, 1])
    return np.array([w, x, y, z])


def _mat(q):
    w, x, y, z = q / np.linalg.norm(q)
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def _slerp(a, b, t):
    d = float(np.dot(a, b))
    if d < 0:
        b, d = -b, -d
    if d > 0.9995:
        q = a + (b - a) * t
        return q / np.linalg.norm(q)
    th = math.acos(d)
    return (math.sin((1 - t) * th) * a + math.sin(t * th) * b) / math.sin(th)


def blend_pose(pa, pb, t):
    out = []
    for va, vb in zip(pa, pb):
        p = np.array(va[:3]) * (1 - t) + np.array(vb[:3]) * t
        q = _slerp(_quat(g.euler_to_matrix(va[3:])), _quat(g.euler_to_matrix(vb[3:])), t)
        out.append((*p, *g.matrix_to_euler(_mat(q))))
    return out


def _frame(m, name, f):
    seq = next(q for q in m.sequences if q.name == name)
    f = seq.numframes - 1 if f in ("end", -1) else min(int(f), seq.numframes - 1)
    return seq.frames[0][f]


def _ease(t):
    return t * t * (3 - 2 * t)


def _build_sequence(m: g.StudioModel, s: dict) -> g.Sequence:
    src = next(q for q in m.sequences if q.name == s.get("from", s["name"]))
    a, b = s.get("frames", [0, src.numframes - 1])
    a = src.numframes - 1 if a == "end" else a
    b = src.numframes - 1 if b == "end" else b
    step = 1 if b >= a else -1
    idx = list(range(a, b + step, step))
    frames = [list(src.frames[0][i]) for i in idx]
    lead = 0
    if s.get("blend_in"):
        name, f, n = s["blend_in"]
        start = _frame(m, name, f)
        pre = [blend_pose(start, frames[0], _ease(k / n)) for k in range(n)]
        frames = pre + frames
        lead = n
    if s.get("blend_out"):
        name, f, n = s["blend_out"]
        end = _frame(m, name, f)
        last = frames[-1]
        frames += [blend_pose(last, end, _ease(k / n)) for k in range(1, n + 1)]
    events = []
    if s.get("events", True):
        lo, hi = min(a, b), max(a, b)
        for ev in src.events:
            if lo <= ev.frame <= hi:
                events.append(g.Event(abs(ev.frame - a) + lead, ev.event, ev.type, ev.options))
    flags = g.STUDIO_LOOPING if s.get("loop", bool(src.flags & g.STUDIO_LOOPING)) else 0
    return g.Sequence(s["name"], float(s.get("fps", src.fps)), flags, src.activity, src.actweight, events,
                      len(frames), src.motiontype, src.motionbone, (0, 0, 0), 1, [frames])
