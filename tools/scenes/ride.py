"""The road to Rockwell: the map of the opening ride.

    python ride.py RUNTIME SCENE_FOLDER

Everything is placed along the road: s is the distance from its start, lat the distance to the left of its middle.
Writes maps/ride/world.glb, the trees, the weather and scripts/ride_road.lua with the way of the car, for the script of
the ride, which is ride.lua next to this file. The textures come from the game's own .wad files, signs are painted here.
"""
import importlib.util
import io
import json
import math
import sys
from collections import defaultdict
from pathlib import Path

import numpy as np

import kit
import roadside as RS
from kit import V, Image, Model, box, draw, font, grid, noise, pixels, rg, rng, tint, unit

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
spec = importlib.util.spec_from_file_location('bsp_to_glb', Path(__file__).resolve().parents[1] / 'bsp-to-glb.py')
B = importlib.util.module_from_spec(spec)
spec.loader.exec_module(B)


# few corners, like the rest of the game
def tube(path, radius, sides=4, turn=math.pi / 4, flat=1.0, up=None):
    return kit.tube(path, np.asarray(radius, float) * 1.08, min(sides, 6), turn, flat, up)


def turned(profile, origin, axis, sides=6, first=None):
    return kit.turned(profile, origin, axis, min(sides, 8), first)


def ring(centre, axis, radius, thick, around=10, sides=4):
    return kit.ring(centre, axis, radius, thick, 10, 4)


START, END = -3200.0, 39500.0
STATION, TUNNEL, VILLAGE, HOUSES, LAKE, STRIKE = 420.0, (13500.0, 16500.0), (17300.0, 21600.0), (23900.0, 27600.0), (28900.0, 36900.0), 34700.0
CRAB, TITLE = 19850.0, 23050.0
ROAD = 118.0
FARMS = ((3650., 4350.), (6600., 7050.), (9450., 10000.))        # level ground for what stands alone in the woods before the tunnel
DAM = 36150.0
DS = 32.0


def step(x, a, b):
    t = np.clip((np.asarray(x, float) - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def window(x, a, b, soft):
    return step(x, a - soft, a) * (1 - step(x, b, b + soft))


# --- the road ---------------------------------------------------------------------------------------

S = np.arange(START, END + DS, DS)
calm = 1 - .8 * window(S, -1500, 1500, 900) - .75 * window(S, *VILLAGE, 1500)
yaw = calm * (.46 * np.sin(S / 1950 + .4) + .13 * np.sin(S / 1150 + 2)) + .55 * np.sin(S / 9000)
STEP = np.stack([np.cos(yaw), np.sin(yaw)], 1) * DS
CENTRE = np.concatenate([[[0, 0]], np.cumsum(STEP, 0)[:-1]])
CENTRE -= CENTRE[np.searchsorted(S, 0)]
still = 1 - window(S, -1200, 1500, 900) * .95 - window(S, TUNNEL[0] - 500, TUNNEL[1] + 500, 1500) * .9
HEIGHT = 135 * np.sin(S / 2300 + 1) + 52 * np.sin(S / 830)
HEIGHT = HEIGHT * np.clip(still, 0, 1) * (1 - .9 * window(S, *VILLAGE, 1300)) * (1 - .93 * window(S, *LAKE, 1500))
WATER = -118.0


def centre(s):
    return np.stack([np.interp(s, S, CENTRE[:, 0]), np.interp(s, S, CENTRE[:, 1])], -1)


def heading(s):
    return np.interp(s, S, yaw)


def height(s):
    return np.interp(s, S, HEIGHT)


def place(s, lat, z=0.0, above='road'):
    """a point of the world; z counts from the road, or from the ground"""
    s, lat = np.asarray(s, float), np.asarray(lat, float)
    c, y = centre(s), heading(s)
    base = height(s) if above == 'road' else surface(s, lat)
    return np.stack(np.broadcast_arrays(c[..., 0] - np.sin(y) * lat, c[..., 1] + np.cos(y) * lat, base + z), -1)


# --- the ground -------------------------------------------------------------------------------------

def bumps(s, lat, seed):
    r, out = rng(seed), 0
    for k in range(7):
        a, f = r.uniform(0, math.pi), 1 / r.uniform(90, 620)
        out = out + np.sin((s * math.cos(a) + lat * math.sin(a)) * f + r.uniform(0, 6)) / 7
    return out * 1.6


def ground(s, lat):
    """the shape of the land. Things stand on `surface`, on the triangles made from it"""
    s, lat = np.broadcast_arrays(np.asarray(s, float), np.asarray(lat, float))
    a = np.abs(lat)
    left = lat > 0
    n1 = np.where(left, bumps(s, lat, 1), bumps(s, lat, 2))
    n2 = np.where(left, bumps(s * .4, lat * .4, 3), bumps(s * .4, lat * .4, 4))
    # the road is worn: a crown, and two deep tracks for each direction
    track = np.minimum(np.abs(a - 22), np.abs(a - 90))
    road = np.where(a < 112, 1.2 - 3.4 * np.clip(1 - track / 15, 0, 1), 0) * (1 - window(s, -200, 1050, 100) * (lat < 0))
    # verge, ditch, bank
    ditch = -4 * step(a, 116, 134) - 26 * step(a, 146, 176) * (1 - step(a, 196, 232))
    bank = step(a, 200, 300) * (22 + 30 * n1) + step(a, 290, 560) * (34 + 62 * n1) + np.maximum(a - 420, 0) * (.13 + .15 * n2) + step(a, 800, 1700) * 150
    level = np.where(lat < 0, window(s, -260, 1250, 420), window(s, -100, 900, 400) * .6) * (1 - step(a, 760, 1000))
    village = np.maximum(window(s, *VILLAGE, 700), window(s, *HOUSES, 600) * .85) * (1 - step(a, 640, 1000) * .8)
    for a0, a1 in FARMS:
        village = np.maximum(village, window(s, a0, a1, 420) * .9 * (1 - step(a, 700, 1000)))
    flat = np.clip(level + village, 0, .96)
    bank = bank * (1 - flat)
    ditch = ditch * (1 - np.where(lat < 0, window(s, -160, 1150, 160), 0))
    cut = step(s, TUNNEL[0] - 2600, TUNNEL[0]) * (1 - step(s, TUNNEL[1], TUNNEL[1] + 1300))
    bank = bank + cut * step(a, 200, 560) * (500 + 90 * n1)
    lake = window(s, *LAKE, 900) * (lat < 0)
    shore = -30 * step(a, 150, 260) - 190 * step(a, 250, 520) + step(a, 1500, 2100) * 460 + 16 * n1 * step(a, 200, 320)
    # behind the dam the river falls into a gorge
    fall = step(s, DAM - 60, DAM + 160) * (1 - step(s, DAM + 2100, DAM + 3100)) * (lat < 0)
    shore = shore * (1 - fall) + fall * (step(a, 170, 300) * -40 - 620 * step(a, 290, 520) + 760 * step(a, 1250, 1700) + 50 * n1 * step(a, 240, 420))
    bank = bank * (1 - np.maximum(lake, fall)) + shore * np.maximum(lake, fall)
    # the hill with the dead tree, over the lake
    hill = window(s, STRIKE - 2500, STRIKE - 1500, 700) * (lat > 0) * step(a, 230, 420) * (1 - step(a, 900, 1500))
    bank = bank * (1 - hill) + hill * (90 + 40 * n1)
    inside = (s > TUNNEL[0]) & (s < TUNNEL[1])
    top = 488 + 34 * n1
    return height(s) + np.where(inside, np.where(a < 560, top, np.maximum(bank, top)), road + ditch + bank)


COLUMNS = [0, 11, 22, 33, 56, 79, 90, 101, 118, 134, 148, 168, 182, 198, 226, 262, 310, 370, 450, 560, 720, 940, 1250, 1650, 2150]
LATS = np.array([-c for c in COLUMNS[:0:-1]] + COLUMNS, float)
ROWS = np.array(sorted([s for s in np.arange(START, END, 88.0) if min(abs(s - TUNNEL[0]), abs(s - TUNNEL[1])) > 50] + [t + d for t in TUNNEL for d in (-.01, .01)]))
NET = None


def surface(s, lat):
    """the height of the triangles, not of the formula: what stands on them must not float"""
    global NET
    if NET is None:
        NET = ground(ROWS[:, None], LATS[None])
    s, lat = np.broadcast_arrays(np.asarray(s, float), np.asarray(lat, float))
    i = np.clip(np.searchsorted(ROWS, s, 'right') - 1, 0, len(ROWS) - 2)
    j = np.clip(np.searchsorted(LATS, lat, 'right') - 1, 0, len(LATS) - 2)
    u = np.clip((s - ROWS[i]) / (ROWS[i + 1] - ROWS[i]), 0, 1)
    v = np.clip((lat - LATS[j]) / (LATS[j + 1] - LATS[j]), 0, 1)
    a, b, c, d = NET[i, j], NET[i + 1, j], NET[i + 1, j + 1], NET[i, j + 1]
    return np.where(u >= v, a + (b - a) * u + (c - b) * v, a + (d - a) * v + (c - d) * u)


def near(xy, s):
    """the height of the ground at a point of the world, near the distance s along the road"""
    k = np.arange(s - 700, s + 700, 8.0)
    c = centre(k)
    i = int(np.argmin(((c - np.asarray(xy, float)) ** 2).sum(1)))
    h = float(heading(k[i]))
    return float(surface(k[i], (np.asarray(xy, float) - c[i]) @ V(-math.sin(h), math.cos(h))))


def terrain(m):
    P = place(ROWS[:, None], LATS[None], 0, 'ground')
    kind = bumps(ROWS[:, None] * .7, LATS[None] * 1.4, 9)
    along = np.concatenate([[0], np.cumsum(np.diff(ROWS))])
    for i in range(len(ROWS) - 1):
        s0, s1 = ROWS[i], ROWS[i + 1]
        wall = s1 - s0 < 1
        mid = (s0 + s1) / 2
        inside = TUNNEL[0] < s0 < TUNNEL[1] and not wall
        yard = -150 < mid < 1180
        homes = max(float(window(mid, *VILLAGE, 300)), float(window(mid, *HOUSES, 300)))
        for j in range(len(LATS) - 1):
            a, right = (abs(LATS[j]) + abs(LATS[j + 1])) / 2, LATS[j] < 0
            if wall and a < 200:
                continue            # the mouth of the tunnel
            q = np.array([P[i, j], P[i + 1, j], P[i + 1, j + 1], P[i, j + 1]])
            n = np.cross(q[2] - q[0], q[3] - q[1])
            n = n if n[2] > 0 or wall else -n
            slope = abs(n[2]) / max(np.linalg.norm(n), 1e-6)
            wet = right and (LAKE[0] - 500 < mid < DAM + 2500) and a > 200
            if inside and a < 200:
                continue            # the roof of the tunnel is made with it
            if a < ROAD:
                what = 'r_road'
            elif wall or slope < .66 and a > 226 and not (wet and mid < DAM):
                what = 'nm_rock16'
            elif right and yard and a < 760:
                what = 'r_verge'
            elif a < 150:
                what = 'r_verge'
            elif wet:
                what = 'r_mud' if a < 1250 else 'r_forest'
            elif a < 200:
                what = 'r_mud'
            elif homes > .5 and a < 900:
                what = 'r_grass'
            elif kind[i, j] > .16 and a < 700 or a < 230:
                what = 'r_grass'
            else:
                what = 'r_forest'
            w, h = m.size(what)
            if what == 'r_road':            # one picture over the whole width
                uv = np.stack([.5 + np.array([LATS[j], LATS[j], LATS[j + 1], LATS[j + 1]]) / (2 * ROAD), np.array([along[i], along[i + 1], along[i + 1], along[i]]) / h], 1)
            elif wall or slope < .66:       # drawn from the side
                run = np.array([s0, s1, s1, s0]) if not wall else np.array([LATS[j], LATS[j], LATS[j + 1], LATS[j + 1]])
                uv = np.stack([run / w, -q[:, 2] / h], 1)
            else:
                uv = np.stack([q[:, 0] / w, -q[:, 1] / h], 1)
            facing = V(math.cos(heading(s0)), math.sin(heading(s0)), 0) * (-1 if s0 < 15000 else 1) if wall else V(0, 0, 1)
            m.group = f'ground {int(s0 // 4800)} {"near" if a < 460 else "far"}'
            for t in ((0, 1, 2), (0, 2, 3)):
                p, u = q[list(t)], uv[list(t)]
                c = np.cross(p[1] - p[0], p[2] - p[0])
                if np.linalg.norm(c) < 1e-3:
                    continue
                if c @ facing < 0:
                    p, u = p[::-1], u[::-1]
                m.tris(p, u, what)


# --- building blocks -------------------------------------------------------------------------------

class World(Model):
    def __init__(self, wads):
        super().__init__()
        self.wads, self.things, self.lamps, self.sizes = wads, [], [], {}

    def texture(self, name, as_name=None):
        stored = self.wads.find(name)
        w, h, png = B.picture(*stored)
        self.material(as_name or name, np.asarray(Image.open(io.BytesIO(png)).convert('RGBA' if name.startswith('{') else 'RGB')))
        self.sizes[as_name or name] = (w, h)

    def painted(self, name, picture, size=None, **look):
        self.material(name, picture, **look)
        self.sizes[name] = size or (picture.shape[1], picture.shape[0])

    def size(self, name):
        return self.sizes[name]

    def lamp(self, at, color, value, **keys):
        self.lamps.append((np.asarray(at, float), color, value, keys))

    def thing(self, classname, at, **keys):
        self.things.append((classname, np.asarray(at, float), keys))


class Frame:
    """A place to build at: x to the front, y to the left of it, z up"""

    def __init__(self, at, turn):
        self.o, self.turn = np.asarray(at, float), turn
        c, s = math.cos(turn), math.sin(turn)
        self.R = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])

    def __call__(self, *p):
        return self.o + np.asarray(p if len(p) > 1 else p[0], float) @ self.R.T

    def add(self, m, points, material, away=None, toward=None, **k):
        pts = [self(np.asarray(p, float)) for p in points] if isinstance(points, list) else self(np.asarray(points, float))
        k.setdefault('scale', m.size(material))
        m.add(pts, material, away=None if away is None else self(np.asarray(away, float)), toward=None if toward is None else self.R @ np.asarray(toward, float), **k)

    def block(self, m, lo, hi, material, **k):
        lo, hi = np.minimum(lo, hi), np.maximum(lo, hi)
        self.add(m, box(lo, hi), material, away=(np.asarray(lo, float) + hi) / 2, **k)


