"""Minimal GoldSrc BSP v30 reader: entities, textures, faces with world-space polygons."""
import struct, math, re

LUMP_ENTITIES, LUMP_PLANES, LUMP_TEXTURES, LUMP_VERTICES, LUMP_VISIBILITY, LUMP_NODES, \
LUMP_TEXINFO, LUMP_FACES, LUMP_LIGHTING, LUMP_CLIPNODES, LUMP_LEAVES, LUMP_MARKSURFACES, \
LUMP_EDGES, LUMP_SURFEDGES, LUMP_MODELS = range(15)

class Bsp:
    def __init__(self, path):
        d = open(path, 'rb').read()
        self.data = d
        ver = struct.unpack_from('<i', d, 0)[0]
        assert ver == 30, ver
        self.lumps = [struct.unpack_from('<ii', d, 4 + 8 * i) for i in range(15)]
        self._parse()

    def lump(self, i):
        o, l = self.lumps[i]
        return self.data[o:o + l]

    def _parse(self):
        d = self.data
        ent = self.lump(LUMP_ENTITIES).decode('latin-1', 'replace')
        self.entities = []
        for block in re.findall(r'\{([^}]*)\}', ent):
            e = dict(re.findall(r'"([^"]*)"\s*"([^"]*)"', block))
            self.entities.append(e)
        pl = self.lump(LUMP_PLANES)
        self.planes = [struct.unpack_from('<4fi', pl, i * 20) for i in range(len(pl) // 20)]
        vx = self.lump(LUMP_VERTICES)
        self.vertices = [struct.unpack_from('<3f', vx, i * 12) for i in range(len(vx) // 12)]
        ed = self.lump(LUMP_EDGES)
        self.edges = [struct.unpack_from('<2H', ed, i * 4) for i in range(len(ed) // 4)]
        se = self.lump(LUMP_SURFEDGES)
        self.surfedges = struct.unpack_from('<%di' % (len(se) // 4), se, 0)
        ti = self.lump(LUMP_TEXINFO)
        self.texinfo = [struct.unpack_from('<8fii', ti, i * 40) for i in range(len(ti) // 40)]
        tx = self.lump(LUMP_TEXTURES)
        o = self.lumps[LUMP_TEXTURES][0]
        n = struct.unpack_from('<i', tx, 0)[0]
        offs = struct.unpack_from('<%di' % n, tx, 4)
        self.textures = []
        for off in offs:
            if off < 0:
                self.textures.append(('', 0, 0)); continue
            name, w, h = struct.unpack_from('<16sII', tx, off)
            self.textures.append((name.split(b'\0')[0].decode('latin-1').lower(), w, h))
        fc = self.lump(LUMP_FACES)
        self.faces = [struct.unpack_from('<HHiHH4Bi', fc, i * 20) for i in range(len(fc) // 20)]
        md = self.lump(LUMP_MODELS)
        self.models = [struct.unpack_from('<9f4i3i', md, i * 64) for i in range(len(md) // 64)]

    def face_polygon(self, fi):
        f = self.faces[fi]
        first, num = f[2], f[3]
        pts = []
        for k in range(num):
            e = self.surfedges[first + k]
            v = self.edges[e][0] if e >= 0 else self.edges[-e][1]
            pts.append(self.vertices[v])
        return pts

    def face_texture(self, fi):
        ti = self.texinfo[self.faces[fi][4]]
        return self.textures[ti[8]][0]

    def face_normal(self, fi):
        f = self.faces[fi]
        n = self.planes[f[0]][:3]
        return (-n[0], -n[1], -n[2]) if f[1] else n

    def model_faces(self, mi):
        m = self.models[mi]
        first, num = m[14], m[15]
        return range(first, first + num)

def poly_area(pts):
    if len(pts) < 3: return 0.0
    ax = ay = az = 0.0
    p0 = pts[0]
    for i in range(1, len(pts) - 1):
        a = [pts[i][k] - p0[k] for k in range(3)]
        b = [pts[i + 1][k] - p0[k] for k in range(3)]
        ax += a[1] * b[2] - a[2] * b[1]; ay += a[2] * b[0] - a[0] * b[2]; az += a[0] * b[1] - a[1] * b[0]
    return 0.5 * math.sqrt(ax * ax + ay * ay + az * az)
