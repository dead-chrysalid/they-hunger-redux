"""GoldSrc studio model (MDL v10) reader and SMD/QC writer.

Reads everything studiomdl needs to rebuild a model: bones, controllers,
hitboxes, attachments, sequences (decoded animation, events), body parts,
meshes, textures and skin families. Writes reference/animation SMDs, 8-bit
BMP textures and a QC, so a model can be decompiled, edited as data and
compiled again with the GoldSrc studiomdl.

Angles follow the studio convention: (rx, ry, rz) radians, R = Rz * Ry * Rx.
"""

from __future__ import annotations

import math
import os
import struct
from dataclasses import dataclass, field

import numpy as np

STUDIO_LOOPING = 0x0001

TEX_FLAGS = {
    0x0002: "flatshade",
    0x0004: "chrome",
    0x0008: "fullbright",
    0x0020: "additive",
    0x0040: "masked",
}

ACTIVITY_NAMES = {  # activity.h, the part view and weapon models use
    1: "ACT_IDLE",
    2: "ACT_GUARD",
    3: "ACT_WALK",
    4: "ACT_RUN",
    5: "ACT_FLY",
    6: "ACT_SWIM",
    7: "ACT_HOP",
    8: "ACT_LEAP",
    9: "ACT_FALL",
    10: "ACT_LAND",
    11: "ACT_STRAFE_LEFT",
    12: "ACT_STRAFE_RIGHT",
    13: "ACT_ROLL_LEFT",
    14: "ACT_ROLL_RIGHT",
    15: "ACT_TURN_LEFT",
    16: "ACT_TURN_RIGHT",
    17: "ACT_CROUCH",
    18: "ACT_CROUCHIDLE",
    19: "ACT_STAND",
    20: "ACT_USE",
    21: "ACT_SIGNAL1",
    22: "ACT_SIGNAL2",
    23: "ACT_SIGNAL3",
    24: "ACT_TWITCH",
    25: "ACT_COWER",
    26: "ACT_SMALL_FLINCH",
    27: "ACT_BIG_FLINCH",
    28: "ACT_RANGE_ATTACK1",
    29: "ACT_RANGE_ATTACK2",
    30: "ACT_MELEE_ATTACK1",
    31: "ACT_MELEE_ATTACK2",
    32: "ACT_RELOAD",
    33: "ACT_ARM",
    34: "ACT_DISARM",
}


def cstr(b: bytes) -> str:
    return b.split(b"\0")[0].decode("latin1")


# --- rotation helpers -------------------------------------------------------

def euler_to_matrix(a) -> np.ndarray:
    rx, ry, rz = a
    sx, cx = math.sin(rx), math.cos(rx)
    sy, cy = math.sin(ry), math.cos(ry)
    sz, cz = math.sin(rz), math.cos(rz)
    Rx = np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]])
    Ry = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
    Rz = np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]])
    return Rz @ Ry @ Rx


def matrix_to_euler(R: np.ndarray):
    """Inverse of euler_to_matrix: returns (rx, ry, rz)."""
    sy = -R[2, 0]
    sy = max(-1.0, min(1.0, sy))
    ry = math.asin(sy)
    if abs(sy) < 0.999999:
        rx = math.atan2(R[2, 1], R[2, 2])
        rz = math.atan2(R[1, 0], R[0, 0])
    else:  # gimbal lock: put everything into rz
        rx = 0.0
        rz = math.atan2(-R[0, 1], R[1, 1])
    return (rx, ry, rz)


def make_transform(pos, ang) -> np.ndarray:
    m = np.eye(4)
    m[:3, :3] = euler_to_matrix(ang)
    m[:3, 3] = pos
    return m


def split_transform(m: np.ndarray):
    return tuple(m[:3, 3]), matrix_to_euler(m[:3, :3])


def mirror_pose(v):
    """Bone value (px py pz rx ry rz) mirrored across the XZ plane (left/right)."""
    return (v[0], -v[1], v[2], -v[3], v[4], -v[5])


