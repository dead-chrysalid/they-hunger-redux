"""Scene light maintenance for the hybrid renderer.

Scene lights live in rt/scenes/<map>/<map>.gltf: extras.rt_editor_lights is what the game and the
F10 editor use (intensity in lumens); KHR_lights_punctual mirrors it (candela = lumens / 4pi).

  audit       classify every light (sun, fill, fixture, other) and show the intensity spread
  normalize   scale lamp/other lights once (fill lights, sun and the lights you retuned stay)
  fixtures    place one light per fixture (connected patch of a light texture, see fixtures.json)
              and drop the hand-placed lights sitting on those fixtures

Fill light = 'ambient' 1, or 'ambient' unset and more than 40 units from visible geometry
(same rule as the RTGL1 importer). Retuned light = new, or intensity changed, since the
path-traced era (content commit --base). Both 'normalize' and 'fixtures' write a report.
"""
from __future__ import annotations

import argparse
import collections
import hashlib
import json
import math
import os
import struct
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
FOURPI = 4.0 * math.pi
FILL_DISTANCE = 40.0
NEAR_FIXTURE = 16.0
INVISIBLE = {'aaatrigger', 'clip', 'null', 'origin', 'sky', 'hint', 'skip', 'bevel', 'nodraw'}
FIXTURE_NAME = 'Fixture '


GENERATED_IDS: set = set()  # ids this tool placed (tools/lighting/state.json), filled in main()


def is_fixture_light(l: dict) -> bool:
    # by id: F10 renames lights on save, the id survives
    return l.get('rt_editor_id') in GENERATED_IDS


# ---------------------------------------------------------------- BSP

@dataclass
class Face:
    tex: str
    verts: np.ndarray
    model: int
    normal: np.ndarray = field(default=None)
    area: float = 0.0
    center: np.ndarray = field(default=None)

    def __post_init__(self):
        v = self.verts
        n = np.zeros(3)
        for i in range(1, len(v) - 1):
            n += np.cross(v[i] - v[0], v[i + 1] - v[0])
        a = np.linalg.norm(n)
        self.area = 0.5 * a
        self.normal = n / a if a > 1e-6 else np.zeros(3)
        self.center = v.mean(0)


def parse_entities(text: str) -> list[dict]:
    ents, cur = [], None
    for line in text.splitlines():
        line = line.strip()
        if line == '{':
            cur = {}
        elif line == '}':
            if cur is not None:
                ents.append(cur)
            cur = None
        elif cur is not None and line.startswith('"'):
            parts = line.split('"')
            if len(parts) >= 4:
                cur[parts[1]] = parts[3]
    return ents


