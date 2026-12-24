"""The writer's car: a black sedan of the late thirties, built to be sat in.

    python car.py SCENE_FOLDER          writes HungerRedux/models/ride/car*.glb and their looks to rt/data/textures.json

The origin is on the road between the axles. The driver sits on the left, the eyes at EYE.
"""
import json
import math
import sys
from pathlib import Path

import numpy as np

import kit
from kit import (Image, ImageDraw, ImageFilter, Model, V, box, disc, draw, font, grid, mirror, mo, noise, pixels, rg, rng, tint, unit)


# Everything in this car has few corners, like on the first PlayStation: bars are square, knobs have six sides, wheels twelve
def tube(path, radius, sides=4, turn=math.pi / 4, flat=1.0, up=None):
    return kit.tube(path, np.asarray(radius, float) * 1.12, 4, math.pi / 4, flat, up)


def turned(profile, origin, axis, sides=6, first=None):
    big = max(r for _, r in profile)
    return kit.turned(profile, origin, axis, 12 if big > 6 else 8 if big > 2.6 else 6, first)


def ring(centre, axis, radius, thick, around=12, sides=4, first=None):
    return kit.ring(centre, axis, radius, thick, 12 if radius > 6 else 8, 4, math.pi / 8 if radius < 6 else 0, 2 * math.pi + (math.pi / 8 if radius < 6 else 0), first)


EYE = V(-7, 17.5, 60.5)
WHEEL, WHEEL_R = V(12.5, 17.5, 45.2), 8.7                   # the steering wheel
TILT = math.radians(38)
N = V(-math.cos(TILT), 0, math.sin(TILT))                   # out of it, to the driver
UP = V(math.sin(TILT), 0, math.cos(TILT))
LEFT = V(0, 1, 0)
KEY = V(22.6, 8.4, 41.2)
LEVER, KNOB = V(16.8, 15.6, 42.2), V(12.6, 5.6, 45.6)
RADIO = V(22.4, 0, 43.4)
AXLE, WHEEL_SIDE, TYRE = 65.0, 34.0, 14.0
MIRROR = V(12.5, -1.0, 69.0)


def rim(angle, r=WHEEL_R):
    """a point of the steering wheel, 0 on the left, 90 degrees at the top"""
    return WHEEL + r * (math.cos(angle) * LEFT + math.sin(angle) * UP)


# --- materials --------------------------------------------------------------------------------------

def materials(m):
    n = noise(128, 4, 1)
    m.material('paint', pixels(tint(n, (8, 8, 10), (15, 16, 19))), roughnessDefault=.38, metallicDefault=0.0)
    s = noise(64, 3, 2, .6)
    m.material('chrome', pixels(tint(s, (92, 92, 92), (140, 140, 138)), 40), roughnessDefault=.34, metallicDefault=.9)
    r = np.zeros((64, 64, 3)) + 20 + noise(64, 8, 3)[..., None] * 14
    r[::8] *= .5
    m.material('rubber', pixels(r), roughnessDefault=.75, metallicDefault=0.0)

    # oxblood leather in wide pleats
    x, y = np.meshgrid(np.arange(128), np.arange(128))
    pleat = np.abs(((x / 128 * 4) % 1) - .5) * 2
    shade = .55 + .45 * np.sqrt(np.clip(1 - pleat ** 4, 0, 1))
    leather = tint(noise(128, 6, 4), (46, 23, 17), (68, 36, 25)) * shade[..., None]
    crack = noise(128, 16, 5, .7)
    leather[crack > .72] *= .72
    leather[(pleat > .95)] = leather[(pleat > .95)] * .4
    m.material('leather', pixels(leather), roughnessDefault=.62, metallicDefault=0.0)
    plain = tint(noise(128, 6, 14), (42, 21, 15), (62, 33, 23))
    plain[crack > .74] *= .75
    m.material('hide', pixels(plain), roughnessDefault=.65, metallicDefault=0.0)

    # walnut, painted on metal
    g = np.sin((x * .02 + noise(128, 3, 6) * 5 + noise(128, 24, 7) * .8) * 6.28) * .5 + .5
    wood = tint(g * .7 + noise(128, 30, 8) * .3, (26, 15, 9), (52, 31, 18), (70, 44, 26))
    m.material('walnut', pixels(wood), roughnessDefault=.5, metallicDefault=0.0)
    m.material('trim', pixels(tint(noise(64, 5, 9), (20, 19, 18), (31, 29, 27))), roughnessDefault=.75, metallicDefault=0.0)
    cloth = tint(noise(128, 40, 10, .8), (58, 54, 47), (80, 75, 65))
    cloth[(x + y) % 4 == 0] *= .88
    stain = noise(128, 3, 11)
    cloth *= (1 - .3 * np.clip(stain - .55, 0, 1) * 3)[..., None]
    m.material('headliner', pixels(cloth), roughnessDefault=.95, metallicDefault=0.0)
    carpet = tint(noise(64, 30, 12, .9), (24, 22, 21), (48, 43, 39))
    m.material('carpet', pixels(carpet), roughnessDefault=1.0, metallicDefault=0.0)
    ivory = tint(noise(64, 4, 13), (112, 104, 82), (142, 132, 106))
    m.material('ivory', pixels(ivory, 32), roughnessDefault=.5, metallicDefault=0.0)

    tweed = tint(noise(128, 50, 15, .9), (66, 54, 40), (104, 86, 62))
    tweed[((x + y) % 8 < 2)] *= .7
    tweed[((x - y) % 16 < 1)] *= 1.25
    m.material('tweed', pixels(tweed), roughnessDefault=.95, metallicDefault=0.0)
    glove = tint(noise(64, 6, 16), (52, 33, 20), (84, 55, 33))
    m.material('glove', pixels(glove), roughnessDefault=.5, metallicDefault=0.0)
    trousers = tint(noise(64, 28, 17, .8), (30, 31, 36), (48, 48, 54))
    m.material('trousers', pixels(trousers), roughnessDefault=.95, metallicDefault=0.0)
    paper, pen = draw((128, 160), (188, 180, 156), 18, 7)
    pen.text((8, 4), 'ROCKWELL', fill=(26, 24, 22), font=font(21, 'timesbd.ttf'))
    pen.text((22, 25), 'GAZETTE', fill=(26, 24, 22), font=font(18, 'timesbd.ttf'))
    pen.line((5, 47, 123, 47), fill=(40, 36, 32), width=2)
    pen.text((7, 51), 'STRANGE LIGHTS', fill=(20, 18, 17), font=font(14))
    pen.text((7, 66), 'OVER VALLEY', fill=(20, 18, 17), font=font(14))
    r = rng(19)
    for k in range(84, 156, 4):
        for a, b in ((7, 60), (68, 121)):
            if a == 68 and k < 122:
                continue
            e = b - (r.integers(0, 22) if r.random() < .2 else 0)
            pen.line((a, k, e, k), fill=(92, 86, 74))
    pen.rectangle((68, 84, 121, 119), fill=(96, 92, 82))
    pen.polygon([(68, 119), (84, 98), (96, 110), (108, 92), (121, 112), (121, 119)], fill=(48, 45, 41))
    pen.ellipse((96, 87, 103, 91), fill=(226, 222, 208))
    m.material('gazette', np.asarray(paper), roughnessDefault=.9, metallicDefault=0.0)

    dials(m)
    im, pen = draw((64, 96), (14, 14, 15))
    for x in range(2, 64, 6):
        pen.line((x, 0, x, 96), fill=(118, 118, 116)); pen.line((x + 1, 0, x + 1, 96), fill=(66, 66, 66))
    m.material('grille', np.asarray(im), roughnessDefault=.4, metallicDefault=.5)
    im, pen = draw((32, 32), (12, 12, 15))
    for x in range(4, 32, 10):
        pen.rectangle((x, 2, x + 3, 29), fill=(3, 3, 4)); pen.line((x + 4, 2, x + 4, 29), fill=(38, 39, 43))
    m.material('louvre', np.asarray(im), roughnessDefault=.4, metallicDefault=0.0)
    m.material('lamp', np.full((8, 8, 3), (255, 226, 170), np.uint8), emissiveMult=1.0, roughnessDefault=.3)
    m.material('lampoff', pixels(tint(noise(32, 4, 20), (120, 122, 120), (168, 170, 166))), roughnessDefault=.12, metallicDefault=.6)
    m.material('tail', np.full((8, 8, 3), (170, 12, 8), np.uint8), emissiveMult=.6, roughnessDefault=.3)
    m.material('needle', np.full((8, 8, 3), (222, 74, 34), np.uint8), emissiveMult=.005, roughnessDefault=.4)
    m.material('mark', np.full((8, 8, 3), (150, 44, 22), np.uint8), roughnessDefault=.5)
    m.material('drop', np.full((8, 8, 3), 255, np.uint8), isGlass=True)
    # the world in the mirror
    m.material('mirror', np.full((8, 8, 3), 235, np.uint8), roughnessDefault=0.0, metallicDefault=1.0, isMirror=True)


