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
        "hand": "Bone_Lefthand", "palm": "Bone 04", "forearm": "joint39",
        "thumb": ["Bone05", "Bone06", "Bone07"],
        "index": ["Bone21", "Bone22", "Bone23"],
        "middle": ["Bone17", "Bone18", "Bone19"],
        "ring": ["Bone13", "Bone14", "Bone15"],
        "pinky": ["Bone09", "Bone10", "Bone11"],
    },
    "R": {
        "hand": "Bone_Righthand", "palm": "Bone26", "forearm": "joint40",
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

DEFAULT_HAND_TEXTURE_WORDS = ("hand", "glove", "finger", "view_skin", "sleeve")


def canonical_names(side: str) -> dict:
    """source bone name -> arms_* name for one side."""
    spec = HAND_BONES[side]
    out = {spec["hand"]: f"arms_{side}_hand", spec["palm"]: f"arms_{side}_palm",
           spec["forearm"]: f"arms_{side}_forearm"}
    for finger in FINGERS:
        for k, b in enumerate(spec[finger]):
            out[b] = f"arms_{side}_{finger}{k + 1}"
    return out


@dataclass
class HandRig:
    """Bone indices of one hand in a model, by anatomical role."""
    side: str
    bones: dict  # role -> bone index ('hand', 'palm', 'forearm', 'thumb1'...)


def find_hand(model: g.StudioModel, side: str) -> HandRig | None:
    spec = HAND_BONES[side]

    def idx(name):
        i = model.bone_index(name)
        if i < 0:
            for alt in FALLBACKS.get(name, []):
                i = model.bone_index(alt)
                if i >= 0:
                    break
        return i

    bones = {"hand": idx(spec["hand"]), "palm": idx(spec["palm"]), "forearm": idx(spec["forearm"])}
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


ROLES = ["forearm", "hand", "palm"] + [f"{f}{k}" for f in FINGERS for k in (1, 2, 3)]
ROLE_PARENT = {"forearm": None, "hand": "forearm", "palm": "hand"}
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

    # hand meshes, re-expressed in arms bone space (vertices stay where they were)
    meshes, used_tex = [], []
    for bp in m.bodyparts:
        for sm in bp.models:
            for me in sm.meshes:
                tex = m.textures[m.skinfamilies[0][me.skinref]]
                if tex.name not in c.hand_textures:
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
    pose = [tuple(b.value) for b in bones]
    arms = g.StudioModel(modelname, (0, 0, 0), 0, bones, [], [],
                         [g.Sequence("idle", 30.0, g.STUDIO_LOOPING, 0, 0, [], 1, 0, 0, (0, 0, 0), 1, [[pose]])],
                         used_tex, [list(range(len(used_tex)))],
                         [g.BodyPart("arms", 1, [g.SubModel("arms", meshes)])], [])
    _write_and_compile(arms, outdir, modelname, studiomdl)
    return arms


# --- weapon conversion ----------------------------------------------------------

@dataclass
class ConvertReport:
    name: str
    scale: float
    mirrored: dict
    removed_textures: list
    bones: int


def convert_weapon(c: Canonical, src: str, outdir: str, modelname: str, studiomdl: str,
                   hand_words=DEFAULT_HAND_TEXTURE_WORDS, scale: float | None = None,
                   mirror: bool = False, muzzle_shift: dict | None = None) -> ConvertReport:
    m = g.read_mdl(src)
    if mirror:
        # left-handed sources: the mirrored hands then take the opposite canonical hand
        m = g.mirror_model(m)
    world = m.world_transforms(m.bind_pose())
    rigs, frames, sizes = {}, {}, []
    for side in "LR":
        rig = find_hand(m, side)
        if rig is None:
            raise ValueError(f"{src}: no {side} hand rig")
        f, s = anatomy(m, rig, world)
        rigs[side], frames[side] = rig, f
        sizes.append(s)
    s = scale if scale is not None else c.size / float(np.mean(sizes))

    # a hand whose thumb sits on the other side is mirrored: it shows the other hand
    mirrored = {side: thumb_side(rigs[side], world, frames[side]) != c.thumb[side] for side in "LR"}

    new_bones = [g.Bone(b.name, b.parent, b.flags, list(b.controllers),
                        [*(np.array(b.value[:3]) * s), *b.value[3:]], list(b.scale)) for b in m.bones]
    arm_offsets = []  # local transform of each arms_* bone under its weapon bone
    for side in "LR":
        target_side = ("R" if side == "L" else "L") if mirrored[side] else side
        for role in ROLES:
            t = rigs[target_side].bones[role]
            # world: target_world * O == canonical-anatomy-aligned frame
            A_t = world[t][:3, :3].T @ frames[target_side][role]
            A_c = c.model.world_transforms(c.model.bind_pose())[c.rigs[side].bones[role]][:3, :3].T @ c.frames[side][role]
            O = np.eye(4)
            O[:3, :3] = A_t @ A_c.T
            pos, ang = g.split_transform(O)
            new_bones.append(g.Bone(role_name(side, role), t, 0, [-1] * 6, [*pos, *ang], [1] * 6))
            arm_offsets.append((pos, ang))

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

    out = g.StudioModel(modelname, tuple(np.array(m.eyeposition) * s), m.flags, new_bones, m.controllers,
                        [g.Hitbox(h.bone, h.group, tuple(np.array(h.bbmin) * s), tuple(np.array(h.bbmax) * s))
                         for h in hitboxes],
                        sequences, m.textures, m.skinfamilies, bodyparts,
                        _attachments(m, s, muzzle_shift or {}))
    _write_and_compile(out, outdir, modelname, studiomdl, skip_textures=hand_tex)
    return ConvertReport(os.path.basename(src), s, mirrored, removed, len(new_bones))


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
