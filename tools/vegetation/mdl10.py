"""Minimal GoldSrc studio model (MDL v10) reader: reference-pose triangles, UVs, textures.

Only what the vegetation converter needs: bones posed at frame 0 of sequence 0, every body part's
first submodel, triangles (strips and fans expanded), per-vertex texel UVs, and 8-bit textures with
their palettes. Masked textures (flag 0x40) treat palette index 255 as transparent.
"""
import math
import struct

import numpy as np

STUDIO_NF_FLATSHADE = 0x0001
STUDIO_NF_CHROME = 0x0002
STUDIO_NF_FULLBRIGHT = 0x0004
STUDIO_NF_ADDITIVE = 0x0020
STUDIO_NF_MASKED = 0x0040


class Texture:
    def __init__(self, name, flags, width, height, indices, palette):
        self.name = name
        self.flags = flags
        self.width = width
        self.height = height
        self.indices = indices  # (h, w) uint8
        self.palette = palette  # (256, 3) uint8

    @property
    def masked(self):
        return bool(self.flags & STUDIO_NF_MASKED)

    def rgba(self):
        rgb = self.palette[self.indices]
        a = np.full(self.indices.shape, 255, np.uint8)
        if self.masked:
            a[self.indices == 255] = 0
        return np.dstack([rgb, a])


class Mesh:
    """Triangles of one texture: positions (n,3), uv texels (n,2), normals (n,3), tris (m,3)."""

    def __init__(self, texture, positions, uvs, normals, tris):
        self.texture = texture
        self.positions = positions
        self.uvs = uvs
        self.normals = normals
        self.tris = tris


def _angle_matrix(a):
    # HL AngleQuaternion order: R = Rz(a[2]) * Ry(a[1]) * Rx(a[0])
    cx, sx = math.cos(a[0]), math.sin(a[0])
    cy, sy = math.cos(a[1]), math.sin(a[1])
    cz, sz = math.cos(a[2]), math.sin(a[2])
    rx = np.array([[1, 0, 0], [0, cx, -sx], [0, sx, cx]])
    ry = np.array([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
    rz = np.array([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]])
    return rz @ ry @ rx


class Model:
    def __init__(self, path):
        self.path = path
        d = open(path, 'rb').read()
        self.data = d
        if d[:4] != b'IDST' or struct.unpack_from('<i', d, 4)[0] != 10:
            raise ValueError(f'{path}: not a v10 studio model')
        o = 8 + 64 + 4 + 12 * 5
        (self.flags, numbones, boneindex, _nbc, _bci, _nhb, _hbi, numseq, seqindex, _nsg, seqgroupindex,
         numtex, texindex, _texdata, numskinref, numskinfam, skinindex, numbp, bpindex) = struct.unpack_from('<19i', d, o)
        self.textures = []
        for i in range(numtex):
            to = texindex + i * 80
            name = d[to:to + 64].split(b'\0')[0].decode('latin-1')
            fl, w, h, idx = struct.unpack_from('<4i', d, to + 64)
            ind = np.frombuffer(d, np.uint8, w * h, idx).reshape(h, w)
            pal = np.frombuffer(d, np.uint8, 768, idx + w * h).reshape(256, 3)
            self.textures.append(Texture(name, fl, w, h, ind, pal))
        self.skinref = list(struct.unpack_from(f'<{numskinref}h', d, skinindex)) if numskinref else []
        self.bones = self._pose(numbones, boneindex, numseq, seqindex, seqgroupindex)
        self.meshes = self._read_meshes(numbp, bpindex)

    def _pose(self, numbones, boneindex, numseq, seqindex, seqgroupindex):
        d = self.data
        bones = []
        anim = None
        if numseq:
            animindex = struct.unpack_from('<i', d, seqindex + 124)[0]
            anim = animindex  # sequence group 0 lives in this file (Xash ignores the group's data field)
        for b in range(numbones):
            bo = boneindex + b * 112
            parent = struct.unpack_from('<i', d, bo + 32)[0]
            value = list(struct.unpack_from('<6f', d, bo + 32 + 8 + 24))
            scale = struct.unpack_from('<6f', d, bo + 32 + 8 + 48)
            if anim is not None:
                ao = anim + b * 12
                offs = struct.unpack_from('<6H', d, ao)
                for j in range(6):
                    if offs[j]:
                        # frame 0: first mstudioanimvalue_t is {valid,total}, the next is the value
                        v = struct.unpack_from('<h', d, ao + offs[j] + 2)[0]
                        value[j] += v * scale[j]
            m = np.eye(4)
            m[:3, :3] = _angle_matrix(value[3:6])
            m[:3, 3] = value[0:3]
            if parent >= 0:
                m = bones[parent] @ m
            bones.append(m)
        return bones

    def _read_meshes(self, numbp, bpindex):
        d = self.data
        out = []
        for b in range(numbp):
            bo = bpindex + b * 76
            nummodels, _base, modelindex = struct.unpack_from('<3i', d, bo + 64)
            if nummodels <= 0:
                continue
            mo = modelindex  # first submodel only
            nummesh, meshindex, numverts, vertinfo, vertindex, numnorms, norminfo, normindex = \
                struct.unpack_from('<8i', d, mo + 72)
            vb = np.frombuffer(d, np.uint8, numverts, vertinfo)
            vp = np.frombuffer(d, np.float32, numverts * 3, vertindex).reshape(-1, 3).astype(np.float64)
            nb = np.frombuffer(d, np.uint8, numnorms, norminfo)
            npn = np.frombuffer(d, np.float32, numnorms * 3, normindex).reshape(-1, 3).astype(np.float64)
            wp = np.empty_like(vp)
            for i in range(numverts):
                m = self.bones[vb[i]]
                wp[i] = m[:3, :3] @ vp[i] + m[:3, 3]
            wn = np.empty_like(npn)
            for i in range(numnorms):
                wn[i] = self.bones[nb[i]][:3, :3] @ npn[i]
            for k in range(nummesh):
                numtris, triindex, skinref, _nn, _ni = struct.unpack_from('<5i', d, meshindex + k * 20)
                tex = self.textures[self.skinref[skinref] if skinref < len(self.skinref) else skinref]
                pos, uv, nrm, tris = [], [], [], []
                p = triindex
                while True:
                    cnt = struct.unpack_from('<h', d, p)[0]
                    p += 2
                    if cnt == 0:
                        break
                    fan = cnt < 0
                    cnt = abs(cnt)
                    base = len(pos)
                    for i in range(cnt):
                        vi, ni, s, t = struct.unpack_from('<4h', d, p)
                        p += 8
                        pos.append(wp[vi])
                        nrm.append(wn[ni])
                        uv.append((s, t))
                    for i in range(cnt - 2):
                        if fan:
                            tris.append((base, base + i + 1, base + i + 2))
                        elif i % 2 == 0:
                            tris.append((base + i, base + i + 1, base + i + 2))
                        else:
                            tris.append((base + i + 1, base + i, base + i + 2))
                if tris:
                    out.append(Mesh(tex, np.array(pos), np.array(uv, np.float64), np.array(nrm), np.array(tris, np.int64)))
        return out

    def bounds(self):
        p = np.concatenate([m.positions for m in self.meshes])
        return p.min(0), p.max(0)