def by_road(s, lat, extra=0.0, sink=0.0, ground_at=None):
    """a frame whose front looks at the road"""
    y = float(heading(s)) + (-math.pi / 2 if lat > 0 else math.pi / 2) + extra
    p = place(s, lat, 0, 'ground')
    if ground_at is not None:
        p[2] = ground_at
    return Frame(p - V(0, 0, sink), y)


def holed(f, m, material, axis, at, u, v, holes, front, thick=0):
    """A wall with openings. axis 0: at x = at, u along y; axis 1: at y = at, u along x. holes: (u0, v0, u1, v1)"""
    us = sorted({u[0], u[1], *(h[0] for h in holes), *(h[2] for h in holes)})
    vs = sorted({v[0], v[1], *(h[1] for h in holes), *(h[3] for h in holes)})
    P = (lambda a, b: (at, a, b)) if axis == 0 else (lambda a, b: (a, at, b))
    n = V(front, 0, 0) if axis == 0 else V(0, front, 0)
    w, h = m.size(material)
    for a0, a1 in zip(us[:-1], us[1:]):
        for b0, b1 in zip(vs[:-1], vs[1:]):
            mid = ((a0 + a1) / 2, (b0 + b1) / 2)
            if any(o[0] < mid[0] < o[2] and o[1] < mid[1] < o[3] for o in holes):
                continue
            f.add(m, grid([[P(a0, b1), P(a1, b1)], [P(a0, b0), P(a1, b0)]]), material, toward=n, uv=(a0 / w, -b1 / h, a1 / w, -b0 / h))
    if thick:
        for a0, b0, a1, b1 in holes:
            Q = (lambda d, a, b: (at - front * d, a, b)) if axis == 0 else (lambda d, a, b: (a, at - front * d, b))
            c = Q(thick / 2, (a0 + a1) / 2, (b0 + b1) / 2)
            for p in ([(a0, b0), (a1, b0)], [(a1, b0), (a1, b1)], [(a1, b1), (a0, b1)], [(a0, b1), (a0, b0)]):
                q = grid([[Q(0, *p[0]), Q(0, *p[1])], [Q(thick, *p[0]), Q(thick, *p[1])]])
                f.add(m, q, 'nm_wood16', toward=V(*c) - q.reshape(-1, 3).mean(0))


def frame_of(f, m, x, y0, z0, y1, z1, cross=True, material='nm_wood16', w=3.0):
    """boards around a window in the front wall, and its bars"""
    for lo, hi in (((x - 1, y0 - w, z0 - w), (x + 2, y0, z1 + w)), ((x - 1, y1, z0 - w), (x + 2, y1 + w, z1 + w)), ((x - 1, y0, z1), (x + 2, y1, z1 + w)), ((x - 1, y0 - 2, z0 - w), (x + 4, y1 + 2, z0))):
        f.block(m, lo, hi, material)
    if cross:
        c, h = (y0 + y1) / 2, (z0 + z1) / 2
        f.block(m, (x - 5, c - 1.2, z0), (x - 3, c + 1.2, z1), material)
        f.block(m, (x - 5, y0, h - 1.2), (x - 3, y1, h + 1.2), material)


