"""The building kit for new places. A place is a script beside the layout of a mega map, named in it under "places":

    "places": [{"file": "corridor.py", "areas": ["they12"]}]

and it begins with   begin('corridor', 'they12').   Everything here is known in it; docs/map-kit.md has a picture of each shape and the
numbers that fit the player. Lengths are game units: x east, y north, z up. Shapes return faces, put() makes a solid object of
them, show() one that nobody runs into. `with here(at, yaw):` gives a place its own zero and direction, for shapes, things,
entities and lamps alike. Straight lines and corners, no round things: a column has six or eight sides.
"""
import bmesh, contextlib, random, sys
from mathutils import Matrix
from mathutils.bvhtree import BVHTree
from areas import *
import areas as lib
UP = np.array((0., 0, 1))
v3 = lambda *a: np.array(a[0] if len(a) == 1 else a, float)
one = lambda v: np.asarray(v, float) / max(np.linalg.norm(v), 1e-9)

# --- the place ----------------------------------------------------------------------------------------------------------
NOW = {'place': '', 'area': '', 'folder': '', 'number': {}, 'files': {}, 'things': {}, 'solid': None, 'ways': [], 'eyes': [], 'fine': []}
STACK = [(np.eye(3), np.zeros(3))]
LIBRARIES = []                          # Blender projects whose materials can be used, filled by join_areas.py


def begin(name, area, seed=1):
    """name: the beginning of all names here. area: the original map that it belongs to"""
    NOW.update(place=name, area=area, number={}, solid=None); random.seed(seed); np.random.seed(seed)
    del STACK[1:]
    assert area + ' walls' in OB, f'there is no area {area}'


def like(): return OB[NOW['area'] + ' walls']


def matrix(yaw=0, pitch=0, roll=0):
    y, p, r = np.radians((yaw, pitch, roll)); cy, sy, cp, sp, cr, sr = np.cos(y), np.sin(y), np.cos(p), np.sin(p), np.cos(r), np.sin(r)
    return np.array([[cy, -sy, 0], [sy, cy, 0], [0, 0, 1]]) @ np.array([[cp, 0, sp], [0, 1, 0], [-sp, 0, cp]]) @ np.array([[1, 0, 0], [0, cr, -sr], [0, sr, cr]])


@contextlib.contextmanager
def here(at, yaw=0, pitch=0, roll=0):
    M, o = STACK[-1]; STACK.append((M @ matrix(yaw, pitch, roll), M @ v3(at) + o))
    try: yield
    finally: STACK.pop()


def world(p):
    """a point of this place, as a point of the map"""
    M, o = STACK[-1]; return M @ v3(p) + o


def yaw_of(yaw=0):
    d = STACK[-1][0] @ matrix(yaw) @ v3(1, 0, 0); return float(np.degrees(np.arctan2(d[1], d[0])))


def numbered(name):
    n = NOW['number'][name] = NOW['number'].get(name, 0) + 1; return f'{name} {n}'


def full(name): return name if name.startswith(NOW['place']) else f'{NOW["place"]} {name}'


# --- materials ----------------------------------------------------------------------------------------------------------
def names_in(f):
    if f not in NOW['files']:
        with bpy.data.libraries.load(f) as (src, _): NOW['files'][f] = set(src.materials)
    return NOW['files'][f]


def load(wanted):
    """materials of other maps, from the first library that has them"""
    wanted = {m for m in wanted if m not in bpy.data.materials}
    for f in LIBRARIES:
        if not wanted: break
        here_ = sorted(wanted & names_in(f)); wanted -= set(here_)
        if here_:
            with bpy.data.libraries.load(f) as (_, dst): dst.materials = here_
    SIZE.update({k: x for k, x in sizes().items() if k not in SIZE}); return wanted


def fetch(text, folder):
    """every material that a script names, before it runs. Not those that it makes of its own pictures"""
    own = {f[:-4] for f in os.listdir(os.path.join(folder, 'pictures'))} if os.path.isdir(os.path.join(folder, 'pictures')) else set()
    load({a or b for a, b in re.findall(r"'([^'\s]{2,40})'|\"([^\"\s]{2,40})\"", text)} - own - {'null', 'clip'})


def size(mat):
    """of a texture; fetches the material from another map when this one does not have it"""
    if mat not in bpy.data.materials and load({mat}):
        if mat in ('null', 'clip'): size('aaatrigger'); bpy.data.materials['aaatrigger'].copy().name = mat; return (128, 128)
        import difflib
        known = {m.name for m in bpy.data.materials}.union(*NOW['files'].values()); raise SystemExit(f'no material {mat}. Perhaps: {difflib.get_close_matches(mat, known, 8, .5)}')
    return SIZE.get(mat, (128, 128))


def material(name, base, picture=None):
    """a new one, as another one but with a picture from the folder pictures/"""
    size(base); m = bpy.data.materials[base].copy(); m.name = name; assert m.name == name, f'{name} is there already'
    if picture:
        im = bpy.data.images.load(os.path.join(NOW['folder'], 'pictures', picture)); im.name = name; im.pack(); SIZE[name] = tuple(im.size)
        for n in m.node_tree.nodes:
            if n.type == 'TEX_IMAGE': n.image = im
    m.use_fake_user = True


# --- shapes: they return faces ------------------------------------------------------------------------------------------
def face(p, mat, out, along=None, scale=1.0, shift=(0, 0)):
    """a flat face that looks towards the direction `out`, one pixel per unit. along: where the picture's u axis goes"""
    p = np.array(p, float); n = np.cross(p, np.roll(p, -1, 0)).sum(0); l = np.linalg.norm(n)
    if l < .05: return []
    n /= l
    if n @ np.asarray(out, float) < 0: p, n = p[::-1], -n
    if along is not None: u = np.asarray(along, float); u = one(u - n * (u @ n)); v = np.cross(n, u)
    elif abs(n[2]) > .9: u, v = v3(1, 0, 0), v3(0, 1, 0)
    else: v = one(UP - n * n[2]); u = np.cross(v, n)
    w, h = size(mat); return [Poly(p, np.stack([(p @ u * scale + shift[0]) / w, (p @ v * scale + shift[1]) / h], 1), mat)]