def mirror_model(m: "StudioModel") -> "StudioModel":
    """Left/right mirror of a model in its own space (Y negated).

    Every bone transform L becomes M L M with M = diag(1, -1, 1), which keeps
    rotations proper; geometry in bone space is mirrored and triangle winding
    reversed so faces still point outwards.
    """
    flip = lambda t: (t[0], -t[1], t[2])
    bones = [Bone(b.name, b.parent, b.flags, list(b.controllers), list(mirror_pose(b.value)), list(b.scale))
             for b in m.bones]
    sequences = []
    for q in m.sequences:
        frames = [[[mirror_pose(v) for v in pose] for pose in blend] for blend in q.frames]
        sequences.append(Sequence(q.name, q.fps, q.flags, q.activity, q.actweight, q.events, q.numframes,
                                  q.motiontype, q.motionbone, flip(q.linearmovement), q.numblends, frames))
    bodyparts = []
    for bp in m.bodyparts:
        models = []
        for sm in bp.models:
            meshes = []
            for me in sm.meshes:
                tris = [tuple(Vertex(v.bone, flip(v.pos), v.normal_bone, flip(v.normal), v.s, v.t)
                              for v in reversed(t)) for t in me.triangles]
                meshes.append(Mesh(me.skinref, tris))
            models.append(SubModel(sm.name, meshes))
        bodyparts.append(BodyPart(bp.name, bp.base, models))
    hitboxes = [Hitbox(h.bone, h.group, (h.bbmin[0], -h.bbmax[1], h.bbmin[2]), (h.bbmax[0], -h.bbmin[1], h.bbmax[2]))
                for h in m.hitboxes]
    return StudioModel(m.name, flip(m.eyeposition), m.flags, bones, m.controllers, hitboxes, sequences,
                       m.textures, m.skinfamilies, bodyparts,
                       [Attachment(a.name, a.type, a.bone, flip(a.org)) for a in m.attachments])


# --- data model ---------------------------------------------------------------

@dataclass
class Bone:
    name: str
    parent: int
    flags: int
    controllers: list
    value: list  # px py pz rx ry rz default pose
    scale: list


@dataclass
class Event:
    frame: int
    event: int
    type: int
    options: str


@dataclass
class Sequence:
    name: str
    fps: float
    flags: int
    activity: int
    actweight: int
    events: list
    numframes: int
    motiontype: int
    motionbone: int
    linearmovement: tuple
    numblends: int
    # frames[blend][frame][bone] = (px, py, pz, rx, ry, rz)
    frames: list = field(default_factory=list)


@dataclass
class Texture:
    name: str
    flags: int
    width: int
    height: int
    pixels: bytes
    palette: bytes


@dataclass
class Vertex:
    bone: int
    pos: tuple  # bone-local
    normal_bone: int
    normal: tuple
    s: int
    t: int


@dataclass
class Mesh:
    skinref: int
    triangles: list  # list of (Vertex, Vertex, Vertex)


@dataclass
class SubModel:
    name: str
    meshes: list


@dataclass
class BodyPart:
    name: str
    base: int
    models: list


@dataclass
class Attachment:
    name: str
    type: int
    bone: int
    org: tuple


@dataclass
class Hitbox:
    bone: int
    group: int
    bbmin: tuple
    bbmax: tuple


@dataclass
class Controller:
    bone: int
    type: int
    start: float
    end: float
    rest: int
    index: int


@dataclass
class StudioModel:
    name: str
    eyeposition: tuple
    flags: int
    bones: list
    controllers: list
    hitboxes: list
    sequences: list
    textures: list
    skinfamilies: list  # [family][skinref] = texture index
    bodyparts: list
    attachments: list

    def bone_index(self, name: str) -> int:
        for i, b in enumerate(self.bones):
            if b.name == name:
                return i
        return -1

    def world_transforms(self, pose) -> list:
        """pose[bone] = (px, py, pz, rx, ry, rz) -> list of 4x4 world matrices."""
        out = []
        for i, b in enumerate(self.bones):
            local = make_transform(pose[i][:3], pose[i][3:])
            out.append(local if b.parent < 0 else out[b.parent] @ local)
        return out

    def bind_pose(self) -> list:
        return [tuple(b.value) for b in self.bones]


