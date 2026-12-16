"""Uniform first-person arms for GoldSrc view models.

A canonical arms rig (bones named arms_*) is taken from one source model. Every
weapon is converted so that it carries the arms_* bones (as children of its own
arm bones, with constant offsets that line up the anatomy) and no hand meshes.
The arms model (canonical meshes on arms_* bones) is drawn by the client with
its bones merged by name from the weapon, so hands change in one place.

Offsets come from anatomical frames built from joint positions in each rig's
bind pose: length axis along the bone, palm normal for roll. Mirrored hands
(opposite handedness, see thumb_side) take the opposite canonical hand. Weapons are
scaled to the canonical hand size; a view model scaled about the eye renders
the same, and the arms then fit without stretching.
"""

from __future__ import annotations

import os
import subprocess
from dataclasses import dataclass

import numpy as np

import goldsrc_mdl as g

# canonical arms bone -> bone name in the cstrike/CSO hand rig lineage
# (3ds Max bones). Fingers are numbered the same in both lineages.
HAND_BONES = {
    "L": {
        "hand": "Bone_Lefthand", "palm": "Bone 04", "forearm": "joint39", "elbow": "Bone01",
        "thumb": ["Bone05", "Bone06", "Bone07"],
        "index": ["Bone21", "Bone22", "Bone23"],
        "middle": ["Bone17", "Bone18", "Bone19"],
        "ring": ["Bone13", "Bone14", "Bone15"],
        "pinky": ["Bone09", "Bone10", "Bone11"],
    },
    "R": {
        "hand": "Bone_Righthand", "palm": "Bone26", "forearm": "joint40", "elbow": "Bone04",
        "thumb": ["Bone27", "Bone28", "Bone29"],
        "index": ["Bone31", "Bone32", "Bone33"],
        "middle": ["Bone35", "Bone36", "Bone37"],
        "ring": ["Bone39", "Bone40", "Bone41"],
        "pinky": ["Bone43", "Bone44", "Bone45"],
    },
}
# rigs without a palm or forearm twist bone use these instead
FALLBACKS = {
    "Bone 04": ["Bone_Lefthand"],
    "Bone26": ["Bone_Righthand"],
    "joint39": ["Bone_Se_Hand-L", "Bone_Lefthand"],
    "joint40": ["Bone_Se_Hand-R", "Bone_Righthand"],
}
FINGERS = ["thumb", "index", "middle", "ring", "pinky"]

DEFAULT_HAND_TEXTURE_WORDS = ("hand", "glove", "finger", "view_skin", "sleeve", "thumb")

# The canonical sleeve is lengthened past the elbow so no weapon shows a bare
# forearm or the open end of the tube: rings behind the wrist follow the elbow
# bone (the forearm direction), the rest stays on the wrist.
SLEEVE_TEXTURE = "brit_sleeve.bmp"
SLEEVE_ELBOW_Z = -8.5      # forearm-local z (wrist 0, towards the elbow negative) moved to the elbow bone
SLEEVE_TAPER = 0.7         # sleeve radius at the elbow and behind it, relative to the source sleeve
SLEEVE_TAPER_FROM, SLEEVE_TAPER_TO = -2.5, -8.5  # forearm-local z range of the taper
SLEEVE_BEND_Z = -12.0      # rings between this and SLEEVE_ELBOW_Z ride the bend bone (the joint)
SLEEVE_EXTRA_RINGS = 1
SLEEVE_RING_STEP = 6.0
SLEEVE_RING_WIDEN = 0.0
DROP_ARM_TEXTURES = ("view_skin.bmp",)  # bare forearm, now covered by the sleeve


def canonical_names(side: str) -> dict:
    """source bone name -> arms_* name for one side."""
    spec = HAND_BONES[side]
    out = {spec["hand"]: f"arms_{side}_hand", spec["palm"]: f"arms_{side}_palm",
           spec["forearm"]: f"arms_{side}_forearm", spec["elbow"]: f"arms_{side}_elbow"}
    for finger in FINGERS:
        for k, b in enumerate(spec[finger]):
            out[b] = f"arms_{side}_{finger}{k + 1}"
    return out


@dataclass
class HandRig:
    """Bone indices of one hand in a model, by anatomical role."""
    side: str
    bones: dict  # role -> bone index ('hand', 'palm', 'forearm', 'thumb1'...)