def quad(p, mat, out, along=None, scale=1.0):
    """four corners that need not be flat: two triangles, folded along the shorter line, with one picture over both"""
    p = np.array(p, float); n = one(np.cross(p[2] - p[0], p[3] - p[1])); n = n if n @ np.asarray(out, float) > 0 else -n
    if along is not None: u = one(np.asarray(along, float) - n * (np.asarray(along, float) @ n)); v = np.cross(n, u)
    elif abs(n[2]) > .9: u, v = v3(1, 0, 0), v3(0, 1, 0)
    else: v = one(UP - n * n[2]); u = np.cross(v, n)
    w, h = size(mat); uv = np.stack([p @ u * scale / w, p @ v * scale / h], 1); r = []
    for t in (((0, 1, 2), (0, 2, 3)) if np.linalg.norm(p[0] - p[2]) < np.linalg.norm(p[1] - p[3]) else ((0, 1, 3), (1, 2, 3))):
        q, x = p[list(t)], uv[list(t)]; c = np.cross(q[1] - q[0], q[2] - q[0])
        if np.linalg.norm(c) < .05: continue
        r.append(Poly(q[::-1], x[::-1], mat) if c @ n < 0 else Poly(q, x, mat))
    return r


def skin(rows, mat, look, closed=False, mats=None):
    """a wall over rows of points (each the same number, the lowest row first). The picture goes on over all corners.
    look: a point from which it is seen, or a function: middle of a face -> direction. mats: another material for some columns, {column: material}"""
    R = np.array(rows, float); n, m = R.shape[:2]; w, h = size(mat); last = m if closed else m - 1; r = []
    steps = np.linalg.norm(np.roll(R, -1, 1) - R, axis=2).mean(0)[:last]; U = np.r_[0, np.cumsum(steps)]
    if closed and m > 2: U = U * max(1, round(U[-1] / w)) * w / U[-1]         # the end meets the beginning
    V = np.r_[0, np.cumsum(np.linalg.norm(R[1:] - R[:-1], axis=2).mean(1))]
    for i in range(n - 1):
        for k in range(last):
            j = (k + 1) % m; p = np.array([R[i, k], R[i, j], R[i + 1, j], R[i + 1, k]]); uv = np.array([(U[k], V[i]), (U[k + 1], V[i]), (U[k + 1], V[i + 1]), (U[k], V[i + 1])]); c = p.mean(0); d = look(c) if callable(look) else v3(look) - c
            mat_ = (mats or {}).get(k, mat); a, b = size(mat_)
            for t in (((0, 1, 2), (0, 2, 3)) if np.linalg.norm(p[0] - p[2]) < np.linalg.norm(p[1] - p[3]) else ((0, 1, 3), (1, 2, 3))):
                q, x = p[list(t)], uv[list(t)] / (a, b); s = np.cross(q[1] - q[0], q[2] - q[0])
                if np.linalg.norm(s) > .05: r.append(Poly(q[::-1], x[::-1], mat_) if s @ d < 0 else Poly(q, x, mat_))
    return r


def picture(p, mat, out):
    """the whole picture on four corners: bottom left, bottom right, top right, top left as seen from the front"""
    size(mat); p, uv = np.array(p, float), np.array([(0, 0), (1, 0), (1, 1), (0, 1)], float)
    if np.cross(p[1] - p[0], p[3] - p[0]) @ np.asarray(out, float) < 0: p, uv = p[::-1], uv[::-1]
    return [Poly(p, uv, mat)]


def both(p, uv, mat):
    """a face and its back side, a little apart: two faces on the same points would become one"""
    size(mat); p, uv = np.array(p, float), np.array(uv, float); n = one(np.cross(p[1] - p[0], p[2] - p[0])) * .15
    return [Poly(p + n, uv, mat), Poly((p - n)[::-1], uv[::-1], mat)]


def card(a, b, down, mat, repeat=1.0):
    """a flat picture that is seen from both sides, hanging from the line a - b"""
    a, b, down = v3(a), v3(b), v3(down); return both([a + down, b + down, b, a], [(0, 0), (repeat, 0), (repeat, 1), (0, 1)], mat)