# --- reader -------------------------------------------------------------------

def _decode_anim(data: bytes, panim: int, numbones: int, numframes: int, bones):
    """Decode one blend's mstudioanim_t array starting at panim."""
    frames = [[None] * numbones for _ in range(numframes)]
    for b in range(numbones):
        offsets = struct.unpack_from("<6H", data, panim + b * 12)
        channels = []
        for j in range(6):
            vals = [0.0] * numframes
            if offsets[j]:
                base = panim + b * 12 + offsets[j]
                for f in range(numframes):
                    k = f
                    p = base
                    while True:
                        valid, total = data[p], data[p + 1]
                        if total == 0:
                            break
                        if total > k:
                            break
                        k -= total
                        p += (valid + 1) * 2
                    valid = data[p]
                    if valid > k:
                        v = struct.unpack_from("<h", data, p + (k + 1) * 2)[0]
                    else:
                        v = struct.unpack_from("<h", data, p + valid * 2)[0]
                    vals[f] = v
            channels.append(vals)
        bone = bones[b]
        for f in range(numframes):
            frames[f][b] = tuple(bone.value[j] + channels[j][f] * bone.scale[j] for j in range(6))
    return frames


def read_mdl(path: str) -> StudioModel:
    data = open(path, "rb").read()
    ident, version = struct.unpack_from("<4si", data, 0)
    if ident != b"IDST" or version != 10:
        raise ValueError(f"{path}: not a GoldSrc MDL v10 ({ident!r} {version})")
    name = cstr(data[8:72])
    eyeposition = struct.unpack_from("<3f", data, 76)
    flags = struct.unpack_from("<i", data, 136)[0]
    (numbones, boneindex, numbc, bcindex, numhb, hbindex, numseq, seqindex,
     numseqgroups, seqgroupindex, numtex, texindex, texdataindex, numskinref,
     numskinfam, skinindex, numbp, bpindex, numatt, attindex) = struct.unpack_from("<20i", data, 140)

    bones = []
    for i in range(numbones):
        o = boneindex + i * 112
        bname = cstr(data[o:o + 32])
        parent, bflags = struct.unpack_from("<2i", data, o + 32)
        ctl = list(struct.unpack_from("<6i", data, o + 40))
        value = list(struct.unpack_from("<6f", data, o + 64))
        scale = list(struct.unpack_from("<6f", data, o + 88))
        bones.append(Bone(bname, parent, bflags, ctl, value, scale))

    controllers = []
    for i in range(numbc):
        o = bcindex + i * 24
        bone, typ, start, end, rest, index = struct.unpack_from("<2i2f2i", data, o)
        controllers.append(Controller(bone, typ, start, end, rest, index))

    hitboxes = []
    for i in range(numhb):
        o = hbindex + i * 32
        bone, group = struct.unpack_from("<2i", data, o)
        hitboxes.append(Hitbox(bone, group, struct.unpack_from("<3f", data, o + 8),
                               struct.unpack_from("<3f", data, o + 20)))

    groups = []
    for i in range(numseqgroups):
        o = seqgroupindex + i * 104
        groups.append((cstr(data[o:o + 32]), cstr(data[o + 32:o + 96]),
                       struct.unpack_from("<i", data, o + 100)[0]))

    sequences = []
    for i in range(numseq):
        o = seqindex + i * 176
        label = cstr(data[o:o + 32])
        fps, sflags, activity, actweight, numevents, eventindex, numframes = struct.unpack_from("<f6i", data, o + 32)
        motiontype, motionbone = struct.unpack_from("<2i", data, o + 68)
        linear = struct.unpack_from("<3f", data, o + 76)
        numblends, animindex = struct.unpack_from("<2i", data, o + 120)
        seqgroup = struct.unpack_from("<i", data, o + 156)[0]
        events = []
        for e in range(numevents):
            eo = eventindex + e * 76
            frame, ev, typ = struct.unpack_from("<3i", data, eo)
            events.append(Event(frame, ev, typ, cstr(data[eo + 12:eo + 76])))
        if seqgroup != 0:
            raise ValueError(f"{path}: sequence {label} is in an external group")
        base = groups[0][2] + animindex if groups else animindex
        seq = Sequence(label, fps, sflags, activity, actweight, events, numframes,
                       motiontype, motionbone, linear, numblends)
        for blend in range(numblends):
            seq.frames.append(_decode_anim(data, base + blend * numbones * 12, numbones, numframes, bones))
        sequences.append(seq)

    textures = []
    for i in range(numtex):
        o = texindex + i * 80
        tname = cstr(data[o:o + 64])
        tflags, w, h, index = struct.unpack_from("<4i", data, o + 64)
        pixels = data[index:index + w * h]
        palette = data[index + w * h:index + w * h + 768]
        textures.append(Texture(tname, tflags, w, h, pixels, palette))

    skinfamilies = []
    for f in range(numskinfam):
        skinfamilies.append(list(struct.unpack_from(f"<{numskinref}h", data, skinindex + f * numskinref * 2)))

    bodyparts = []
    for i in range(numbp):
        o = bpindex + i * 76
        bpname = cstr(data[o:o + 64])
        nummodels, base, modelindex = struct.unpack_from("<3i", data, o + 64)
        models = []
        for m in range(nummodels):
            mo = modelindex + m * 112
            mname = cstr(data[mo:mo + 64])
            (typ, radius, nummesh, meshindex, numverts, vertinfoindex, vertindex,
             numnorms, norminfoindex, normindex, numgroups, groupindex) = struct.unpack_from("<if10i", data, mo + 64)
            vbone = data[vertinfoindex:vertinfoindex + numverts]
            nbone = data[norminfoindex:norminfoindex + numnorms]
            verts = [struct.unpack_from("<3f", data, vertindex + k * 12) for k in range(numverts)]
            norms = [struct.unpack_from("<3f", data, normindex + k * 12) for k in range(numnorms)]
            meshes = []
            for k in range(nummesh):
                me = meshindex + k * 20
                numtris, triindex, skinref, _, _ = struct.unpack_from("<5i", data, me)
                tris = []
                p = triindex
                while True:
                    count = struct.unpack_from("<h", data, p)[0]
                    p += 2
                    if count == 0:
                        break
                    fan = count < 0
                    count = abs(count)
                    strip = []
                    for _ in range(count):
                        vi, ni, s, t = struct.unpack_from("<4h", data, p)
                        p += 8
                        strip.append(Vertex(vbone[vi], verts[vi], nbone[ni], norms[ni], s, t))
                    for j in range(2, count):
                        if fan:
                            tri = (strip[0], strip[j - 1], strip[j])
                        elif j % 2:
                            tri = (strip[j - 1], strip[j - 2], strip[j])
                        else:
                            tri = (strip[j - 2], strip[j - 1], strip[j])
                        # GoldSrc strips wind the other way round from SMD triangles
                        tris.append((tri[2], tri[1], tri[0]))
                meshes.append(Mesh(skinref, tris))
            models.append(SubModel(mname, meshes))
        bodyparts.append(BodyPart(bpname, base, models))

    attachments = []
    for i in range(numatt):
        o = attindex + i * 88
        aname = cstr(data[o:o + 32])
        typ, bone = struct.unpack_from("<2i", data, o + 32)
        attachments.append(Attachment(aname, typ, bone, struct.unpack_from("<3f", data, o + 40)))

    return StudioModel(name, eyeposition, flags, bones, controllers, hitboxes, sequences,
                       textures, skinfamilies, bodyparts, attachments)