def find_hand(model: g.StudioModel, side: str, override: dict | None = None) -> HandRig | None:
    spec = dict(HAND_BONES[side])
    spec.update((override or {}).get(side, {}))

    def idx(name):
        i = model.bone_index(name)
        if i < 0:
            for alt in FALLBACKS.get(name, []):
                i = model.bone_index(alt)
                if i >= 0:
                    break
        return i

    bones = {"hand": idx(spec["hand"]), "palm": idx(spec["palm"]), "forearm": idx(spec["forearm"]),
             "elbow": idx(spec["elbow"])}
    for finger in FINGERS:
        for k, b in enumerate(spec[finger]):
            bones[f"{finger}{k + 1}"] = idx(b)
    if any(v < 0 for v in bones.values()):
        return None
    return HandRig(side, bones)


def length_axis(model: g.StudioModel, i: int) -> np.ndarray:
    """Bone-local direction the bone points along (towards its children)."""
    kids = [k for k, b in enumerate(model.bones) if b.parent == i]
    for k in kids:
        v = np.array(model.bones[k].value[:3])
        if np.linalg.norm(v) > 1e-3:
            return v / np.linalg.norm(v)
    # leaf: same convention as the parent
    p = model.bones[i].parent
    return length_axis(model, p) if p >= 0 else np.array([1.0, 0, 0])


def anatomy(model: g.StudioModel, rig: HandRig, world) -> tuple[dict, float]:
    """Anatomical world frames per role at the bind pose, and the hand size."""
    pos = {r: world[i][:3, 3] for r, i in rig.bones.items()}
    n = np.cross(pos["index1"] - pos["hand"], pos["pinky1"] - pos["hand"])
    n /= np.linalg.norm(n)
    frames = {}

    def frame(x, up):
        x = x / np.linalg.norm(x)
        y = up - np.dot(up, x) * x
        y /= np.linalg.norm(y)
        return np.column_stack([x, y, np.cross(x, y)])

    hand_dir = pos["middle1"] - pos["hand"]
    for role, i in rig.bones.items():
        if role in ("hand", "palm", "forearm"):
            frames[role] = frame(hand_dir, n)
        elif role == "elbow":
            frames[role] = frame(pos["hand"] - pos["elbow"], n)
        else:
            x = world[i][:3, :3] @ length_axis(model, i)
            frames[role] = frame(x, n)
    size = (np.linalg.norm(pos["middle1"] - pos["hand"]) + np.linalg.norm(pos["middle2"] - pos["middle1"]) +
            np.linalg.norm(pos["middle3"] - pos["middle2"]))
    return frames, size


def thumb_side(rig: HandRig, world, frames) -> float:
    """+1/-1: handedness of the hand's joints (left vs right hand shape).

    Sign of (hand direction x index-to-pinky span) . thumb tip. All three are
    plain vectors, so a mirrored hand flips the sign; the anatomical frames use
    a cross-product palm normal and cannot tell a hand from its mirror image.
    """
    p = lambda role: world[rig.bones[role]][:3, 3]
    span = np.cross(p("middle1") - p("hand"), p("index1") - p("pinky1"))
    return float(np.sign(np.dot(span, p("thumb3") - p("hand"))))


# --- canonical arms -----------------------------------------------------------

@dataclass
class Canonical:
    model: g.StudioModel
    rigs: dict          # side -> HandRig
    frames: dict        # side -> role frames
    size: float
    thumb: dict         # side -> thumb side sign
    hand_textures: set


def load_canonical(path: str, hand_words=DEFAULT_HAND_TEXTURE_WORDS) -> Canonical:
    m = g.read_mdl(path)
    world = m.world_transforms(m.bind_pose())
    rigs, frames, thumb, sizes = {}, {}, {}, []
    for side in "LR":
        rig = find_hand(m, side)
        if rig is None:
            raise ValueError(f"{path}: no {side} hand rig")
        f, s = anatomy(m, rig, world)
        rigs[side], frames[side], thumb[side] = rig, f, thumb_side(rig, world, f)
        sizes.append(s)
    hand_tex = {t.name for t in m.textures if any(w in t.name.lower() for w in hand_words)}
    return Canonical(m, rigs, frames, float(np.mean(sizes)), thumb, hand_tex)


def role_name(side: str, role: str) -> str:
    return f"arms_{side}_{role}"