def house(m, name, s, lat, wide=300, deep=230, tall=128, floor=14, siding='nm_wood13', roof='nm_roof1', windows=((-90, 'dark'), (90, 'lit')), door=0, up=(),
          turn=0.0, porch=True, chimney=True, lamp=(255, 164, 78), value=9, figures=(), paper='out_tnt2', ridge=92, pattern=None, curtain=True, ww=25):
    """Front wall at x = 0. windows: (middle, 'lit', 'dark' or 'boards'); up: the same for the floor above.
    figures: which lit windows somebody stands at. Returns their places in the world: (spot, direction)"""
    corners = [by_road(s, lat, turn)(x, y, 0) for x in (0, -deep) for y in (-wide / 2, wide / 2)]
    base = by_road(s, lat, turn).o[2]
    f = by_road(s, lat, turn, ground_at=base + floor)
    m.group = name
    tall = tall + (118 if up else 0)
    W, stood = wide / 2, []
    sill, top = 34, 100 + (ww - 25)
    holes = [(c - ww, sill, c + ww, top) for c, _ in windows] + [(c - ww, 118 + sill, c + ww, 118 + top - 6) for c, _ in up]
    if door is not None:
        holes.append((door - 21, 0, door + 21, 90))
    low = -120
    holed(f, m, siding, 0, 0, (-W, W), (0, tall), holes, 1, 7)
    for y in (-W, W):
        holed(f, m, siding, 1, y, (-deep, 0), (0, tall), [], math.copysign(1, y))
        # gable
        g = grid([[(-deep, y, tall), (0, y, tall)], [(-deep / 2, y, tall + ridge), (-deep / 2, y, tall + ridge)]])
        f.add(m, g, siding, toward=(0, math.copysign(1, y), 0))
    holed(f, m, siding, 0, -deep, (-W, W), (0, tall), [], -1)
    f.block(m, (-deep - 2, -W - 2, low), (2.5, W + 2, 0), 'nm_rock11')
    # roof with eaves
    e, t = 22, 7
    k = ridge / (deep / 2)
    for sgn in (1, -1):
        x0, z0, x1, z1 = -deep / 2 + sgn * (deep / 2 + e), tall - e * k, -deep / 2, tall + ridge
        f.add(m, grid([[(x1, -W - e, z1 + t), (x1, W + e, z1 + t)], [(x0, -W - e, z0 + t), (x0, W + e, z0 + t)]]), roof, toward=(sgn, 0, 1))
        f.add(m, grid([[(x1, -W - e, z1), (x1, W + e, z1)], [(x0, -W - e, z0), (x0, W + e, z0)]]), 'nm_wood13', toward=(-sgn * k, 0, -1))
        f.add(m, grid([[(x0, -W - e, z0), (x0, W + e, z0)], [(x0, -W - e, z0 + t), (x0, W + e, z0 + t)]]), 'nm_wood16', toward=(sgn, 0, 0))
        for y in (-W - e, W + e):
            f.add(m, grid([[(x0, y, z0), (x1, y, z1)], [(x0, y, z0 + t), (x1, y, z1 + t)]]), 'nm_wood16', toward=(0, math.copysign(1, y), 0))
    if chimney:
        f.block(m, (-deep / 2 - 40, W * .55 - 16, tall), (-deep / 2 - 8, W * .55 + 16, tall + ridge + 44), 'nm_rock31')
    if porch:
        f.block(m, (2, -W, low), (86, W, -1), 'nm_rock11')
        f.block(m, (2, -W, -3), (88, W, 0), 'nm_wood8')
        f.add(m, grid([[(0, -W - 8, 126), (0, W + 8, 126)], [(98, -W - 8, 104), (98, W + 8, 104)]]), roof, toward=(0, 0, 1))
        f.add(m, grid([[(0, -W - 8, 122), (0, W + 8, 122)], [(98, -W - 8, 100), (98, W + 8, 100)]]), 'nm_wood13', toward=(0, 0, -1))
        f.add(m, grid([[(98, -W - 8, 104), (98, W + 8, 104)], [(98, -W - 8, 97), (98, W + 8, 97)]]), 'nm_wood16', toward=(1, 0, 0))
        for y in np.linspace(-W + 6, W - 6, 4):
            f.block(m, (80, y - 3, 0), (86, y + 3, 101), 'nm_wood16')
        for a, b in ((-W + 6, -W / 3 + 2), (W / 3 - 2, W - 6)):
            f.block(m, (81, a, 30), (85, b, 34), 'nm_wood16')
            for y in np.arange(a + 10, b, 12):
                f.block(m, (82, y - 1, 0), (84, y + 1, 30), 'nm_wood16')
        f.block(m, (88, -30, low), (104, 30, -8), 'nm_wood8')
    if door is not None:
        f.block(m, (-7, door - 21, 0), (-4, door + 21, 90), 'nm_wood8')
        frame_of(f, m, 0, door - 21, 0, door + 21, 90, False)
        f.block(m, (-4, door + 14, 40), (-1.5, door + 17, 43), 'metal')
    lit = False
    for level, row in ((0, windows), (118, up)):
        for i, (c, kind) in enumerate(row):
            z0, z1 = level + sill, level + top - (6 if level else 0)
            frame_of(f, m, 0, c - ww, z0, c + ww, z1, kind != 'boards')
            if kind == 'boards':
                f.block(m, (-9, c - ww, z0), (-7.5, c + ww, z1), 'black')
                for j, (dz, a) in enumerate(((10, .12), (30, -.09), (52, .05))):
                    y = np.array([-ww - 7, ww + 7])
                    f.add(m, tube([(3.5, c + y[0], z0 + dz + a * y[0]), (3.5, c + y[1], z0 + dz + a * y[1])], 6.5, 4, turn=math.pi / 4, flat=1), 'nm_wood13')
            elif kind == 'dark':
                f.block(m, (-9, c - ww, z0), (-7, c + ww, z1), 'pane')
            else:
                # a room of its own behind each lit window
                r0, r1, d = c - 62, c + 62, 118
                r0, r1 = max(r0, -W + 4), min(r1, W - 4)
                fl, ce = level, level + 112
                f.add(m, grid([[(-d, r0, ce), (-d, r1, ce)], [(-d, r0, fl), (-d, r1, fl)]]), paper, toward=(1, 0, 0))
                f.add(m, grid([[(-d, r0, ce), (-7, r0, ce)], [(-d, r0, fl), (-7, r0, fl)]]), paper, toward=(0, 1, 0))
                f.add(m, grid([[(-d, r1, ce), (-7, r1, ce)], [(-d, r1, fl), (-7, r1, fl)]]), paper, toward=(0, -1, 0))
                f.add(m, grid([[(-d, r0, fl), (-7, r0, fl)], [(-d, r1, fl), (-7, r1, fl)]]), 'nm_wood8', toward=(0, 0, 1))
                f.add(m, grid([[(-d, r0, ce), (-7, r0, ce)], [(-d, r1, ce), (-7, r1, ce)]]), 'nm_conc3', toward=(0, 0, -1))
                holed(f, m, paper, 0, -7, (r0, r1), (fl, ce), [(c - ww, z0, c + ww, z1)], -1)
                keys = {'style': pattern} if pattern else {}
                m.lamp(f(-88, c + (12 if i % 2 else -12), ce - 14), lamp, value, _radius=3, **keys)
                f.add(m, turned([(0, 1), (-9, 1.2), (-10, 5), (-16, 9)], V(-88, c + (12 if i % 2 else -12), ce), (0, 0, 1), 8), 'shade', both=True)
                if curtain:
                    for a, b in ((c - ww - 2, c - ww + 9), (c + ww - 9, c + ww + 2)):
                        ys = np.linspace(a, b, 7)
                        f.add(m, grid([[(-11 - 1.6 * (q % 2), y, zz) for q, y in enumerate(ys)] for zz in (z1 + 2, z0 - 4)]), 'curtain', both=True, toward=(1, 0, 0))
                if (level, i) in figures or (not level and i in figures):
                    stood.append((f(-34, c, fl), math.degrees(f.turn)))
                lit = True
    return f, stood


def pole(m, s, lat, tall=330):
    p = place(s, lat, 0, 'ground')
    f = Frame(p, float(heading(s)))
    m.group = f'things {int(s // 4800)}'
    f.add(m, tube([(0, 0, -20), (0, 0, tall)], [5.5, 4], 6), 'r_plank', scale=128)
    f.block(m, (-2.5, -44, tall - 34), (2.5, 44, tall - 27), 'r_plank')
    for y in (-38, -14, 14, 38):
        f.add(m, turned([(0, 2), (4, 2.4), (6, 1.4), (7, 0)], V(0, y, tall - 27), (0, 0, 1), 6), 'glassware')
    return [f(0, y, tall - 20) for y in (-38, -14, 14, 38)]


def wires(m, rows):
    for a, b in zip(rows[:-1], rows[1:]):
        for p, q in zip(a, b):
            m.add(tube([p + (q - p) * t - V(0, 0, 60 * t * (1 - t) * 4 * np.linalg.norm(q - p) / 900) for t in np.linspace(0, 1, 6)], .7, 3), 'black')


def street_lamp(m, s, lat, value=9, pattern=None, on=True):
    f = by_road(s, lat)
    m.group = f'things {int(s // 4800)}'
    f.add(m, tube([(0, 0, -20), (0, 0, 14), (0, 0, 16), (0, 0, 178)], [6, 5, 3.2, 2.4], 8), 'metal')
    f.add(m, tube([(0, 0, 170), (8, 0, 186), (24, 0, 190), (36, 0, 186)], 1.6, 6), 'metal')
    f.add(m, turned([(0, 3), (-3, 9), (-6, 11)], V(37, 0, 188), (0, 0, 1), 10), 'metal', both=True)
    f.add(m, turned([(-4, 4.5), (-9, 4), (-12, 0)], V(37, 0, 188), (0, 0, 1), 8), 'glow' if on else 'glassware', away=(37, 0, 183))
    if on:
        m.lamp(f(37, 0, 173), (255, 172, 88), value, _radius=4, **({'style': pattern} if pattern else {}))


def sign(m, s, lat, name, wide, tall, up=70, turn=0.0, posts=1):
    """faces the car that comes along"""
    f = Frame(place(s, lat, 0, 'ground'), float(heading(s)) + math.pi + turn)
    m.group = f'things {int(s // 4800)}'
    f.add(m, grid([[(1, -wide / 2, up + tall), (1, wide / 2, up + tall)], [(1, -wide / 2, up), (1, wide / 2, up)]]), name, toward=(1, 0, 0), uv=(0, 0, 1, 1))
    f.block(m, (-1.5, -wide / 2, up), (.9, wide / 2, up + tall), 'nm_wood13')
    for y in ((0,) if posts == 1 else np.linspace(-wide / 2 + 8, wide / 2 - 8, posts)):
        f.block(m, (-6, y - 2.5, -30), (-1.5, y + 2.5, up + tall * .8), 'r_plank')
    return f