# --- writers ------------------------------------------------------------------

def _fmt(v: float) -> str:
    s = f"{v:.6f}"
    return "0.000000" if s == "-0.000000" else s


def write_skeleton(f, bones, pose_frames):
    f.write("version 1\nnodes\n")
    for i, b in enumerate(bones):
        f.write(f'{i} "{b.name}" {b.parent}\n')
    f.write("end\nskeleton\n")
    for t, pose in enumerate(pose_frames):
        f.write(f"time {t}\n")
        for i, v in enumerate(pose):
            f.write(f"{i} " + " ".join(_fmt(x) for x in v) + "\n")
    f.write("end\n")


def texture_file_name(tex: Texture) -> str:
    base = os.path.splitext(tex.name)[0]
    return base + ".bmp"


def write_reference_smd(path, model: StudioModel, submodel: SubModel, skin_textures=None):
    """Triangles in model space at the bind pose. skin_textures maps skinref -> Texture."""
    world = model.world_transforms(model.bind_pose())
    skin_textures = skin_textures or {}
    with open(path, "w", newline="\n") as f:
        write_skeleton(f, model.bones, [model.bind_pose()])
        f.write("triangles\n")
        for mesh in submodel.meshes:
            tex = model.textures[model.skinfamilies[0][mesh.skinref]] if model.skinfamilies else model.textures[mesh.skinref]
            tex = skin_textures.get(mesh.skinref, tex)
            for tri in mesh.triangles:
                f.write(texture_file_name(tex) + "\n")
                for v in tri:
                    m = world[v.bone]
                    p = m[:3, :3] @ np.array(v.pos) + m[:3, 3]
                    nm = world[v.normal_bone][:3, :3] @ np.array(v.normal)
                    u = v.s / tex.width
                    vv = 1.0 - v.t / tex.height
                    f.write(f"{v.bone} " + " ".join(_fmt(x) for x in (*p, *nm)) + f" {_fmt(u)} {_fmt(vv)}\n")
        f.write("end\n")