ROLES = ["elbow", "forearm", "hand", "palm"] + [f"{f}{k}" for f in FINGERS for k in (1, 2, 3)]
ROLE_PARENT = {"elbow": None, "forearm": "elbow", "hand": "forearm", "palm": "hand"}
for _f in FINGERS:
    ROLE_PARENT[f"{_f}1"] = "palm"
    ROLE_PARENT[f"{_f}2"] = f"{_f}1"
    ROLE_PARENT[f"{_f}3"] = f"{_f}2"


def build_arms_model(c: Canonical, outdir: str, modelname: str, studiomdl: str):
    """The arms model: canonical hand meshes on arms_* bones, posed as in the source."""
    m = c.model
    world = m.world_transforms(m.bind_pose())
    # arms skeleton: one tree per side, world bind transforms from the source
    bones, bone_world, src_to_arms = [], [], {}
    for side in "LR":
        for role in ROLES:
            src = c.rigs[side].bones[role]
            parent_role = ROLE_PARENT[role]
            parent = -1 if parent_role is None else [b.name for b in bones].index(role_name(side, parent_role))
            wm = world[src]
            local = wm if parent < 0 else np.linalg.inv(bone_world[parent]) @ wm
            pos, ang = g.split_transform(local)
            bones.append(g.Bone(role_name(side, role), parent, 0, [-1] * 6, [*pos, *ang], [1] * 6))
            bone_world.append(wm)
            src_to_arms.setdefault(src, len(bones) - 1)

    # elbow joint: a bone halfway between the forearm and the upper arm carries the
    # sleeve ring at the joint, so a bent arm bends instead of folding
    for side in "LR":
        e = [b.name for b in bones].index(role_name(side, "elbow"))
        bones.append(g.Bone(role_name(side, "bend"), e, 0, [-1] * 6, [0, 0, 0, 0, 0, 0], [1] * 6))
        bone_world.append(bone_world[e])

    # hand meshes, re-expressed in arms bone space (vertices stay where they were)
    meshes, used_tex = [], []
    for bp in m.bodyparts:
        for sm in bp.models:
            for me in sm.meshes:
                tex = m.textures[m.skinfamilies[0][me.skinref]]
                if tex.name not in c.hand_textures or tex.name.lower() in DROP_ARM_TEXTURES:
                    continue
                if tex not in used_tex:
                    used_tex.append(tex)
                tris = []
                for t in me.triangles:
                    vs = []
                    for v in t:
                        b = src_to_arms.get(v.bone)
                        if b is None:
                            raise ValueError(f"hand vertex on non-arm bone {m.bones[v.bone].name}")
                        p = world[v.bone][:3, :3] @ np.array(v.pos) + world[v.bone][:3, 3]
                        nm = world[v.normal_bone][:3, :3] @ np.array(v.normal)
                        inv = np.linalg.inv(bone_world[b])
                        lp = inv[:3, :3] @ p + inv[:3, 3]
                        nb = src_to_arms.get(v.normal_bone, b)
                        ln = np.linalg.inv(bone_world[nb])[:3, :3] @ nm
                        vs.append(g.Vertex(b, tuple(lp), nb, tuple(ln), v.s, v.t))
                    tris.append(tuple(vs))
                meshes.append(g.Mesh(used_tex.index(tex), tris))
    names = [b.name for b in bones]
    for me in meshes:
        if used_tex[me.skinref].name == SLEEVE_TEXTURE:
            me.triangles = _extend_sleeve(me.triangles, names, bone_world)
    pose = [tuple(b.value) for b in bones]
    arms = g.StudioModel(modelname, (0, 0, 0), 0, bones, [], [],
                         [g.Sequence("idle", 30.0, g.STUDIO_LOOPING, 0, 0, [], 1, 0, 0, (0, 0, 0), 1, [[pose]])],
                         used_tex, [list(range(len(used_tex)))],
                         [g.BodyPart("arms", 1, [g.SubModel("arms", meshes)])], [])
    _write_and_compile(arms, outdir, modelname, studiomdl)
    return arms


