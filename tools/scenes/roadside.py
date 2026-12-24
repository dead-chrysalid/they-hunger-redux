"""What stands and lies along the road of the opening ride: ground pictures, roots, bushes, fallen trees, rocks, crosses, washing on a line, and
the place at the end where the lightning strikes: the landing, the transformer and the dam of Rockwell.

Used by ride.py, whose functions come in as `R` (place, by_road, Frame, height ...). Straight edges, few corners.
"""
import math

import numpy as np

from kit import V, draw, font, grid, noise, pixels, rng, tint, tube, turned, unit


# --- the ground, painted ---------------------------------------------------------------------------------

def specks(a, seed, count, *colors, size=1):
    r = rng(seed)
    h, w = a.shape[:2]
    for _ in range(count):
        x, y, c = r.integers(w), r.integers(h), np.array(colors[r.integers(len(colors))], float)
        for i in range(size):
            for j in range(1 + (r.random() < .4) * size):
                a[(y + j) % h, (x + i) % w] = c * r.uniform(.8, 1.15)
    return a


def ground_pictures(m):
    n = 256
    soft, fine = noise(n, 6, 61, .6), noise(n, 48, 62, .8)
    # the road: one picture across its whole width, so the tracks are where the cars drive. u: left to right
    road = tint(soft * .55 + fine * .45, (26, 22, 18), (42, 36, 29), (56, 49, 40))
    u = np.linspace(-118, 118, n)
    y = np.arange(n)
    for lane in (-56, 56):
        for wheel in (-34, 34):
            d = np.abs(u - lane - wheel)
            rut = np.clip(1 - d / 13, 0, 1)[None, :, None]
            road = road * (1 - .5 * rut ** .6) + np.array([5, 4, 3]) * rut
            # the profile of tyres, worn away here and there
            print_ = ((y[:, None] // 3 + (d[None, :] // 3).astype(int)) % 3 == 0) & (d[None, :] < 8) & (noise(n, 9, int(170 + lane + wheel)) > .45)
            road[print_] *= .62
    middle = np.clip(1 - np.abs(u) / 13, 0, 1)[None, :, None] * np.clip((soft[..., None] - .35) * 3, 0, 1)
    road = road * (1 - .6 * middle) + tint(fine, (28, 30, 17), (52, 50, 30)) * .6 * middle
    edge = np.clip((np.abs(u) - 98) / 20, 0, 1)[None, :, None]
    road = road * (1 - edge * .5) + tint(fine, (34, 31, 26), (66, 61, 53)) * edge * .5
    road = specks(road, 63, 900, (78, 73, 65), (64, 58, 50), (16, 14, 12))
    m.painted('r_road', pixels(road, 90), (236, 256), roughnessDefault=.97)
    verge = tint(fine * .6 + soft * .4, (28, 25, 21), (50, 46, 39), (68, 63, 55))
    m.painted('r_verge', pixels(specks(verge, 64, 2600, (88, 84, 76), (70, 66, 58), (22, 20, 17)), 90), (200, 200), roughnessDefault=.97)
    mud = tint(noise(n, 9, 65, .7), (15, 13, 11), (29, 24, 19), (38, 32, 25))
    m.painted('r_mud', pixels(specks(mud, 66, 260, (44, 33, 20), (50, 37, 21), (34, 29, 18), size=2), 90), (220, 220), roughnessDefault=.9)
    grass = tint(noise(n, 40, 67, .85) * .7 + soft * .3, (15, 17, 11), (28, 31, 18), (43, 44, 27), (54, 50, 33))
    m.painted('r_grass', pixels(grass, 90), (256, 256), roughnessDefault=.97)
    floor = tint(noise(n, 60, 68, .8) * .75 + soft * .25, (13, 11, 8), (27, 22, 15), (40, 31, 20), (33, 31, 18))
    m.painted('r_forest', pixels(specks(floor, 69, 1500, (66, 44, 22), (54, 34, 17), (47, 41, 24), size=2), 90), (300, 300), roughnessDefault=.98)
    bark = noise(64, 4, 71, .8)
    bark = tint(bark * .5 + .5 * np.tile(noise(64, 22, 72)[:1], (64, 1)), (17, 13, 10), (38, 30, 23), (52, 43, 34))
    m.painted('r_bark', pixels(bark, 24), (48, 64), roughnessDefault=.95)
    stone = tint(noise(64, 5, 73, .75), (26, 27, 27), (46, 47, 46), (62, 62, 59))
    m.painted('r_stone', pixels(stone, 60), (64, 64), roughnessDefault=.9)
    old = tint(noise(128, 5, 74, .8), (34, 31, 27), (56, 52, 45), (70, 66, 58)) * np.where(np.arange(128) % 16 < 1, .45, 1)[:, None, None]
    m.painted('r_plank', pixels(old, 60), (128, 128), roughnessDefault=.92)
    rust = tint(noise(64, 7, 75, .8), (20, 16, 14), (38, 26, 19), (50, 34, 24))
    m.painted('r_rust', pixels(rust, 22), (64, 64), roughnessDefault=.85)
    m.painted('sheet', pixels(tint(noise(64, 6, 76, .7), (92, 90, 84), (128, 125, 116)), 24), (64, 64), roughnessDefault=.95)


# --- things of the forest -----------------------------------------------------------------------------------

def roots(m, p, size, seed, rise=(0, 0)):
    """wedges of wood from the trunk into the ground. p: where the tree stands; rise: how the ground climbs along x and y"""
    r = rng(seed)
    turn, k = r.uniform(0, 6.28), r.integers(4, 6)
    for i in range(k):
        a = turn + i * 2 * math.pi / k + r.uniform(-.3, .3)
        out, side = V(math.cos(a), math.sin(a), 0), V(-math.sin(a), math.cos(a), 0)
        long = size * r.uniform(1.9, 2.9)
        end = p + out * long
        end[2] += (rise[0] * out[0] + rise[1] * out[1]) * long - 3
        top, w = p + out * size * .35 + V(0, 0, size * r.uniform(.8, 1.25)), size * .42
        a0, b0 = p + out * size * .5 + side * w - V(0, 0, 9), p + out * size * .5 - side * w - V(0, 0, 9)
        for q, n in (([top, a0, end], side), ([top, end, b0], -side)):
            q = np.array(q)
            if np.cross(q[1] - q[0], q[2] - q[0]) @ (n + V(0, 0, .5)) < 0:
                q = q[::-1]
            m.tris(q, np.array([(0, 0), (1, .2), (.5, 2.0)]), 'r_bark')


def rock(m, p, size, seed, material='r_stone'):
    """a block with corners knocked off: eight points, no two alike"""
    r = rng(seed)
    turn = r.uniform(0, 6.28)
    ring = [(math.cos(turn + i * 1.257 + r.uniform(-.2, .2)), math.sin(turn + i * 1.257 + r.uniform(-.2, .2))) for i in range(5)]
    low = [p + V(x * size * r.uniform(.85, 1.15), y * size * r.uniform(.7, 1), -size * .5) for x, y in ring]
    high = [p + V(x * size * r.uniform(.45, .8), y * size * r.uniform(.4, .7), size * r.uniform(.45, .8)) for x, y in ring]
    c = p + V(0, 0, 0)
    m.add(np.array([high + high[:1], low + low[:1]]), material, scale=64, away=c)
    for i in range(1, 4):
        q = np.array([high[0], high[i], high[i + 1]])
        q = q if np.cross(q[1] - q[0], q[2] - q[0])[2] > 0 else q[::-1]
        m.tris(q, q[:, :2] / 64, material)


def log(m, R, s, lat, length, thick, turn, seed, stump=True):
    """a fallen trunk, broken branches, and its stump"""
    r = rng(seed)
    a = float(R.heading(s)) + turn
    d = V(math.cos(a), math.sin(a), 0)
    p = R.place(s, lat, 0, 'ground')
    ends = [p, p + d * length]
    q = R.near(ends[1][:2], s)
    ends[1][2] = q
    ends = [e + V(0, 0, thick * .7) for e in ends]
    m.add(tube([ends[0], ends[0] * .5 + ends[1] * .5, ends[1]], [thick, thick * .85, thick * .55], 8), 'r_bark', scale=(48, 64))
    for e, w in ((ends[0], -1), (ends[1], 1)):
        m.add(turned([(0, 0), (.1, thick * (1 if w < 0 else .6))], e, d * w, 6), 'r_plank', toward=d * w)
    for k in range(9):
        at = ends[0] + (ends[1] - ends[0]) * r.uniform(.45, .95)
        way = unit(V(*r.normal(0, 1, 2), r.uniform(.2, 1.4)) + d * .6)
        m.add(tube([at, at + way * r.uniform(24, 60)], [thick * .22, .6], 3), 'r_bark', scale=(48, 64))
    if stump:
        t = p - d * thick * 2.2
        m.add(turned([(-20, thick * 1.5), (3, thick * 1.05), (thick * 1.6, thick)], t, (0, 0, 1), 7), 'r_bark', scale=(48, 64), away=t)
        for i in range(5):                      # splinters
            b = t + V(math.cos(i * 1.26), math.sin(i * 1.26), 0) * thick * .55 + V(0, 0, thick * 1.5)
            m.add(tube([b, b + V(0, 0, r.uniform(8, 26))], [thick * .34, .3], 4), 'r_plank', scale=32)


def cross(m, R, s, lat, tall=40, turn=0.0, lean=0.0, stone=False):
    f = R.by_road(s, lat, turn)
    what, w = ('r_stone', 4.2) if stone else ('r_plank', 2.2)
    L = lambda y, z: (math.sin(lean) * z, y + math.sin(lean * .7) * z, z)                   # noqa: E731
    f.add(m, tube([L(0, -14), L(0, tall)], w * 1.2, 4, turn=math.pi / 4), what)
    f.add(m, tube([L(-tall * .3, tall * .68), L(tall * .3, tall * .70)], w * 1.1, 4, turn=math.pi / 4), what)


def slab(m, R, s, lat, seed):
    """a grave stone, sunken"""
    r = rng(seed)
    f = R.by_road(s, lat, r.uniform(-.3, .3))
    k, h, w = r.uniform(-.16, .16), r.uniform(26, 40), r.uniform(9, 13)
    pts = lambda x: [(x + k * z, y, z) for y, z in ((-w, -12), (-w, h * .8), (-w * .5, h), (w * .5, h), (w, h * .8), (w, -12))]             # noqa: E731
    a, b = pts(3), pts(-3)
    f.add(m, grid([[a[0], a[1], a[2]], [a[5], a[4], a[3]]]), 'r_stone', toward=(1, 0, 0))
    f.add(m, grid([[b[0], b[1], b[2]], [b[5], b[4], b[3]]]), 'r_stone', toward=(-1, 0, 0))
    f.add(m, grid([a, b]), 'r_stone', away=(0, 0, h * .4))


def graveyard(m, R, s0, s1, lat0, lat1):
    """behind an iron fence, before the title"""
    r = rng(91)
    m.group = 'graves fence'
    side = 1 if lat0 > 0 else -1
    line = [(s, lat0) for s in np.arange(s0, s1 + 1, 64)]
    gate = len(line) // 2
    for i, ((a, la), (b, lb)) in enumerate(zip(line[:-1], line[1:])):
        if i == gate:
            continue
        p, q = R.place(a, la, 0, 'ground'), R.place(b, lb, 0, 'ground')
        for z in (12, 44):
            m.add(tube([p + V(0, 0, z), q + V(0, 0, z)], 1.0, 4), 'r_rust', scale=32)
        for t in np.linspace(0, 1, 7)[:-1]:
            c = p + (q - p) * t + V(r.uniform(-1, 1), r.uniform(-1, 1), 0)
            m.add(tube([c - V(0, 0, 8), c + V(0, 0, 50), c + V(0, 0, 58)], [.8, .8, .05], 3), 'r_rust', scale=32)
    for k in (gate, gate + 1):
        p = R.place(line[k][0], line[k][1], 0, 'ground')
        m.block(p - V(8, 8, 20), p + V(8, 8, 74), 'r_stone', scale=64)
        m.add(turned([(74, 13), (90, 0)], p, (0, 0, 1), 4, first=V(1, 1, 0)), 'r_stone', scale=64, away=p + V(0, 0, 40))
    m.group = 'graves'
    for i, s in enumerate(np.arange(s0 + 60, s1 - 40, 84)):
        for j, k in enumerate(np.arange(abs(lat0) + 56, abs(lat1), 82)):
            if r.random() < .22:
                continue
            at = s + r.uniform(-14, 14), side * (k + r.uniform(-12, 12))
            if r.random() < .5:
                cross(m, R, *at, r.uniform(34, 52), r.uniform(-.4, .4), r.uniform(-.2, .2), r.random() < .3)
            else:
                slab(m, R, *at, 900 + i * 17 + j)


def washing(m, R, s, lat):
    """a line with sheets that nobody took in. The head lamps find them"""
    f = R.by_road(s, lat, .3)
    for y in (-88, 88):
        f.add(m, tube([(0, y, -14), (0, y, 84)], 3, 4), 'r_plank')
        f.add(m, tube([(-16, y, 80), (16, y, 80)], 2, 4), 'r_plank')
    f.add(m, tube([(0, -88, 82), (0, 0, 74), (0, 88, 82)], .5, 3), 'black')
    r = rng(92)
    for y, w, h in ((-62, 34, 58), (-14, 40, 64), (38, 26, 44), (68, 22, 50)):
        x0 = r.uniform(5, 14)
        rows = [[(k * x0 * (1 if j % 2 else .4), y + (j - 1.5) * w / 3, 77 - k * h) for j in range(4)] for k in (0, .5, 1)]
        f.add(m, grid(rows), 'sheet', both=True, toward=(1, 0, 0))


def scarecrow(m, R, s, lat):
    f = R.by_road(s, lat, .15)
    f.add(m, tube([(0, 0, -14), (0, 0, 86)], 2.4, 4), 'r_plank')
    f.add(m, tube([(0, -38, 66), (0, 38, 70)], 2.0, 4), 'r_plank')
    f.add(m, tube([(0, 0, 30), (1, 0, 50), (0, 0, 72)], [15, 11, 13], 5), 'r_bark', scale=(48, 64))                            # a coat
    for y in (-1, 1):
        f.add(m, tube([(0, y * 8, 69), (0, y * 30, 67), (1, y * 37, 58)], [6, 5, 7], 4), 'r_bark', scale=(48, 64))
    f.add(m, turned([(74, 0), (76, 7), (88, 8), (93, 0)], V(0, 0, 0), (0, 0, 1), 6), 'sheet', away=(0, 0, 83))
    f.add(m, turned([(90, 15), (91, 9), (102, 6), (103, 0)], V(0, 0, 0), (0, 0, 1), 6), 'black', both=True)


def woodpile(m, R, s, lat, seed):
    f, r = R.by_road(s, lat, .1), rng(seed)
    for row in range(4):
        for k in range(9 - row):
            y = (k - (8 - row) / 2) * 11
            z = 5 + row * 9.4
            f.add(m, tube([(-20 + r.uniform(-3, 3), y, z), (20 + r.uniform(-3, 3), y, z)], 5.4, 5, turn=r.uniform(0, 6)), 'r_bark', scale=(48, 64))
            f.add(m, turned([(0, 0), (.1, 5.2)], V(20, y, z), (1, 0, 0), 5), 'r_plank', toward=(1, 0, 0))


def mailbox(m, R, s, lat):
    f = R.by_road(s, lat, 0)
    f.add(m, tube([(0, 0, -16), (2, 1, 40)], 2, 4), 'r_plank')
    f.block(m, (-9, -4.5, 40), (10, 4.5, 50), 'r_rust')


def wreck(m, R, s, lat):
    """a car that did not make it, years ago: rust, nose in the ditch, no glass"""
    f = R.by_road(s, lat, 1.15)
    f.o = f.o + V(0, 0, 4)
    tip = lambda x, y, z: (x, y, z - x * .16)                       # noqa: E731
    side = [(-84, 16), (-80, 34), (-40, 40), (-28, 62), (22, 62), (36, 40), (78, 34), (84, 14)]
    for y in (-27, 27):
        P = [tip(x, y, z) for x, z in side]
        Q = [tip(x, y, 12) for x, _ in side]
        f.add(m, grid([P, Q]), 'r_rust', toward=(0, y, 0))
        for x in (-54, 54):
            f.add(m, turned([(-4, 0), (-4, 13), (4, 13), (4, 0)], V(*tip(x, y * 1.02, 12)), (0, 1, 0), 8), 'black')
        f.add(m, grid([[tip(-24, y * 1.02, 58), tip(20, y * 1.02, 58)], [tip(-32, y * 1.02, 42), tip(30, y * 1.02, 42)]]), 'black', toward=(0, y, 0))
    f.add(m, grid([[tip(x, -27, z) for x, z in side], [tip(x, 27, z) for x, z in side]]), 'r_rust', away=(0, 0, 10))
    f.add(m, grid([[tip(23, -22, 60), tip(23, 22, 60)], [tip(34.5, -24, 43), tip(34.5, 24, 43)]]), 'black', toward=(1, 0, .5))


def reeds(m, R, s, lat, seed, count=14, tall=46):
    r = rng(seed)
    base = R.place(s, lat, 0, 'ground')
    for _ in range(count):
        p = base + V(*r.normal(0, 26, 2), -10)
        d = V(r.uniform(-.25, .25), r.uniform(-.25, .25), 1)
        h = tall * r.uniform(.7, 1.3) + 10
        side = unit(V(*r.normal(0, 1, 2), 0)) * 1.7
        q = np.array([p - side, p + side, p + d * h])
        for k in (q, q[::-1]):
            m.tris(k, np.array([(0, 1), (.2, 1), (.1, 0)]), 'r_grass')


# --- the end: the landing, the transformer, the dam -----------------------------------------------------------

def signs_of_the_lake(m, worn):
    im, pen = draw((256, 160), (148, 142, 122))
    pen.rectangle((5, 5, 250, 154), outline=(120, 22, 16), width=7)
    pen.text((128, 36), 'DANGER', fill=(140, 22, 16), font=font(46), anchor='mm')
    pen.text((128, 82), 'STRONG CURRENT', fill=(26, 24, 22), font=font(25), anchor='mm')
    pen.text((128, 122), 'DAM 400 YARDS', fill=(26, 24, 22), font=font(25), anchor='mm')
    m.painted('sign_current', worn(im, 46), roughnessDefault=.8)


def landing(m, R, s, water):
    """boat house on piles, a jetty, a boat. One lamp still burns"""
    lat = -300
    y0 = float(R.heading(s)) - math.pi / 2                  # x: away from the road, over the water; y: along the road, onwards
    o = R.place(s, lat, 0, 'ground')
    f = R.Frame(V(o[0], o[1], water + 26), y0)
    m.group = 'landing'
    f.block(m, (-150, -34, -4), (300, 34, 0), 'r_plank')
    for x in np.arange(-140, 300, 88):
        for y in (-32, 32):
            f.add(m, tube([(x, y, -190), (x, y, 14 if x > -60 else 2)], 4.5, 5), 'r_bark', scale=(48, 64))
    for x0, x1 in ((40, 124), (140, 290)):
        f.block(m, (x0, 29, 30), (x1, 32, 34), 'r_plank')
    # the house: x 60 to 250, beside the jetty, further along
    X0, X1, Y0, Y1, H, G = 46, 232, 36, 186, 88, 58
    R.holed(f, m, 'r_plank', 0, X0, (Y0, Y1), (-10, H), [(Y0 + 52, 0, Y0 + 98, 72)], -1, 5)
    R.holed(f, m, 'r_plank', 0, X1, (Y0, Y1), (-10, H), [(Y0 + 22, -10, Y1 - 22, 66)], 1, 5)
    R.holed(f, m, 'r_plank', 1, Y0, (X0, X1), (-10, H), [(X0 + 74, 34, X0 + 112, 66)], -1, 5)
    R.holed(f, m, 'r_plank', 1, Y1, (X0, X1), (-10, H), [], 1)
    for w, n in (((X0 + 5, X1 - 5, Y0 + 5, Y1 - 5), 1),):
        a, b, c, d = w
        for q, t in ((grid([[(a, c, H), (a, d, H)], [(a, c, 0), (a, d, 0)]]), (1, 0, 0)), (grid([[(a, d, H), (b, d, H)], [(a, d, 0), (b, d, 0)]]), (0, -1, 0)), (grid([[(a, c, H), (b, c, H)], [(a, c, 0), (b, c, 0)]]), (0, 1, 0))):
            f.add(m, q, 'r_plank', toward=t)
    f.block(m, (X0, Y0, -6), (X0 + 70, Y1, 0), 'r_plank')
    mid = (Y0 + Y1) / 2
    for y, n in ((Y0, -1), (Y1, 1)):
        f.add(m, grid([[(X0 - 14, y + n * 16, H - 12), (X1 + 14, y + n * 16, H - 12)], [(X0 - 14, mid, H + G), (X1 + 14, mid, H + G)]]), 'nm_roof1', toward=(0, n, 1))
        f.add(m, grid([[(X0 - 14, y + n * 16, H - 15), (X1 + 14, y + n * 16, H - 15)], [(X0 - 14, mid, H + G - 3), (X1 + 14, mid, H + G - 3)]]), 'r_plank', toward=(0, -n, -1))
    for x, n in ((X0, -1), (X1, 1)):
        q = np.array([f(x, Y0, H), f(x, Y1, H), f(x, mid, H + G - 4)])
        q = q if np.cross(q[1] - q[0], q[2] - q[0]) @ (f.R @ V(n, 0, 0)) > 0 else q[::-1]
        m.tris(q, np.array([(0, 0), (1.2, 0), (.6, .5)]), 'r_plank')
    # the lamp on its post, a crate, rope and oars, the boat
    f.add(m, tube([(-20, -30, -20), (-20, -30, 104)], 3, 4), 'r_plank')
    f.add(m, tube([(-20, -30, 101), (-20, -12, 104)], 1.6, 4), 'r_rust')
    f.add(m, turned([(0, 1), (-2, 8), (-7, 9)], V(-20, -12, 104), (0, 0, 1), 6), 'r_rust', both=True)
    f.add(m, turned([(-3, 4), (-9, 3.4), (-11, 0)], V(-20, -12, 104), (0, 0, 1), 6), 'glow', away=(-20, -12, 98))
    m.lamp(f(-20, -12, 88), (255, 176, 92), 7, _radius=3, style=33, targetname='landing_lamp')
    f.block(m, (0, -28, 0), (26, -6, 22), 'nm_wood8')
    f.add(m, tube([(262, 24, 0), (264, 26, 74)], 1.4, 4), 'r_plank')
    boat(m, R.Frame(f(196, -74, -26), y0 + .16))
    sign = R.sign(m, s - 330, -188, 'sign_current', 92, 58, 44)
    return f, sign


def boat(m, f):
    """a rowing boat, half full"""
    rows = []
    for x, w, z in ((-58, 13, 16), (-30, 21, 14), (10, 22, 14), (42, 13, 17), (62, .5, 23)):
        rows.append([(x, -w, z), (x * .96, -w * .7, 0), (x * .93, 0, -5), (x * .96, w * .7, 0), (x, w, z)])
    f.add(m, grid(rows), 'r_plank', both=True, toward=(0, 0, -1))
    f.add(m, grid([[(-58, -13, 16), (-58, 13, 16)], [(-55, -8, -3), (-55, 8, -3)]]), 'r_plank', both=True, toward=(-1, 0, 0))
    for x in (-34, 8):
        f.block(m, (x - 5, -19, 8), (x + 5, 19, 10), 'r_plank')


def transformer(m, R, s, lat):
    """two poles with a platform: here the current for the village comes from the dam"""
    f = R.Frame(R.place(s, lat, 0, 'ground'), float(R.heading(s)))
    m.group = 'transformer'
    for y in (-46, 46):
        f.add(m, tube([(0, y, -26), (0, y * .94, 372)], [7, 5], 6), 'r_bark', scale=(48, 64))
    f.add(m, tube([(0, -46, 60), (0, 45, 210)], 2.4, 4), 'r_plank')
    f.add(m, tube([(0, 46, 60), (0, -45, 210)], 2.4, 4), 'r_plank')
    for z, w in ((232, 62), (330, 78), (352, 78)):
        f.block(m, (-3.5, -w, z), (3.5, w, z + 7), 'r_plank')
    f.block(m, (-22, -54, 239), (22, 54, 243), 'r_plank')
    for y in (-30, 0, 30):
        f.block(m, (-12, y - 11, 243), (12, y + 11, 280), 'r_rust')
        for x in (-6, 6):
            f.add(m, turned([(280, 2.6), (284, 3.6), (288, 2), (292, 3.2), (296, 0)], V(x, y, 0), (0, 0, 1), 5), 'glassware')
        f.add(m, tube([(6, y, 295), (0, y * 2.2, 357)], .5, 3), 'black')
    f.block(m, (7, -12, 60), (9, 12, 80), 'sign_bend')
    tops = [f(0, y, 360) for y in (-70, -24, 24, 70)]
    return f(0, 0, 300), tops


def dam(m, R, s, water, lat0=-196.0, lat1=-2060.0):
    """The lake ends at a wall of stone. In its middle the house of the sluice, with a red light that never goes out"""
    a, b = R.place(s, lat0), R.place(s, lat1)
    y0 = math.atan2(b[1] - a[1], b[0] - a[0])
    f = R.Frame(V(a[0], a[1], water), y0)                   # x: over the lake. y: +: to the lake or away from it, see `up`
    along = V(math.cos(float(R.heading(s))), math.sin(float(R.heading(s))), 0)
    up = -1 if (f.R @ V(0, 1, 0)) @ along > 0 else 1        # where the car comes from
    L = float(np.linalg.norm(b[:2] - a[:2]))
    m.group = 'dam'
    Q = lambda x, y, z: (x, y * up, z)                      # noqa: E731
    top, wide = 38, 34
    gate = (560, 740)
    for x0, x1 in ((-60, gate[0]), (gate[1], L)):
        f.add(m, grid([[Q(x0, wide, top), Q(x1, wide, top)], [Q(x0, wide + 26, -260), Q(x1, wide + 26, -260)]]), 'nm_rock11', toward=Q(0, 1, 0))
        f.add(m, grid([[Q(x0, -wide, top), Q(x1, -wide, top)], [Q(x0, -wide - 60, -760), Q(x1, -wide - 60, -760)]]), 'nm_rock11', toward=Q(0, -1, 0))
        f.add(m, grid([[Q(x0, wide, top), Q(x1, wide, top)], [Q(x0, -wide, top), Q(x1, -wide, top)]]), 'nm_conc3', toward=(0, 0, 1))
        for y in (wide - 5, -wide + 5):
            for z in (22, 40):
                f.add(m, tube([Q(x0, y, top + z), Q(x1, y, top + z)], 1.4, 4), 'r_rust', scale=32)
            for x in np.arange(x0 + 20, x1, 92):
                f.add(m, tube([Q(x, y, top - 4), Q(x, y, top + 41)], 1.8, 4), 'r_rust', scale=32)
    for x in np.arange(170, L, 330):                        # buttresses
        if gate[0] - 60 < x < gate[1] + 60:
            continue
        f.block(m, Q(x - 20, wide, -260), Q(x + 20, wide + 44, top + 8), 'nm_rock11')
        f.block(m, Q(x - 24, wide - 2, top + 8), Q(x + 24, wide + 48, top + 16), 'nm_conc3')
    # the sluice: two towers and a house over them, the water goes through below
    x0, x1 = gate
    for x in (x0, x1 - 44):
        f.block(m, Q(x, -70, -700), Q(x + 44, 72, 96), 'nm_rock11')
        f.block(m, Q(x - 5, -75, 96), Q(x + 49, 77, 104), 'nm_conc3')
    c = (x0 + x1) / 2
    f.block(m, Q(x0 + 44, -12, -40), Q(x1 - 44, 12, 30), 'r_rust')                      # the gate itself, open a little
    f.block(m, Q(x0 + 4, -58, 104), Q(x1 - 4, 58, 218), 'nm_rock11')
    for x in (c - 40, c + 40):
        f.block(m, Q(x - 14, 58, 138), Q(x + 14, 60, 182), 'pane')
    f.block(m, Q(c - 54, 58.5, 139), Q(c - 26, 60.6, 181), 'dimglow')
    f.block(m, Q(c - 42, 59, 138), Q(c - 38, 62, 182), 'r_rust')
    f.block(m, Q(c - 54, 59, 158), Q(c - 26, 62, 162), 'r_rust')
    e = 14
    for y, n in ((58, 1), (-58, -1)):
        f.add(m, grid([[Q(x0 - e, y + n * e, 208), Q(x1 + e, y + n * e, 208)], [Q(x0 - e, 0, 300), Q(x1 + e, 0, 300)]]), 'nm_roof1', toward=Q(0, n, 1))
    for x, n in ((x0 + 4, -1), (x1 - 4, 1)):
        q = np.array([f(*Q(x, 58, 218)), f(*Q(x, -58, 218)), f(*Q(x, 0, 296))])
        q = q if np.cross(q[1] - q[0], q[2] - q[0]) @ (f.R @ V(n, 0, 0)) > 0 else q[::-1]
        m.tris(q, np.array([(0, 0), (.8, 0), (.4, .7)]), 'nm_rock11')
    f.add(m, tube([Q(c, 0, 296), Q(c, 0, 352)], 2.2, 4), 'r_rust', scale=32)
    f.add(m, turned([(352, 0), (352, 6), (364, 5), (366, 0)], V(*Q(c, 0, 0)), (0, 0, 1), 6), 'redglow', away=Q(c, 0, 358))
    m.lamp(f(*Q(c, 40, 372)), (255, 24, 10), 14, _radius=6)
    return f(*Q(c, 0, 368)), [f(*Q(x0 + 30, y, 222)) for y in (50, 20, -10, -40)]