_ROOT_UNROTATE = make_transform((0, 0, 0), (0, 0, -math.pi / 2))


def write_animation_smd(path, bones, frames):
    """GoldSrc studiomdl turns animation roots by +90 degrees about Z (its default
    $origin rotation; reference meshes are left alone), so pre-rotate roots by -90."""
    out = []
    for pose in frames:
        fixed = list(pose)
        for i, b in enumerate(bones):
            if b.parent < 0:
                pos, ang = split_transform(_ROOT_UNROTATE @ make_transform(pose[i][:3], pose[i][3:]))
                fixed[i] = (*pos, *ang)
        out.append(fixed)
    with open(path, "w", newline="\n") as f:
        write_skeleton(f, bones, out)


def write_bmp(path, tex: Texture):
    w, h = tex.width, tex.height
    row = (w + 3) & ~3
    header_size = 14 + 40 + 1024
    size = header_size + row * h
    out = bytearray()
    out += struct.pack("<2sIHHI", b"BM", size, 0, 0, header_size)
    out += struct.pack("<IiiHHIIiiII", 40, w, h, 1, 8, 0, row * h, 2835, 2835, 256, 256)
    pal = tex.palette
    for i in range(256):
        r, g, b = pal[i * 3:i * 3 + 3]
        out += bytes((b, g, r, 0))
    for y in range(h - 1, -1, -1):
        line = tex.pixels[y * w:(y + 1) * w]
        out += line + b"\0" * (row - w)
    open(path, "wb").write(out)


def decompile(model: StudioModel, outdir: str, modelname: str):
    """Write SMDs, BMPs and a QC that rebuilds the model as-is."""
    os.makedirs(outdir, exist_ok=True)
    for tex in model.textures:
        write_bmp(os.path.join(outdir, texture_file_name(tex)), tex)
    ref_files = {}
    for bp in model.bodyparts:
        for sm in bp.models:
            if not sm.meshes:
                continue
            fname = f"ref_{sm.name}.smd"
            write_reference_smd(os.path.join(outdir, fname), model, sm)
            ref_files[id(sm)] = fname
    for seq in model.sequences:
        for blend, frames in enumerate(seq.frames):
            write_animation_smd(os.path.join(outdir, f"seq_{seq.name}{'' if blend == 0 else '_b' + str(blend)}.smd"), model.bones, frames)
    write_qc(model, os.path.join(outdir, "model.qc"), modelname, ref_files)