def _extend_sleeve(tris, names, bone_world):
    """Lengthen the sleeve tube past its open end; the back rings ride the elbow bone."""
    out = []
    for side in "LR":
        fi, ei = names.index(f"arms_{side}_forearm"), names.index(f"arms_{side}_elbow")
        bi = names.index(f"arms_{side}_bend")
        F, E = bone_world[fi], bone_world[ei]
        Finv = np.linalg.inv(F)
        to_f = lambda v: Finv[:3, :3] @ (bone_world[v.bone][:3, :3] @ np.array(v.pos) + bone_world[v.bone][:3, 3]) + Finv[:3, 3]
        side_tris = [t for t in tris if names[t[0].bone].startswith(f"arms_{side}_")]
        if not side_tris:
            continue
        pts = [(to_f(v), v) for t in side_tris for v in t]
        zmin = min(p[2] for p, _ in pts)
        # back ring: unique (t) around the tube at the open end
        ring = {}
        for p, v in pts:
            if p[2] < zmin + 0.25:
                ring.setdefault(v.t, (p, v))
        ring = [ring[k] for k in sorted(ring)]
        center = np.mean([p for p, _ in ring], axis=0)
        center[2] = zmin
        # winding: match an existing triangle of the tube (outward normal)
        a, b, c = side_tris[0]
        pa, pb, pc = to_f(a), to_f(b), to_f(c)
        geo = np.cross(pb - pa, pc - pa)
        mid = (pa + pb + pc) / 3
        radial = mid - np.array([center[0], center[1], mid[2]])
        flip = np.dot(geo, radial) < 0

        def vert(p, s, t):
            # taper: full width at the wrist, slimmer from mid-forearm back
            k = float(np.clip((p[2] - SLEEVE_TAPER_FROM) / (SLEEVE_TAPER_TO - SLEEVE_TAPER_FROM), 0.0, 1.0))
            f = 1.0 + (SLEEVE_TAPER - 1.0) * k
            p = np.array([center[0] + (p[0] - center[0]) * f, center[1] + (p[1] - center[1]) * f, p[2]])
            # back of the sleeve on the elbow bone, in elbow space
            wp = F[:3, :3] @ p + F[:3, 3]
            if p[2] < SLEEVE_ELBOW_Z:
                inv = np.linalg.inv(E)  # the bend bone rests on the elbow
                lp = inv[:3, :3] @ wp + inv[:3, 3]
                nrm = inv[:3, :3] @ (F[:3, :3] @ _radial(p, center))
                b = bi if p[2] > SLEEVE_BEND_Z else ei
                return g.Vertex(b, tuple(lp), b, tuple(nrm), s, t)
            return g.Vertex(fi, tuple(p), fi, tuple(_radial(p, center)), s, t)

        # move the existing back part of the sleeve onto the elbow bone
        for t in side_tris:
            out.append(tuple(vert(to_f(v), v.s, v.t) for v in t))
        u_back = ring[0][1].s
        u_front = 46
        prev = [(p, v.t) for p, v in ring]
        for k in range(1, SLEEVE_EXTRA_RINGS + 1):
            widen = 1.0 + SLEEVE_RING_WIDEN * k
            cur = []
            for p, tt in [(p, v.t) for p, v in ring]:
                q = center + (p - center) * widen
                q[2] = zmin - SLEEVE_RING_STEP * k
                cur.append((q, tt))
            u0 = u_back if k % 2 else u_front
            u1 = u_front if k % 2 else u_back
            for j in range(len(cur) - 1):
                p00, t0 = prev[j]
                p01, t1 = prev[j + 1]
                p10, _ = cur[j]
                p11, _ = cur[j + 1]
                q1 = (vert(p00, u0, t0), vert(p10, u1, t0), vert(p11, u1, t1))
                q2 = (vert(p00, u0, t0), vert(p11, u1, t1), vert(p01, u0, t1))
                for tri in (q1, q2):
                    va, vb, vc = tri
                    out.append((va, vc, vb) if flip else tri)
            prev = cur
    return out


def _rotation_between(a, b):
    """Smallest rotation taking direction a onto direction b."""
    a = a / np.linalg.norm(a)
    b = b / np.linalg.norm(b)
    v = np.cross(a, b)
    c = float(a @ b)
    if c < -0.9999:
        return -np.eye(3)
    k = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return np.eye(3) + k + k @ k / (1 + c)


def _radial(p, center):
    r = np.array([p[0] - center[0], p[1] - center[1], 0.0])
    n = np.linalg.norm(r)
    return r / n if n > 1e-6 else np.array([1.0, 0, 0])


# --- weapon conversion ----------------------------------------------------------