def fence(m, s0, s1, lat, seed=0):
    r = rng(seed)
    m.group = f'things {int(s0 // 4800)}'
    spots = np.arange(s0, s1, 92)
    tops = []
    for s in spots:
        f = Frame(place(s, lat + r.uniform(-4, 4), 0, 'ground'), float(heading(s)) + r.uniform(-.1, .1))
        f.add(m, tube([(0, 0, -14), (r.uniform(-3, 3), r.uniform(-3, 3), 46)], 3.4, 5), 'r_plank', scale=128)
        tops.append(f)
    for a, b in zip(tops[:-1], tops[1:]):
        for z in (18, 38):
            if r.random() < .13:
                continue
            m.add(tube([a(0, 0, z + r.uniform(-2, 2)), b(0, 0, z + r.uniform(-2, 2))], 3.2, 4, turn=math.pi / 4, flat=.5), 'r_plank', scale=128)


# --- the places ------------------------------------------------------------------------------------

def gas_station(m):
    s, lat = STATION, -452
    f = by_road(s, lat)
    m.group = 'station'
    W, D, H = 190, 210, 142
    f.block(m, (-D - 20, -W - 60, -60), (330, W + 60, 1), 'r_stone', scale=128)
    holes = [(-150, 26, -34, 104), (62, 26, 160, 104), (-8, 0, 40, 96)]
    holed(f, m, 'nm_rock31', 0, 0, (-W, W), (0, 26), [(-8, 0, 40, 26)], 1)
    holed(f, m, 'boards', 0, 0, (-W, W), (26, H), [(a, max(b, 26), c, d) for a, b, c, d in holes], 1, 8)
    for y in (-W, W):
        holed(f, m, 'boards', 1, y, (-D, 0), (0, H), [], math.copysign(1, y))
    holed(f, m, 'boards', 0, -D, (-W, W), (0, H), [], -1)
    # inside
    for q, n in ((grid([[(-D + 6, -W + 6, H - 6), (-D + 6, W - 6, H - 6)], [(-D + 6, -W + 6, 1), (-D + 6, W - 6, 1)]]), (1, 0, 0)),
                 (grid([[(-D, -W + 6, H - 6), (0, -W + 6, H - 6)], [(-D, -W + 6, 1), (0, -W + 6, 1)]]), (0, 1, 0)),
                 (grid([[(-D, W - 6, H - 6), (0, W - 6, H - 6)], [(-D, W - 6, 1), (0, W - 6, 1)]]), (0, -1, 0))):
        f.add(m, q, 'out_tnt2', toward=n)
    f.add(m, grid([[(-D, -W, 1), (0, -W, 1)], [(-D, W, 1), (0, W, 1)]]), 'nm_wood8', toward=(0, 0, 1))
    f.add(m, grid([[(-D, -W, H - 6), (0, -W, H - 6)], [(-D, W, H - 6), (0, W, H - 6)]]), 'nm_conc3', toward=(0, 0, -1))
    holed(f, m, 'out_tnt2', 0, -8, (-W, W), (0, H), holes, -1)
    for a, b, c, d in holes[:2]:
        frame_of(f, m, 0, a, b, c, d, False, 'white')
        for y in np.linspace(a, c, 4)[1:-1]:
            f.block(m, (-5, y - 1.2, b), (-3, y + 1.2, d), 'white')
    f.block(m, (-120, -160, 0), (-90, -30, 40), 'nm_wood8')                  # counter
    f.block(m, (-104, -70, 40), (-92, -52, 54), 'metal')                      # till
    for z in (34, 62, 90):
        f.block(m, (-D + 6, -150, z), (-D + 30, 150, z + 3), 'nm_wood16')
        r = rng(int(z))
        for y in np.arange(-144, 146, 9):
            if r.random() < .75:
                h = r.uniform(8, 17)
                f.add(m, turned([(0, 3), (h, 3), (h, 0)], V(-D + 20, y, z + 3), (0, 0, 1), 7), ['red', 'white', 'metal', 'shade'][r.integers(4)], away=(-D + 20, y, z + 6))
    m.lamp(f(-100, -90, H - 20), (255, 184, 104), 9, _radius=3)
    m.lamp(f(-100, 100, H - 20), (255, 184, 104), 6, _radius=3, style=10)
    # canopy
    f.block(m, (-D - 8, -W - 10, H), (300, W + 10, H + 26), 'white')
    f.block(m, (296, -W - 13, H + 7), (303.5, W + 13, H + 19), 'red')
    f.block(m, (-8, -W - 13, H + 7), (300, -W - 9.5, H + 19), 'red')
    f.block(m, (-8, W + 9.5, H + 7), (300, W + 13, H + 19), 'red')
    for y in (-W + 16, W - 16):
        f.block(m, (238, y - 9, 0), (256, y + 9, 40), 'nm_rock31')
        f.add(m, tube([(247, y, 40), (247, y, H)], 4, 8), 'white')
    for x, y, on, style in ((150, -84, 1, 10), (150, 84, 1, None)):
        f.block(m, (x - 5, y - 30, H - 4), (x + 5, y + 30, H), 'metal')
        f.add(m, tube([(x, y - 27, H - 5.5), (x, y + 27, H - 5.5)], 1.8, 6), 'glowcold')
        m.lamp(f(x, y, H - 14), (205, 226, 255), 6.5, _radius=5, **({'style': style} if style else {}))
    # pumps
    f.block(m, (222, -112, 0), (272, 112, 8), 'r_stone')
    for y in (-58, 58):
        f.block(m, (236, y - 11, 8), (258, y + 11, 66), 'red')
        f.block(m, (235, y - 12, 66), (259, y + 12, 70), 'white')
        f.add(m, grid([[(235.8, y - 7, 62), (235.8, y + 7, 62)], [(235.8, y - 7, 48), (235.8, y + 7, 48)]]), 'gauge', toward=(-1, 0, 0), uv=(1, 0, 0, 1))
        f.add(m, turned([(0, 4), (3, 4), (6, 8), (13, 9.5), (20, 8), (23, 0)], V(247, y, 70), (0, 0, 1), 12), 'globe', away=(247, y, 82))
        m.lamp(f(228, y, 108), (255, 214, 170), .5, _radius=4)
        f.add(m, tube([(236, y + 12, 44), (228, y + 18, 30), (229, y + 17, 14), (235, y + 13, 22), (236, y + 12.5, 52)], 1.2, 5), 'black')
    # a sign on a mast, by the road
    g = Frame(f(292, 262, 0), float(heading(s)) + math.pi + .12)
    g.add(m, tube([(0, 0, -30), (0, 0, 250)], 5, 8), 'white')
    g.block(m, (-7, -66, 186), (7, 66, 262), 'red')
    for sgn in (1, -1):
        g.add(m, grid([[(7.4 * sgn, -62 * sgn, 258), (7.4 * sgn, 62 * sgn, 258)], [(7.4 * sgn, -62 * sgn, 190), (7.4 * sgn, 62 * sgn, 190)]]), 'gas', toward=(sgn, 0, 0), uv=(0, 0, 1, 1))
        m.lamp(g(30 * sgn, 0, 222), (255, 80, 44), 2.2, _radius=10)
    # an air tank, barrels, tyres, a bench
    for x, y, z in ((26, -172, 0), (52, -176, 0), (34, -150, 0)):
        f.add(m, turned([(0, 11), (1, 12), (15, 11.4), (16, 12.2), (32, 11.4), (33, 12), (34, 11), (34, 0)], V(x, y, z), (0, 0, 1), 12), 'nm_metal8', away=(x, y, 17))
    for i in range(4):
        f.add(m, ring(V(22, 176, 5 + i * 8.6), (0, 0, 1), 11, 4.2, 14, 6), 'tyre')
    f.block(m, (10, 62, 15), (28, 118, 18), 'nm_wood13')
    for y in (66, 114):
        f.block(m, (12, y - 2, 0), (26, y + 2, 15), 'nm_wood16')
    return f