def dials(m):
    """gauges and radio: dark by day, amber when the lamps are on"""
    def face(size, start, end, marks, labels, title, small=None):
        k = 4
        im, pen = draw(size * k, (24, 19, 13))
        c = size * k / 2
        ink = (255, 196, 104)
        for i in range(marks + 1):
            a = math.radians(start + (end - start) * i / marks)
            long = i % (marks // (len(labels) - 1)) == 0
            r0, r1 = c * (.74 if long else .82), c * .9
            pen.line((c - math.cos(a) * r0, c - math.sin(a) * r0, c - math.cos(a) * r1, c - math.sin(a) * r1), fill=ink, width=k * (2 if long else 1))
        f = font(int(size * k * (.13 if len(labels) > 4 else .17)))
        for i, l in enumerate(labels):
            a = math.radians(start + (end - start) * i / (len(labels) - 1))
            pen.text((c - math.cos(a) * c * .56, c - math.sin(a) * c * .56), l, fill=ink, font=f, anchor='mm')
        pen.text((c, c * 1.42), title, fill=(210, 150, 76), font=font(int(size * k * .1)), anchor='mm')
        if small:
            w = c * .34
            pen.rectangle((c - w, c * 1.56, c + w, c * 1.76), fill=(8, 7, 6), outline=(120, 90, 50), width=k)
            pen.text((c, c * 1.66), small, fill=(224, 214, 190), font=font(int(size * k * .085)), anchor='mm')
        return np.asarray(im.resize((size, size), Image.LANCZOS))
    faces = {'dial_speed': face(128, -20, 200, 20, ['0', '20', '40', '60', '80', '100'], 'MILES', '041938'),
             'dial_fuel': face(64, 20, 160, 4, ['E', '', 'F'], 'FUEL'), 'dial_temp': face(64, 20, 160, 4, ['C', '', 'H'], 'TEMP')}
    k = 4
    im, pen = draw((128 * k, 32 * k), (30, 20, 10))
    pen.rectangle((0, 0, 128 * k, 32 * k), fill=(74, 42, 14))
    for i, t in enumerate(['55', '60', '70', '80', '100', '120', '140', '160']):
        x = (8 + i * 16) * k
        pen.text((x, 9 * k), t, fill=(255, 226, 160), font=font(8 * k), anchor='mm')
        pen.line((x, 17 * k, x, 24 * k), fill=(255, 214, 140), width=k)
        pen.line((x + 8 * k, 20 * k, x + 8 * k, 24 * k), fill=(220, 170, 90), width=k)
    pen.line((0, 24 * k, 128 * k, 24 * k), fill=(255, 214, 140), width=k)
    faces['dial_radio'] = np.asarray(im.resize((128, 32), Image.LANCZOS))
    c = 64
    im, pen = draw(64 * 4, (206, 198, 176))
    c = 128
    for i in range(12):
        a = math.radians(i * 30)
        pen.line((c + math.sin(a) * 96, c - math.cos(a) * 96, c + math.sin(a) * 114, c - math.cos(a) * 114), fill=(24, 20, 16), width=9 if i % 3 == 0 else 5)
    for a, l, w in ((math.radians(312), 60, 11), (math.radians(108), 92, 7)):
        pen.line((c, c, c + math.sin(a) * l, c - math.cos(a) * l), fill=(18, 15, 12), width=w)
    faces['dial_clock'] = np.asarray(im.resize((64, 64), Image.LANCZOS))
    for name, picture in faces.items():
        m.material(name, picture, roughnessDefault=.4, metallicDefault=0.0)
        m.material(name + '_on', (picture * np.array([1, .72, .4])).astype(np.uint8) if 'clock' in name else picture, roughnessDefault=.4, metallicDefault=0.0,
                   emissiveMult=.008 if 'clock' in name else .045 if 'radio' not in name else .07)


# --- the body ----------------------------------------------------------------------------------------

# one ring around the car at each place: (x, half width and height of: sill, side, belt, edge of the lid, middle of the lid)
RINGS = [(91.0, (8.0, 17), (10.5, 30), (9.5, 41), (5.5, 45.0), 45.8),
         (76.0, (14.0, 16), (17.0, 32), (15.5, 43.5), (8.5, 47.6), 48.6),
         (54.0, (19.0, 15), (23.0, 33), (21.0, 45.5), (11.5, 49.0), 50.0),
         (42.0, (26.0, 14), (28.0, 34), (26.5, 47.0), (13.5, 50.0), 50.7),
         (33.5, (35.5, 14), (37.4, 35), (35.2, 50.0), (15.0, 50.6), 51.0),
         (-46.0, (35.5, 14), (37.4, 35), (35.2, 50.0), (15.0, 50.6), 51.0),
         (-71.0, (29.5, 14), (31.0, 34), (28.0, 51.0), (15.0, 52.0), 52.4),
         (-87.0, (25.5, 15), (27.0, 31), (24.0, 44.0), (13.0, 46.6), 47.4),
         (-99.0, (19.5, 16), (21.0, 26), (17.5, 33.0), (9.0, 35.6), 36.2)]


def shell(m):
    """The body: angular, closed, every piece shares its edges with the next. The world must not be seen through it"""
    m.group = 'body'
    both = lambda points, *a, toward=(0, 0, 1), **k: [m.add(np.asarray(p, float), *a, toward=q, **k)     # noqa: E731
                                                      for p, q in ((points, V(*toward)), (mirror(points), V(*toward) * V(1, -1, 1)))]
    side = [[(x, y, z) for y, z in (sill, wide, belt)] for x, sill, wide, belt, lid, top in RINGS]
    for i in range(len(RINGS) - 1):
        both(grid(side[i:i + 2]), 'paint', scale=48, toward=(0, 1, 0))
        m.add(grid([[(r[0], -r[1][0], r[1][1]), (r[0], r[1][0], r[1][1])] for r in RINGS[i:i + 2]]), 'trim', toward=(0, 0, -1))
        if i in (4, 5):
            continue                    # the cabin is open to the top
        lid = [[(r[0], -r[3][0], r[3][1]), (r[0], -r[4][0], r[4][1]), (r[0], 0, r[5]), (r[0], r[4][0], r[4][1]), (r[0], r[3][0], r[3][1])] for r in RINGS[i:i + 2]]
        m.add(grid(lid), 'paint', scale=48, toward=(0, 0, 1))
    for r, front in ((RINGS[0], 1), (RINGS[-1], -1)):
        x = r[0]
        half = [r[1], r[2], r[3], r[4]]
        m.add(grid([[(x, -y, z), (x, 0, z), (x, y, z)] for y, z in half] + [[(x, 0, r[5])] * 3]), 'trim' if front > 0 else 'paint', scale=48, toward=(front, 0, 0))
    # grille: one plate, its bars are painted
    g = [[(92.6, -y, z), (93.4, 0, z), (92.6, y, z)] for y, z in ((5.2, 44.6), (9.2, 40.5), (10.2, 30), (7.8, 18))]
    for a, b in zip(g[:-1], g[1:]):         # the bars stand upright, whatever the outline does
        for i in (0, 1):
            q = np.array([a[i], b[i], b[i + 1], a[i + 1]], float)
            u = np.stack([.5 + q[:, 1] / 20.4, (45 - q[:, 2]) / 27], 1)
            for k in ((0, 1, 2), (0, 2, 3)):
                m.tris(q[list(k)], u[list(k)], 'grille')
    edge = [p[0] for p in g] + [p[2] for p in g[::-1]]
    for a, b in zip(edge, edge[1:] + edge[:1]):
        m.add(tube([V(*a) + (.2, 0, 0), V(*b) + (.2, 0, 0)], .75, 4, turn=math.pi / 4), 'chrome')
    m.add(grid([[V(*p) * (0, 1, 1) + (91, 0, 0) for p in edge + edge[:1]], [V(*p) for p in edge + edge[:1]]]), 'chrome', away=(92, 0, 32))
    m.add(tube([(34, 0, 51.4), (54, 0, 50.4), (76, 0, 49.0), (91, 0, 46.2)], .5, 4, turn=math.pi / 4), 'chrome')
    # ornament: a bird of a kind
    m.add(tube([(82, 0, 48.4), (87, 0, 50.0), (92, 0, 51.4)], [.3, .8, .1], 4), 'chrome')
    for s in (1, -1):
        m.add(grid([[(88.4, 0, 50.4), (86.0, 0, 49.8)], [(80.0, s * 3.4, 52.0), (79.0, s * 3.2, 51.9)]]), 'chrome', both=True, toward=(0, 0, 1))
    # louvres in the hood's sides
    for x0, y0, x1, y1 in ((44, 27.7, 54, 23.4), (55.5, 22.9, 70, 19.0)):
        both(grid([[(x0, y0 + .3, 41.5), (x1, y1 + .3, 41.5)], [(x0, y0 + .5, 34.5), (x1, y1 + .5, 34.5)]]), 'louvre', uv=(0, 0, (x1 - x0) / 11, 1), toward=(0, 1, 0))

    # fenders: a plate with an arch cut out, folded over the wheel
    front = [(30, 14), (36, 27), (46, 36), (57, 41.4), (68, 42.6), (80, 39.4), (90, 32), (96, 23), (97, 13)]
    rear = [(-34, 14), (-40, 27), (-50, 36), (-60, 40.6), (-71, 40.8), (-82, 36.6), (-91, 29), (-96, 21), (-97, 13)]
    inner = lambda x: min(np.interp(-x, [-r[0] for r in RINGS], [r[2][0] for r in RINGS]) - 2.5, 35)        # noqa: E731
    for shape, x0, sgn in ((front, AXLE, -1), (rear, -AXLE, 1)):
        arch = [(x0 + sgn * 17.5 * math.cos(t), max(13 + 17.5 * math.sin(t), 13)) for t in np.linspace(0, math.pi, 9)]
        fold = [(x0 + (x - x0) * .94, 13 + (z - 13) * .90) for x, z in shape]
        both(grid([[(x, 42.5, z) for x, z in arch], [(x, 42.5, z) for x, z in fold]]), 'paint', scale=48, toward=(0, 1, 0))
        both(grid([[(x, 42.5, z) for x, z in fold], [(x, 38.5, z) for x, z in shape]]), 'paint', scale=48, toward=(0, 1, .6))
        both(grid([[(x, 38.5, z) for x, z in shape], [(x, inner(x), z) for x, z in shape]]), 'paint', scale=48, toward=(0, 0, 1))
        both(grid([[(x, 42.5, z) for x, z in arch], [(x, inner(x), z) for x, z in arch]]), 'trim', toward=(0, 0, -1))
        both(grid([[(x, inner(x), z) for x, z in arch], [(x, inner(x), z) for x, z in shape]]), 'trim', toward=(0, -1, 0))
        for (x, z), (u, w) in ((shape[0], arch[0]), (shape[-1], arch[-1])):
            both(grid([[(x, 38.5, z), (x, inner(x), z)], [(u, 42.5, w), (u, inner(x), w)]]), 'trim', toward=(0, 0, -1))
    # running boards, up to the body
    for s in (1, -1):
        m.block((-35, s * 33, 11), (31, s * 42, 14.2), 'rubber')
    # bumpers: three straight pieces
    for x, s in ((102, 1), (-104, -1)):
        path = [(x - s * 9, -40, 19), (x, -24, 19), (x, 24, 19), (x - s * 9, 40, 19)]
        for a, b in zip(path[:-1], path[1:]):
            e = unit(V(*b) - V(*a)) * .7
            m.add(tube([V(*a) - e, V(*b) + e], [2.6, 2.6], flat=.45, up=(0, 0, 1)), 'chrome', scale=24, away=(V(*a) + V(*b)) / 2)
        for y in (-13, 13):
            m.block((x - s * 14, y - 1.2, 17.6), (x, y + 1.2, 20.4), 'trim')
            m.block((x - 1, y - 1.4, 14), (x + 1.8 * s, y + 1.4, 25), 'chrome')

    # head lamps on stalks between hood and fender
    for s in (1, -1):
        o = V(72, s * 24.5, 46.6)
        first = V(0, math.cos(math.pi / 8), math.sin(math.pi / 8))
        m.add(turned([(-9, 0), (-7, 2.4), (-2, 5.0), (4.4, 5.6)], o, (1, 0, 0), 8, first=first), 'paint', away=o)
        m.add(turned([(4.4, 5.6), (5.6, 5.9), (5.6, 5.0)], o, (1, 0, 0), 8, first=first), 'chrome', away=o)
        m.block(o + V(-2, -1.4, -12), o + V(1, 1.4, -4), 'paint')
        for on in (0, 1):
            m.add(turned([(5.0, 5.2), (5.9, 3.4), (6.0, 0)], o, (1, 0, 0), 8, first=first), 'lamp' if on else 'lampoff', away=o, group=('lamps', on))
            m.block((-97.6, s * 33 - 2, 24), (-95.4, s * 33 + 2, 29), 'tail' if on else 'trim', group=('lamps', on))
        m.block((-96, s * 33 - 2.6, 23.2), (-92, s * 33 + 2.6, 29.8), 'trim')
        if s == 1:                              # what still burns under water, at the end of the ride
            m.add(turned([(5.1, 5.1), (6.0, 3.3), (6.1, 0)], o, (1, 0, 0), 8, first=first), 'lamp', away=o, group=('drowned', 1))
    m.group = 'body'
    # doors: painted joints would be too fine for this, two dark lines and two handles
    for s in (1, -1):
        y = lambda z: s * (np.interp(z, (14, 35, 50), (35.5, 37.4, 35.2)) + .12)             # noqa: E731
        for x in (30.5, -14.5, -44):
            m.add(grid([[(x - .35, y(z), z), (x + .35, y(z), z)] for z in (49.6, 35, 15)]), 'trim', toward=(0, s, 0))
        m.add(grid([[(33.5, y(46.6), 47), (-46, y(46.6), 47)], [(33.5, y(46.0), 46), (-46, y(46.0), 46)]]), 'chrome', toward=(0, s, 0))
        for x in (-4, -37):
            m.block((x - 3.5, s * 37, 42), (x + 3.5, s * 39, 43.4), 'chrome')

    # --- the roof: outside and inside. (x, half width and height of the edge, height of the middle)
    line = [(14.5, 29.5, 70.8, 74.0), (2, 29.5, 72.6, 76.6), (-22, 29.5, 73.4, 77.6), (-44, 29.5, 71.6, 75.0), (-56, 29.0, 65.6, 69.4), (-68, 28.3, 54.6, 57.0), (-71, 28.0, 51.0, 52.4)]
    out = [[(x, -h, e), (x, -h * .84, e + (c - e) * .55), (x, -14, e + (c - e) * .92), (x, 14, e + (c - e) * .92), (x, h * .84, e + (c - e) * .55), (x, h, e)] for x, h, e, c in line]
    out[-1] = [(-71, -28, 51.0), (-71, -23.5, 51.4), (-71, -14, 52.1), (-71, 14, 52.1), (-71, 23.5, 51.4), (-71, 28, 51.0)]
    inside = [[(x + (1.6 if x < -50 else 0), y * .94, z - (2.0 if x > -50 else 1.2)) for (x, y, z) in row] for row in out]
    for rows, what, way, k in ((out, 'paint', (0, 0, 1), 48), (inside, 'headliner', (0, 0, -1), 30)):
        if what == 'headliner':
            m.group = 'cabin'
        for i in range(len(rows) - 1):
            for j in range(5):
                if i == 4 and j == 2:
                    continue            # the rear window
                m.add(grid([rows[i][j:j + 2], rows[i + 1][j:j + 2]]), what, scale=k, toward=way)
    m.group = 'body'
    # the frame closes the gap between both skins, all around the window
    hole = lambda r: [V(*r[4][2]), V(*r[4][3]), V(*r[5][3]), V(*r[5][2])]                  # noqa: E731
    a, b = hole(out), hole(inside)
    mid = sum(a) / 4
    for i in range(4):
        j = (i + 1) % 4
        q = grid([[a[i], a[j]], [b[i], b[j]]])
        m.add(q, 'trim', toward=mid - q.reshape(-1, 3).mean(0), both=True)
    # quarter panels behind the doors, outside and inside
    for s in (1, -1):
        for off, what, k in ((0, 'paint', 48), (2.2, 'headliner', 30)):
            low = [(-46, 35.2, 50.0), (-58.5, 31.6, 50.5), (-68, 28.9, 50.9), (-71, 28.0, 51.0)]
            high = [(-44, 29.5, 71.6), (-56, 29.0, 65.6), (-68, 28.3, 54.6), (-71, 28.0, 51.0)]
            if off:
                low, high = [(x + (1.6 if x < -50 else 0), y - off, z) for x, y, z in low], [(x + (1.6 if x < -50 else 0), y * .94, z - (2.0 if x > -50 else 1.2)) for x, y, z in high]
                m.group = 'cabin'
            m.add(grid([[(x, s * y, z) for x, y, z in high], [(x, s * y, z) for x, y, z in low]]), what, scale=k, toward=(0, s * (-1 if off else 1), 0))
            m.group = 'body'
    # posts: square, and into the roof and the doors with both ends. The windows are open: panes would only make the picture muddy
    def post(a, b, wide, deep):
        a, b = V(*a), V(*b)
        for s in (1, -1):
            corner = [V(-wide, 0, 0), V(wide, 0, 0), V(wide, -s * deep, 0), V(-wide, -s * deep, 0)]
            p, q = a * V(1, s, 1), b * V(1, s, 1)
            for i in range(4):
                c, d = corner[i], corner[(i + 1) % 4]
                m.add(grid([[p + c, p + d], [q + c, q + d]]), 'paint' if i == 0 else 'trim', scale=24, away=(p + q) / 2 - V(0, s * deep / 2, 0))
    post((30.6, 35.2, 49), (13.4, 29.5, 72.4), 1.5, 2.8)
    post((-14, 35.2, 49), (-15, 29.5, 74.0), 2.4, 2.8)
    post((-45, 35.2, 49), (-43.5, 29.5, 72.6), 2.6, 2.8)
    for s in (1, -1):           # beams over the doors
        beam = [(15.5, 71.2), (2, 72.8), (-22, 73.6), (-45, 71.6)]
        for (x0, z0), (x1, z1) in zip(beam[:-1], beam[1:]):
            c = [(29.7, .6), (29.7, -2.2), (26.2, -2.2), (26.2, .8)]
            for i in range(4):
                (y, d), (w, e) = c[i], c[(i + 1) % 4]
                m.add(grid([[(x0, s * y, z0 + d), (x1, s * y, z1 + d)], [(x0, s * w, z0 + e), (x1, s * w, z1 + e)]]), 'trim', scale=24, away=((x0 + x1) / 2, s * 28, (z0 + z1) / 2 - .8))
        # sill below the windows
        m.add(grid([[(33.5, s * 35.2, 50.0), (-46, s * 35.2, 50.0)], [(33.5, s * 32.6, 50.0), (-46, s * 32.6, 50.0)]]), 'paint', scale=24, toward=(0, 0, 1))


def cabin(m):
    m.group = 'cabin'
    m.joint = 'root'
    for s in (1, -1):
        # doors
        rows = [[(x, s * y, z) for x in (33.4, 10, -14, -60)] for y, z in ((33.0, 14.8), (33.4, 40), (32.8, 47.5), (33.2, 49.6))]
        m.add(grid(rows), 'hide', scale=26, toward=(0, -s, 0))
        m.add(grid([[(33.4, s * 32.4, 49.6), (-59, s * 32.4, 49.6)], [(33.4, s * 33.6, 50.3), (-59, s * 33.6, 50.3)]]), 'walnut', scale=20, toward=(0, 0, 1))
        m.add(tube([(29, s * 32.7, 47.6), (-46, s * 32.7, 47.6)], .28, 5), 'chrome')
        m.add(tube([(29, s * 33.0, 39.0), (-13, s * 33.0, 39.0)], .22, 5), 'chrome')
        m.add([g for g in box((-9, s * 30.0, 37.2), (6, s * 33.4, 39.4))], 'leather', scale=20, away=(-1.5, s * 31.7, 38.3))
        o = V(13, s * 32.8, 35.6)               # window crank
        m.add(turned([(0, 1.3), (.8, 1.1), (1.2, 0)], o, (0, -s, 0), 10), 'chrome', away=o + V(0, s, 0))
        m.add(tube([o + V(0, -s * .9, 0), o + V(-1.6, -s * 1.3, 2.2), o + V(-2.6, -s * 1.3, 3.6)], .32, 5), 'chrome')
        m.add(turned([(0, .55), (1.4, .65), (1.8, .3), (1.9, 0)], o + V(-2.6, -s * 1.1, 3.6), (0, -s, 0), 8), 'ivory', away=o + V(-2.6, 0, 3.6))
        o = V(4, s * 32.8, 43.6)                # handle
        m.add(tube([o, o + V(0, -s * 1.4, 0), o + V(-4, -s * 1.7, -.4)], .42, 6), 'chrome')
    # behind the seat in the back: the wall to the boot and the shelf below the window
    m.add(grid([[(-59.6, y, 50.6), (-59.6, y, 15)] for y in (-34, 0, 34)]), 'hide', scale=24, toward=(1, 0, 0))
    m.add(grid([[(-59.6, -32, 50.6), (-59.6, 32, 50.6)], [(-71, -28.5, 50.9), (-71, 28.5, 50.9)]]), 'carpet', scale=20, toward=(0, 0, 1))
    # floor
    m.add(grid([[(33.3, y, 26), (26, y, 16), (-8, y, 15), (-60, y, 15)] for y in (-35, -6, 6, 35)]), 'carpet', scale=20, toward=(0, 0, 1))
    m.add(grid([[(33.4, -36, 50), (33.4, 36, 50)], [(33.2, -36, 26), (33.2, 36, 26)]]), 'carpet', scale=20, toward=(-1, 0, 0))
    m.add(tube([(33, 0, 17), (10, 0, 16), (-14, 0, 15)], [5.5, 5, 4.5], 8, flat=.6, up=(0, 0, 1)), 'carpet', scale=20)
    for y, w in ((24, 1.6), (18, 1.6), (11.5, 1.1)):
        m.add(box((26.6, y - w, 20), (27.6, y + w, 24 if w > 1.2 else 26.5)), 'rubber', away=(28.5, y, 22))
        m.add(tube([(27.4, y, 22), (32, y, 27)], .35, 5), 'chrome')

    # seats: one bench in front, one behind
    for x, back in ((0, False), (-34, True)):
        seat = [[(x + 7, y, 24), (x + 7.6, y, 29), (x + 6, y, 32.4), (x + 1, y, 33.6), (x - 8, y, 32.8), (x - 13, y, 32)] for y in np.linspace(-32.2, 32.2, 3)]
        m.add(np.swapaxes(grid(seat), 0, 1), 'leather', repeat=(5, 1.1), toward=(0, 0, 1))
        m.add(grid([[(x + 7, -31, 24), (x + 7, 31, 24)], [(x + 6, -31, 15), (x + 6, 31, 15)]]), 'hide', scale=26, toward=(1, 0, 0))
        rest = [[(x - 11, y, 31), (x - 13, y, 40), (x - 15.6, y, 50), (x - 17.4, y, 54.4), (x - 19.6, y, 55.6), (x - 22, y, 54), (x - 22.5, y, 40), (x - 22.5, y, 15)] for y in np.linspace(-32.2, 32.2, 3)]
        m.add(np.swapaxes(grid(rest), 0, 1), 'leather', repeat=(5, 2.4), away=(x - 17.5, 0, 38))
        m.add(tube([(x - 22.6, -28, 51), (x - 22.6, 28, 51)], .5, 6), 'chrome')

    # on the seat beside the driver: hat, newspaper, the case with the typewriter
    c = V(-4, -9, 33.5)
    m.add(grid([[c + V(7.5, 5.6, .5), c + V(6.6, -5.8, .7)], [c + V(-1, 5.0, .9), c + V(-1.8, -6.4, 1.0)], [c + V(-8.5, 4.4, .5), c + V(-9.6, -7, .3)]]), 'gazette',
          uv=(0, 0, 1, 1), toward=(0, 0, 1))
    case = V(-3, -23, 34)
    m.add(box(case + V(-9, -7, 0), case + V(8, 7, 7.5)), 'hide', scale=22, away=case + V(0, 0, 3.7))
    for y in (-4.4, 4.4):
        m.add(box(case + V(7.9, y - .8, 3), case + V(8.5, y + .8, 5.2)), 'chrome', away=case + V(7, y, 4))
    m.add(tube([case + V(8, -2.4, 3.6), case + V(10, -1.8, 3.4), case + V(10, 1.8, 3.4), case + V(8, 2.4, 3.6)], .5, 6), 'leather')
    hat = case + V(-1, 0, 7.5)
    m.add(turned([(.35, 7.4), (.1, 6.6), (.4, 4.4), (2.6, 4.1), (4.4, 3.6), (4.8, 2.6), (4.2, 0)], hat, (0, 0, 1), 16), 'tweed', scale=9, away=hat + V(0, 0, 1), both=True)
    m.add(kit.turned([(.45, 4.7), (1.7, 4.55)], hat, (0, 0, 1), 12), 'trim', away=hat)

    windshield(m)
    dashboard(m)
    steering(m)


def windshield(m):
    base = lambda y: V(33.6 - 3.4 * (abs(y) / 32) ** 1.6, y, 50.4 - .5 * (abs(y) / 32) ** 2)          # noqa: E731
    top = lambda y: V(16.6 - 3.0 * (abs(y) / 28) ** 1.6, y * .88, 73.6 - .5 * (abs(y) / 28) ** 2)      # noqa: E731
    ys = np.array([-32, -20, 0, 20, 32.0])
    m.add(tube([base(y) for y in ys], .8, 6), 'trim')
    m.add(tube([top(y) for y in ys], .9, 6), 'trim')
    m.add(tube([base(y) + V(.6, 0, .4) for y in ys], .45, 5), 'chrome')
    m.add(tube([base(0), base(0) * .5 + top(0) * .5, top(0)], .62, 6), 'chrome')
    # between glass and dashboard
    m.add(grid([[base(y) for y in ys], [V(24.4 - 1.6 * (abs(y) / 32) ** 2, y, 50.4) for y in ys]]), 'trim', scale=20, toward=(0, 0, 1))
    # wipers: they turn on the frame below the glass
    for name, y in (('wiper_l', 19.0), ('wiper_r', -9.0)):
        o = base(y) + V(1.2, 0, .6)
        t = top(y) + V(1.2, 0, 0)
        d, side = unit(t - o), unit(V(0, 1, 0))
        out = unit(np.cross(d, side))
        out = out if out[0] > 0 else -out
        m.add(turned([(-.6, .9), (.5, .8), (.8, 0)], o, out, 8), 'chrome', joint=name)
        # lying to the right, the left one in front of the driver
        lie = unit(-side * .985 + d * .17)
        m.add(tube([o + out * .5, o + lie * 6 + out * .55, o + lie * 13 + out * .25], [.34, .26, .2], 5), 'chrome', joint=name)
        m.add(tube([o + lie * 4.5 + out * .1, o + lie * 20 + out * .1], .3, 4), 'rubber', joint=name)
        WIPER[name] = (o, out)
    # rain on the glass: four pictures of drops that the script changes
    m.joint = 'root'
    for k in range(1, 5):
        r = rng(200 + k)
        for _ in range(150):
            y, h = r.uniform(-29, 29), r.uniform(.03, .97)
            if abs(y) < 1.2:
                continue
            p = base(y) * (1 - h) + top(y) * h + V(.35, 0, 0)
            up, s = unit(top(y) - base(y)), V(0, 1, 0)
            n = unit(np.cross(s, up))
            n = n if n[0] > 0 else -n
            size = .10 + .16 * r.random() ** 3
            long = 1 + 1.6 * r.random() ** 4
            a = np.linspace(0, 2 * math.pi, 7)
            rim_ = np.array([p + s * math.cos(t) * size + up * math.sin(t) * size * long for t in a])
            m.add(np.array([np.broadcast_to(p + n * size * .45, rim_.shape), rim_]), 'drop', both=True, toward=n, group=('drops', k))
    m.group = 'cabin'
    # mirror with something for luck
    m.add(tube([top(0) + V(-.6, 0, 0), MIRROR + V(1.5, 0, 1.6), MIRROR + V(.6, 0, 0)], .4, 6), 'chrome')
    aim = unit(EYE + V(0, 0, 0) - MIRROR)
    look = unit(aim + unit(V(-59, 0, 64.5) - MIRROR))   # halfway between the driver and the rear window
    s, u = unit(np.cross(V(0, 0, 1), look)), None
    u = np.cross(look, s)
    shape = np.array([(5.2, .9), (4.2, 1.75), (-4.2, 1.75), (-5.2, .9), (-5.2, -.9), (-4.2, -1.75), (4.2, -1.75), (5.2, -.9), (5.2, .9)])
    edge = lambda k, d: np.array([MIRROR + look * d + s * p[0] * k + u * p[1] * k for p in shape])        # noqa: E731
    m.add(np.array([np.broadcast_to(MIRROR + look * .5, (9, 3)), edge(.93, .5)]), 'mirror', toward=look, group=('mirror', 0))
    m.add(np.array([edge(.93, .5), edge(1.03, .62), edge(1.06, 0), edge(.7, -1.1), edge(0, -1.2)]), 'chrome', away=MIRROR)
    # a rabbit's foot on a chain
    h = CHARM
    m.add(tube([h, h - V(0, 0, 3.2)], .1, 4), 'chrome', joint='charm')
    f = h - V(0, 0, 3.0)
    m.add(turned([(0, .55), (.5, .62), (.8, .5)], f, (0, 0, -1), 8), 'chrome', joint='charm')
    m.add(tube([f - V(0, 0, .6), f - V(.05, 0, 1.6), f - V(.1, 0, 2.6), f - V(-.4, 0, 3.4), f - V(-.7, 0, 3.7)], [.5, .62, .6, .5, .15], 7), 'ivory', joint='charm')
    # sun visors
    for s in (1, -1):
        p = [[V(12.6, s * y, 72.2), V(6.0, s * y, 73.9)] for y in (7, 25)]
        for k, d in ((0, V(0, 0, -1)), (.55, V(0, 0, 1))):
            m.add(grid(p) + V(0, 0, k), 'headliner', scale=20, toward=d)
    m.add(turned([(0, 2.2), (.6, 2.0), (1.2, 1.3), (1.4, 0)], V(-14, 0, 75.3), (0, 0, -1), 12), 'lampoff', away=(-14, 0, 77))


WIPER, CHARM = {}, MIRROR + V(.5, 0, -1.5)


def dashboard(m):
    m.joint = 'root'
    face_x = lambda y, z: 22.8 - 1.6 * (abs(y) / 32) ** 2 + (46 - z) * .08            # noqa: E731
    ys = np.array([-32.6, -21, -8, 8, 21, 32.6])
    prof = [(24.4, 50.4), (21.8, 50.3), (20.6, 49.2), (20.9, 48.0)]
    m.add(grid([[(x - 1.6 * (abs(y) / 32) ** 2, y, z) for y in ys] for x, z in prof]), 'trim', scale=20, toward=(-1, 0, 1))
    m.add(tube([(20.5 - 1.6 * (abs(y) / 32) ** 2, y, 47.9) for y in ys], .3, 5), 'chrome')
    m.add(grid([[(face_x(y, z), y, z) for y in ys] for z in (47.9, 45, 41, 37.4)]), 'walnut', scale=26, toward=(-1, 0, 0))
    m.add(tube([(face_x(y, 37.2) - .1, y, 37.2) for y in ys], .32, 5), 'chrome')
    m.add(grid([[(face_x(y, 37.2), y, 37.2) for y in ys], [(28, y, 35.4) for y in ys], [(33.4, y, 35) for y in ys]]), 'trim', scale=20, toward=(0, 0, -1))
    back = V(-1, 0, .06)

    def dial(name, y, z, r, needle=None, rest=0.0):
        c = V(face_x(y, z) - .55, y, z)
        for on in (0, 1):
            turn = math.pi / 8          # eight corners, one side lies flat
            d = disc(c, back, r, 8, first=V(0, math.cos(turn), 0) + math.sin(turn) * np.cross(unit(back), V(0, 1, 0)))
            a = np.linspace(0, 2 * math.pi, 9) + turn
            uv = np.stack([np.stack([np.full(9, .5), np.full(9, .5)], 1), np.stack([.5 - .5 * np.cos(a) * 1, .5 - .5 * np.sin(a) * (-1 if np.cross(unit(back), V(0, 1, 0))[2] < 0 else 1)], 1)])
            P = np.concatenate([np.stack([d[0, :-1], d[1, :-1], d[1, 1:]], 1)])
            T = np.concatenate([np.stack([uv[0, :-1], uv[1, :-1], uv[1, 1:]], 1)])
            if np.cross(P[0, 1] - P[0, 0], P[0, 2] - P[0, 0]) @ back < 0:
                P, T = P[:, ::-1], T[:, ::-1]
            m.tris(P, T, name + ('_on' if on else ''), group=('gauges', on))
        m.add(ring(c - V(.1, 0, 0), back, r + .15, .38, first=(0, 1, 0)), 'chrome')
        m.add(turned([(0, .5), (.35, .45), (.5, 0)], c, back, 8), 'chrome')
        if needle:
            NEEDLES[needle] = (c + V(-.3, 0, 0), rest)
            p = c + V(-.3, 0, 0)
            tip = V(0, math.cos(rest), math.sin(rest))
            across = V(0, -math.sin(rest), math.cos(rest))
            m.add(grid([[p - tip * r * .2 - across * .16, p - tip * r * .2 + across * .16], [p + tip * r * .82 - across * .05, p + tip * r * .82 + across * .05]]), 'needle',
                  toward=back, joint=needle)
        return c
    dial('dial_speed', 17.5, 43.4, 4.1, 'needle_speed', math.radians(-20))
    dial('dial_fuel', 25.6, 43.2, 2.1, 'needle_fuel', math.radians(38))
    dial('dial_temp', 10.2, 45.0, 1.7, 'needle_temp', math.radians(24))
    c = V(face_x(-20, 43.6) - .5, -20, 43.6)            # clock in the lid of the glove box
    dial('dial_clock', -13.2, 43.4, 2.3)
    m.add(tube([(face_x(-18, z) - .15, y, z) for y, z in ((-17.5, 47), (-30, 47), (-30.4, 40), (-17.1, 40), (-17.5, 47))], .2, 4), 'chrome')
    m.add(turned([(0, .8), (.8, .9), (1.3, .5), (1.4, 0)], c + V(0, -1, -.6), back, 8), 'chrome', away=c + V(1, -1, 0))

    # radio: a grille of bars, the scale and two knobs
    x = face_x(0, 44) - .4
    m.add(box((x, -7.4, 38.4), (x + 1.4, 7.4, 47.3)), 'trim', away=(x + .8, 0, 43))
    for y in np.linspace(-6.4, 6.4, 7):
        m.add(tube([(x - .1, y, 44.6), (x - .3, y, 45.9), (x - .1, y, 47.0)], .22, 4), 'chrome')
    for on in (0, 1):
        g = grid([[(x - .08, 4.6, 43.9), (x - .08, -4.6, 43.9)], [(x - .08, 4.6, 41.5), (x - .08, -4.6, 41.5)]])
        m.add(g, 'dial_radio' + ('_on' if on else ''), uv=(0, 0, 1, 1), toward=(-1, 0, 0), group=('radio', on))
    m.add(tube([(x - .1, y, z) for y, z in ((4.8, 44.1), (-4.8, 44.1), (-4.8, 41.3), (4.8, 41.3), (4.8, 44.1))], .24, 5), 'chrome')
    m.add(grid([[(x - .3, .12, 43.9), (x - .3, -.12, 43.9)], [(x - .3, .12, 41.5), (x - .3, -.12, 41.5)]]) + V(0, 1.4, 0), 'mark', toward=(-1, 0, 0), joint='radio_needle')
    for y in (6.1, -6.1):
        o = V(x, y, 42.7)
        m.add(turned([(0, 1.15), (.9, 1.05), (1.2, .7), (1.25, 0)], o, (-1, 0, 0), 12), 'ivory', away=o + V(1, 0, 0), joint='radio_knob' if y < 0 else 'root')
    for i, y in enumerate((-3.6, -1.2, 1.2, 3.6)):
        o = V(x, y, 39.7)
        m.add(box(o + V(-.7, -.9, -.6), o + V(0, .9, .6)), 'ivory', away=o)
    # key plate, choke and throttle
    m.add(turned([(-.3, 1.5), (.35, 1.4), (.5, .5), (.2, .3), (.2, 0)], KEY, back, 14), 'chrome', away=KEY + V(2, 0, 0))
    for y in (27.5, 30.2):
        o = V(face_x(y, 39.2), y, 39.2)
        m.add(turned([(0, .3), (1.2, .3), (1.3, .9), (1.9, .8), (2.1, 0)], o, back, 8), 'ivory', away=o + V(-1, 0, 0))
    key(m, 'key')


def key(m, joint, grow=1.0):
    """in the lock, its head across"""
    o = KEY + V(-.3, 0, 0)
    k = grow
    m.add(box(o + V(-1.5, -.14 * k, -.3 * k), o + V(.2, .14 * k, .3 * k)), 'chrome', away=o + V(-.6, 0, 0), joint=joint)
    m.add(turned([(-.16 * k, 0), (-.16 * k, .95 * k), (.16 * k, .95 * k), (.16 * k, 0)], o + V(-2.3, 0, 0), (0, 1, 0), 12), 'chrome', away=o + V(-2.3, 0, 0), joint=joint)
    m.add(ring(o + V(-2.9, 0, -.7), (0, .3, .1), .6 * k, .08 * k, 12, 4), 'chrome', joint=joint)
    m.add(box(o + V(-3.3, -.25 * k, -3.1), o + V(-2.5, .1 * k, -1.2)), 'hide', scale=6, away=o + V(-2.9, 0, -2.2), joint=joint)


def steering(m):
    m.joint = 'steer'
    m.add(ring(WHEEL, N, WHEEL_R, .62, first=LEFT), 'ivory', scale=10)
    # grips for the fingers
    hub = WHEEL - N * 1.4
    m.add(turned([(-1.4, 2.4), (.2, 2.3), (1.1, 1.7), (1.5, .9), (1.6, 0)], hub, N, 16), 'ivory', away=hub - N * 2)
    m.add(turned([(1.35, 1.1), (1.75, .9), (1.8, 0)], hub, N, 12), 'chrome', away=hub)
    for a in (0, 180, 270):
        a = math.radians(a)
        t = LEFT * -math.sin(a) + UP * math.cos(a)
        rows = [(hub + (rim(a, 1.6) - WHEEL), .8), (rim(a, WHEEL_R * .55) - N * .8, .6), (rim(a, WHEEL_R - .2), .5)]
        m.add(grid([[c - t * w, c + N * .22, c + t * w] for c, w in rows]), 'chrome', both=True, toward=N)
    m.joint = 'root'
    m.add(tube([hub - N * .8, hub - N * 9, hub - N * 22], [1.5, 1.35, 1.35], 10), 'trim', scale=14)
    m.add(turned([(-10.6, 1.9), (-9, 2.0), (-8.6, 1.4)], hub, N, 12), 'chrome', away=hub - N * 9.6)
    lever(m, 'lever')


def lever(m, joint, grow=1.0):
    p = [LEVER, LEVER * .6 + KNOB * .4 + V(-.3, 0, .2), LEVER * .25 + KNOB * .75, KNOB]
    m.add(tube(p, [.42 * grow, .36 * grow, .32 * grow, .3 * grow], 6), 'chrome', joint=joint)
    d = unit(KNOB - LEVER)
    m.add(turned([(-.9, .4 * grow), (-.5, .95 * grow), (.3, 1.15 * grow), (1.0, .9 * grow), (1.3, 0)], KNOB, d, 10), 'ivory', away=KNOB, joint=joint)


NEEDLES = {}


def wheels(m):
    m.group = 'wheels'
    for name, x, s in WHEELS:
        o = V(x, s * WHEEL_SIDE, TYRE)
        a = V(0, s, 0)
        m.add(turned([(-3.4, 8.5), (-3.6, 12.6), (-2.4, 14), (2.4, 14), (3.6, 12.6), (3.4, 8.5)], o, a, 18), 'rubber', scale=12, away=o, joint=name)
        m.add(turned([(3.2, 8.7), (2.4, 7.6), (2.2, 4.4), (3.6, 4.0), (4.4, 2.6), (4.6, 0)], o, a, 18), 'chrome', scale=12, away=o - a * 3, joint=name)
        m.add(turned([(-3.2, 8.7), (-2.8, 0)], o, a, 18), 'trim', away=o + a * 3, joint=name)
        m.add(turned([(2.0, 9.2), (2.0, 0)], o, a, 18), 'trim', toward=a, joint=name)


WHEELS = [('wheel_fl', AXLE, 1), ('wheel_fr', AXLE, -1), ('wheel_rl', -AXLE, 1), ('wheel_rr', -AXLE, -1)]


# --- the driver --------------------------------------------------------------------------------------

SHOULDER = {1: V(-12.5, 27, 51), -1: V(-12.5, 8, 51)}
GRIP = {1: math.radians(24), -1: math.radians(156)}         # where the hands hold the wheel
UPPER, FORE = 15.4, 14.2
WRIST = 4.3


def grip_frame(s, angle=None):
    """the hand on the wheel: X from the wrist to the knuckles, Y along the rim"""
    a = GRIP[s] if angle is None else angle
    out = math.cos(a) * LEFT + math.sin(a) * UP
    along = -math.sin(a) * LEFT + math.cos(a) * UP
    x = unit(-N * .8 - out * .42 + along * (.22 if s > 0 else -.22) * -1 + UP * .25)
    y = unit(along - x * np.dot(along, x))
    return np.stack([x, y, np.cross(x, y)], 1), rim(a)


def driver(m, r):
    m.group = ('driver', 1)         # not shown: part("car", "driver", 1) in the script brings the body back
    for s, side in ((1, 'l'), (-1, 'r')):
        F, o = grip_frame(s)
        at = lambda *p: o + F @ V(*p)            # noqa: E731
        out = math.cos(GRIP[s]) * LEFT + math.sin(GRIP[s]) * UP
        k = 1 if (F[:, 2] @ out) > 0 else -1        # local Z away from the middle of the wheel
        j = 'hand_' + side
        # back of the hand and wrist
        sections = [(-WRIST - .8, .15, 1.25, 1.0), (-WRIST + .9, .3, 1.45, .95), (-2.0, .75, 1.95, .95), (-.55, 1.05, 2.05, .8), (.1, 1.0, 1.95, .62)]
        rows = []
        for x, z, w, h in sections:
            rows.append([at(x, w * math.cos(t), k * z + h * math.sin(t)) for t in np.linspace(0, 2 * math.pi, 11)])
        m.add(np.array(rows), 'glove', scale=9, away=at(-2, 0, k * .6), joint=j)
        m.add(disc(at(.1, 0, k * 1.0), F[:, 0], .62, 10, first=F[:, 1], wide=3.1), 'glove', scale=9, toward=F[:, 0], joint=j)
        # seam and button of the driving glove
        m.add(ring(at(-WRIST + .2, 0, k * .25), F[:, 0], 1.32, .16, 14, 4), 'hide', joint=j)
        # fingers around the rim
        for i, y in enumerate((1.5, .52, -.46, -1.4)):
            reach = (1.0, 1.08, 1.04, .9)[i]
            path = [at(-.5, y, k * 1.45)]
            for t in np.linspace(75, -120, 7):
                t = math.radians(t)
                path.append(at(1.18 * reach * math.cos(t) + .05, y * (1 + .06 * math.cos(t)), k * 1.22 * math.sin(t)))
            m.add(tube(path, [.5, .53, .52, .5, .5, .46, .44, .3], 7), 'glove', scale=6, joint=j)
        # thumb lies along the rim, on the inside
        d = 1 if s > 0 else -1
        m.add(tube([at(-2.3, d * 1.2, -k * .05), at(-1.5, d * 2.1, -k * .75), at(-.9, d * 2.9, -k * .95), at(-.35, d * 3.6, -k * .9)], [.62, .6, .55, .3], 7), 'glove', scale=6, joint=j)
        # sleeve
        e, w = r.head('fore_' + side), r.head('hand_' + side)
        q = w - unit(w - e) * .2
        m.add(tube([e, e * .75 + q * .25, e * .3 + q * .7, q - unit(w - e) * 1.2, q], [2.9, 2.75, 2.35, 2.15, 2.2], 10), 'tweed', scale=9, joint='fore_' + side)
        m.add(tube([q - unit(w - e) * .3, q + unit(w - e) * 1.1], [1.75, 1.6], 10), 'headliner', scale=9, joint='fore_' + side)
        sh = r.head('arm_' + side)
        m.add(tube([sh, sh * .6 + e * .4, e * .85 + sh * .15, e, e + unit(w - e) * .6], [3.9, 3.5, 3.0, 2.95, 2.7], 10), 'tweed', scale=9, joint='arm_' + side)
    # lap and legs: what one sees looking down
    for y, foot in ((23.6, (27, 24, 20)), (11.8, (26, 11.6, 21))):
        m.add(tube([(-13, y - (y - 17.5) * .4, 35.4), (-3, y, 36.8), (6.6, y + (.8 if y > 17 else -.4), 37.6), (9.6, y + (.8 if y > 17 else -.4), 35.4)], [5.0, 4.5, 3.7, 3.4], 10), 'trousers', scale=12, joint='root')
        m.add(tube([(8.4, y + (.6 if y > 17 else -.3), 37.4), (13, foot[1], 30), (22, foot[1], foot[2] - .5)], [3.4, 3.0, 2.3], 10), 'trousers', scale=12, joint='root')
        m.add(tube([(20.5, foot[1], foot[2] - 1.6), (24, foot[1], foot[2] - 1.0), (27.4, foot[1], foot[2] + 1.8)], [1.9, 1.9, 1.2], 8), 'hide', joint='root')
    m.add(tube([(-13, 17.5, 34), (-13.5, 17.5, 40), (-14, 17.5, 47), (-14.6, 17.5, 52)], [6.6, 6.8, 7.6, 5.0], 12, flat=1.35, up=(1, 0, 0)), 'tweed', scale=9, joint='root')


# --- movement ----------------------------------------------------------------------------------------

def rigging():
    r = rg.Rig()
    r.add('root', None, V(0, 0, 0), basis=np.eye(3))
    r.add('steer', 'root', WHEEL, basis=np.eye(3))
    for s, side in ((1, 'l'), (-1, 'r')):
        F, o = grip_frame(s)
        wrist = o - F[:, 0] * WRIST
        a = SHOULDER[s]
        d = np.linalg.norm(wrist - a)
        c = min((UPPER ** 2 + d * d - FORE ** 2) / (2 * UPPER * d), 1)
        v = unit(wrist - a)
        pole = POLE[s]
        side_ = unit(pole - v * np.dot(v, pole))
        elbow = a + v * UPPER * c + side_ * UPPER * math.sqrt(max(1 - c * c, 0))
        r.add('arm_' + side, 'root', a, elbow)
        r.add('fore_' + side, 'arm_' + side, elbow, wrist)
        r.add('hand_' + side, 'fore_' + side, wrist, basis=F)
    r.add('key', 'root', KEY, basis=np.eye(3))
    r.add('lever', 'root', LEVER, basis=np.eye(3))
    r.add('charm', 'root', CHARM, basis=np.stack([V(0, 0, -1), V(0, 1, 0), V(1, 0, 0)], 1))
    r.add('radio_needle', 'root', RADIO, basis=np.eye(3))
    r.add('radio_knob', 'root', RADIO + V(0, -6.1, -.7), basis=np.eye(3))
    for n, x, s in WHEELS:
        r.add(n, 'root', V(x, s * WHEEL_SIDE, TYRE), basis=np.eye(3))
    for n in ('wiper_l', 'wiper_r'):
        r.add(n, 'root', WIPER[n][0], basis=np.eye(3))
    for n, (c, _) in NEEDLES.items():
        r.add(n, 'root', c, basis=np.eye(3))
    return r


POLE = {1: V(-.1, .75, -1), -1: V(-.15, -.55, -1)}


def smooth(t):
    t = min(max(t, 0), 1)
    return t * t * (3 - 2 * t)


class Driver:
    def __init__(self, r):
        self.r = r
        self.bind = {side: r.bind[r.index('hand_' + side)][:3, :3] for side in 'lr'}

    def pose(self, steer=0.0, right=None, left=None, key=0.0, lever=(0, 0), knob=0.0, needle=0.0, spin=0.0, bounce=0.0, wipe=None):
        """right, left: (how far away from the wheel 0..1, wrist, rotation of the hand)"""
        p = rg.Pose(self.r)
        S = rg.axis_angle(N, steer)
        p.rotate('steer', S)
        for s, side, off in ((1, 'l', left), (-1, 'r', right)):
            F, o = grip_frame(s)
            wrist, turn = WHEEL + S @ (o - F[:, 0] * WRIST - WHEEL), S
            if off:
                k, to, R = off
                wrist = wrist * (1 - k) + np.asarray(to, float) * k - N * -2.2 * math.sin(math.pi * k)
                turn = rg.slerp(S, R, k)
            p.ik('arm_' + side, 'fore_' + side, 'hand_' + side, wrist + V(0, 0, bounce), POLE[s], POLE[s], turn)
        p.rotate('key', rg.axis_angle(V(-1, 0, 0), key))
        ax = unit(np.cross(KNOB - LEVER, V(0, 0, 1)))
        p.rotate('lever', rg.axis_angle(ax, lever[0]) @ rg.axis_angle(V(0, 0, 1), lever[1]))
        p.rotate('radio_knob', rg.axis_angle(V(-1, 0, 0), knob)).move('radio_needle', V(0, needle, 0))
        for n, _, s in WHEELS:
            p.rotate(n, rg.axis_angle(V(0, 1, 0), spin))
        if wipe is not None:        # there and back in the first 1.4 of 2 seconds
            k = .5 - .5 * math.cos(math.pi * min((wipe % 2) / .7, 2))
            for n in ('wiper_l', 'wiper_r'):
                p.rotate(n, rg.axis_angle(WIPER[n][1], SWEEP * k))
        p.rotate('needle_fuel', rg.axis_angle(V(1, 0, 0), math.radians(100) * FULL))
        return p


def toward(grab, fingers, thumb):
    """a wrist and a rotation so that the fist closes around `grab`"""
    x = unit(fingers)
    y = unit(np.asarray(thumb, float) - x * np.dot(thumb, x))
    F = np.stack([x, y, np.cross(x, y)], 1)
    F0, _ = grip_frame(-1)
    return np.asarray(grab, float) - x * WRIST, F @ F0.T


def animate(r):
    d = Driver(r)
    at_key = toward(KEY + V(-2.9, -.1, -.2), V(.95, .18, -.1), V(0, .15, 1))
    at_knob = toward(KNOB + V(-.2, 0, .2), V(.75, .45, -.1), V(.1, .2, 1))
    at_radio = toward(RADIO + V(-1.6, -6.1, -.7), V(.9, -.35, -.05), V(0, .1, 1))
    C = lambda *k: rg.Curve(list(k))              # noqa: E731
    clips = []

    def clip(name, seconds, fn, **kw):
        clips.append(rg.sample(r, name, seconds, fn, 30, **kw))
    clip('parked', 2, lambda t: d.pose(bounce=.05 * math.sin(math.pi * t)), loop=True)
    off = lambda k, to: (smooth(k), *to)          # noqa: E731

    def key_fail(t):            # hand to the key, two turns, the starter only coughs
        k = min(t / .55, (3.1 - t) / .5, 1)
        a = np.interp(t, (.65, .8, 1.45, 1.6, 1.8, 1.95, 2.45, 2.55), (0, 1, 1, .35, .35, 1, 1, .3))
        shake = .05 * math.sin(t * 70) if .8 < t < 1.45 or 1.95 < t < 2.45 else 0
        to = (at_key[0], rg.axis_angle(V(-1, 0, 0), a * .75) @ at_key[1])
        return d.pose(right=off(k, to), key=a * 1.1 + shake)
    clip('key_fail', 3.1, key_fail)

    def key_start(t):
        k = min(t / .5, (3.0 - t) / .6, 1)
        a = np.interp(t, (.6, .75, 1.9, 2.1), (.3, 1, 1, .55))
        to = (at_key[0], rg.axis_angle(V(-1, 0, 0), a * .75) @ at_key[1])
        return d.pose(right=off(k, to), key=a * 1.1 + (.05 * math.sin(t * 80) if .75 < t < 1.9 else 0))
    clip('key_start', 3.0, key_start)

    def shift(t):               # out of neutral, towards the driver and down into first
        k = min(t / .5, (2.4 - t) / .55, 1)
        b = smooth((t - .65) / .3)
        a = smooth((t - 1.0) / .4)
        L = rg.axis_angle(unit(np.cross(KNOB - LEVER, V(0, 0, 1))), -a * .33) @ rg.axis_angle(V(0, 0, 1), -b * .16)
        to = (LEVER + L @ (at_knob[0] - LEVER), L @ at_knob[1])
        return d.pose(right=off(k, to), lever=(-a * .33, -b * .16), key=.6)
    clip('shift', 2.4, shift)

    def radio(t):
        k = min(t / .55, (2.3 - t) / .55, 1)
        a = np.interp(t, (.7, 1.0, 1.2, 1.6), (0, .8, .7, 1.6))
        to = (at_radio[0], rg.axis_angle(V(-1, 0, 0), a * .5) @ at_radio[1])
        return d.pose(right=off(k, to), knob=a, needle=-a * 1.6, key=.6, lever=(-.33, -.16), spin=t * math.pi * 2, wipe=t)
    clip('radio', 2.3, radio)

    g = dict(key=.6, lever=(-.33, -.16), needle=-2.5, knob=1.6)
    for name, a in (('drive_right', -.85), ('drive', 0), ('drive_left', .85)):
        clip(name, 2, lambda t, a=a: d.pose(steer=a + .018 * math.sin(math.pi * t) + .01 * math.sin(3 * math.pi * t), spin=t * math.pi * 2,
                                            bounce=.09 * math.sin(math.pi * 3 * t), wipe=t, **g), loop=True)
    for c in clips[-3:]:
        c.events = [(0.02, 1100, 'ride/wipe.wav')]
    clips[-2].extra = {'blend': {'clips': ['drive_right', 'drive', 'drive_left'], 'start': -30, 'end': 30, 'param': 0}}

    def jolt(t):                # the thump: both hands clamp the wheel, the car twitches
        a = math.exp(-t * 2.6) * math.sin(t * 13) * .55
        return d.pose(steer=a, spin=t * math.pi * 2, bounce=.7 * math.exp(-t * 5) * math.sin(t * 24), wipe=t, **g)
    clip('jolt', 2, jolt)

    def struck(t):              # the wheel is torn round
        a = 1.6 * smooth(t / .35) - .4 * smooth((t - .5) / .5) + .1 * math.sin(t * 31) * math.exp(-t)
        return d.pose(steer=a * .75, spin=t * 9, bounce=.8 * math.exp(-t * 3) * math.sin(t * 29), **g)
    clip('struck', 1.6, struck)

    return clips


SWEEP = 1.95
FULL = .97                      # the tank: he has just been at the pumps


def moved(m, origin):
    """the game looks for things to use around their origin"""
    for parts in m.parts.values():
        parts[:] = [(p - origin, *rest) for p, *rest in parts]


def cut_door(m):
    """The driver's door is a choice of its own (door 0: closed, 1: gone), and a model that can be kicked out. Its triangles are cut out of the body"""
    lo, hi = V(-14.2, 27, 15.5), V(30.2, 60, 50.6)
    planes = [(V(1, 0, 0), lo[0]), (V(-1, 0, 0), -hi[0]), (V(0, 0, 1), lo[2]), (V(0, 0, -1), -hi[2]), (V(0, 1, 0), lo[1])]

    def split(poly, n, d):
        """the corners (x, y, z, u, v) on the side of the plane, and those behind it"""
        a, b = [], []
        for p, q in zip(poly, poly[1:] + poly[:1]):
            s, t = p[:3] @ n - d, q[:3] @ n - d
            (a if s >= 0 else b).append(p)
            if s * t < 0:
                c = p + (q - p) * (s / (s - t))
                a.append(c)
                b.append(c)
        return a, b
    door = []
    for g in (('body', 0), ('cabin', 0)):
        rest = []
        for pos, uv, tex, joint in m.parts[g]:
            if joint != 'root' or m.materials[tex] in ('rubber', 'carpet', 'leather') and g[0] == 'body':
                rest.append((pos, uv, tex, joint))
                continue
            kept, cut = [], []
            for p, u in zip(pos, uv):
                poly = [np.concatenate([a, b]) for a, b in zip(p, u)]
                for n, d in planes:
                    if len(poly) < 3:
                        break
                    poly, out = split(poly, n, d)
                    kept += [(out[0], out[i], out[i + 1]) for i in range(1, len(out) - 1)]
                cut += [(poly[0], poly[i], poly[i + 1]) for i in range(1, len(poly) - 1)]
            for found, to in ((kept, rest), (cut, door)):
                if found:
                    f = np.array(found)
                    to.append((f[..., :3], f[..., 3:], tex, 'root'))
        m.parts[g] = rest
    m.parts[('door', 0)] = door
    m.tris([[(0, 0, 20), (.02, 0, 20), (0, .02, 20)]], np.zeros((1, 3, 2)), 'trim', group=('door', 1))
    return [(p.copy(), u.copy(), t, j) for p, u, t, j in door]


DOOR = V(8, 34, 36)             # its middle; it hangs at x = 30.2


def build(scene):
    out = scene / 'HungerRedux/models/ride'
    m = Model()
    materials(m)
    shell(m)
    cabin(m)
    wheels(m)
    door = cut_door(m)
    r = rigging()
    # which way the wipers turn: up, not into the hood
    global SWEEP
    o, axis = WIPER['wiper_l']
    lie = V(.03, -.985, .17)
    if (rg.axis_angle(axis, .5) @ lie)[2] < lie[2]:
        SWEEP = -abs(SWEEP)
    driver(m, r)
    clips = animate(r)
    amber = [255, 176, 84]
    info = {
        'bounds': [[-104, -42, 0], [104, 42, 76]],
        'springs': [{'joint': 'charm', 'tip': [6, 0, 0], 'stiffness': 26, 'damping': 1.3, 'gravity': 0, 'limit': 38}],
        'controllers': [{'name': 'speed', 'joint': 'needle_speed', 'axis': [1, 0, 0], 'start': 0, 'end': 220}],
        'attachments': [{'name': n, 'joint': 'root', 'position': [float(x) for x in p]} for n, p in (('eye', EYE), ('hood', (55, 0, 50)), ('radio', RADIO))],
        'lights': [
            # one beam for both lamps: from the seat nobody can tell, and it is one shadow less for each pixel
            {'joint': 'root', 'position': [80, 0, 46], 'direction': [1, 0, -.026], 'color': [255, 206, 138], 'intensity': 2400, 'inner': 6, 'outer': 29, 'radius': 2.6, 'bodygroup': 'lamps', 'scatters': 1},
            {'joint': 'root', 'position': [80, 23.6, 46], 'direction': [1, -.05, -.1], 'color': [255, 206, 138], 'intensity': 150, 'inner': 8, 'outer': 40, 'radius': 2.2, 'bodygroup': 'drowned', 'scatters': 1},
            {'joint': 'root', 'position': [-100, 0, 30], 'color': [255, 24, 10], 'intensity': 2.5, 'bodygroup': 'lamps', 'radius': 2},
            {'joint': 'root', 'position': [17.5, 17.5, 46.6], 'color': amber, 'intensity': .045, 'bodygroup': 'gauges', 'radius': 1.6},
            {'joint': 'root', 'position': [18.5, 0, 43], 'color': [255, 160, 60], 'intensity': .016, 'bodygroup': 'radio', 'radius': 1.6}],
    }
    mo.Surface.normals.__defaults__ = (35.0,)          # flat faces, hard edges
    triangles = m.export(out / 'car.glb', 'car', r, clips, info)
    rules = m.rules('models/ride/car')
    # what lights up when it can be used: a slightly bigger copy
    for name, make, origin in (('car_key', key, KEY), ('car_lever', lever, KNOB)):
        k = Model()
        materials(k)
        k.joint = 'root'
        make(k, 'root', 1.12)
        moved(k, origin)
        rr = rg.Rig()
        rr.add('root', None, V(0, 0, 0), basis=np.eye(3))
        k.export(out / f'{name}.glb', name, rr, [rg.Clip('idle', [rr.bind_local()] * 2, 10, True)])
        rules += [e for e in k.rules('models/ride/' + name) if any(w in e['textureName'] for w in ('chrome', 'ivory', 'hide'))]
    k = Model()
    materials(k)
    k.parts[('body', 0)] = door
    moved(k, DOOR)
    rr = rg.Rig()
    rr.add('root', None, V(0, 0, 0), basis=np.eye(3))
    k.export(out / 'car_door.glb', 'car_door', rr, [rg.Clip('idle', [rr.bind_local()] * 2, 10, True)])
    rules += k.rules('models/ride/car_door')
    k = Model()
    materials(k)
    k.joint = 'root'
    o = V(21.9, -6.1, 42.7)
    k.add(turned([(0, 1.25), (.95, 1.15), (1.3, .75), (1.35, 0)], o, (-1, 0, 0), 12), 'ivory', away=o + V(1, 0, 0))
    moved(k, o)
    rr = rg.Rig()
    rr.add('root', None, V(0, 0, 0), basis=np.eye(3))
    k.export(out / 'car_radio.glb', 'car_radio', rr, [rg.Clip('idle', [rr.bind_local()] * 2, 10, True)])
    rules += [e for e in k.rules('models/ride/car_radio') if 'ivory' in e['textureName']]
    looks = scene / 'rt/data/textures.json'
    looks.parent.mkdir(parents=True, exist_ok=True)
    old = json.loads(looks.read_text())['array'] if looks.exists() else []
    looks.write_text(json.dumps({'array': [e for e in old if not e['textureName'].startswith('#models/ride/car')] + rules}, indent=1))
    where = {'EYE': EYE, 'KEY': KEY, 'LEVER': KNOB, 'RADIO': o}
    (scene / 'HungerRedux/scripts').mkdir(parents=True, exist_ok=True)
    (scene / 'HungerRedux/scripts/ride_car.lua').write_text('-- written by tools/scenes/car.py\n' + ''.join(f'{n} = {{{p[0]:.2f}, {p[1]:.2f}, {p[2]:.2f}}}\n' for n, p in where.items()))
    print(triangles, 'triangles', {'/'.join(map(str, g)): sum(len(p[0]) for p in ps) for g, ps in m.parts.items()})
    return m, r, clips


if __name__ == '__main__':
    build(Path(sys.argv[1]))