@dataclass
class ConvertReport:
    name: str
    scale: float
    mirrored: dict
    removed_textures: list
    bones: int


def convert_weapon(c: Canonical, src, outdir: str, modelname: str, studiomdl: str,
                   hand_words=DEFAULT_HAND_TEXTURE_WORDS, scale: float | None = None,
                   mirror: bool = False, muzzle_shift: dict | None = None,
                   rig_override: dict | None = None, arm_overrides: dict | None = None,
                   elbow_follow: bool = True) -> ConvertReport:
    # elbow_follow False: the sleeve stays straight on the forearm (no upper arm), as the
    # umbrella and chainsaw were tuned
    # src: a path, or a StudioModel already edited by the roster's steps
    m = g.read_mdl(src) if isinstance(src, str) else src
    src = src if isinstance(src, str) else m.name
    if mirror:
        # left-handed sources: the mirrored hands then take the opposite canonical hand
        m = g.mirror_model(m)
    world = m.world_transforms(m.bind_pose())
    rigs, frames, sizes = {}, {}, []
    for side in "LR":
        rig = find_hand(m, side, rig_override)
        if rig is None:
            raise ValueError(f"{src}: no {side} hand rig")
        f, s = anatomy(m, rig, world)
        rigs[side], frames[side] = rig, f
        sizes.append(s)
    rigid_elbow = {side: _elbow_is_rigid(m, rigs[side]) for side in "LR"}
    s = scale if scale is not None else c.size / float(np.mean(sizes))

    # a hand whose thumb sits on the other side is mirrored: it shows the other hand
    mirrored = {side: thumb_side(rigs[side], world, frames[side]) != c.thumb[side] for side in "LR"}

    new_bones = [g.Bone(b.name, b.parent, b.flags, list(b.controllers),
                        [*(np.array(b.value[:3]) * s), *b.value[3:]], list(b.scale)) for b in m.bones]
    arm_offsets = []  # local transform of each arms_* bone under its weapon bone
    elbow_specs = {}  # side -> (pack upper-arm bone, pack elbow bone, canonical forearm->elbow)
    cworld = c.model.world_transforms(c.model.bind_pose())
    for side in "LR":
        target_side = ("R" if side == "L" else "L") if mirrored[side] else side
        offsets, parents = {}, {}
        # forearm before elbow: a stretchy elbow is placed from the forearm
        for role in ["forearm"] + [r for r in ROLES if r != "forearm"]:
            t = rigs[target_side].bones[role]
            # world: target_world * O == canonical-anatomy-aligned frame
            A_t = world[t][:3, :3].T @ frames[target_side][role]
            A_c = cworld[c.rigs[side].bones[role]][:3, :3].T @ c.frames[side][role]
            O = np.eye(4)
            O[:3, :3] = A_t @ A_c.T
            if role == "elbow" and not rigid_elbow[target_side]:
                # the rig stretches its elbow bone in animations: keep the arms elbow
                # rigid with the forearm at the canonical distance instead
                t = rigs[target_side].bones["forearm"]
                Cf = cworld[c.rigs[side].bones["forearm"]]
                Ce = cworld[c.rigs[side].bones["elbow"]]
                O = offsets["forearm"] @ np.linalg.inv(Cf) @ Ce
            offsets[role], parents[role] = O, t
        # the sleeve behind the elbow belongs to the upper arm: where the rig has one
        # (the elbow bone's parent), the arms elbow rides it and points back at the shoulder
        e = rigs[target_side].bones["elbow"]
        up = m.bones[e].parent
        if elbow_follow and rigid_elbow[target_side] and up >= 0 and np.linalg.norm(world[e][:3, 3] - world[up][:3, 3]) > 2.0:
            Ew = world[e] @ offsets["elbow"]
            # at the end of our own forearm (the pack's elbow joint may sit elsewhere),
            # aimed along the pack's upper arm
            Fw = world[rigs[target_side].bones["forearm"]] @ offsets["forearm"]
            Cf = cworld[c.rigs[side].bones["forearm"]]
            Ce = cworld[c.rigs[side].bones["elbow"]]
            rel = np.linalg.inv(Cf) @ Ce
            Ew[:3, 3] = Fw[:3, 3] + Fw[:3, :3] @ (rel[:3, 3] / s)
            updir = world[e][:3, 3] - world[up][:3, 3]
            updir /= np.linalg.norm(updir)
            Ew[:3, :3] = _rotation_between(Ew[:3, 2], updir) @ Ew[:3, :3]
            O = np.linalg.inv(world[up]) @ Ew
            O[:3, 3] *= s  # source units -> output units
            offsets["elbow"], parents["elbow"] = O, up
            # re-placed every frame from our forearm and the pack's upper arm (_pose_elbow_bones)
            elbow_specs[side] = (up, e, rel)
        for role in ROLES:
            pos, ang = g.split_transform(offsets[role])
            new_bones.append(g.Bone(role_name(side, role), parents[role], 0, [-1] * 6, [*pos, *ang], [1] * 6))
            arm_offsets.append((pos, ang))
        # bend: on the elbow's parent; its per-frame pose is filled in below
        pos, ang = g.split_transform(offsets["elbow"])
        new_bones.append(g.Bone(role_name(side, "bend"), parents["elbow"], 0, [-1] * 6, [*pos, *ang], [1] * 6))
        arm_offsets.append((pos, ang))

    # hand-set arm bones: name -> [parent bone name, px, py, pz, rx, ry, rz] in output units
    # (written by the Blender alignment scene, see tools/viewmodels/blend_arms.py)
    for name, v in (arm_overrides or {}).items():
        i = next(k for k, b in enumerate(new_bones) if b.name == name)
        parent = next(k for k, b in enumerate(new_bones) if b.name == v[0])
        new_bones[i].parent = parent
        new_bones[i].value = list(v[1:7])
        arm_offsets[i - len(m.bones)] = (tuple(v[1:4]), tuple(v[4:7]))

    # drop hand meshes and empty bodyparts
    hand_tex = {i for i, t in enumerate(m.textures) if any(w in t.name.lower() for w in hand_words)}
    removed = sorted(m.textures[i].name for i in hand_tex)
    bodyparts = []
    for bp in m.bodyparts:
        models = []
        for sm in bp.models:
            meshes = []
            for me in sm.meshes:
                if m.skinfamilies[0][me.skinref] in hand_tex:
                    continue
                tris = [tuple(g.Vertex(v.bone, tuple(np.array(v.pos) * s), v.normal_bone, v.normal, v.s, v.t)
                              for v in t) for t in me.triangles]
                meshes.append(g.Mesh(me.skinref, tris))
            models.append(g.SubModel(sm.name, meshes))
        if any(sm.meshes for sm in models) or all(not sm.meshes for sm in bp.models):
            bodyparts.append(g.BodyPart(bp.name, bp.base, models))

    # studiomdl drops bones without vertices: anchor every arms_* bone with a
    # tiny triangle (0.01 units) so the client can merge the arms model onto it
    first = next(sm for bp in bodyparts for sm in bp.models if sm.meshes)
    skinref = first.meshes[0].skinref
    anchor = []
    for b in range(len(m.bones), len(new_bones)):
        vs = [g.Vertex(b, p, b, (0.0, 0.0, 1.0), 0, 0) for p in ((0, 0, 0), (0.01, 0, 0), (0, 0.01, 0))]
        anchor.append(tuple(vs))
    first.meshes.append(g.Mesh(skinref, anchor))

    # bones studiomdl keeps: skinned or attached ones and their ancestors
    kept = {v.bone for bp in bodyparts for sm in bp.models for me in sm.meshes for t in me.triangles for v in t}
    kept |= {a.bone for a in m.attachments}
    for b in list(kept):
        p = new_bones[b].parent
        while p >= 0:
            kept.add(p)
            p = new_bones[p].parent
    hitboxes = [h for h in m.hitboxes if h.bone in kept]

    sequences = []
    for seq in m.sequences:
        blends = []
        for frames_ in seq.frames:
            out = []
            for pose in frames_:
                p = [(*(np.array(v[:3]) * s), *v[3:]) for v in pose]
                p += [(*pos, *ang) for pos, ang in arm_offsets]
                out.append(p)
            blends.append(out)
        sequences.append(g.Sequence(seq.name, seq.fps, seq.flags, seq.activity, seq.actweight, seq.events,
                                    seq.numframes, seq.motiontype, seq.motionbone,
                                    tuple(np.array(seq.linearmovement) * s), seq.numblends, blends))

    if not arm_overrides:
        _pose_elbow_bones(new_bones, sequences, elbow_specs)
    else:
        _pose_elbow_bones(new_bones, sequences, {k: v for k, v in elbow_specs.items()
                                                  if role_name(k, "elbow") not in arm_overrides})
    _pose_bend_bones(new_bones, sequences)
    out = g.StudioModel(modelname, tuple(np.array(m.eyeposition) * s), m.flags, new_bones, m.controllers,
                        [g.Hitbox(h.bone, h.group, tuple(np.array(h.bbmin) * s), tuple(np.array(h.bbmax) * s))
                         for h in hitboxes],
                        sequences, m.textures, m.skinfamilies, bodyparts,
                        _attachments(m, s, muzzle_shift or {}))
    _write_and_compile(out, outdir, modelname, studiomdl, skip_textures=hand_tex)
    return ConvertReport(os.path.basename(src), s, mirrored, removed, len(new_bones))