def tunnel(m):
    a = np.linspace(0, math.pi, 13)
    half, low = 150.0, 118.0
    prof = [(half, -4)] + [(half * math.cos(t), low + 128 * math.sin(t)) for t in a] + [(-half, -4)]
    ss = np.arange(TUNNEL[0], TUNNEL[1] + 1, 100.0)
    for k in range(0, len(ss) - 1, 10):
        part = ss[k:k + 11]
        m.group = f'tunnel {k}'
        rows = np.array([[place(s, y, z) for y, z in prof] for s in part])
        mid = place(part[len(part) // 2], 0, 110)
        P = np.swapaxes(rows, 0, 1)
        for i in range(len(prof) - 1):
            q = P[i:i + 2]
            m.add(q, 'nm_rock11', scale=(150, 107), toward=mid - q.reshape(-1, 3).mean(0) + 0, repeat=None)
        floor = np.array([[place(s, y, .1) for y in (150, 60, -60, -150)] for s in part])
        m.add(floor, 'nm_rock18', scale=m.size('nm_rock18'), toward=(0, 0, 1))
    # ribs and lamps
    for i, s in enumerate(np.arange(TUNNEL[0] + 250, TUNNEL[1], 500)):
        f = Frame(place(s, 0, 0), float(heading(s)))
        m.group = f'tunnel {i // 2 * 10}'
        rib = [grid([[(x, (half - d) * math.cos(t), low + (128 - d) * math.sin(t)) for t in a] for x in (-14, 14)]) for d in (9,)][0]
        f.add(m, rib, 'nm_conc3', toward=(0, 0, -1) if 0 else V(0, 0, -1))
        for x in (-14, 14):
            f.add(m, grid([[(x, (half - d) * math.cos(t), low + (128 - d) * math.sin(t)) for t in a] for d in (0, 9)]), 'nm_conc3', toward=(math.copysign(1, x), 0, 0))
        on = i in (0, 3, 5)
        f.block(m, (-9, -9, low + 108), (9, 9, low + 119), 'metal')
        f.add(m, turned([(0, 7), (-6, 6), (-9, 0)], V(0, 0, low + 108), (0, 0, 1), 8), 'glow' if on else 'glassware', away=(0, 0, low + 105))
        if on:
            m.lamp(f(0, 0, low + 92), (255, 166, 80), 15, _radius=4, **({'style': 10} if i == 3 else {}))
    # the portals
    for s, sgn in ((TUNNEL[0], -1), (TUNNEL[1], 1)):
        f = Frame(place(s, 0, 0), float(heading(s)) + (math.pi if sgn < 0 else 0))
        m.group = f'portal {sgn}'
        inner = [(y, z) for y, z in prof]
        outer = []
        for y, z in inner:
            if z < low + 5:
                outer.append((math.copysign(206, y), max(z, -30)))
            else:
                k = min(206 / max(abs(y), 1e-6), (452 - low) / max(z - low, 1e-6))
                outer.append((y * k, low + (z - low) * k))
        f.add(m, grid([[(6, y, z) for y, z in inner], [(6, y, z) for y, z in outer]]), 'nm_rock11', toward=(1, 0, 0), uv=None)
        wide = [(y * 1.0 + math.copysign(26, y) * abs(math.cos(math.atan2(max(z - low, 0), y))), z + 26 * math.sin(math.atan2(max(z - low, 0), y))) for y, z in inner]
        f.add(m, grid([[(20, y, z) for y, z in inner], [(20, y, z) for y, z in wide]]), 'nm_conc3', toward=(1, 0, 0))
        f.add(m, grid([[(20, y, z) for y, z in wide], [(5, y, z) for y, z in wide]]), 'nm_conc3', away=(0, 0, 60))
        f.add(m, grid([[(20, y, z) for y, z in inner], [(-2, y, z) for y, z in inner]]), 'nm_conc3', toward=(0, 0, -1))
        f.block(m, (-20, -230, 440), (26, 230, 474), 'nm_conc3')
        for y in (-196, 196):
            f.block(m, (0, y - 34, -60), (30, y + 34, 500), 'nm_rock11')
            f.block(m, (-4, y - 39, 500), (35, y + 39, 512), 'nm_conc3')
            g = V(34, math.copysign(160, y), 172)
            f.block(m, (29, g[1] - 4 + math.copysign(20, y), 166), (40, g[1] + 4 + math.copysign(20, y), 180), 'metal')
            f.add(m, turned([(0, 5), (-7, 6), (-12, 0)], V(46, g[1] + math.copysign(20, y), 180), (0, 0, 1), 8), 'glow', away=(46, g[1] + math.copysign(20, y), 174))
            m.lamp(f(52, g[1] + math.copysign(18, y), 162), (255, 176, 92), 7, _radius=4)


def village(m):
    """Nobody is awake. Two windows have light, and in one of them somebody stands"""
    house(m, 'house a', 17950, 420, windows=((-92, 'dark'), (92, 'dark')), paper='nm_wood18')
    house(m, 'house b', 18300, -470, wide=360, deep=250, siding='nm_wood18', windows=((-120, 'dark'), (-52, 'dark'), (110, 'dark')), up=((-90, 'dark'), (0, 'lit'), (90, 'dark')), roof='out_roof3a', value=5)
    house(m, 'house c', 18900, 440, wide=280, siding='r_plank', windows=((-86, 'boards'), (86, 'dark')), porch=False, chimney=False, tall=170)
    _, first = house(m, 'house d', 19450, -345, windows=((-92, 'lit'), (92, 'dark')), figures=(0,), value=9)
    house(m, 'house e', 19900, 450, wide=330, windows=((-108, 'dark'), (-50, 'dark'), (106, 'boards')), siding='nm_wood18')
    house(m, 'house f', 20900, -500, wide=320, siding='nm_rock31', windows=((-100, 'dark'), (100, 'boards')), up=((-80, 'dark'), (80, 'dark')), porch=False)
    house(m, 'house g', 21350, 430, windows=((-92, 'boards'), (92, 'dark')), siding='r_plank')
    for i, (s, lat) in enumerate(((17500, 141), (18550, -141), (19200, 141), (20250, -141), (21100, 141))):
        street_lamp(m, s, lat, on=i in (0, 2), pattern=10 if i == 2 else None)
    fence(m, 17600, 17800, 250, 1); fence(m, 18120, 18700, 262, 2); fence(m, 18560, 19250, -270, 3); fence(m, 19650, 20700, -262, 4); fence(m, 20150, 21100, 266, 5)
    for s, lat in ((17950, 420), (18300, -470), (18900, 440), (19450, -345), (19900, 450), (20900, -500), (21350, 430)):
        way_in(m, s, lat)
    m.group = 'things village'
    RS.washing(m, ME, 18660, -345)
    RS.scarecrow(m, ME, 20560, 330)
    RS.woodpile(m, ME, 18230, 345, 81); RS.woodpile(m, ME, 21620, 330, 82); RS.woodpile(m, ME, 19760, -330, 83)
    RS.graveyard(m, ME, 21990, 22560, -252, -520)
    return {'first': first}


def woods(m):
    """On the way to the tunnel: a farm where one window has light, a chapel, and a sawmill"""
    house(m, 'farm', 4020, 400, wide=330, windows=((-104, 'dark'), (-46, 'dark'), (104, 'boards')), up=((-90, 'dark'), (0, 'lit'), (90, 'dark')), siding='nm_wood18', roof='out_roof3a', value=6)
    house(m, 'barn', 3640, 470, wide=250, deep=300, tall=170, siding='r_plank', windows=((-70, 'boards'), (70, 'boards')), porch=False, chimney=False, ridge=110)
    street_lamp(m, 4230, 141, pattern=10)
    way_in(m, 4020, 400)
    RS.scarecrow(m, ME, 4180, -330); RS.washing(m, ME, 3830, 330); RS.woodpile(m, ME, 4330, 330, 84)
    # the chapel: narrow and high, its window red
    f, _ = house(m, 'chapel', 6830, -390, wide=190, deep=300, tall=150, ridge=170, siding='boards', windows=((-52, 'dark'), (56, 'lit')), porch=False, chimney=False, curtain=False, lamp=(255, 70, 36), value=7)
    f.block(m, (-14, -3, 300), (-8, 3, 372), 'black'); f.block(m, (-14, -18, 342), (-8, 18, 348), 'black')
    way_in(m, 6830, -390)
    for i, (s, lat) in enumerate(((6650, -262), (6700, -300), (6970, -258), (7020, -292), (7060, -340))):
        RS.cross(m, ME, s, lat, 38 + 5 * (i % 3), .3 * (-1) ** i, .12 * (i % 2), i == 3)
    # candles where somebody missed the bend
    for s, lat in ((8566, -136), (8596, -139)):
        p = place(s, lat, 0, 'ground')
        m.group = 'things bend'
        m.add(turned([(0, 1.6), (5, 1.5), (7.5, 0)], p, (0, 0, 1), 6), 'dimglow', away=p + V(0, 0, 3))
        m.lamp(p + V(0, 0, 13), (255, 150, 60), 1.6, _radius=1, style=6)
    # the sawmill
    house(m, 'mill', 9720, 430, wide=380, deep=240, tall=150, siding='r_plank', windows=((-120, 'boards'), (120, 'dark')), porch=False, chimney=False)
    street_lamp(m, 9560, 141)
    for k, (s, lat) in enumerate(((9520, 330), (9600, 338), (9900, 325))):
        RS.woodpile(m, ME, s, lat, 85 + k)
    way_in(m, 9720, 430)
    street_lamp(m, 12600, -141, pattern=10)


def way_in(m, s, lat):
    """planks over the ditch, and the box for the letters"""
    side = 1 if lat > 0 else -1
    a, b = place(s, side * 139, 1), place(s, side * 236, 2, 'ground')
    y = float(heading(s))
    d = V(math.cos(y), math.sin(y), 0)
    m.group = f'things {int(s // 4800)}'
    for z, w, top in ((0, 27, True), (-5, 24, False)):
        m.add(grid([[a - d * w + V(0, 0, z), a + d * w + V(0, 0, z)], [b - d * w + V(0, 0, z), b + d * w + V(0, 0, z)]]), 'r_plank', scale=128, toward=(0, 0, 1 if top else -1))
    for k in (-27, 27):
        m.add(grid([[a + d * k, b + d * k], [a + d * k - V(0, 0, 6), b + d * k - V(0, 0, 6)]]), 'r_plank', scale=128, toward=d * k)
    RS.mailbox(m, ME, s + 48, side * 137)


def watchers(m):
    """The houses after the title. Most are dead and dark. One stands at a window, one at another, upstairs. The third stands on his porch without
    any light: only the head lamps find him"""
    out = []
    red = (255, 134, 58)
    k = dict(lamp=red, curtain=False, ww=33)
    out += house(m, 'watched 0', 24150, -345, windows=((-92, 'dark'), (92, 'lit')), figures=(1,), value=9, **k)[1]
    house(m, 'watched 1', 24800, 345, porch=False, wide=360, deep=250, siding='nm_wood18', roof='out_roof3a', windows=((-120, 'dark'), (-54, 'boards'), (112, 'dark')), up=((-90, 'dark'), (0, 'dark'), (90, 'dark')), **k)
    out += house(m, 'watched 2', 25500, -335, siding='nm_rock31', porch=False, windows=((-94, 'dark'), (94, 'dark')), up=((-94, 'dark'), (94, 'lit')), figures=((118, 1),), value=8, **k)[1]
    house(m, 'watched 3', 26150, 345, windows=((-92, 'dark'), (92, 'boards')), siding='r_plank', **k)
    f, _ = house(m, 'watched 4', 26750, -340, wide=340, windows=((-110, 'dark'), (-50, 'dark'), (106, 'boards')), siding='nm_wood18', **k)
    out.append((f(64, 52, 0), math.degrees(f.turn)))
    house(m, 'watched 5', 27350, 350, porch=False, windows=((-92, 'boards'), (92, 'boards')), roof='out_roof3a', siding='r_plank', **k)
    for s, lat in ((24150, -345), (24800, 345), (25500, -335), (26150, 345), (26750, -340), (27350, 350)):
        way_in(m, s, lat)
    fence(m, 24350, 24950, -262, 6); fence(m, 25050, 25950, 256, 7); fence(m, 26250, 27100, 262, 8)
    return out


def pictures(m, wads):
    for t in ('nm_rock18', 'nm_rock16', 'nm_rock11', 'nm_rock31', 'nm_wood13', 'nm_wood16', 'nm_wood18', 'nm_wood8', 'nm_roof1', 'out_roof3a',
              'nm_conc3', 'nm_metal8', 'out_tnt2'):
        m.texture(t)
    RS.ground_pictures(m)
    m.painted('black', np.full((16, 16, 3), 9, np.uint8), roughnessDefault=.7)
    m.painted('pane', np.full((16, 16, 3), (7, 8, 11), np.uint8), roughnessDefault=.12)
    m.painted('metal', pixels(tint(noise(64, 6, 33), (52, 54, 56), (84, 86, 86))), roughnessDefault=.4, metallicDefault=.8)
    m.painted('white', pixels(tint(noise(128, 5, 34, .7), (88, 84, 75), (120, 115, 103)), 30), roughnessDefault=.7)
    m.painted('red', pixels(tint(noise(128, 5, 35, .7), (62, 17, 13), (92, 25, 18)), 30), roughnessDefault=.6)
    x = np.arange(128) % 16
    b = tint(noise(128, 6, 36, .7), (82, 79, 70), (110, 106, 95)) * np.where(x < 2, .55, 1)[:, None, None]
    m.painted('boards', pixels(b, 30), roughnessDefault=.85)
    def worn(im, seed, colors=30):
        a = np.asarray(im, float)
        h, w = a.shape[:2]
        n = noise(256, 6, seed, .75)[:h, :w]
        rust = (n > .63)[..., None]
        a = a * (.72 + .4 * n[..., None])
        return pixels(np.where(rust, a * .45 + np.array([40, 20, 9]) * .8, a), colors)
    m.painted('tyre', pixels(tint(noise(64, 12, 37), (16, 16, 17), (30, 30, 31))), roughnessDefault=.85)
    m.painted('shade', pixels(tint(noise(32, 4, 38), (150, 120, 70), (190, 156, 96))), roughnessDefault=.7)
    m.painted('curtain', pixels(tint(noise(64, 8, 39), (120, 104, 84), (158, 140, 112))), roughnessDefault=.95)
    m.painted('glassware', np.full((8, 8, 3), (92, 116, 108), np.uint8), roughnessDefault=.1)
    m.painted('glow', np.full((8, 8, 3), (255, 190, 112), np.uint8), emissiveMult=.4)
    m.painted('dimglow', np.full((8, 8, 3), (226, 142, 62), np.uint8), emissiveMult=.12)
    m.painted('redglow', np.full((8, 8, 3), (255, 26, 12), np.uint8), emissiveMult=.8)
    m.painted('glowcold', np.full((8, 8, 3), (216, 232, 255), np.uint8), emissiveMult=.4)
    im, pen = draw(64, (228, 218, 196))
    pen.rectangle((4, 4, 60, 30), fill=(20, 18, 16)); pen.text((32, 17), '1.03.7', fill=(240, 230, 200), font=font(16), anchor='mm')
    pen.text((32, 46), 'GAL', fill=(140, 20, 14), font=font(18), anchor='mm')
    m.painted('gauge', np.asarray(im), roughnessDefault=.3)
    im, pen = draw((128, 64), (240, 232, 214))
    for q in (0, 64):
        pen.ellipse((q + 6, 6, q + 58, 58), fill=(176, 26, 18)); pen.text((q + 32, 32), 'GAS', fill=(250, 240, 220), font=font(20), anchor='mm')
    m.painted('globe', (np.asarray(im) * .7).astype(np.uint8), emissiveMult=.006)
    im, pen = draw((256, 140), (232, 224, 200))
    pen.rectangle((0, 0, 256, 92), fill=(176, 26, 18)); pen.text((128, 48), 'GAS', fill=(255, 244, 222), font=font(88), anchor='mm')
    pen.text((128, 116), 'LAST FOR 40 MILES', fill=(34, 26, 22), font=font(23), anchor='mm')
    m.painted('gas', worn(im, 40), emissiveMult=.03)

    im, pen = draw((256, 128), (150, 147, 134)); pen.rectangle((4, 4, 251, 123), outline=(24, 24, 22), width=4)
    pen.text((128, 42), 'ROCKWELL', fill=(22, 22, 20), font=font(40), anchor='mm'); pen.text((128, 90), '8 MI', fill=(22, 22, 20), font=font(36), anchor='mm')
    m.painted('sign_miles', worn(im, 41), roughnessDefault=.45)
    im, pen = draw((256, 160), (36, 66, 46)); pen.rectangle((5, 5, 250, 154), outline=(220, 214, 190), width=4)
    pen.text((128, 34), 'WELCOME TO', fill=(226, 220, 196), font=font(24), anchor='mm'); pen.text((128, 78), 'ROCKWELL', fill=(236, 230, 206), font=font(43), anchor='mm')
    pen.text((128, 126), 'POP. 312', fill=(226, 220, 196), font=font(27), anchor='mm')
    pen.line((92, 128, 178, 124), fill=(150, 18, 12), width=7); pen.text((206, 122), '0', fill=(160, 20, 14), font=font(40), anchor='mm')
    m.painted('sign_town', worn(im, 42), roughnessDefault=.45)
    im, pen = draw((128, 128), (150, 116, 24)); pen.rectangle((4, 4, 123, 123), outline=(20, 20, 18), width=5)
    pen.line((74, 104, 74, 74, 44, 54, 44, 34), fill=(20, 20, 18), width=11, joint='curve'); pen.polygon([(28, 40), (60, 40), (44, 16)], fill=(20, 20, 18))
    m.painted('sign_bend', worn(im, 43), roughnessDefault=.45)
    im, pen = draw((256, 128), (120, 84, 52))
    pen.text((128, 40), 'HE COMETH', fill=(232, 222, 200), font=font(38), anchor='mm'); pen.text((128, 90), 'REPENT', fill=(190, 40, 26), font=font(44), anchor='mm')
    m.painted('sign_repent', worn(im, 44), roughnessDefault=.9)
    im, pen = draw((256, 128), (196, 188, 160))
    pen.rectangle((0, 0, 256, 34), fill=(130, 24, 18)); pen.text((128, 17), 'BMRF RADIO  78.0', fill=(244, 236, 214), font=font(24), anchor='mm')
    pen.text((128, 64), 'ALL NIGHT', fill=(26, 24, 22), font=font(34), anchor='mm'); pen.text((128, 100), 'STAY AWAKE WITH US', fill=(26, 24, 22), font=font(21), anchor='mm')
    m.painted('sign_radio', worn(im, 45), roughnessDefault=.7)
    RS.signs_of_the_lake(m, worn)
    m.painted('lake', np.full((16, 16, 3), (9, 12, 14), np.uint8), roughnessDefault=.06)


def road_things(m):
    rows, s = [], START + 200
    while s < END - 300:
        if TUNNEL[0] - 350 < s < TUNNEL[1] + 350:
            if len(rows) > 1:
                wires(m, rows)
            rows, s = [], TUNNEL[1] + 400
            continue
        # on the left, where nothing else is
        rows.append(pole(m, s, 243))
        s += 640
    wires(m, rows)
    sign(m, 2500, -142, 'sign_miles', 84, 42)
    sign(m, 5600, 143, 'sign_repent', 90, 45, 40, .15)
    sign(m, 8350, -142, 'sign_bend', 44, 44, 60)
    f = sign(m, 10600, -330, 'sign_radio', 250, 125, 70, .2, 3)
    m.lamp(f(60, 0, 60), (255, 190, 116), 6, _radius=3)
    f.add(m, turned([(0, 4), (8, 7)], V(58, 0, 52), (-.6, 0, .8), 8), 'metal', both=True)
    sign(m, 16950, -142, 'sign_town', 110, 69, 50)
    sign(m, 28350, -142, 'sign_bend', 44, 44, 60)
    fence(m, 1500, 2300, 252, 11); fence(m, 3300, 4700, -254, 12); fence(m, 9100, 10100, 256, 13)
    # the bend that somebody missed
    m.group = 'things bend'
    RS.wreck(m, ME, 8830, -205)
    for i, (s, lat) in enumerate(((8560, -143), (8590, -146), (8622, -141))):
        RS.cross(m, ME, s, lat, (40, 34, 24)[i], (.2, -.1, .1)[i], (.05, -.12, .16)[i])
    # posts and a rail between road and lake. Where the car leaves the road boards are nailed to it: somebody was here before
    ss = np.arange(LAKE[0] - 300, DAM - 200, 110)
    for a in ss:
        m.group = f'things {int(a // 4800)}'
        f = Frame(place(a, -141, 0, 'ground'), float(heading(a)))
        f.block(m, (-3.5, -3.5, -30), (3.5, 3.5, 34), 'r_plank')
    for a, b in zip(ss[:-1], ss[1:]):
        if a < BREAK[1] and b > BREAK[0]:
            continue
        m.group = f'things {int(a // 4800)}'
        m.add(tube([place(a, -141, 27, 'ground'), place(b, -141, 27, 'ground')], 2.6, 4), 'r_plank')
    RS.reeds(m, ME, 34060, -300, 95, 26)
    for i, s in enumerate(np.arange(29200, 36000, 330)):
        m.group = f'things {int(s // 4800)}'
        RS.reeds(m, ME, float(s) + 60 * math.sin(i * 9.1), -255 - 22 * math.sin(i * 5.3), 400 + i, 16)


BREAK = (STRIKE + 430, STRIKE + 770)


def forest_floor(m, taken):
    """Every wood has fallen trees, stumps and stones"""
    r = rng(78)
    s, i = START + 500, 0
    while s < 33600:
        s += r.uniform(150, 420)
        i += 1
        side = 1 if r.random() < .5 else -1
        lat = side * r.uniform(236, 420)
        homes = max(window(s, *VILLAGE, 200), window(s, *HOUSES, 200))
        if TUNNEL[0] - 200 < s < TUNNEL[1] + 200 or homes > .2 or side < 0 and s > LAKE[0] - 800:
            continue
        if any(x0 < s < x1 and y0 < lat < y1 for x0, x1, y0, y1 in taken):
            continue
        m.group = f'things {int(s // 4800)}'
        k = r.random()
        if k < .28:
            RS.log(m, ME, s, lat, r.uniform(150, 330), r.uniform(9, 17), r.uniform(-1.2, 1.2) + (0 if r.random() < .5 else math.pi), 500 + i)
        elif k < .8:
            for j in range(r.integers(1, 4)):
                size = r.uniform(9, 30)
                RS.rock(m, place(s + r.uniform(-70, 70), lat + r.uniform(-30, 50) * side, 0, 'ground'), size, 700 + i * 5 + j, 'r_stone')
        else:
            for j in range(3):
                RS.reeds(m, ME, s + j * 40, side * r.uniform(176, 200), 800 + i * 3 + j, 9, 30)
    # one lies over the ditch, its crown almost on the road
    m.group = 'things 1'
    RS.log(m, ME, 5950, -330, 235, 15, 1.35, 499)


def trees(m, taken):
    r, out = rng(77), []
    near_ = {}

    def put(s, lat, model, scale, foot=True):
        thick = {'pinetree': 17, 'buzzer_tree': 13}.get(model, 8) * scale
        p = place(s, lat, 0, 'ground')
        dx = (near(p[:2] + V(thick, 0), s) - near(p[:2] - V(thick, 0), s)) / (2 * thick)
        dy = (near(p[:2] + V(0, thick), s) - near(p[:2] - V(0, thick), s)) / (2 * thick)
        # as deep as the lower side needs it, so that no trunk stands in the air
        p[2] -= min(thick * math.hypot(dx, dy) + 2.5, 40)
        out.append({'model': model, 'p': [round(float(v), 1) for v in p], 'yaw': round(float(r.uniform(0, 360)), 1), 'scale': round(float(scale), 3), 'r': 0, 'h': 0})
        if foot and abs(lat) < 520:
            m.group = f'roots {int(s // 4800)}'
            RS.roots(m, place(s, lat, 0, 'ground'), thick, 3000 + len(out), (dx, dy))
    for _ in range(9000):
        s, side = r.uniform(START + 60, END - 60), 1 if r.random() < .5 else -1
        # behind the fifth row nobody sees a tree at night
        a = 246 + 760 * r.random() ** 1.35
        lat = side * a
        if TUNNEL[0] - 100 < s < TUNNEL[1] + 100 and a < 620:
            continue
        thin = max(window(s, *VILLAGE, 300), window(s, *HOUSES, 300))
        if (thin > .1 and a < 860) or (r.random() < thin * .5):
            continue
        if side < 0 and LAKE[0] - 700 < s < DAM + 2900 and (a > 300 or r.random() < .8):
            continue
        if any(x0 < s < x1 and y0 < lat < y1 for x0, x1, y0, y1 in taken):
            continue
        gap = 118 if a < 700 else 185
        c = (int(s // 180), int(lat // 180))
        if any((s - q[0]) ** 2 + (lat - q[1]) ** 2 < gap * gap for i in (-1, 0, 1) for j in (-1, 0, 1) for q in near_.get((c[0] + i, c[1] + j), ())):
            continue
        near_.setdefault(c, []).append((s, lat))
        leafy = .5 + .5 * math.sin(s / 1900) > .72
        kind = 'buzzer_tree' if leafy and r.random() < .6 else 'pinetree' if r.random() < .9 else 'buzzer_tree'
        put(s, lat, kind, {'pinetree': r.uniform(.8, 1.45), 'buzzer_tree': r.uniform(.8, 1.3)}[kind])
    # dead looking ones close to the houses and between the graves, and one at the lake that the lightning finds
    for s, lat in ((17700, 330), (18600, 560), (19150, -330), (20450, 430), (21150, -340), (24450, 330), (25150, -330), (26450, -340), (27050, 340), (22290, -470)):
        put(s, lat, 'buzzer_tree', r.uniform(.9, 1.25))
    # the other side of the lake
    for s in np.arange(LAKE[0] + 300, DAM - 100, 140):
        put(s + r.uniform(-60, 60), r.uniform(-2080, -1700), 'pinetree', r.uniform(.8, 1.35))
    # behind the village, so that no bare hill stands there
    for s in (*np.arange(VILLAGE[0], VILLAGE[1], 170), *np.arange(HOUSES[0], HOUSES[1], 170)):
        for side in (1, -1):
            put(s + r.uniform(-60, 60), side * r.uniform(690, 900), 'pinetree', r.uniform(.9, 1.4))
    return out


def build(runtime, scene):
    wads = B.Wads([runtime / 'HungerRedux', runtime / 'valve'])
    m = World(wads)
    pictures(m, wads)
    terrain(m)
    station = gas_station(m)
    tunnel(m)
    first = village(m)['first']
    woods(m)
    seen = watchers(m)
    road_things(m)
    taken = [(3420, 4420, 140, 800), (4080, 4280, -420, -240), (6560, 7120, -760, -140), (9380, 10020, 140, 760), (-700, 1500, -1000, -140), (-200, 1000, 140, 330), (10200, 10900, -520, -200), (2300, 2700, -300, -150), (8500, 9050, -330, -120), (21900, 22650, -560, -230),
             (STRIKE - 2300, STRIKE - 1900, 240, 440), (STRIKE - 330, STRIKE + 330, 230, 480), (DAM - 200, DAM + 200, 180, 400)]
    water = WATER + float(height((LAKE[0] + LAKE[1]) / 2))
    RS.landing(m, ME, STRIKE - 330, water)
    boxes, tops = RS.transformer(m, ME, STRIKE + 40, 330)
    mast, hooks = RS.dam(m, ME, DAM, water)
    wires(m, [tops, hooks])
    planted = trees(m, taken)
    forest_floor(m, taken)

    g = B.Glb()
    for (group, _), parts in sorted(m.parts.items()):
        by = defaultdict(list)
        for pos, uv, tex, _ in parts:
            name = m.materials[tex]
            buf = io.BytesIO()
            if name not in g.materials:
                Image.fromarray(np.asarray(m.pictures[tex]).astype(np.uint8)).save(buf, 'PNG')
            idx = g.material(name, buf.getvalue() or None, holes=name.startswith('{'))
            by[idx] += [(p, u, (0, 1, 2)) for p, u in zip(pos, uv)]
        origin = np.mean([p for ps in by.values() for c, _, _ in ps for p in c], 0).round()
        mesh = g.mesh(group, {k: [(p - origin, u, t) for p, u, t in v] for k, v in by.items()})
        thin = any(w in group for w in ('things', 'roots'))
        g.node(group.split()[0], group, origin, mesh=mesh, **({'extras': {'solid': 0}} if thin else {}))
    # the lake
    buf = io.BytesIO()
    Image.fromarray(m.pictures[m.materials.index('lake')]).save(buf, 'PNG')
    water_z, water = water, g.material('lake', buf.getvalue())
    P = np.array([[place(s, lat) for lat in np.linspace(-190, -2150, 5)] for s in np.linspace(LAKE[0] - 900, DAM, 14)])
    P[..., 2] = water_z
    w = Model()
    w.material('lake', np.zeros((4, 4, 3)))
    w.add(P, 'lake', scale=(128, 128), toward=(0, 0, 1))
    pos, uv, _, _ = w.parts[('body', 0)][0]
    o = P.reshape(-1, 3).mean(0).round()
    g.node('water', 'lake', o, mesh=g.mesh('lake', {water: [(p - o, u, (0, 1, 2)) for p, u in zip(pos, uv)]}), extras={'solid': 0})

    for i, (at, color, value, keys) in enumerate(m.lamps):
        g.light(f'lamp {i}', 'point', [1, 1, 1], 1, at, extras={'_light': f'{color[0]} {color[1]} {color[2]} {value}', **{k: str(v) for k, v in keys.items()}})
    g.light('dusk', 'directional', [1, 1, 1], 1, (0, 0, 2000), (.35, .5, -.75), extras={'_light': '140 158 200 .4'})

    def point(name, classname, at, angles=None, **keys):
        e = {'classname': classname, **{k: str(v) for k, v in keys.items()}}
        if angles is not None:
            e['angles'] = f'0 {angles:.1f} 0'
        g.node('things', name, at, extras=e)
    way = [(420, -292), (640, -292), (860, -272), (1080, -212), (1300, -132), (1520, -78), (1760, -58)] + [(s, -56) for s in np.arange(2000, END - 300, 220)]
    path = [place(s, lat, .6) for s, lat in way]
    path[:3] = [p + V(0, 0, .8) for p in path[:3]]
    run = np.concatenate([[0], np.cumsum([np.linalg.norm(b - a) for a, b in zip(path[:-1], path[1:])])])
    at = lambda s: round(float(np.interp(s, [w[0] for w in way], run)), 1)          # noqa: E731
    head = math.degrees(float(heading(420)))
    car = path[0]
    point('start', 'info_player_start', car + V(0, 0, 40), head)
    point('world', 'worldspawn', (0, 0, 0), skyname='nmare', message='They Hunger', MaxRange='9000', startdark='1')
    point('car', 'cine_actor', car, head, targetname='car', model='models/ride/car.glb', sequencename='parked', axles=130, rough=1, gauge=.22, shelter='-78 -34 40 34 75')
    for n in ('key', 'lever', 'radio'):
        point(n, 'cine_actor', car, head, targetname=n, model=f'models/ride/car_{n}.glb', usable=0, target=f'use_{n}')
    cube = Model()
    cube.material('trigger', np.zeros((4, 4, 3)))
    cube.block((-8, -8, -8), (8, 8, 8), 'trigger')
    volume = g.mesh('storm', {g.material('trigger', color=[1, .4, 0, .3]): [(p, u, (0, 1, 2)) for pos, uv, *_ in cube.parts[('body', 0)] for p, u in zip(pos, uv)]})
    g.node('things', 'storm', place(420, 0, 900), mesh=volume, extras={'classname': 'trigger_weather', 'targetname': 'storm', 'weather': 'ride_storm', 'fade': '16'})
    for i, (p, a) in enumerate([*first, *seen]):
        point(f'watcher {i}', 'cine_actor', p, a, targetname='neighbour' if i < len(first) else f'watcher{i - len(first) + 1}', model=WATCHERS[i % len(WATCHERS)], sequencename='idle1')
    # the boards that the car goes through
    boards = Model()
    boards.material('r_plank', np.zeros((4, 4, 3)))
    ends = [place(s, -139, 0, 'ground') for s in (BREAK[0] - 40, (BREAK[0] + BREAK[1]) / 2, BREAK[1] + 40)]
    for z, tilt in ((14, 3), (26, -4), (38, 2)):
        for a, b in zip(ends[:-1], ends[1:]):
            boards.add(tube([a + V(0, 0, z), b + V(0, 0, z + tilt)], 4.6, 4, flat=.4), 'r_plank', scale=128)
    o = np.mean(ends, 0).round()
    plank = g.material('r_plank')
    faces = [(p - o, u, (0, 1, 2)) for pos, uv, *_ in boards.parts[('body', 0)] for p, u in zip(pos, uv)]
    g.node('things', 'rail', o, mesh=g.mesh('rail', {plank: faces}), extras={'classname': 'func_breakable', 'targetname': 'rail', 'health': '1', 'material': '1', 'spawnflags': '1'})
    out = scene / 'HungerRedux/maps/ride'
    g.write(out / 'world.glb')
    marks = {'road': at(2000), 'bend1': at(8350), 'bend2': at(28350), 'tunnel_in': at(TUNNEL[0]), 'tunnel_out': at(TUNNEL[1]), 'village': at(VILLAGE[0]), 'neighbour': at(19450), 'crab': at(CRAB), 'title': at(TITLE),
             'houses': at(HOUSES[0]), 'storm': at(HOUSES[1] - 600), 'lake': at(LAKE[0]), 'strike': at(STRIKE), 'rail': at(STRIKE + 560), 'dam': at(DAM), 'finish': round(float(run[-1]), 1)}
    off = [(STRIKE - 300, -56), (STRIKE, -56), (STRIKE + 330, -70), (STRIKE + 560, -128), (STRIKE + 760, -235), (STRIKE + 940, -365), (STRIKE + 1110, -500)]
    sink = [place(s, lat, .6 if lat > -150 else 0, 'road' if lat > -150 else 'ground') + V(0, 0, 0 if lat > -150 else 6) for s, lat in off]
    sink[-2][2], sink[-1][2] = P[..., 2].min() + 4, P[..., 2].min() - 70
    title = place(TITLE, 0, 150)
    tree = [round(float(v), 1) for v in place(STRIKE - 2100, 330, 0, 'ground')]
    lua = ['-- written by tools/scenes/ride.py', 'path("road", {'] + [f'\t{{{p[0]:.1f}, {p[1]:.1f}, {p[2]:.1f}}},' for p in path] + ['})', 'AT = {']
    lua += [f'\t{k} = {v},' for k, v in marks.items()] + ['}', f'TITLE = {{{title[0]:.1f}, {title[1]:.1f}, {title[2]:.1f}}}', f'TITLE_YAW = {math.degrees(float(heading(TITLE))) + 180:.1f}',
            f'WATCHERS = {len(seen)}', 'path("off", {' + ', '.join(f'{{{p[0]:.1f}, {p[1]:.1f}, {p[2]:.1f}}}' for p in sink) + '})', f'TREE = {{{tree[0]}, {tree[1]}, {tree[2]}}}', 'BOXES = {' + ', '.join(f'{v:.1f}' for v in boxes) + '}', 'MAST = {' + ', '.join(f'{v:.1f}' for v in mast) + '}', '']
    (scene / 'HungerRedux/scripts').mkdir(parents=True, exist_ok=True)
    (scene / 'HungerRedux/scripts/ride_road.lua').write_text('\n'.join(lua), encoding='utf-8')
    (out / 'script.lua').write_text(Path(__file__).with_name('ride.lua').read_text(encoding='utf-8'), encoding='utf-8')
    f = scene / 'rt/scenes/ride/ride.trees.json'
    f.parent.mkdir(parents=True, exist_ok=True)
    f.write_text('{"version":1,"trees":[\n' + ',\n'.join(json.dumps(t, separators=(',', ':')) for t in planted) + '\n],"forestErase":[]}\n', encoding='utf-8')
    data = scene / 'rt/data'
    (data / 'weather.json').write_text(json.dumps({'maps': {'ride': {'weather': 'thunderstorm', 'adjust': {
        'fogDensity': [.6], 'fogSkyLight': [2.4], 'fogAmbient': [.03, .033, .042], 'fogGround': [3], 'rainWetness': [.12], 'lightning': [0], 'rain': [.55], 'rainBrightness': [1.6], 'rainLength': [1], 'rainAngle': [6],
        'stormWind': [.2], 'skyIntensity': [.55]}},
        'ride_storm': {'weather': 'thunderstorm', 'adjust': {'fogDensity': [.6], 'fogSkyLight': [2.4], 'fogAmbient': [.03, .033, .042], 'lightning': [.25], 'rain': [1], 'rainBrightness': [1.6], 'rainWetness': [.16],
                                                            'skyIntensity': [.55]}}}}, indent=1))
    # grass grows where the painted grass is, thin and short
    live = json.loads((runtime / 'rt/data/vegetation.json').read_text(encoding='utf-8-sig'))['grassMaterials']
    mine = [{'texture': 'r_grass', 'density': .8, 'height': .95}, {'texture': 'r_forest', 'density': .1, 'height': .7}]
    (data / 'vegetation.json').write_text(json.dumps({'grassMaterials': [e for e in live if not e['texture'].startswith('r_')] + mine}, indent=1))
    looks = data / 'textures.json'
    old = json.loads(looks.read_text())['array'] if looks.exists() else []
    looks.write_text(json.dumps({'array': [e for e in old if not e['textureName'].startswith(('#maps/', '#models/ride/title'))] + sign_of_the_title(m, scene)
                                 + [{'textureName': f'#maps/{n}.mip', **k} for n, k in m.look.items() if k]}, indent=1))
    ext = CENTRE.max(0) - CENTRE.min(0)
    print(sum(len(p[0]) for ps in m.parts.values() for p in ps), 'triangles', len(m.lamps), 'lamps', len(planted), 'trees', len(seen), 'watchers', 'size', ext.round(), marks)
    return m, planted


def sign_of_the_title(m, scene):
    """the red letters of the original, big enough to drive through"""
    t = Model()
    w, h, png = B.picture(*m.wads.find('{nm_they5'))
    a = np.asarray(Image.open(io.BytesIO(png)).convert('RGBA')).copy()
    a[a[..., 3] < 128] = 0
    t.material('hunger', a, emissiveMult=.16, roughnessDefault=.6)
    t.add(grid([[(0, -270, 90), (0, 270, 90)], [(0, -270, -90), (0, 270, -90)]]), 'hunger', uv=(0, 0, 1, 1), toward=(1, 0, 0), both=True)
    r = rg.Rig()
    r.add('root', None, V(0, 0, 0), basis=np.eye(3))
    t.export(scene / 'HungerRedux/models/ride/title.glb', 'title', r, [rg.Clip('idle', [r.bind_local()] * 2, 10, True)],
             {'lights': [{'joint': 'root', 'position': [d, y, -30], 'color': [255, 20, 8], 'intensity': 26, 'radius': 14, 'scatters': 1} for d in (40, -40) for y in (-140, 140)]})
    return t.rules('models/ride/title')


ME = sys.modules[__name__]
WATCHERS = ['models/characters/enemies/' + n for n in ('zombie2.mdl', 'zombie3.mdl', 'nursezombie.mdl', 'zombie_fresh.mdl', 'zombie.mdl')]

if __name__ == '__main__':
    build(Path(sys.argv[1]), Path(sys.argv[2]))