def beam(a, b, w, h, mat, up=UP, caps=True, end=None, scale=1.0):
    """a square timber from a to b. end: width and height there"""
    a, b = v3(a), v3(b); d = one(b - a); s = np.cross(d, up); s = one(s) if np.linalg.norm(s) > .05 else v3(1, 0, 0); t = np.cross(s, d); ew, eh = end or (w, h)
    A = [a + s * x * w / 2 + t * y * h / 2 for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1))]; Z = [b + s * x * ew / 2 + t * y * eh / 2 for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    r = [q for i, o in enumerate((-t, s, t, -s)) for q in face([A[i], A[(i + 1) % 4], Z[(i + 1) % 4], Z[i]], mat, o, d, scale)]
    return r + (face(A, mat, -d, s) + face(Z, mat, d, s) if caps else [])


def block(lo, hi, mat, top=None, along=None, skip=()):
    """a box. skip: sides that nobody sees, (2, -1) is the one below"""
    a, b = v3(lo), v3(hi); lo, hi = np.minimum(a, b), np.maximum(a, b); r = []
    for ax in range(3):
        for sign, at in ((-1, lo), (1, hi)):
            if (ax, sign) in skip: continue
            o = [i for i in range(3) if i != ax]; p = np.zeros((4, 3)); p[:, ax] = at[ax]; p[:, o] = [(lo[o[0]], lo[o[1]]), (hi[o[0]], lo[o[1]]), (hi[o[0]], hi[o[1]]), (lo[o[0]], hi[o[1]])]
            n = np.zeros(3); n[ax] = sign; r += face(p, (top or mat) if ax == 2 and sign > 0 else mat, n, along)
    return r


def ring(at, r, sides=6, turn=0.):
    """corners around a point, for prism()"""
    return [(at[0] + r * np.cos(a), at[1] + r * np.sin(a)) for a in np.arange(sides) * 2 * np.pi / sides + turn]


def prism(foot, z0, z1, mat, top=None, shrink=1.0, lean=(0, 0), bottom=False):
    """a column over an outline; the top can be smaller and lean"""
    f = np.array(foot, float); c = f.mean(0); g = c + (f - c) * shrink + np.array(lean, float); r = []; N = len(f)
    for i in range(N):
        j = (i + 1) % N; m = (f[i] + f[j]) / 2 - c; r += quad([(*f[i], z0), (*f[j], z0), (*g[j], z1), (*g[i], z1)], mat, (*m, 0))
    r += face([(*p, z1) for p in g], top or mat, UP)
    return r + (face([(*p, z0) for p in f], mat, -UP) if bottom else [])


def boulder(at, across, seed, mat='nm_rock16', points=9):
    """a pointed rock with few faces. across: half of its size"""
    r = np.random.default_rng(seed); p = r.normal(size=(points, 3)); p /= np.linalg.norm(p, axis=1)[:, None]; p = p * r.uniform(.8, 1.1, (points, 1)) * v3(across) + v3(at)
    b = bmesh.new()
    for x in p: b.verts.new(x)
    bmesh.ops.convex_hull(b, input=b.verts); out = [q for f in b.faces for q in face([v.co[:] for v in f.verts], mat, np.array(f.verts[0].co) - v3(at))]; b.free()
    return out


def turned(polys, at=(0, 0, 0), yaw=0, pitch=0, roll=0):
    """faces that were built around 0 0 0, turned and put somewhere"""
    M, o = matrix(yaw, pitch, roll), v3(at); return [Poly(q.p @ M.T + o, q.uv, q.mat) for q in polys]


def pipe(points, r, mat, sides=6, caps=True):
    """a pipe with corners along a line; also for cables, with three sides"""
    P = [v3(p) for p in points]; R = []
    for i, p in enumerate(P):
        d = one(P[min(i + 1, len(P) - 1)] - P[max(i - 1, 0)]); s = np.cross(d, UP); s = one(s) if np.linalg.norm(s) > .05 else v3(1, 0, 0); t = np.cross(s, d)
        R.append([p + (s * np.cos(a) + t * np.sin(a)) * r for a in np.arange(sides) * 2 * np.pi / sides + np.pi / sides])
    return hull_faces(R, checked(mat), False, caps)


def checked(mat): size(mat); return mat


def cable(a, b, sag, mat='nm_metal5', r=.9, parts=6):
    """hangs between two points"""
    a, b = v3(a), v3(b); return pipe([a + (b - a) * t - UP * sag * 4 * t * (1 - t) for t in np.linspace(0, 1, parts + 1)], r, mat, 3, False)


def wall(a, b, z0, z1, thick, mat, holes=(), frame=None, inside=None, bar=6):
    """from a to b (x, y), with doors and windows: (from, to, below, above) along it. inside: another material on the left side"""
    a, b = v3(*a[:2], 0), v3(*b[:2], 0); d = one(b - a); L = np.linalg.norm(b - a); left = np.cross(UP, d); r = []; at = 0; P = lambda s, z: a + d * s + UP * z

    def part(s0, s1, l, h):
        if s1 - s0 < .5 or h - l < .5: return []
        q = beam(P(s0, (l + h) / 2), P(s1, (l + h) / 2), thick, h - l, mat)
        if inside: q = [x for f in q for x in (face(f.p, inside, left, d) if f.n @ left > .9 else [f])]
        return q
    for s0, s1, l, h in sorted(holes):
        r += part(at, s0, z0, z1) + part(s0, s1, z0, l) + part(s0, s1, h, z1); at = s1; w = thick + 4
        if frame:
            r += beam(P(s0, l), P(s0, h + bar / 2), w, bar, frame, up=d) + beam(P(s1, l), P(s1, h + bar / 2), w, bar, frame, up=d) + beam(P(s0 - bar / 2, h), P(s1 + bar / 2, h), w, bar, frame)
            if l > z0 + 4: r += beam(P(s0 - bar, l), P(s1 + bar, l), w + 6, bar - 1, frame)
    return r + part(at, L, z0, z1)


def stairs(a, b, width, mat, top=None, step=8):
    """from a up to b, solid below. The height of a step divides the way evenly, 8 is usual, 18 the most"""
    a, b = v3(a), v3(b); n = max(1, round((b[2] - a[2]) / step)); assert (b[2] - a[2]) / n <= 18, 'steps too high'
    d = v3(*(b - a)[:2], 0); L = np.linalg.norm(d); d = one(d); s = np.cross(d, UP) * width / 2; assert L / n >= 8, 'steps too short'; r = []; h = (b[2] - a[2]) / n
    for i in range(n):
        z0, z1 = a[2] + h * i, a[2] + h * (i + 1); p, q, e = a + d * L * i / n, a + d * L * (i + 1) / n, a + d * L; at = lambda x, z, k: v3(*(x + s * k)[:2], z)
        r += face([at(p, z0, -1), at(p, z0, 1), at(p, z1, 1), at(p, z1, -1)], mat, -d) + face([at(p, z1, -1), at(p, z1, 1), at(q, z1, 1), at(q, z1, -1)], top or mat, UP, s)
        for k in (-1, 1): r += face([at(p, a[2], k), at(q, a[2], k), at(q, z1, k), at(p, z1, k)], mat, s * k)
    return r + face([at(e, a[2], -1), at(e, a[2], 1), at(e, b[2], 1), at(e, b[2], -1)], mat, d)


def ramp(a, b, width, mat, thick=8):
    """a slope to walk on"""
    a, b = v3(a), v3(b); assert abs(b[2] - a[2]) <= np.linalg.norm((b - a)[:2]), 'steeper than 45 degrees'
    d = one(b - a); up = one(np.cross(np.cross(d, UP), d)); return beam(a - up * thick / 2, b - up * thick / 2, width, thick, mat, up=up)


def gable(lo, hi, rise, mat, over=14, thick=4, along='x', under=None, ends=None):
    """a roof with two slopes over the box lo - hi (only x, y; z is the top of the walls of lo). ends: material of the triangles"""
    (x0, y0, z), (x1, y1) = v3(lo), v3(hi)[:2]; flip = along == 'y'
    if flip: x0, y0, x1, y1 = y0, x0, y1, x1
    m = (y0 + y1) / 2; slope = rise / (m - y0); r = []
    for s, e in ((-1, y0 - over), (1, y1 + over)):
        p = [v3(x0 - over, e, z - over * slope), v3(x1 + over, e, z - over * slope), v3(x1 + over, m, z + rise), v3(x0 - over, m, z + rise)]; n = one(v3(0, s * slope, 1)); q = [x + n * thick for x in p]; q[2][1] = q[3][1] = m; q[2][2] = q[3][2] = z + rise + thick / n[2]
        r += face(q, mat, n) + face(p, under or mat, -n)
        for i, j, o in ((0, 1, v3(0, s, 0)), (1, 2, v3(1, 0, 0)), (3, 0, v3(-1, 0, 0))): r += face([p[i], p[j], q[j], q[i]], under or mat, o)
    if ends:
        for x, s in ((x0, -1), (x1, 1)):
            for k in (0, 1): r += face([(x + s * k * -4, y0, z), (x + s * k * -4, y1, z), (x + s * k * -4, m, z + rise)], ends, (s * (1 - 2 * k), 0, 0))
    if flip:
        for q in r: q.p = q.p[::-1, [1, 0, 2]].copy(); q.uv = q.uv[::-1].copy()
    return r


def railing(points, mat='nm_metal8', tall=38, gap=90, bars=(38, 20)):
    """posts and bars along a line, for example above a hall"""
    r = []; P = [v3(p) for p in points]
    for i, (a, b) in enumerate(zip(P, P[1:])):
        m = max(1, round(np.linalg.norm(b - a) / gap)); r += [q for z in bars for q in beam(a + UP * z, b + UP * z, 3.5, 3.5, mat)]
        r += [q for k in range(m + (i == len(P) - 2)) for q in beam(a + (b - a) * k / m, a + (b - a) * k / m + UP * tall, 4, 4, mat, up=(1, 0, 0))]
    return r


def fence(points, wire, tall=96, gap=128, post='nm_metal8', repeat=None):
    """(solid, to look at): posts, and wire that is seen from both sides"""
    posts, net = [], []; P = [v3(p) for p in points]
    for i, (a, b) in enumerate(zip(P, P[1:])):
        L = np.linalg.norm(b - a); m = max(1, round(L / gap)); net += card(a + UP * tall, b + UP * tall, -UP * tall, checked(wire), repeat or L / SIZE[wire][0])
        posts += [q for k in range(m + (i == len(P) - 2)) for q in beam(a + (b - a) * k / m - UP * 8, a + (b - a) * k / m + UP * (tall + 6), 5, 5, post, up=(1, 0, 0))]
    return posts, net


def door_faces(w, h, thick, mat, frame=None):
    """a door with a frame around it, hinge at 0 0 0, for turning('func_door_rotating', ...)"""
    r = block((0, -thick / 2, 1), (w, thick / 2, h), mat)
    if frame: r += [q for y in (-1, 1) for lo, hi in (((0, 1), (5, h)), ((w - 5, 1), (w, h)), ((5, h - 6), (w - 5, h)), ((5, 1), (w - 5, 9)), ((5, h * .45), (w - 5, h * .45 + 5))) for q in block((lo[0], y * thick / 2, lo[1]), (hi[0], y * (thick / 2 + 1), hi[1]), frame)]
    return r


# --- ground, rock, water ------------------------------------------------------------------------------------------------
def inside_line(p, line):
    a = np.asarray(line, float)[:, :2]; b = np.roll(a, -1, 0); up = (a[:, 1] > p[1]) != (b[:, 1] > p[1]); t = np.where(up, b[:, 1] - a[:, 1], 1)
    return (up & (p[0] < (b[:, 0] - a[:, 0]) * (p[1] - a[:, 1]) / t + a[:, 0])).sum() % 2 == 1


def inset(P, dist):
    """an outline moved inwards, by one distance or one for each corner"""
    P = np.array(P, float)[:, :2]; dist = np.broadcast_to(dist, len(P)); r = []; way = np.sign(sum(np.cross(P[i], P[(i + 1) % len(P)]) for i in range(len(P))))
    for i, p in enumerate(P):
        d0, d1 = one(p - P[i - 1]), one(P[(i + 1) % len(P)] - p); n0, n1 = [np.array((-d[1], d[0])) * way for d in (d0, d1)]; m = n0 + n1; r.append(p + m / max(m @ m / 2, .35) * dist[i])
    return np.array(r)


def land(rings, flat_mat, steep_mat=None, steep=.45, side=UP):
    """ground between closed lines, the largest first: each a list of (x, y, z). Slopes of more than `steep` get the other material"""
    V, E, H = [], [], []
    for p in rings:
        p = np.array(p, float); k = len(V); V += [Vector(x) for x in p[:, :2].tolist()]; H += p[:, 2].tolist(); E += [(k + i, k + (i + 1) % len(p)) for i in range(len(p))]
    P, _, F, orig, *_ = delaunay_2d_cdt(V, E, [], 0, .01); lost = [tuple(round(x) for x in p) for p, o in zip(P, orig) if not o]; assert not lost, f'lines of the ground cross at {lost}'
    P = [np.array((*p[:], H[o[0]])) for p, o in zip(P, orig)]; r = []
    for f in F:
        t = np.array([P[i] for i in f])
        if inside_line(t.mean(0), rings[0]): n = one(np.cross(t[1] - t[0], t[2] - t[0])); r += face(t, steep_mat if steep_mat and np.hypot(*n[:2]) / max(abs(n[2]), 1e-6) > steep else flat_mat, side, v3(1, 0, 0))
    return r


def cliff(line, z0, z1, mat='nm_rock16', rough=26, lean=20, rows=3, seed=1, look=None, closed=False):
    """rock along a line of (x, y), each corner with its own lean. look: a point (x, y) on the side from which it is seen; without one it is seen from the left of the line. z0, z1: numbers or one for each corner"""
    q = random.Random(seed); P = np.array(line, float)[:, :2]; N = len(P); z0, z1 = np.broadcast_to(z0, N), np.broadcast_to(z1, N); look = v3(*look[:2], 0) if look is not None else None; R = []
    for k in range(rows + 1):
        row = []
        for i, p in enumerate(P):
            d = one(P[(i + 1) % N if closed else min(i + 1, N - 1)] - P[i - 1 if closed else max(i - 1, 0)]); n = np.array((d[1], -d[0]))
            if look is not None and n @ (look[:2] - p) > 0: n = -n       # it leans away from there
            t = k / rows; row.append(v3(*(p + n * (lean * t + q.uniform(-rough, rough) * (0 < k) * .7) + d * q.uniform(-rough, rough) * .5 * (0 < k) * (closed or 0 < i < N - 1)), z0[i] + (z1[i] - z0[i]) * t + q.uniform(-rough, rough) * .6 * (0 < k < rows)))
        R.append(row)
    def side(m):
        i = int(np.argmin(np.linalg.norm((P + np.roll(P, -1, 0))[:None if closed else -1] / 2 - m[:2], axis=1))); d = P[(i + 1) % N] - P[i]; n = v3(-d[1], d[0], 0)
        return v3(*(look[:2] - m[:2]), 0) if look is not None else n
    return skin(R, mat, side, closed)


def tunnel(points, width, height, mat='nm_rock16', floor=None, rough=9, seed=1, ends=None):
    """a tunnel with a flat floor, straight walls and a low gable, along x, y, z of the floor. ends: outlines of five corners to begin and to
    end with (floor left, floor right, right, top, left), as opening() gives them"""
    P = [v3(p) for p in points]; q = random.Random(seed); R = []
    for i, p in enumerate(P):
        d = one((P[min(i + 1, len(P) - 1)] - P[max(i - 1, 0)])[:2]); l = v3(-d[1], d[0], 0); e = i in (0, len(P) - 1); u = lambda x: 0 if e else q.uniform(-x, x); w = width / 2 + u(rough)
        R.append([p + l * w, p - l * w, p - l * (w - u(rough) - rough) + UP * (height * .72 + u(rough)), p + l * u(rough) + UP * (height + u(rough)), p + l * (w - u(rough) - rough) + UP * (height * .72 + u(rough))])
    if ends: R[0], R[-1] = ends[0] or R[0], ends[1] or R[-1]
    r = []; along = 0.; w, h = size(mat)
    for a, b in zip(R, R[1:]):
        a, b = np.array(a), np.array(b); mid = (a.mean(0) + b.mean(0)) / 2; L = np.linalg.norm(b.mean(0) - a.mean(0)); around = np.r_[0, np.cumsum(np.linalg.norm(np.roll(R[min(1, len(R) - 1)], -1, 0) - R[min(1, len(R) - 1)], axis=1))]
        for k in range(5):
            j = (k + 1) % 5; p = np.array([a[k], b[k], b[j], a[j]]); m = (floor or mat) if k == 0 else mat
            if k == 0: r += quad(p, m, UP); continue
            uv = np.array([(along, around[k]), (along + L, around[k]), (along + L, around[k + 1]), (along, around[k + 1])]) / (w, h)
            for t in (((0, 1, 2), (0, 2, 3)) if np.linalg.norm(p[0] - p[2]) < np.linalg.norm(p[1] - p[3]) else ((0, 1, 3), (1, 2, 3))):
                q, x = p[list(t)], uv[list(t)]; s = np.cross(q[1] - q[0], q[2] - q[0])
                if np.linalg.norm(s) > .05: r.append(Poly(q[::-1], x[::-1], m) if s @ (mid - q.mean(0)) < 0 else Poly(q, x, m))
        along += L
    return r


def opening(a, b, s0, s1, floor, side, top):
    """the outline of a mouth in the wall from a to b (x, y): floor (s0, then s1 along it), side, top, side"""
    a, b = v3(*a[:2], 0), v3(*b[:2], 0); d = one(b - a); P = lambda s, z: a + d * s + UP * z; return [P(s0, floor), P(s1, floor), P(s1, side), P((s0 + s1) / 2, top), P(s0, side)]


def with_hole(mouth, corners, mat, out):
    """a wall (corners: a below, b below, b above, a above) with such an opening"""
    a, b, c, d = [v3(x) for x in corners]; p0, p1, p2, top, p3 = mouth; share = lambda p: np.linalg.norm((p - a)[:2]) / np.linalg.norm((b - a)[:2]); hi = lambda p: d + (c - d) * share(p); lo = lambda p: a + (b - a) * share(p)
    return [q for p in ([a, lo(p0), p0, p3, hi(p3), d], [lo(p1), b, c, hi(p2), p2, p1], [p3, top, hi(top), hi(p3)], [top, p2, hi(p2), hi(top)]) for q in face(p, mat, out)]


def cut_walls(lo, hi, what=None):
    """takes a box of this place out of the old walls, for a door or a tunnel. Returns the material that was there most"""
    o = OB[what] if what else like(); M, at = STACK[-1]; box = np.minimum(v3(lo), v3(hi)), np.maximum(v3(lo), v3(hi)); old = read(o); r = []; gone = {}
    for q in old:
        p = (q.p - at) @ M
        if (p.max(0) <= box[0] + .05).any() or (p.min(0) >= box[1] - .05).any(): r.append(q); continue
        local = Poly(p, q.uv, q.mat); left = without(local, box); area = lambda x: np.linalg.norm(np.cross(x, np.roll(x, -1, 0)).sum(0)) / 2; d = area(p) - sum(area(x.p) for x in left)
        if d < .5: r.append(q); continue
        gone[q.mat] = gone.get(q.mat, 0) + d
        for x in left: x.p = x.p @ M.T + at; r.append(x)
    write(o, r); NOW['solid'] = None; assert gone, f'no wall of {o.name} in the box {world(lo).round()} {world(hi).round()}'
    say('cut out of', o.name, {k: round(x) for k, x in gone.items()}); return max(gone, key=gone.get)


def water(outline, bottom, top, name='water', surface=None, below=None, **keys):
    """a body of water over an outline. Looks like that of the nearest old area when nothing else is said"""
    old = next((o for o in OB if o.get('classname') == 'func_water' and root(o) == NOW['area']), None) or next((o for o in OB if o.get('classname') == 'func_water'), None)
    k = {a: x for a, x in old.items() if isinstance(x, (str, int, float)) and a != 'targetname'} if old else {'classname': 'func_water', 'skin': '-3'}
    surface = checked(surface or next((q.mat for q in (read(old) if old else ()) if q.mat.startswith('!')), '!nm_water3')); below = checked(below or 'aaatrigger'); P = np.array(outline, float)[:, :2]; r = []
    for t in tessellate_polygon([[Vector((*p, 0)) for p in P]]): r += face([(*P[i], top) for i in t], surface, UP) + face([(*P[i], bottom) for i in t], below, -UP)
    for i in range(len(P)):
        j = (i + 1) % len(P); w = P[j] - P[i]; o = np.array((-w[1], w[0])); o = -o if inside_line((P[i] + P[j]) / 2 + one(o) * 2, P) else o
        r += face([(*P[i], bottom), (*P[j], bottom), (*P[j], top), (*P[i], top)], below, (*o, 0))
    return brush('func_water', r, name=name, **{**k, **keys})


def sky(outline, z0, z1, mat='sky'):
    """walls of sky around an outline and a lid, seen from inside"""
    P = np.array(outline, float)[:, :2]; c = v3(*P.mean(0), (z0 + z1) / 2); r = []
    for i in range(len(P)): j = (i + 1) % len(P); p = [(*P[i], z0), (*P[j], z0), (*P[j], z1), (*P[i], z1)]; r += face(p, mat, c - np.mean(p, 0))
    return r + [q for t in tessellate_polygon([[Vector((*p, 0)) for p in P]]) for q in face([(*P[i], z1) for i in t], mat, -UP)]


# --- making objects -----------------------------------------------------------------------------------------------------
def moved(polys): M, o = STACK[-1]; return [Poly(q.p @ M.T + o, q.uv, q.mat) for q in polys]


def put(name, *polys, keys={}):
    """a solid object. The same name again: more of the same object. A name in the plural is taken apart into single things"""
    faces = moved([q for p in polys for q in p]); name = full(name); assert faces, f'{name} has no faces'
    if name in OB: write(OB[name], read(OB[name]) + faces); o = OB[name]
    else: o = new(name, faces, like(), dict(keys))
    if not keys.get('solid', 1) == 0: NOW['solid'] = None
    return o


def show(name, *polys): return put(name, *polys, keys={'solid': 0})


def thing(name, at, yaw=0, pitch=0, roll=0, solid=True):
    """something from the library of the asset browser (its .glb lies in things/ beside the script, or in the library)"""
    if name not in NOW['things']:
        file = next((f for f in (os.path.join(NOW['folder'], 'things', name + '.glb'), *(os.path.join(d, name + '.glb') for d in NOW.get('library', ()))) if os.path.exists(f)), None); assert file, f'no thing {name}'
        have = set(OB); bpy.ops.import_scene.gltf(filepath=file, import_shading='FLAT'); mine = [o for o in OB if o not in have]; bpy.context.view_layer.update(); polys = [q for o in mine if o.type == 'MESH' for q in read(o)]
        for q in polys:
            base = re.sub(r'\.\d{3}$', '', q.mat)
            if base not in bpy.data.materials: bpy.data.materials[q.mat].name = base
            q.mat = base
        for o in mine: OB.remove(o)
        SIZE.update({k: x for k, x in sizes().items() if k not in SIZE}); NOW['things'][name] = polys
    return (put if solid else show)(numbered(full(name.split('/')[-1].replace('_', ' '))), turned(NOW['things'][name], at, yaw, pitch, roll))


def entity(cls, at, yaw=None, name=None, **keys):
    if yaw is not None: keys['angles'] = f'0 {yaw_of(yaw):g} 0'
    return point(numbered(full(name or cls)), world(at), {'classname': cls, **{k: str(x) for k, x in keys.items()}}, like())


TREES = {'pinetree': 706, 'see_derewo': 550, 'buzzer_tree': 495, 's_tree': 463, 's_tree2': 417, 'hessi_zypresse': 223, 'hil_baum01': 512, 'hil_baum02': 512, 'normal_tree': 233}        # models: how tall they are at scale 1


def tree(at, kind='conifer', tall=500, yaw=None, trunk=0, name=None):
    """a tree that the renderer draws: "conifer", "broadleaf" or a model of TREES. trunk: half of the width of what one bumps into,
    0 where nobody gets to it. Each looks different, but the same after every build"""
    p = world(at); q = random.Random(f'{kind} {np.round(p).tolist()}'); keys = {'tree': kind, 'tall': tall, 'seed': q.randrange(1, 1 << 24)}
    if kind in TREES: keys['scale'] = round(tall / TREES[kind], 3)
    if trunk: keys.update(trunk=trunk, trunkheight=min(round(tall * .8), 400))
    return entity('th_tree', at, q.uniform(0, 360) if yaw is None else yaw, name or 'tree', **keys)


def cut_trees(lo, hi):
    """removes the trees that stand in a box: room for something new"""
    lo, hi = world(lo), world(hi); lo, hi = np.minimum(lo, hi), np.maximum(lo, hi); n = 0
    for o in [o for o in OB if o.get('classname') == 'th_tree']:
        p = G(np.array(o.matrix_world.translation))
        if (p > lo).all() and (p < hi).all(): OB.remove(o); n += 1
    return n


def old_trees(lists, areas):
    """the trees of the original maps, from trees.json"""
    count, out = {}, {}
    for o in [o for o in OB if o.get('classname') in ('cycler_tree', 'cycler_tree_large')]: OB.remove(o)
    for o in OB:
        if o.get('classname') == 'info_plants': o['only'] = 'grass'
    for name, rows in lists.items():
        if name not in areas: continue
        at = np.array([t[1:4] for t in rows], float) + np.array(lib.AT[name][1], float); tall = np.array([t[6] for t in rows], float)
        # a tree that stands behind the painted wall of its own area can stand in a room of another one
        inside = np.zeros(len(rows), bool)
        for other, a in areas.items():
            if other == name: continue
            for part in (.1, .25, .45):
                P = at + np.array((0, 0, 1)) * (tall * part)[:, None]
                inside |= a.air(P) & ~a.lost(P)
        inside &= np.array([t[8] == 0 for t in rows])        # what one could bump into was wanted there
        out[name] = int(inside.sum())
        parent = OB[name]; back = parent.matrix_world.inverted(); where = OB[name + ' walls'].users_collection[0]
        for i, t in enumerate(rows):
            if inside[i]: continue
            o = OB.new(f'{name} tree {i + 1}', None); o.empty_display_size = .3; o.parent = parent; where.objects.link(o); o.location = back @ Vector(B(at[i]))
            o['classname'] = 'th_tree'; o['tree'] = t[0]; o['tall'] = f'{t[6]:g}'
            if t[4]: o['angles'] = f'0 {t[4]:g} 0'
            if t[5] != 1: o['scale'] = f'{t[5]:g}'
            if t[7]: o['seed'] = str(t[7])
            if t[8]: o['trunk'] = f'{t[8]:g}'; o['trunkheight'] = f'{t[9]:g}'
            count[name] = count.get(name, 0) + 1
    bpy.context.view_layer.update()
    say('trees', count, 'left out, because they stand in another area:', {k: v for k, v in out.items() if v})


def brush(cls, polys, name=None, **keys):
    keys.pop('classname', None); return new(numbered(full(name or cls)), moved(polys), like(), {'classname': cls, **{k: str(x) for k, x in keys.items()}})


def trigger(cls, lo, hi, **keys): return brush(cls, solid(np.minimum(v3(lo), v3(hi)), np.maximum(v3(lo), v3(hi)), checked('aaatrigger')), **keys)


def turning(cls, polys, at, name=None, **keys):
    """something that turns around `at`"""
    o = brush(cls, polys, name, **keys); q = read(o); w = o.matrix_world.copy(); w.translation = Vector(B(np.array([world(at)], float))[0]); o.matrix_world = w; bpy.context.view_layer.update(); write(o, q); return o


def sound(file, at, targetname='', volume=10, pitch=100, near=2, loop=True, **keys):
    """near: 1 a small circle, 2 a room, 4 a hall, 8 everywhere. A sound without a loop needs a name and is played by it"""
    k = {'message': file, 'health': volume, 'pitch': pitch, 'pitchstart': pitch, 'spawnflags': near + (0 if loop else 48), **{x: 0 for x in ('preset', 'volstart', 'fadein', 'fadeout', 'spinup', 'spindown', 'lfotype', 'lforate', 'lfomodpitch', 'lfomodvol', 'cspinup')}, **keys}
    assert loop or targetname, 'nobody can play a sound without a name'
    if targetname: k['targetname'] = targetname
    return entity('ambient_generic', at, **k)


# --- lamps: by what they are, so that none is stronger than its fixture ---------------------------------------------------
KINDS = {                 # watt, radius of the source, colour
    'glimmer': (.4, 1.5, (1, .7, .4)), 'candle': (2, 2, (1, .6, .25)), 'oil': (4, 3, (1, .62, .28)), 'warning': (4, 3, (1, .3, .1)), 'bulb': (5, 3, (1, .82, .55)),
    'tube': (6, 6, (.8, .92, 1)), 'yard': (15, 4, (1, .8, .5)), 'emergency': (15, 4, (1, .12, .06)), 'landmark': (240, 14, (.6, .7, 1)), 'fill': (40, 60, (.5, .6, .8))}


def light(kind, at, watt=None, color=None, style=None, switch=None, volumetric=False):
    """switch: a targetname, then triggers turn it on and off (starts dark with switch='-name')"""
    w, r, c = KINDS[kind]; o = OB.new(numbered(full('light')), bpy.data.lights.new(full('light'), 'POINT')); like().users_collection[0].objects.link(o); o.parent = like().parent
    o.data.color, o.data.energy, o['_radius'] = color or c, watt or w, r; bpy.context.view_layer.update(); place(o, world(at))
    if kind == 'fill': o['_fill'] = 1
    if volumetric: o['_volumetric'] = 1
    if switch:
        style = NOW.setdefault('styles', {}).get(switch.lstrip('-')) or free_style(); NOW['styles'][switch.lstrip('-')] = style
        if not any(x.get('targetname') == switch.lstrip('-') and x.get('classname') == 'light' for x in OB): entity('light', at, targetname=switch.lstrip('-'), style=style, spawnflags=int(switch[0] == '-'))
    if style is not None: o['style'] = style
    return o


def free_style():
    used = {int(float(o['style'])) for o in OB if 'style' in o and str(o['style']).replace('.', '', 1).isdigit()}; return next(n for n in range(200, 255) if n not in used)


def oil_lamp(at, **keys):
    """stands on something and burns"""
    x, y, z = at; n = numbered(full('oil lamp')); six = lambda r: ring(at, r)
    show(n, prism(six(5), z, z + 5, 'nm_metal2', shrink=.8), prism(six(2.4), z + 5, z + 15, 'nm_glass5'), prism(six(4.6), z + 15, z + 19, 'nm_metal2', shrink=.4, bottom=True), *(beam((x + s * 4, y, z + 4), (x + s * 4, y, z + 16), .8, .8, 'nm_metal2', up=(1, 0, 0)) for s in (-1, 1)))
    return light('oil', (x, y, z + 24), style=keys.pop('style', 6), **keys)


def bulb(at, drop=24, **keys):
    """hangs from the ceiling at `at`"""
    x, y, z = at; n = numbered(full('bulb')); b = z - drop
    show(n, beam((x, y, b + 8), (x, y, z), 1, 1, 'nm_metal5', up=(1, 0, 0)), prism(ring(at, 9, 8), b + 3, b + 9, 'nm_metal8', shrink=.25, bottom=True), prism(ring(at, 2.4), b - 3, b + 3, 'nm_glass5', bottom=True)); return light('bulb', (x, y, b - 8), **keys)


def tube(a, b, **keys):
    """a neon tube below the ceiling, from a to b"""
    a, b = v3(a), v3(b); show(numbered(full('tube')), beam(a - UP * 2, b - UP * 2, 9, 4, 'nm_metal2'), beam(a - UP * 5.5, b - UP * 5.5, 2.6, 2.6, 'nm_glass5')); return light('tube', (a + b) / 2 - UP * 13, **keys)


def yard_lamp(at, yaw=0, tall=170, **keys):
    """a wooden post with an arm and a shade. yaw: where the arm goes"""
    with here(at, yaw):
        n = numbered(full('yard lamp')); put(n, beam((0, 0, -10), (0, 0, tall), 7, 7, 'nm_wood24', up=(1, 0, 0)), beam((0, 0, tall - 8), (34, 0, tall - 4), 4, 4, 'nm_metal5'), prism(ring((34, 0), 12, 8), tall - 18, tall - 8, 'nm_metal8', shrink=.3, bottom=True), prism(ring((34, 0), 3), tall - 23, tall - 18, 'nm_glass5', bottom=True))
        return light('yard', (34, 0, tall - 29), **keys)


def sign(mat, at, yaw, w, h, posts=0, name='sign'):
    """a board with a whole picture. at: its middle, posts: how far they go down below it"""
    with here(at, yaw):
        q = [(0, x * w / 2, z * h / 2) for x, z in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
        return put(numbered(full(name)), picture(q, mat, (1, 0, 0)), beam((-2.2, -w / 2, 0), (-2.2, w / 2, 0), 4, h, 'nm_wood13'), *(beam((-6, x * w * .36, -posts - h / 2), (-6, x * w * .36, h / 2 + 6), 6, 6, 'nm_wood24', up=(1, 0, 0)) for x in (-1, 1) if posts))


def walkway(points, width=92, name='walkway', ground=None, seed=3, mat='nm_wood13', under='nm_wood16'):
    """single planks to look at and one smooth strip to walk on, on posts where the ground is far below. ground: height(x, y), or None for what is there"""
    q = random.Random(seed); name = full(name); ground = ground or (lambda x, y: floor_at(x, y, 9999, local=True))
    for a, b in zip(points, points[1:]):
        a, b = v3(a), v3(b); d = one(b - a); s = one(np.cross(d, UP)); up = np.cross(s, d); L = np.linalg.norm(b - a); n = max(1, round(L / 15)); step = L / n; r = []
        for i in range(n):
            c = a + d * step * (i + .5); w = width / 2 + q.uniform(-3, 5); t = s * w + d * q.uniform(-1.2, 1.2); o = s * q.uniform(-2, 2) + up * (q.uniform(-2.4, -1.4) + (q.uniform(-1.5, 0) if q.random() < .2 else 0)); r += beam(c + o - t, c + o + t, step - 1.6, 3, mat, up=up)
        for side in (-1, 1): r += beam(a + s * side * (width / 2 - 12) - up * 8, b + s * side * (width / 2 - 12) - up * 8, 6, 9, under, up=up)
        show(name, r); m = max(1, round(L / 130)); posts = []
        for i in range(m + 1):
            for side in (-1, 1):
                p = a + d * (L * (i + .06) / (m + .12)) + s * side * (width / 2 + 5); g = ground(p[0], p[1])
                if g is not None and p[2] - g >= 14: posts.append(beam((p[0], p[1], g - 10), (p[0] + q.uniform(-3, 3), p[1] + q.uniform(-3, 3), p[2] + q.choice((6, 12, 26, 34))), 8, 8, 'nm_wood24', up=(1, 0, 0)))
        put(name + ' strip', beam(a - up * 3, b - up * 3, width, 6, 'null', up=up))
        if posts: put(name + ' posts', *posts)


# --- where things stand -------------------------------------------------------------------------------------------------
AIR = re.compile(r'^(!|\*|aaatrigger|trigger|clip|sky|origin|hint|skip)|water', re.I)


def tree_of(objects):
    """what a ray meets: faces of these objects, as (BVHTree, name of the object of each face)"""
    V, F, who = [], [], []
    for o in objects:
        for q in read(o):
            if AIR.search(q.mat): continue
            k = len(V); V += q.p.tolist(); F.append(list(range(k, k + len(q.p)))); who.append(o.name)
    return (BVHTree.FromPolygons(V, F), who) if F else (None, who)


def solids():
    if NOW['solid'] is None: NOW['solid'] = tree_of([o for o in OB if o.type == 'MESH' and o.parent and o.get('solid', 1) != 0 and (not o.get('classname') or o.get('classname') in ('func_wall', 'func_breakable', 'func_detail')) and len(o.data.polygons)])[0]
    return NOW['solid']


def floor_at(x, y, below=9999, local=False):
    """height of what one stands on at x, y, below a height. local: in and out as numbers of this place (not for a leaning one)"""
    p = world((x, y, 0)) if local else v3(x, y, 0); z0 = STACK[-1][1][2] if local else 0; hit = solids().ray_cast(Vector((p[0], p[1], below)), Vector((0, 0, -1)))[0]
    return None if hit is None else float(hit[2] - z0)


def stand(at, sink=0, up=60):
    """the same place, on the ground below it"""
    p = world(at); z = floor_at(p[0], p[1], p[2] + up); assert z is not None, f'nothing below {p.round()}'
    return (at[0], at[1], at[2] + z - p[2] - sink)


def is_free(at, half=16, tall=72):
    """nothing in a box that stands there"""
    p = world(at); t = solids()
    for z in np.linspace(2, tall - 2, 5):
        for a in np.arange(8) * np.pi / 4:
            if t.ray_cast(Vector(p + UP * z), Vector((np.cos(a), np.sin(a), 0)), half * (1.4 if a % (np.pi / 2) > .1 else 1))[0] is not None: return False
    return t.ray_cast(Vector(p + UP * 2), Vector((0, 0, 1)), tall - 2)[0] is None


def scatter(outline, count, gap=60, ways=(), clear=80, seed=1, where=None):
    """places (x, y) in an outline, `gap` apart, and `clear` away from the ways (lists of points)"""
    q = random.Random(seed); P = np.array(outline, float)[:, :2]; lo, hi = P.min(0), P.max(0); r = []; W = [(v3(a)[:2], v3(b)[:2]) for w in ways for a, b in zip(w, w[1:])]
    for _ in range(count * 60):
        if len(r) == count: break
        p = np.array((q.uniform(lo[0], hi[0]), q.uniform(lo[1], hi[1])))
        if not inside_line(p, P) or any(np.linalg.norm(p - x) < gap for x in r) or (where and not where(*p)): continue
        if any(np.linalg.norm(p - a - (b - a) * np.clip((p - a) @ (b - a) / max((b - a) @ (b - a), 1e-9), 0, 1)) < clear for a, b in W): continue
        r.append(p)
    return [tuple(p) for p in r]


# --- for the checks -----------------------------------------------------------------------------------------------------
def way(*points):
    """the player walks here (points on the floor). checks.py walks it with a box and looks around on it"""
    NOW['ways'].append((NOW['place'], [world(p) for p in points]))


def fine(a, b='*'):
    """two objects may go into each other: names or beginnings of names"""
    NOW['fine'].append((full(a), full(b) if b != '*' else b))


# --- finding old objects ------------------------------------------------------------------------------------------------
number = lambda o: (verts(o).min(0) + verts(o).max(0)) / 2 if o.type == 'MESH' else G(np.array(o.matrix_world.translation))
kind = lambda o: o.get('classname') or o.type


def find(what, area, at, near=2):
    """the one object of a kind (class or type) at a place"""
    r = [o for o in OB if o.parent and kind(o) == what and root(o) == area and np.abs(number(o) - at).max() < near]; assert len(r) == 1, (what, area, at, [o.name for o in r]); return r[0]