def _pose_elbow_bones(bones, sequences, specs):
    """arms_*_elbow every frame: at the end of our forearm, aimed along the pack's upper arm."""
    if not specs:
        return
    idx = {b.name: i for i, b in enumerate(bones)}
    tmp = g.StudioModel("", (0, 0, 0), 0, bones, [], [], [], [], [], [], [])

    def place(pose, w):
        for side, (up, pe, rel) in specs.items():
            ei, fi = idx[role_name(side, "elbow")], idx[role_name(side, "forearm")]
            F = w[fi]
            E = np.eye(4)
            E[:3, 3] = (F @ rel)[:3, 3]
            d = w[pe][:3, 3] - w[up][:3, 3]
            E[:3, :3] = _rotation_between(F[:3, 2], d) @ F[:3, :3]
            par = bones[ei].parent
            L = np.linalg.inv(w[par]) @ E if par >= 0 else E
            pos, ang = g.split_transform(L)
            pose[ei] = (*pos, *ang)
        return pose

    for seq in sequences:
        for frames_ in seq.frames:
            for k, pose in enumerate(frames_):
                frames_[k] = place(list(pose), tmp.world_transforms(pose))
    bind = place([tuple(b.value) for b in bones], tmp.world_transforms(tmp.bind_pose()))
    for side in specs:
        ei = idx[role_name(side, "elbow")]
        bones[ei].value = list(bind[ei])