class Bsp:
    def __init__(self, path: Path):
        d = path.read_bytes()
        self.data = d
        lumps = [struct.unpack_from('<ii', d, 4 + 8 * i) for i in range(15)]
        lump = lambda i: d[lumps[i][0]:lumps[i][0] + lumps[i][1]]
        self.entities = parse_entities(lump(0).split(b'\0')[0].decode('latin1'))
        verts = np.frombuffer(lump(3), dtype='<f4').reshape(-1, 3).astype(np.float64)
        edges = np.frombuffer(lump(12), dtype='<u2').reshape(-1, 2)
        sedges = np.frombuffer(lump(13), dtype='<i4')
        texinfo, tex = lump(6), lump(2)
        self.tex_lump_offset = lumps[2][0]
        nt = struct.unpack_from('<i', tex, 0)[0]
        self.tex_offsets = struct.unpack_from('<%di' % nt, tex, 4)
        names = [tex[o:o + 16].split(b'\0')[0].decode('latin1').lower() if o >= 0 else '?' for o in self.tex_offsets]
        faces = lump(7)
        planes = np.frombuffer(lump(1), dtype=np.dtype([('n', '<f4', 3), ('d', '<f4'), ('t', '<i4')]))['n'].astype(np.float64)
        models = lump(14)
        face_model = {}
        for m in range(len(models) // 64):
            first, num = struct.unpack_from('<ii', models, m * 64 + 56)
            for f in range(first, first + num):
                face_model[f] = m
        self.planes = planes
        self.nodes = [struct.unpack_from('<ihh', lump(5), i * 24) for i in range(len(lump(5)) // 24)]
        self.leaf_contents = [struct.unpack_from('<i', lump(10), i * 28)[0] for i in range(len(lump(10)) // 28)]
        self.plane_d = np.frombuffer(lump(1), dtype=np.dtype([('n', '<f4', 3), ('d', '<f4'), ('t', '<i4')]))['d'].astype(np.float64)
        self.head = struct.unpack_from('<i', models, 36)[0]
        self.faces: list[Face] = []
        for i in range(len(faces) // 20):
            pl, side, fe, ne, ti = struct.unpack_from('<HHiHH', faces, i * 20)
            mip = struct.unpack_from('<i', texinfo, ti * 40 + 32)[0]
            vs = []
            for k in range(fe, fe + ne):
                e = sedges[k]
                vs.append(verts[edges[e][0]] if e >= 0 else verts[edges[-e][1]])
            face = Face(names[mip], np.array(vs), face_model.get(i, 0))
            # the winding is clockwise seen from the front: take the facing from the plane
            pn = planes[pl] * (-1.0 if side else 1.0)
            if face.normal.any() and np.dot(face.normal, pn) < 0:
                face.normal = -face.normal
            self.faces.append(face)
        self.model_class = {0: 'worldspawn'}
        self.model_entity = {0: {}}
        for e in self.entities:
            m = e.get('model', '')
            if m.startswith('*'):
                self.model_class[int(m[1:])] = e.get('classname', '')
                self.model_entity[int(m[1:])] = e

    def solid(self, p) -> bool:
        """Is the point inside world solid (hull 0 of the world model)?"""
        n = self.head
        while n >= 0:
            pl, c0, c1 = self.nodes[n]
            n = c0 if np.dot(self.planes[pl], p) - self.plane_d[pl] >= 0 else c1
        return self.leaf_contents[-n - 1] == -2

    def clear_path(self, a, b, step: float = 2.0) -> bool:
        a, b = np.asarray(a, float), np.asarray(b, float)
        n = max(int(np.linalg.norm(b - a) / step), 1)
        return not any(self.solid(a + (b - a) * (i / n)) for i in range(n + 1))

    INVISIBLE = ('aaatrigger', 'clip', 'null', 'origin', 'hint', 'skip', 'bevel')

    def opaque(self, f: 'Face') -> bool:
        """Does the face block light? World and solid-rendered brush entities do; additive and
        texture-alpha brushes (glass, glows), triggers and tool textures do not."""
        if f.tex.lower() in self.INVISIBLE:
            return False
        if f.model == 0:
            return True
        if self.model_class.get(f.model, '').startswith('trigger_'):
            return False
        return self.model_entity.get(f.model, {}).get('rendermode', '0') in ('0', '4')

    def _face_arrays(self):
        if getattr(self, '_fa', None) is None:
            lo = np.array([f.verts.min(0) for f in self.faces])
            hi = np.array([f.verts.max(0) for f in self.faces])
            nn = np.array([f.normal for f in self.faces])
            dd = np.array([float(np.dot(f.normal, f.verts[0])) for f in self.faces])
            op = np.array([self.opaque(f) for f in self.faces])
            # what stops light: not alpha-tested brushes either (grates, grilles, foliage cards)
            lt = op & np.array([f.model == 0 or self.model_entity.get(f.model, {}).get('rendermode', '0') == '0'
                                for f in self.faces])
            self._fa = (lo, hi, nn, dd, op, lt)
        return self._fa

    def segment_hit(self, a, b, skip=frozenset(), light: bool = False) -> float | None:
        """Fraction along a->b where the segment first hits an opaque face (not in skip, a set
        of face ids), or None."""
        a, b = np.asarray(a, float), np.asarray(b, float)
        lo, hi, nn, dd, op, lt = self._face_arrays()
        smin, smax = np.minimum(a, b) - 0.01, np.maximum(a, b) + 0.01
        cand = np.where((lt if light else op) & np.all(lo <= smax, 1) & np.all(hi >= smin, 1))[0]
        best = None
        d = b - a
        for c in cand:
            f = self.faces[c]
            if id(f) in skip:
                continue
            den = float(np.dot(nn[c], d))
            if abs(den) < 1e-9:
                continue
            t = (dd[c] - float(np.dot(nn[c], a))) / den
            if t < 0.0 or t > 1.0 or (best is not None and t >= best):
                continue
            q = a + d * t
            v = f.verts
            e = np.roll(v, -1, axis=0) - v
            side = np.einsum('ij,j->i', np.cross(e, q - v), nn[c])
            if np.all(side >= -1e-3) or np.all(side <= 1e-3):
                best = t
        return best

    def texture_pixels(self, name: str, wads: list[Path]):
        """RGB texels of a texture, from the BSP or the WADs (None if unknown)."""
        for off in self.tex_offsets:
            if off < 0:
                continue
            n, px = _miptex(self.data, self.tex_lump_offset + off)
            if n == name and px is not None:
                return px  # embedded in the BSP; otherwise the BSP only names it and a WAD has it
        for w in wads:
            for n, px in _wad_textures(w):
                if n == name:
                    return px
        return None


def _miptex(d: bytes, o: int):
    name = d[o:o + 16].split(b'\0')[0].decode('latin1').lower()
    w, h = struct.unpack_from('<II', d, o + 16)
    off0 = struct.unpack_from('<I', d, o + 24)[0]
    if off0 == 0 or w == 0 or h == 0:
        return name, None
    px = np.frombuffer(d, dtype=np.uint8, count=w * h, offset=o + off0)
    po = o + off0 + w * h + (w // 2) * (h // 2) + (w // 4) * (h // 4) + (w // 8) * (h // 8) + 2
    pal = np.frombuffer(d, dtype=np.uint8, count=768, offset=po).reshape(256, 3)
    rgb = pal[px].astype(np.float64)
    if name.startswith('{'):
        rgb = rgb[px != 255]
    return name, rgb


_wad_cache: dict[Path, list] = {}


def _wad_textures(path: Path):
    if path not in _wad_cache:
        d = path.read_bytes()
        n, o = struct.unpack_from('<4xii', d, 0)
        out = []
        for i in range(n):
            fo, _, _, t = struct.unpack_from('<iiiB', d, o + i * 32)
            if t == 0x43:
                name, px = _miptex(d, fo)
                if px is not None:
                    out.append((name, px))
        _wad_cache[path] = out
    return _wad_cache[path]


def point_poly_distance(p: np.ndarray, f: Face) -> float:
    vs, n = f.verts, f.normal
    if not n.any():
        return float(np.linalg.norm(p - f.center))
    h = np.dot(p - f.center, n)
    q = p - h * n
    inside = all(np.dot(np.cross(vs[(i + 1) % len(vs)] - vs[i], q - vs[i]), n) >= -1e-3 for i in range(len(vs)))
    if inside:
        return abs(h)
    best = 1e18
    for i in range(len(vs)):
        a, b = vs[i], vs[(i + 1) % len(vs)]
        ab = b - a
        t = np.clip(np.dot(p - a, ab) / max(np.dot(ab, ab), 1e-9), 0, 1)
        best = min(best, float(np.linalg.norm(p - (a + t * ab))))
    return best


class FaceIndex:
    def __init__(self, faces: list[Face]):
        self.faces = faces
        self.centers = np.array([f.center for f in faces])
        self.radii = np.array([np.linalg.norm(f.verts - f.center, axis=1).max() for f in faces])

    def nearest(self, p, limit: float, skip=lambda f: False):
        cand = np.where(np.linalg.norm(self.centers - p, axis=1) < self.radii + limit)[0]
        best = (1e18, None)
        for c in cand:
            f = self.faces[c]
            if skip(f):
                continue
            d = point_poly_distance(p, f)
            if d < best[0]:
                best = (d, f)
        return best


# ---------------------------------------------------------------- scenes

class Scene:
    def __init__(self, path: Path):
        self.path = path
        self.gltf = json.loads(path.read_text(encoding='utf-8'))
        self.lights: list[dict] = self.gltf.setdefault('extras', {}).setdefault('rt_editor_lights', [])

    @property
    def editor_owned(self) -> bool:
        """Lights are in extras.rt_editor_lights (the importer then ignores the KHR nodes)."""
        e = self.gltf.get('extras', {})
        return bool(e.get('rt_suppress_original_lights')) and 'rt_editor_lights' in e

    def save(self):
        """Writes extras.rt_editor_lights and brings the KHR_lights_punctual mirror in line, in place:
        matching lights get the new intensity/colour/name, removed ones go, new ones are appended.
        Every other node is left as it is."""
        if not self.editor_owned:
            raise RuntimeError(f'{self.path}: lights are not editor-owned; not writing')
        g = self.gltf
        khr = g.setdefault('extensions', {}).setdefault('KHR_lights_punctual', {}).setdefault('lights', [])
        nodes = g['nodes']
        wanted = {l['rt_editor_id']: l for l in self.lights}

        def khr_entry(l, old=None):
            e = dict(old) if old else {'name': l['name']}
            e['name'] = l['name']
            new_color = [c / 255.0 for c in l['color']]
            if not old or [round(c * 255) for c in old.get('color', [])] != list(l['color']):
                e['color'] = new_color
            new_i = l['intensity'] if l['type'] == 'directional' else l['intensity'] / FOURPI
            if not old or abs(old.get('intensity', 0) - new_i) > 1e-4 * max(new_i, 1):
                e['intensity'] = new_i
            e['type'] = l['type']
            ex = dict(e.get('extras', {}))
            for k in ('rt_editor_id', 'rt_source_radius', 'rt_angular_diameter_degrees', 'lightstyle', 'isVolumetric', 'ambient'):
                if k in l:
                    ex[k] = l[k]
            e['extras'] = ex
            return e

        # light nodes by editor id
        light_nodes = {}
        for ni, n in enumerate(nodes):
            ext = n.get('extensions', {}).get('KHR_lights_punctual')
            if ext is not None:
                lid = n.get('extras', {}).get('rt_editor_id') or khr[ext['light']].get('extras', {}).get('rt_editor_id')
                light_nodes[lid] = ni
        # drop nodes (and their KHR lights) that are no longer wanted
        drop_nodes = {ni for lid, ni in light_nodes.items() if lid not in wanted}
        drop_lights = {nodes[ni]['extensions']['KHR_lights_punctual']['light'] for ni in drop_nodes}
        light_remap, kept = {}, []
        for li, l in enumerate(khr):
            if li not in drop_lights:
                light_remap[li] = len(kept)
                kept.append(l)
        node_remap, new_nodes = {}, []
        for ni, n in enumerate(nodes):
            if ni in drop_nodes:
                continue
            node_remap[ni] = len(new_nodes)
            ext = n.get('extensions', {}).get('KHR_lights_punctual')
            if ext is not None:
                ext['light'] = light_remap[ext['light']]
            new_nodes.append(n)
        for n in new_nodes:
            if 'children' in n:
                n['children'] = [node_remap[c] for c in n['children'] if c in node_remap]
        for sc in g.get('scenes', []):
            sc['nodes'] = [node_remap[c] for c in sc['nodes'] if c in node_remap]
        khr[:] = kept
        g['nodes'] = new_nodes
        # update or append
        present = {}
        for ni, n in enumerate(new_nodes):
            ext = n.get('extensions', {}).get('KHR_lights_punctual')
            if ext is not None:
                present[n.get('extras', {}).get('rt_editor_id') or khr[ext['light']].get('extras', {}).get('rt_editor_id')] = (ni, ext['light'])
        root = next((ni for ni, n in enumerate(new_nodes) if n.get('name') == 'rtgl1_main_root'), None)
        for l in self.lights:
            if l['rt_editor_id'] in present:
                ni, li = present[l['rt_editor_id']]
                khr[li] = khr_entry(l, khr[li])
                new_nodes[ni]['name'] = l['name']
                continue
            khr.append(khr_entry(l))
            node = {'extensions': {'KHR_lights_punctual': {'light': len(khr) - 1}}, 'name': l['name']}
            if l['type'] != 'directional':
                node['translation'] = l['position']
            node['extras'] = {'rt_editor_id': l['rt_editor_id']}
            new_nodes.append(node)
            if root is not None:
                new_nodes[root].setdefault('children', []).append(len(new_nodes) - 1)
        tmp = self.path.with_suffix('.gltf.tmp')
        tmp.write_bytes(json.dumps(g).encode('utf-8'))  # the format the editor and Blender export write
        os.replace(tmp, self.path)


def _rotation_to(d):
    # quaternion turning glTF's -Z light axis onto d
    a = np.array([0.0, 0.0, -1.0])
    b = np.array(d, dtype=float)
    b /= max(np.linalg.norm(b), 1e-9)
    c = np.dot(a, b)
    if c < -0.999999:
        return [1.0, 0.0, 0.0, 0.0]
    axis = np.cross(a, b)
    q = np.array([axis[0], axis[1], axis[2], 1.0 + c])
    q /= np.linalg.norm(q)
    return [float(x) for x in q]


def git_base_lights(content: Path, base: str, m: str) -> dict | None:
    try:
        text = subprocess.run(['git', '-C', str(content), 'show', f'{base}:rt/scenes/{m}/{m}.gltf'],
                              capture_output=True, check=True).stdout
    except subprocess.CalledProcessError:
        return None
    g = json.loads(text)
    return {l['rt_editor_id']: l for l in g.get('extras', {}).get('rt_editor_lights', [])}


# ---------------------------------------------------------------- fixtures

class FixtureTable:
    def __init__(self, path: Path):
        t = json.loads(path.read_text(encoding='utf-8'))
        self.raw = t
        self.classes = t['classes']
        self.textures = {k.lower(): v for k, v in t['textures'].items()}
        self.exclude = {x.lower() for x in t.get('exclude', [])}
        self.attached_scale = float(t.get('attachedScale', 6400))
        self.brush_entities = set(t.get('brushEntities', []))
        self.bright = {m.lower(): {k.lower(): float(v) for k, v in d.items()} for m, d in t.get('brightness', {}).items()}

    def map_brightness(self, m: str) -> dict:
        """The map's own multipliers, keyed as F10 shows them (texture without +0/+a)."""
        return {k: v for k, v in self.bright.get(m.lower(), {}).items() if k != '*' and v != 1.0}

    def brightness(self, m: str, tex: str) -> float:
        """Multiplier for a map's fixture lights of one texture: "<map>" then "*" (all maps),
        each by texture name (with or without +0/~) then "*" (all textures)."""
        f = 1.0
        for scope in ('*', m.lower()):
            d = self.bright.get(scope, {})
            for key in (tex, _base(tex), _base(tex).lstrip('~')):
                if key in d:
                    f *= d[key]
                    break
            else:
                f *= d.get('*', 1.0)
        return f

    def is_fixture(self, tex: str) -> bool:
        if tex in self.exclude or _base(tex).lstrip('~') in self.exclude or _base(tex) in self.exclude:
            return False
        return tex in self.textures or '~' in tex


def _base(tex: str) -> str:
    # '+0name' .. '+9name' animate, '+aname' .. '+jname' are the toggled ('off') frames
    return tex[2:] if len(tex) > 2 and tex[0] == '+' else tex


def _off_frame(tex: str) -> bool:
    return len(tex) > 2 and tex[0] == '+' and tex[1] in 'abcdefghij'


@dataclass
class Fixture:
    tex: str
    faces: list
    klass: str = ''
    position: np.ndarray = None
    direction: np.ndarray = None
    area: float = 0.0
    bmin: np.ndarray = None
    bmax: np.ndarray = None
    center: np.ndarray = None
    flat: bool = False
    mount: str = ''                 # closed shapes: wall / hanging / standing / free
    id_position: np.ndarray = None  # the first placement rule: fixture ids are made from it
    piece_positions: list = None    # merged fixture: the id positions of all its pieces


def cluster_fixtures(bsp: Bsp, table: FixtureTable) -> list[Fixture]:
    faces = [f for f in bsp.faces if table.is_fixture(f.tex) and f.area > 0.5 and
             (f.model == 0 or bsp.model_class.get(f.model) in table.brush_entities)]
    faces = [f for f in faces if bsp.model_entity.get(f.model, {}).get('rendermode', '0') in ('0', '4', '5')
             or f.model == 0]
    lo = np.array([f.verts.min(0) for f in faces]) if faces else np.zeros((0, 3))
    hi = np.array([f.verts.max(0) for f in faces]) if faces else np.zeros((0, 3))
    parent = list(range(len(faces)))

    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i
    gap = 2.0
    for i in range(len(faces)):
        touch = np.all((lo <= hi[i] + gap) & (hi >= lo[i] - gap), axis=1)
        for j in np.where(touch)[0]:
            if j > i and _base(faces[j].tex) == _base(faces[i].tex):
                parent[find(i)] = find(j)
    groups: dict[int, list] = {}
    for i in range(len(faces)):
        groups.setdefault(find(i), []).append(faces[i])

    out = []
    min_area = float(table.raw.get('minArea', 4))
    for fs in groups.values():
        on = [f for f in fs if not _off_frame(f.tex)]
        if not on:
            continue  # only the 'off' frames of a toggled light texture
        if sum(f.area for f in fs) < min_area:
            continue  # a sliver (a glint on a prop), not a light
        out.extend(_split(Fixture(on[0].tex, fs), table))
    for fx in out:
        _place(fx, table)
    # pieces of one lamp (a shade and its top, both glass) that do not touch: one fixture.
    # The merged fixture keeps the id of its largest piece.
    merge = float(table.raw.get('mergeGap', 10))
    merged = True
    while merged:
        merged = False
        for i in range(len(out)):
            for j in range(i + 1, len(out)):
                a, b = out[i], out[j]
                if _base(a.tex) != _base(b.tex) or a.klass in ('panel', 'ember') or b.klass in ('panel', 'ember'):
                    continue
                if np.all(a.bmin <= b.bmax + merge) and np.all(b.bmin <= a.bmax + merge):
                    keep = a if a.area >= b.area else b
                    m = Fixture(keep.tex, a.faces + b.faces)
                    _place(m, table)
                    m.id_position = keep.id_position
                    m.piece_positions = ((a.piece_positions or [a.id_position]) +
                                         (b.piece_positions or [b.id_position]))
                    out[i] = m
                    del out[j]
                    merged = True
                    break
            if merged:
                break
    for fx in out:
        place_by_mount(fx, bsp, table)
    return out


def _split(fx: Fixture, table: FixtureTable) -> list[Fixture]:
    """Long fixtures (tubes, light strips) get one light per segment."""
    seg = table.classes['panel'].get('segment', 128)
    pts = np.vstack([f.verts for f in fx.faces])
    ext = pts.max(0) - pts.min(0)
    axis = int(np.argmax(ext))
    n = int(math.ceil(ext[axis] / seg - 0.25)) if ext[axis] > seg * 1.25 else 1
    if n <= 1:
        return [fx]
    start = pts.min(0)[axis]
    parts = [[] for _ in range(n)]
    for f in fx.faces:
        k = min(int((f.center[axis] - start) / (ext[axis] / n)), n - 1)
        parts[k].append(f)
    return [Fixture(fx.tex, p) for p in parts if p]


def _place(fx: Fixture, table: FixtureTable):
    area = sum(f.area for f in fx.faces)
    nsum = sum(f.normal * f.area for f in fx.faces)
    center = sum(f.center * f.area for f in fx.faces) / area
    pts = np.vstack([f.verts for f in fx.faces])
    fx.bmin, fx.bmax, fx.area = pts.min(0), pts.max(0), area
    spec = table.textures.get(fx.tex, {})
    k = spec.get('class')
    if not k:
        k = 'lamp' if area <= table.classes['lamp'].get('maxArea', 1200) else 'panel'
    fx.klass = k
    flatness = np.linalg.norm(nsum) / area
    offset = spec.get('offset', table.classes[k].get('offset', 6))
    fx.center = center
    fx.flat = flatness > 0.6
    if fx.flat:
        # a flat light (panel, sign, tube face): just in front of its outermost face
        fx.direction = nsum / np.linalg.norm(nsum)
        fx.id_position = center + fx.direction * offset
        outer = float((pts @ fx.direction).max() - center @ fx.direction)
        fx.position = center + fx.direction * (outer + offset)
    else:
        fx.direction = np.array([0.0, 0.0, -1.0])
        fx.position = np.array([center[0], center[1], pts.min(0)[2] - offset * 0.5])
        fx.id_position = fx.position.copy()


def place_by_mount(fx: Fixture, bsp: 'Bsp', table: 'FixtureTable'):
    """A closed shape (lamp cylinder, lantern, bulb cage) gets its light by how it is mounted,
    read from the geometry around it:
      on a wall   -> out in front of it, away from the wall, at mid height
      hanging / standing / free -> inside, if its surfaces let light through (additive or
                     alpha-tested glass); otherwise just outside, on the side away from the mount
    """
    if fx.flat or fx.klass == 'ember':
        # embers (coal heaps, often inside a furnace): not a lamp, the old placement works
        settle(fx, bsp, table)
        return
    own = {id(f) for f in fx.faces}
    c = (fx.bmin + fx.bmax) / 2
    half = (fx.bmax - fx.bmin) / 2
    reach = 6.0
    support = {}
    for axis in range(3):
        for sgn in (-1.0, 1.0):
            d = np.zeros(3)
            d[axis] = sgn
            # a few rays from inside the shape out past its side: a wall/ceiling/floor/bracket there
            hits = 0
            for o in ((0, 0), (0.5, 0), (-0.5, 0), (0, 0.5), (0, -0.5)):
                u, v = [k for k in range(3) if k != axis]
                p0 = c.copy()
                p0[u] += o[0] * half[u]
                p0[v] += o[1] * half[v]
                p1 = p0 + d * (half[axis] + reach)
                if bsp.segment_hit(p0 + d * half[axis] * 0.5, p1, own) is not None or bsp.solid(p1):
                    hits += 1
            support[(axis, sgn)] = hits >= 2
    walls = [(a, s) for (a, s), hit in support.items() if a < 2 and hit]
    see_through = not any(bsp.opaque(f) for f in fx.faces)
    offset_wall = float(table.classes.get(fx.klass, {}).get('wallOffset', 12))
    offset_out = float(table.classes.get(fx.klass, {}).get('offset', 6))
    if len(walls) == 1:
        a, s = walls[0]
        n = np.zeros(3)
        n[a] = -s
        fx.mount = 'wall'
        target = c + n * (half[a] + offset_wall)
        fx.direction = n
    else:
        up, down = support[(2, 1.0)], support[(2, -1.0)]
        fx.mount = 'hanging' if up and not down else 'standing' if down and not up else 'free'
        if see_through:
            target = c.copy()
        elif fx.mount == 'standing':
            target = np.array([c[0], c[1], fx.bmax[2] + offset_out])
            fx.direction = np.array([0.0, 0.0, 1.0])
        else:
            target = np.array([c[0], c[1], fx.bmin[2] - offset_out])
    # never into a wall: back off toward the centre until the spot is open
    for k in np.linspace(1.0, 0.0, 9):
        p = c + (target - c) * k
        if not bsp.solid(p) and bsp.segment_hit(c, p, own) is None:
            fx.position = p
            break
    else:
        fx.position = c
    settle(fx, bsp, table)


_RAYS = [np.array(v, float) / np.linalg.norm(v) for v in
         ([1, 0, 0], [-1, 0, 0], [0, 1, 0], [0, -1, 0], [0, 0, 1], [0, 0, -1],
          [1, 1, 1], [-1, -1, 1], [1, -1, -1], [-1, 1, -1])]


def openness(bsp: 'Bsp', p, own) -> int:
    """Of 10 directions, how many are free for 32 units: a light that sees 0-1 lights nothing."""
    if bsp.solid(p):
        return -1
    return sum(1 for d in _RAYS if bsp.segment_hit(p, p + d * 32, own, light=True) is None)


def settle(fx: Fixture, bsp: 'Bsp', table: 'FixtureTable'):
    """Common sense for placements that end up inside a wall or boxed in (a panel face that
    points into the ceiling, a lamp sunk into a recess): try the spots just outside each side of
    the fixture and its centre, take the most open one."""
    own = {id(f) for f in fx.faces}
    if openness(bsp, fx.position, own) >= 2:
        return
    c = (fx.bmin + fx.bmax) / 2
    half = (fx.bmax - fx.bmin) / 2
    off = float(table.classes.get(fx.klass, {}).get('offset', 6))
    cands = [fx.position, c]
    if fx.id_position is not None:
        cands.append(fx.id_position)  # the first rule's spot: a new rule never does worse
    for axis in range(3):
        for sgn in (-1.0, 1.0):
            for k in (1.0, 2.0, 4.0):  # flush-mounted strips: the open side can be a little further
                q = c.copy()
                q[axis] += sgn * (half[axis] + off * k)
                cands.append(q)
    best = max(cands, key=lambda q: (openness(bsp, q, own), q[2] <= c[2]))
    if openness(bsp, best, own) > openness(bsp, fx.position, own):
        d = best - c
        if np.linalg.norm(d) > 1e-3:
            fx.direction = d / np.linalg.norm(d)
        fx.position = best


def texture_color(bsp: Bsp, tex: str, wads, cache: dict):
    if tex not in cache:
        px = bsp.texture_pixels(tex, wads)
        if px is None or len(px) == 0:
            cache[tex] = [255, 236, 200]
        else:
            lum = px @ np.array([0.2126, 0.7152, 0.0722])
            bright = px[lum >= np.quantile(lum, 0.75)]
            c = bright.mean(0)
            c = c / max(c.max(), 1e-6) * 255
            cache[tex] = [int(round(x)) for x in c]
    return cache[tex]


def piece_ids(m: str, fx: Fixture) -> list[str]:
    """Ids this fixture had before pieces of one lamp were merged (its own id first)."""
    out = [fixture_id(m, fx)]
    for p in fx.piece_positions or []:
        i = fixture_id(m, Fixture(fx.tex, [], id_position=p))
        if i not in out:
            out.append(i)
    return out


def fixture_id(m: str, fx: Fixture) -> str:
    pos = fx.id_position if fx.id_position is not None else fx.position  # stable across placement rules
    key = f'{m}|{fx.tex}|' + '|'.join(f'{v:.0f}' for v in np.round(pos / 4) * 4)
    h = int.from_bytes(hashlib.sha1(key.encode()).digest()[:8], 'little')
    # the editor's own lights count down from UINT64_MAX; keep fixtures in the lower half
    return str(h & 0x7FFFFFFFFFFFFFFF)


# ---------------------------------------------------------------- classification

class MapContext:
    def __init__(self, args, m: str):
        self.m = m
        self.scene = Scene(Path(args.scenes) / m / f'{m}.gltf')
        self.bsp = Bsp(Path(args.maps) / f'{m}.bsp')
        self.visible = FaceIndex([f for f in self.bsp.faces if f.tex not in INVISIBLE])
        self.allfaces = FaceIndex(self.bsp.faces)

    def kind(self, l: dict, table: FixtureTable) -> tuple[str, str | None]:
        if l['type'] == 'directional':
            return 'sun', None
        p = np.array(l['position'], dtype=float)
        amb = l.get('ambient')
        if amb == 1:
            return 'fill', None
        d, f = self.visible.nearest(p, FILL_DISTANCE)
        if amb in (None, 0) and f is None:
            return 'fill', None
        if is_fixture_light(l):
            return 'fixture', None
        dn, fn = self.allfaces.nearest(p, NEAR_FIXTURE, skip=lambda f: not table.is_fixture(f.tex))
        if fn is not None:
            return 'lamp', fn.tex
        return 'other', f.tex if f else None


def maps_of(args) -> list[str]:
    if args.maps_list:
        return args.maps_list.split(',')
    return sorted(p.name for p in Path(args.scenes).iterdir()
                  if (p / f'{p.name}.gltf').exists() and (Path(args.maps) / f'{p.name}.bsp').exists())


def load_state(args) -> dict:
    p = Path(args.state)
    return json.loads(p.read_text(encoding='utf-8')) if p.exists() else {'normalized': {}, 'fixtures': {}}


def save_state(args, st):
    Path(args.state).write_text(json.dumps(st, indent=1, sort_keys=True), encoding='utf-8')


def cmd_audit(args, table):
    tot = {}
    for m in maps_of(args):
        ctx = MapContext(args, m)
        if not ctx.scene.editor_owned:
            print(f'{m}: skipped, its lights are not editor-owned (open it in F10 and save once)')
            continue
        counts = {}
        for l in ctx.scene.lights:
            k, _ = ctx.kind(l, table)
            counts.setdefault(k, []).append(round(l['intensity']))
        fx = cluster_fixtures(ctx.bsp, table)
        line = '  '.join(f'{k}={len(v)} (med {sorted(v)[len(v) // 2]:,})' for k, v in sorted(counts.items()))
        print(f'{m:8s} {line}  | fixtures in BSP: {len(fx)}')
        for k, v in counts.items():
            tot.setdefault(k, []).extend(v)
    print('total', {k: len(v) for k, v in tot.items()})


def cmd_normalize(args, table):
    st = load_state(args)
    report = []
    for m in maps_of(args):
        if m in st['normalized'] and not args.force:
            print(f'{m}: already normalized (x{st["normalized"][m]["factor"]}), skipped')
            continue
        ctx = MapContext(args, m)
        if not ctx.scene.editor_owned:
            print(f'{m}: skipped, its lights are not editor-owned (open it in F10 and save once)')
            continue
        base = git_base_lights(Path(args.content), args.base, m) or {}
        changed = 0
        protected = []
        for l in ctx.scene.lights:
            k, tex = ctx.kind(l, table)
            old = l['intensity']
            b = base.get(l['rt_editor_id'])
            if k in ('sun', 'fill', 'fixture'):
                continue
            if b is None or abs(b['intensity'] - old) > 0.01 * max(old, 1):
                protected.append(l['rt_editor_id'])
                report.append((m, l['name'], k, tex, old, old, 'kept: retuned since PT'))
                continue
            # lights at lamp level or dimmer stay as you set them; brighter ones come down by
            # --factor, but not below lamp level (a dim mood light must not get dimmer)
            if old <= args.lamp_min:
                report.append((m, l['name'], k, tex, old, old, 'kept: already at or below lamp level'))
                continue
            new = max(old * args.factor, args.lamp_min)
            # far above lamp level on purpose (fires, streetlights): only the overall scale
            if k == 'lamp' and old <= args.big:
                spec = table.textures.get(tex, {})
                klass = spec.get('class') or 'lamp'
                cap = args.panel_max if klass == 'panel' else args.lamp_max
                new = min(new, cap)
            new = float(round(new / 100) * 100) if new >= 1000 else float(round(new))
            if new != old:
                changed += 1
                l['intensity'] = new
            report.append((m, l['name'], k, tex, old, new, ''))
        if not args.dry_run:
            ctx.scene.save()
            st['normalized'][m] = {'factor': args.factor, 'protected': protected}
        print(f'{m}: {changed} lights rescaled, {len(protected)} kept (retuned since PT)')
    if not args.dry_run:
        save_state(args, st)
    write_report(args.report, ['map', 'light', 'kind', 'near texture', 'before', 'after', 'note'], report)


def read_lenient_json(path: Path):
    """The data files allow // comments and trailing commas."""
    import re
    text = path.read_text(encoding='utf-8')
    text = re.sub(r'//[^\n]*', '', text)
    text = re.sub(r',(\s*[}\]])', r'\1', text)
    return json.loads(text)


def map_attached_lights(args, m: str, table: 'FixtureTable', bsp: 'Bsp') -> dict:
    """Texture-attached lights of a map that light the static world every frame
    (rt/data/scenes/<map>/textures.json, lightEvenOnDynamic). Car textures are left out."""
    p = Path(args.scenes).parent / 'data' / 'scenes' / m / 'textures.json'
    out = {}
    if not p.exists():
        return out
    for e in read_lenient_json(p).get('array', []):
        name = e.get('textureName', '')
        if not e.get('lightEvenOnDynamic') or not e.get('lightIntensity'):
            continue
        tex = name.replace('#maps/', '').replace('.mip', '').lower()
        if not table.is_fixture(tex) and '~' in tex:
            continue  # excluded (car lights)
        # only a texture that is nowhere but on static geometry: on a train or vehicle the light
        # has to move with it and stays dynamic
        owners = {bsp.model_class.get(f.model, 'worldspawn') for f in bsp.faces if _base(f.tex) == _base(tex)}
        if not owners or not owners <= ({'worldspawn'} | table.brush_entities):
            continue
        # RTGL1 places one spot light per connected patch; attachedScale (fixtures.json, measured
        # in game) turns its lightIntensity into F10 lumens of a point light per patch
        out[_base(tex)] = {'name': name, 'color': e.get('lightColor', [255, 255, 255]),
                           'lightIntensity': float(e['lightIntensity'])}
    return out


def drop_dynamic_flag(args, m: str, names: list[str]):
    """Switches lightEvenOnDynamic off for the given textures in the map's textures.json (text edit:
    the file keeps its comments and layout)."""
    import re
    p = Path(args.scenes).parent / 'data' / 'scenes' / m / 'textures.json'
    text = p.read_text(encoding='utf-8')
    for name in names:
        i = text.find('"' + name + '"')
        if i < 0:
            continue
        j = text.find('}', i)
        block = re.sub(r'"lightEvenOnDynamic"\s*:\s*true', '"lightEvenOnDynamic": false', text[i:j])
        text = text[:i] + block + text[j:]
    p.write_text(text, encoding='utf-8')


def cmd_fixtures(args, table):
    """One light per fixture. A fixture that one of your lights sits on keeps that light: its colour,
    intensity, style, radius and volumetric flag stay; only its position moves onto the fixture, and
    only if the way there is clear of world solid (otherwise it stays where you put it). Your spot
    lights are never touched. Fixtures nobody lit get the class default if the class says so
    ('lightUnlit' in fixtures.json)."""
    st = load_state(args)
    wads = sorted(Path(args.wads).glob('*.wad')) + sorted(Path(args.valve_wads).glob('*.wad'))
    report = []
    colors = {}
    for m in maps_of(args):
        ctx = MapContext(args, m)
        if not ctx.scene.editor_owned:
            print(f'{m}: skipped, its lights are not editor-owned (open it in F10 and save once)')
            continue
        bsp = ctx.bsp
        fixtures = cluster_fixtures(bsp, table)
        prev = {l['rt_editor_id']: l for l in ctx.scene.lights if is_fixture_light(l)}
        made = st['fixtures'].get(m, {})
        keep, authored = [], {}
        for l in ctx.scene.lights:
            if is_fixture_light(l):
                continue
            k, tex = ctx.kind(l, table)
            hit = None
            if k == 'lamp' and l['type'] == 'point':
                p = np.array(l['position'], dtype=float)
                for fx in fixtures:
                    if np.all(p >= fx.bmin - args.match) and np.all(p <= fx.bmax + args.match):
                        hit = fx
                        break
            if hit is None:
                if k == 'lamp' and l['type'] == 'spot':
                    for fx in fixtures:  # an aimed spot on a fixture: the fixture counts as lit
                        p = np.array(l['position'], dtype=float)
                        if np.all(p >= fx.bmin - args.match) and np.all(p <= fx.bmax + args.match):
                            authored.setdefault(id(fx), [])
                keep.append(l)
                continue
            authored.setdefault(id(hit), []).append(l)
        # your lights that you deleted (as duplicates of a fixture light) are not "already there"
        gone = [np.array(d['position'], float) for d in st.get('edits', {}).get(m, {}).get('deleted', [])
                if d.get('duplicate')]
        unwanted = [np.array(d['position'], float) for d in st.get('edits', {}).get(m, {}).get('deleted', [])
                    if not d.get('duplicate')]
        present = [l for l in keep if l.get('type') != 'directional' and
                   not any(np.linalg.norm(np.array(l['position'], float) - g) < args.match for g in gone)]
        # and those lights go now (apply-edits would otherwise take the fixture light next to them)
        keep = [l for l in keep if l.get('type') == 'directional' or l in present or
                not any(np.linalg.norm(np.array(l['position'], float) - g) < args.match for g in gone)]
        new_lights, gen = [], {}
        global_tpl = {}
        moved = stayed = unlit = 0
        # attached lights made static on an earlier run are remembered in state.json
        attached = dict(st.setdefault('attached', {}).get(m, {}))
        attached.update(map_attached_lights(args, m, table, bsp))
        if attached:
            st['attached'][m] = attached
        suppressed = set(st.setdefault('suppressed', {}).get(m, []))
        # your light for each texture on this map: the most common colour/intensity/style among the
        # fixtures you lit, hung at the median distance; unlit fixtures of that texture get it
        templates = {}
        by_tex = {}
        for fx in fixtures:
            mine_fx = authored.get(id(fx))
            if mine_fx:
                src = max(mine_fx, key=lambda l: l['intensity'])
                hang = float(np.dot(np.array(src['position'], float) - fx.center, fx.direction)) if fx.flat else None
                by_tex.setdefault(_base(fx.tex), []).append((src, hang, fx.area))
        for t, lst in by_tex.items():
            key = lambda l: (tuple(l['color']), round(l['intensity']), l.get('lightstyle', 0),
                             l.get('rt_source_radius', 2), bool(l.get('isVolumetric', False)))
            common = collections.Counter(key(l) for l, _, _ in lst).most_common(1)[0][0]
            hangs = sorted(h for _, h, _ in lst if h is not None)
            areas = sorted(a for _, _, a in lst)
            templates[t] = {'color': list(common[0]), 'intensity': float(common[1]), 'lightstyle': common[2],
                            'rt_source_radius': common[3], 'isVolumetric': common[4],
                            'hang': hangs[len(hangs) // 2] if hangs else None, 'count': len(lst),
                            'area': areas[len(areas) // 2]}
        st.setdefault('templates', {})[m] = templates
        if args.collect:
            continue
        # a texture you lit on another map only: your lights from there (picked per fixture by size)
        for other, tpls in st.get('templates', {}).items():
            if other == m:
                continue
            for t, tpl in tpls.items():
                if t not in templates:
                    global_tpl.setdefault(t, []).append(tpl)
        for i, fx in enumerate(fixtures):
            spec = table.textures.get(fx.tex, {})
            cls = table.classes[fx.klass]
            ids = piece_ids(m, fx)
            lid = ids[0]
            for alias in ids[1:]:
                st.setdefault('aliases', {}).setdefault(m, {})[alias] = lid
            mine = authored.get(id(fx))
            if mine is not None and not mine:
                continue  # lit by one of your spot lights
            if all(x in suppressed for x in ids):
                continue  # you deleted this fixture's light in F10
            pos = [round(float(x), 2) for x in fx.position]
            if mine:
                src = max(mine, key=lambda l: l['intensity'])
                if fx.flat:
                    # centred on the fixture, but as far from its surface as you hung it: a light
                    # moved up against a ceiling panel only grazes the ceiling around it
                    hang = float(np.dot(np.array(src['position'], float) - fx.center, fx.direction))
                    target = fx.center + fx.direction * max(hang, float(np.dot(fx.position - fx.center, fx.direction)))
                    pos = [round(float(x), 2) for x in target]
                start = fx.position - fx.direction * min(args.match, 6.0)
                safe = (not bsp.solid(np.array(pos)) and bsp.clear_path(src['position'], pos) and
                        np.linalg.norm(np.array(pos) - np.array(src['position'], float)) <= args.max_move and
                        # never into a more closed-in spot than where you put it
                        openness(bsp, np.array(pos, float), set()) >=
                        min(openness(bsp, np.array(src['position'], float), set()), 2))
                light = dict(src)
                st.setdefault('sources', {}).setdefault(m, {})[src['rt_editor_id']] = lid
                light['rt_editor_id'] = lid
                light['name'] = f'{FIXTURE_NAME}{fx.tex} {i + 1}'
                if safe:
                    light['position'] = pos
                    moved += 1
                else:
                    stayed += 1
                report.append((m, src['name'], 'became fixture light', fx.tex, round(src['intensity']),
                               round(light['intensity']), 'moved onto fixture' if safe else 'kept in place (blocked or too far)'))
                for other in mine:
                    if other is not src:
                        new_lights.append(other)  # a second light of yours on the same fixture stays as it is
                        report.append((m, other['name'], 'kept', fx.tex, round(other['intensity']), '', 'second light on fixture'))
            elif _base(fx.tex) in templates or _base(fx.tex) in global_tpl or _base(fx.tex) in attached:
                if any(np.all(g >= fx.bmin - args.match) and np.all(g <= fx.bmax + args.match) for g in unwanted):
                    continue  # you deleted the light that was here: no copy either
                if any(np.all(np.array(l['position'], float) >= fx.bmin - args.match) and
                       np.all(np.array(l['position'], float) <= fx.bmax + args.match) for l in present):
                    report.append((m, f'{FIXTURE_NAME}{fx.tex} {i + 1}', 'skipped', fx.tex, '', '',
                                   'one of your lights is already there'))
                    continue
                tpl = templates.get(_base(fx.tex))
                if not tpl and global_tpl.get(_base(fx.tex)):
                    # the variant closest in size (a 96-unit tube is not lit like a 512-unit one)
                    tpl = min(global_tpl[_base(fx.tex)],
                              key=lambda x: (abs(math.log(max(fx.area, 1) / max(x.get('area', 1), 1))), -x['count']))
                if tpl and fx.area < 0.25 * tpl.get('area', 0):
                    report.append((m, f'{FIXTURE_NAME}{fx.tex} {i + 1}', 'skipped', fx.tex, '', '',
                                   'much smaller than the ones you lit (an indicator dot, not a lamp)'))
                    continue
                if tpl and tpl['hang'] is not None and fx.flat:
                    target = fx.center + fx.direction * max(tpl['hang'], float(np.dot(fx.position - fx.center, fx.direction)))
                    pos = [round(float(x), 2) for x in target]
                if openness(bsp, np.array(pos, float), set()) <= 1:
                    alts = [fx.position] + ([fx.id_position] if fx.id_position is not None else [])
                    alt = [round(float(x), 2) for x in max(alts, key=lambda q: openness(bsp, q, set()))]
                    if openness(bsp, np.array(alt, float), set()) <= 1:
                        report.append((m, f'{FIXTURE_NAME}{fx.tex} {i + 1}', 'skipped', fx.tex, '', '',
                                       'boxed in: a light there would light nothing'))
                        continue
                    pos = alt
                unlit += 1
                light = {
                    'rt_editor_id': lid, 'name': f'{FIXTURE_NAME}{fx.tex} {i + 1}', 'type': 'point',
                    'position': pos, 'direction': [0, 0, -1],
                    'color': list(tpl['color']) if tpl else list(attached[_base(fx.tex)]['color']),
                    'intensity': tpl['intensity'] if tpl else 0.0,
                    'innerConeAngle': 0, 'outerConeAngle': 0.7853982,
                    'rt_source_radius': tpl['rt_source_radius'] if tpl else 2,
                    'rt_angular_diameter_degrees': 0.5, 'lightstyle': tpl['lightstyle'] if tpl else 0,
                    'isVolumetric': tpl['isVolumetric'] if tpl else False, 'ambient': -1,
                }
                report.append((m, light['name'], ('new (like your others)' if _base(fx.tex) in templates else
                                                  'new (like your lights on other maps)') if tpl else 'new (from attached light)',
                               fx.tex, '', round(light['intensity']), ''))
            else:
                if not cls.get('lightUnlit', False) or bsp.solid(fx.position):
                    continue
                unlit += 1
                light = {
                    'rt_editor_id': lid,
                    'name': f'{FIXTURE_NAME}{fx.tex} {i + 1}',
                    'type': 'point',
                    'position': pos,
                    'direction': [0, 0, -1],
                    'color': spec.get('color') or texture_color(bsp, fx.tex, wads, colors),
                    'intensity': float(spec.get('intensity', cls['intensity'])),
                    'innerConeAngle': 0, 'outerConeAngle': 0.7853982,
                    'rt_source_radius': spec.get('radius', cls.get('radius', 2)),
                    'rt_angular_diameter_degrees': 0.5, 'lightstyle': 0, 'isVolumetric': False, 'ambient': -1,
                }
                report.append((m, light['name'], 'new (unlit fixture)', fx.tex, '', round(light['intensity']), fx.klass))
            # the texture's dynamic attached light, now part of the static fixture light
            if _base(fx.tex) in attached:
                # RTGL1 merges a fixture's connected triangles into one patch: one light per fixture
                patches = 1
                add = attached[_base(fx.tex)]['lightIntensity'] * table.attached_scale
                if add > args.lamp_min:  # path-traced era values: the same brightness pass as normalize
                    add = max(add * args.factor, args.lamp_min)
                light['intensity'] = float(round(light['intensity'] + add * patches))
            # map-wide brightness per texture (fixtures.json "brightness")
            light['intensity'] = float(round(light['intensity'] * table.brightness(m, fx.tex)))
            # a fixture light edited in F10 since it was placed stays as the editor left it
            old = prev.get(lid)
            if old is not None and made.get(lid) and _sig(old) != made[lid]:
                light = old
            gen[lid] = _sig(light)
            new_lights.append(light)
        ctx.scene.lights[:] = keep + new_lights
        if attached and not args.dry_run:
            drop_dynamic_flag(args, m, [a['name'] for a in attached.values()])  # no-op once done
            print(f'{m}: attached lights now static: {", ".join(sorted(attached))}')
        n_auth = sum(len(v) for v in authored.values())
        print(f'{m}: {n_auth} of your lights on fixtures ({moved} moved onto the fixture, {stayed} kept in place), '
              f'{unlit} new lights on unlit fixtures, {len(keep)} other lights untouched')
        if not args.dry_run:
            fb = table.map_brightness(m)
            if fb:
                ctx.scene.gltf['extras']['rt_fixture_brightness'] = fb
            else:
                ctx.scene.gltf['extras'].pop('rt_fixture_brightness', None)
            ctx.scene.save()
            st['fixtures'][m] = gen
    if not args.dry_run or args.collect:
        save_state(args, st)
    write_report(args.report, ['map', 'light', 'action', 'texture', 'before', 'after', 'note'], report)


EDIT_KEYS = ('intensity', 'color', 'lightstyle', 'rt_source_radius', 'isVolumetric', 'position')


def cmd_remember(args, table):
    """Records your F10 edits: the runtime scene against the last committed one (--content HEAD).
    Deleted lights are kept by position (a later run removes whatever light sits there),
    changed lights by id. Stored in state.json and applied by apply-edits."""
    st = load_state(args)
    edits = st.setdefault('edits', {})
    for m in maps_of(args):
        path = Path(args.scenes) / m / f'{m}.gltf'
        rel = f'rt/scenes/{m}/{m}.gltf'
        r = subprocess.run(['git', '-C', args.content, 'show', f'HEAD:{rel}'], capture_output=True)
        if r.returncode or not path.exists():
            continue
        old_g, cur_g = json.loads(r.stdout), json.loads(path.read_bytes())
        old = {l['rt_editor_id']: l for l in old_g.get('extras', {}).get('rt_editor_lights', [])}
        cur = {l['rt_editor_id']: l for l in cur_g.get('extras', {}).get('rt_editor_lights', [])}
        ob = old_g.get('extras', {}).get('rt_fixture_brightness', {})
        cb = cur_g.get('extras', {}).get('rt_fixture_brightness', {})
        slid = {t for t in set(ob) | set(cb) if ob.get(t, 1.0) != cb.get(t, 1.0)}
        if slid:
            set_table_brightness(args, m, cb)
            print(f'{m}: fixture brightness from F10: {cb}')
        if old == cur:
            continue
        e = edits.setdefault(m, {'deleted': [], 'changed': {}})
        for i, l in old.items():
            if i not in cur and l.get('type') != 'directional':
                if i in st.get('fixtures', {}).get(m, {}):
                    # a fixture light: the fixture stays dark on later runs
                    sup = st.setdefault('suppressed', {}).setdefault(m, [])
                    if i not in sup:
                        sup.append(i)
                    print(f'{m}: fixture light {l["name"]} deleted, fixture stays dark')
                    continue
                p = np.array(l['position'], float)
                dup = any(j in st.get('fixtures', {}).get(m, {}) and
                          np.linalg.norm(np.array(x['position'], float) - p) < args.match
                          for j, x in cur.items())
                e['deleted'].append({'position': l['position'], 'name': l['name'], 'duplicate': dup})
                print(f'{m}: deleted {l["name"]}')
        for i, l in cur.items():
            if i in old:
                ch = {k: l.get(k) for k in EDIT_KEYS if l.get(k) != old[i].get(k)}
                tex = l['name'][len(FIXTURE_NAME):].rsplit(' ', 1)[0] if l['name'].startswith(FIXTURE_NAME) else ''
                if tex and _base(tex) in slid and set(ch) == {'intensity'}:
                    continue  # moved by the brightness slider, rebuilt from fixtures.json
                if ch:
                    e['changed'].setdefault(i, {}).update(ch)
                    print(f'{m}: changed {l["name"]} {ch}')
            elif l.get('type') != 'directional':
                e.setdefault('added', {})[i] = l
                print(f'{m}: added {l["name"]}')
    save_state(args, st)


def set_table_brightness(args, m: str, values: dict):
    """Writes a map's fixture brightness (from the F10 sliders) into fixtures.json."""
    p = Path(args.table)
    t = json.loads(p.read_text(encoding='utf-8'))
    b = t.setdefault('brightness', {})
    b[m] = {k: round(float(v), 3) for k, v in sorted(values.items()) if abs(float(v) - 1.0) > 1e-3}
    if not b[m]:
        b.pop(m)
    p.write_text(json.dumps(t, indent=2) + '\n', encoding='utf-8')


def cmd_apply_edits(args, table):
    """Applies the edits remember stored, after normalize and fixtures."""
    st = load_state(args)
    for m, e in st.get('edits', {}).items():
        if args.maps_list and m not in args.maps_list.split(','):
            continue
        path = Path(args.scenes) / m / f'{m}.gltf'
        scene = Scene(path)
        n = 0
        for d in e.get('deleted', []):
            if d.get('duplicate'):
                continue  # done by the fixtures pass (the fixture light there stays)
            p = np.array(d['position'], float)
            near = [l for l in scene.lights if l.get('type') != 'directional' and
                    np.linalg.norm(np.array(l['position'], float) - p) < args.match]
            if near:
                victim = min(near, key=lambda l: np.linalg.norm(np.array(l['position'], float) - p))
                scene.lights.remove(victim)
                n += 1
        by_id = {l['rt_editor_id']: l for l in scene.lights}
        sources = st.get('sources', {}).get(m, {})
        aliases = st.get('aliases', {}).get(m, {})
        for i, ch in e.get('changed', {}).items():
            i = i if i in by_id else sources.get(i, i)  # your light became a fixture light
            i = i if i in by_id else aliases.get(i, i)  # its fixture was merged with another piece
            if i in by_id:
                by_id[i].update(ch)
                n += 1
        for i, l in e.get('added', {}).items():
            if i not in by_id:
                scene.lights.append(dict(l))
                n += 1
        if not args.dry_run:
            scene.save()
        print(f'{m}: {n} of your edits applied')


def _sig(l):
    return [round(x, 1) for x in l['position']] + list(l['color']) + [round(l['intensity'])]


def write_report(path, header, rows):
    if not path:
        return
    import csv
    with open(path, 'w', newline='', encoding='utf-8') as f:
        w = csv.writer(f)
        w.writerow(header)
        w.writerows(rows)
    print('report:', path)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('command', choices=['audit', 'normalize', 'fixtures', 'remember', 'apply-edits'])
    ap.add_argument('--scenes', default=str(ROOT / 'work/lighting/rt/scenes'))
    ap.add_argument('--maps', default=str(ROOT / 'work/lighting/HungerRedux/maps'))
    ap.add_argument('--wads', default=str(ROOT / 'work/lighting/HungerRedux'))
    ap.add_argument('--valve-wads', default=str(ROOT / 'work/lighting/valve'))
    ap.add_argument('--content', default=str(ROOT / 'repos/content'))
    ap.add_argument('--base', default='a04d276^', help='content commit of the path-traced era')
    ap.add_argument('--table', default=str(HERE / 'fixtures.json'))
    ap.add_argument('--state', default=str(HERE / 'state.json'))
    ap.add_argument('--only', dest='maps_list', default='', help='comma-separated maps (default: all)')
    ap.add_argument('--factor', type=float, default=0.4)
    ap.add_argument('--lamp-min', type=float, default=60000)
    ap.add_argument('--lamp-max', type=float, default=100000)
    ap.add_argument('--panel-max', type=float, default=140000)
    ap.add_argument('--big', type=float, default=500000, help='lamps above this only get --factor')
    ap.add_argument('--indicator-max', type=float, default=30000)
    ap.add_argument('--match', type=float, default=24.0, help='units around a fixture that count as on it')
    ap.add_argument('--max-move', type=float, default=32.0, help='your lights move onto a fixture at most this far')
    ap.add_argument('--report', default='')
    ap.add_argument('--dry-run', action='store_true')
    ap.add_argument('--force', action='store_true')
    ap.add_argument('--collect', action='store_true', help='fixtures: only record your light per texture (for other maps)')
    args = ap.parse_args()
    table = FixtureTable(Path(args.table))
    for ids in load_state(args).get('fixtures', {}).values():
        GENERATED_IDS.update(ids)
    {'audit': cmd_audit, 'normalize': cmd_normalize, 'fixtures': cmd_fixtures,
     'remember': cmd_remember, 'apply-edits': cmd_apply_edits}[args.command](args, table)


if __name__ == '__main__':
    main()