def write_qc(model: StudioModel, path, modelname, ref_files, extra=""):
    lines = [f'$modelname "{modelname}"', '$cd "."', '$cdtexture "."', "$scale 1.0", ""]
    lines.append("$eyeposition " + " ".join(_fmt(x) for x in model.eyeposition))
    if model.flags:
        lines.append(f"$flags {model.flags}")
    lines.append("")
    for bp in model.bodyparts:
        lines.append(f'$bodygroup "{bp.name}"')
        lines.append("{")
        for sm in bp.models:
            if id(sm) in ref_files:
                lines.append(f'\tstudio "{os.path.splitext(ref_files[id(sm)])[0]}"')
            else:
                lines.append("\tblank")
        lines.append("}")
    lines.append("")
    used = {(model.skinfamilies[0][me.skinref] if model.skinfamilies else me.skinref)
            for bp in model.bodyparts for sm in bp.models for me in sm.meshes}
    for ti, tex in enumerate(model.textures):
        if ti not in used:
            continue
        for bit, mode in TEX_FLAGS.items():
            if tex.flags & bit:
                lines.append(f'$texrendermode "{texture_file_name(tex)}" "{mode}"')
    if len(model.skinfamilies) > 1 and any(
            fam[i] != model.skinfamilies[0][i] and model.skinfamilies[0][i] in used
            for fam in model.skinfamilies for i in range(len(fam))):
        refs = model.skinfamilies[0]
        varying = [i for i in range(len(refs)) if refs[i] in used and any(fam[i] != refs[i] for fam in model.skinfamilies)]
        lines.append("$texturegroup skinfamilies")
        lines.append("{")
        for fam in model.skinfamilies:
            lines.append("\t{ " + " ".join(f'"{texture_file_name(model.textures[fam[i]])}"' for i in varying) + " }")
        lines.append("}")
    for c in model.controllers:
        types = {0x1: "X", 0x2: "Y", 0x4: "Z", 0x8: "XR", 0x10: "YR", 0x20: "ZR"}
        lines.append(f'$controller {c.index} "{model.bones[c.bone].name}" {types.get(c.type & 0x3f, "XR")} {c.start} {c.end}')
    for i, a in enumerate(model.attachments):
        lines.append(f'$attachment {i} "{model.bones[a.bone].name}" ' + " ".join(_fmt(x) for x in a.org))
    for h in model.hitboxes:
        lines.append(f'$hbox {h.group} "{model.bones[h.bone].name}" ' + " ".join(_fmt(x) for x in (*h.bbmin, *h.bbmax)))
    lines.append("")
    if extra:
        lines.append(extra)
    for seq in model.sequences:
        files = [f"seq_{seq.name}{'' if b == 0 else '_b' + str(b)}" for b in range(len(seq.frames))]
        opts = [f"fps {seq.fps:g}"]
        if seq.flags & STUDIO_LOOPING:
            opts.append("loop")
        if seq.activity in ACTIVITY_NAMES:
            opts.append(f"{ACTIVITY_NAMES[seq.activity]} {seq.actweight}")
        body = " ".join(f'"{x}"' for x in files) + " " + " ".join(opts)
        if seq.events:
            lines.append(f'$sequence "{seq.name}" {body} {{')
            for e in seq.events:
                lines.append(f'\t{{ event {e.event} {e.frame} "{e.options}" }}')
            lines.append("}")
        else:
            lines.append(f'$sequence "{seq.name}" {body}')
    open(path, "w", newline="\n").write("\n".join(lines) + "\n")


if __name__ == "__main__":
    import sys
    m = read_mdl(sys.argv[1])
    decompile(m, sys.argv[2], os.path.basename(sys.argv[1]))
    print(f"{m.name}: {len(m.bones)} bones, {len(m.sequences)} sequences, "
          f"{sum(len(me.triangles) for bp in m.bodyparts for sm in bp.models for me in sm.meshes)} triangles")