def _pose_bend_bones(bones, sequences):
    """arms_*_bend: at the elbow, turned halfway from the forearm to the upper arm, every frame."""
    idx = {b.name: i for i, b in enumerate(bones)}
    tmp = g.StudioModel("", (0, 0, 0), 0, bones, [], [], [], [], [], [], [])
    for side in "LR":
        bi, ei, fi = (idx[role_name(side, r)] for r in ("bend", "elbow", "forearm"))
        par = bones[bi].parent
        for seq in sequences:
            for frames_ in seq.frames:
                for k, pose in enumerate(frames_):
                    w = tmp.world_transforms(pose)
                    E, F = w[ei], w[fi]
                    q = _slerp(_quat(F[:3, :3]), _quat(E[:3, :3]), 0.5)
                    B = np.eye(4)
                    B[:3, :3] = _quat_matrix(q)
                    B[:3, 3] = E[:3, 3]
                    L = B if par < 0 else np.linalg.inv(w[par]) @ B
                    pos, ang = g.split_transform(L)
                    pose = list(pose)
                    pose[bi] = (*pos, *ang)
                    frames_[k] = pose
    # rest pose: halfway at the bind pose too (the reference meshes are written there)
    w = tmp.world_transforms(tmp.bind_pose())
    for side in "LR":
        bi, ei, fi = (idx[role_name(side, r)] for r in ("bend", "elbow", "forearm"))
        E, F = w[ei], w[fi]
        B = np.eye(4)
        B[:3, :3] = _quat_matrix(_slerp(_quat(F[:3, :3]), _quat(E[:3, :3]), 0.5))
        B[:3, 3] = E[:3, 3]
        par = bones[bi].parent
        L = B if par < 0 else np.linalg.inv(w[par]) @ B
        pos, ang = g.split_transform(L)
        bones[bi].value = [*pos, *ang]


def _quat(R):
    t = np.trace(R)
    if t > 0:
        s = np.sqrt(t + 1.0) * 2
        q = [0.25 * s, (R[2, 1] - R[1, 2]) / s, (R[0, 2] - R[2, 0]) / s, (R[1, 0] - R[0, 1]) / s]
    elif R[0, 0] > R[1, 1] and R[0, 0] > R[2, 2]:
        s = np.sqrt(1.0 + R[0, 0] - R[1, 1] - R[2, 2]) * 2
        q = [(R[2, 1] - R[1, 2]) / s, 0.25 * s, (R[0, 1] + R[1, 0]) / s, (R[0, 2] + R[2, 0]) / s]
    elif R[1, 1] > R[2, 2]:
        s = np.sqrt(1.0 + R[1, 1] - R[0, 0] - R[2, 2]) * 2
        q = [(R[0, 2] - R[2, 0]) / s, (R[0, 1] + R[1, 0]) / s, 0.25 * s, (R[1, 2] + R[2, 1]) / s]
    else:
        s = np.sqrt(1.0 + R[2, 2] - R[0, 0] - R[1, 1]) * 2
        q = [(R[1, 0] - R[0, 1]) / s, (R[0, 2] + R[2, 0]) / s, (R[1, 2] + R[2, 1]) / s, 0.25 * s]
    q = np.array(q)
    return q / np.linalg.norm(q)


def _quat_matrix(q):
    w, x, y, z = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def _slerp(a, b, t):
    d = float(a @ b)
    if d < 0:
        b, d = -b, -d
    if d > 0.9995:
        q = a + (b - a) * t
        return q / np.linalg.norm(q)
    th = np.arccos(d)
    return (np.sin((1 - t) * th) * a + np.sin(t * th) * b) / np.sin(th)


def _elbow_is_rigid(m: g.StudioModel, rig: HandRig, tolerance: float = 0.1) -> bool:
    """True when the elbow bone keeps its distance to the hand in every frame."""
    e, h = rig.bones["elbow"], rig.bones["hand"]
    bw = m.world_transforms(m.bind_pose())
    bind = np.linalg.norm(bw[e][:3, 3] - bw[h][:3, 3])
    if bind < 1e-3:
        return False
    for seq in m.sequences:
        for pose in seq.frames[0][::2]:
            w = m.world_transforms(pose)
            if abs(np.linalg.norm(w[e][:3, 3] - w[h][:3, 3]) - bind) > tolerance * bind:
                return False
    return True


def _attachments(m: g.StudioModel, s: float, muzzle_shift: dict) -> list:
    """Scaled attachments; muzzle_shift moves one forward (+X at the idle pose, in output units).

    Some pack models put the muzzle attachment inside the barrel, so the flash
    and the tracer start in the gun.
    """
    idle = next((q for q in m.sequences if q.name.startswith("idle")), m.sequences[0])
    world = m.world_transforms(idle.frames[0][0])
    out = []
    for i, a in enumerate(m.attachments):
        org = np.array(a.org) * s
        shift = float(muzzle_shift.get(str(i), 0.0))
        if shift:
            org = org + world[a.bone][:3, :3].T @ np.array([shift, 0.0, 0.0])
        out.append(g.Attachment(a.name, a.type, a.bone, tuple(org)))
    return out


def _write_and_compile(model: g.StudioModel, outdir: str, modelname: str, studiomdl: str, skip_textures=()):
    os.makedirs(outdir, exist_ok=True)
    for i, tex in enumerate(model.textures):
        if i not in skip_textures:
            g.write_bmp(os.path.join(outdir, g.texture_file_name(tex)), tex)
    ref_files = {}
    for bp in model.bodyparts:
        for sm in bp.models:
            if sm.meshes:
                fname = f"ref_{sm.name}.smd"
                g.write_reference_smd(os.path.join(outdir, fname), model, sm)
                ref_files[id(sm)] = fname
    for seq in model.sequences:
        for blend, frames in enumerate(seq.frames):
            g.write_animation_smd(os.path.join(outdir, f"seq_{seq.name}{'' if blend == 0 else '_b' + str(blend)}.smd"),
                                  model.bones, frames)
    g.write_qc(model, os.path.join(outdir, "model.qc"), os.path.basename(modelname), ref_files)
    result = subprocess.run([studiomdl, "model.qc"], cwd=outdir, capture_output=True, text=True, timeout=600)
    target = os.path.join(outdir, os.path.basename(modelname))
    if not os.path.exists(target):
        raise RuntimeError(f"studiomdl failed for {modelname}:\n{result.stdout[-2000:]}")
    return target
