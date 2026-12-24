"""Sounds of the ride that nothing in the game covers:   python sounds.py SCENE_FOLDER"""
import struct
import sys
from pathlib import Path

import numpy as np

import car_sounds as car

RATE = 22050


def save(path, x, loop=False, peak=.85):
    x = x - x.mean()
    data = (np.clip(x / np.abs(x).max() * peak, -1, 1) * 32767).astype('<i2').tobytes()
    chunks = b'fmt ' + struct.pack('<IHHIIHH', 16, 1, 1, RATE, RATE * 2, 2, 16) + b'data' + struct.pack('<I', len(data)) + data
    if loop:
        chunks += b'cue ' + struct.pack('<II', 28, 1) + struct.pack('<II4sIII', 1, 0, b'data', 0, 0, 0)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b'RIFF' + struct.pack('<I', 4 + len(chunks)) + b'WAVE' + chunks)


def time(seconds):
    return np.arange(int(RATE * seconds)) / RATE


def shape(x, *points):
    """gain by frequency; the result repeats without a seam"""
    f = np.fft.rfftfreq(len(x), 1 / RATE)
    return np.fft.irfft(np.fft.rfft(x) * np.interp(np.log(f + 1), [np.log(p[0] + 1) for p in points], [p[1] for p in points]), len(x))


def hiss(n, seed):
    return np.random.default_rng(seed).standard_normal(n)


def ringing(t, *modes):
    return sum(a * np.exp(-t * d) * np.sin(2 * np.pi * f * t) for f, a, d in modes)


def road():
    n = int(RATE * 3)
    low = shape(hiss(n, 3), (0, 0), (35, .5), (90, 1), (260, .55), (700, .16), (2500, .05), (6000, .01))
    r, grit = np.random.default_rng(4), np.zeros(n)
    for _ in range(420):
        k = np.arange(int(r.uniform(60, 240)))
        np.add.at(grit, (r.integers(n) + k) % n, np.exp(-k / r.uniform(10, 45)) * r.standard_normal(len(k)) * r.random() ** 2)
    wet = shape(hiss(n, 5), (0, 0), (900, 0), (2600, .5), (6000, .35), (9000, .1))
    return low / low.std() + .3 * grit / grit.std() + .17 * wet / wet.std()


def thump():
    """something heavy on a tin hood"""
    t = time(1.3)
    out = ringing(t, (52, 1.6, 7), (88, 1.3, 9), (173, 1.2, 10), (264, .6, 9), (417, .45, 12), (691, .3, 15), (1130, .2, 22))
    out += 1.5 * np.exp(-t * 60) * shape(hiss(len(t), 13), (0, 0), (60, 1), (900, .8), (5000, .2))
    rattle = shape(hiss(len(t), 14), (0, 0), (900, .2), (2400, 1), (5000, .2)) * np.exp(-t * 5) * (np.sin(2 * np.pi * 31 * t) > .4)
    return out + .22 * rattle / rattle.std() * np.exp(-t * 4) * .4


def scratch(seed, seconds=.5):
    """claws on glass and paint"""
    t, r = time(seconds), np.random.default_rng(seed)
    out = np.zeros(len(t))
    for i in range(4):
        a, b = sorted(r.uniform(0, seconds, 2))
        b = max(b, a + .12)
        e = np.clip((t - a) / .015, 0, 1) * np.clip((b - t) / .05, 0, 1)
        f = 2 * np.pi * np.cumsum(r.uniform(1900, 3300) * (1 + r.uniform(-.25, .25) * t / seconds) + 60 * hiss(len(t), seed + i)) / RATE
        out += e * (.35 * np.sin(f) + .2 * np.sin(2.02 * f)) * (.6 + .4 * np.sign(np.sin(2 * np.pi * r.uniform(35, 70) * t)))
        out += e * .5 * shape(hiss(len(t), seed + 20 + i), (0, 0), (1200, .1), (3500, 1), (8000, .4))
    return out


def steps(seed, seconds=1.6):
    """small hard feet on the roof, heard from below"""
    t, r = time(seconds), np.random.default_rng(seed)
    out, at = np.zeros(len(t)), .02
    while at < seconds - .3:
        k = time(.28)
        i = int(at * RATE)
        x = ringing(k, (r.uniform(120, 170), 1, 26), (r.uniform(300, 420), .5, 34), (r.uniform(700, 1100), .22, 60)) + .3 * np.exp(-k * 150) * hiss(len(k), int(at * 999))
        out[i:i + len(k)] += x[: len(out) - i] * r.uniform(.45, 1)
        at += r.uniform(.055, .13)
    return out


def wipers():
    """one sweep there and back, 1.4 s, like the animation"""
    t = time(1.4)
    n = len(t)
    v = np.abs(np.sin(2 * np.pi * t / 1.4))
    rub = shape(hiss(n, 15), (0, 0), (400, .5), (1300, 1), (3200, .35)) * v ** 1.4
    f = 2 * np.pi * np.cumsum(560 + 420 * v) / RATE
    squeak = np.sin(f) * np.clip(np.sin(2 * np.pi * t / 1.4 - .5), 0, 1) ** 5
    tick = np.zeros(n)
    for at in (.0, .7):
        k = np.arange(1500)
        np.add.at(tick, (int(at * RATE) + k) % n, np.exp(-k / 130) * np.sin(2 * np.pi * k * 210 / RATE))
    return rub / rub.std() * .5 + .5 * squeak + 1.3 * tick


def strike():
    """lightning into the car"""
    t = time(4.2)
    n = len(t)
    crack = hiss(n, 16) * (np.exp(-t * 26) * 3 + np.exp(-np.abs(t - .09) * 60) * 1.6 + np.exp(-np.abs(t - .21) * 45))
    body = shape(hiss(n, 17), (0, 0), (22, 1), (70, 1), (190, .5), (600, .14), (2200, .03)) * np.exp(-t * 1.15) * np.clip(t / .02, 0, 1)
    r = np.random.default_rng(18)
    buzz = np.sign(np.sin(2 * np.pi * 100 * t + 2 * np.sin(2 * np.pi * 7 * t))) * np.repeat(r.random(n // 400 + 1) > .45, 400)[:n] * np.exp(-t * 1.9)
    buzz = shape(buzz + .7 * buzz * hiss(n, 19), (0, 0), (90, .3), (1000, 1), (5000, .5))
    tin = ringing(t, (71, 1, 3), (143, .7, 4), (305, .45, 5), (522, .35, 6))
    return crack / np.abs(crack).max() + .9 * body / np.abs(body).max() + .28 * buzz / np.abs(buzz).max() + .6 * tin / np.abs(tin).max()


def splash():
    t = time(3.6)
    n = len(t)
    hit = shape(hiss(n, 21), (0, 0), (35, .7), (120, 1), (600, .6), (2500, .3), (7000, .08)) * np.clip(t / .015, 0, 1) * np.exp(-t * 2.3)
    under = shape(hiss(n, 22), (0, 0), (30, .8), (90, 1), (260, .25), (700, .03)) * np.clip((t - .25) / .5, 0, 1) * np.exp(-t * .7)
    r, bubbles = np.random.default_rng(23), np.zeros(n)
    for _ in range(90):
        k = time(r.uniform(.03, .11))
        i = int(RATE * (.35 + 2.6 * r.random() ** 1.3))
        f = r.uniform(180, 620)
        x = np.sin(2 * np.pi * (f * k + f * 3 * k * k)) * np.hanning(len(k)) * r.random()
        x = x[: max(n - i, 0)]
        bubbles[i:i + len(x)] += x
    return hit / hit.std() + 1.1 * under / under.std() + .45 * bubbles / bubbles.std()


def sting():
    """under the title: a low chord that swells, out of tune"""
    t = time(9.0)
    n = len(t)
    e = np.clip(t / 2.2, 0, 1) ** 1.6 * np.clip((9 - t) / 4.5, 0, 1) ** 1.3
    out = np.zeros(n)
    for f, a in ((36.7, 1), (55, .8), (73.4, .7), (77.8, .55), (110, .35), (116.5, .3), (155.6, .16)):
        for d in (-.35, .1, .42):
            p = 2 * np.pi * np.cumsum(f + d + .25 * np.sin(2 * np.pi * (.17 + d * .1) * t)) / RATE
            out += a * sum(np.sin(p * h + h * d * 9) / h ** 1.5 for h in range(1, 7))
    scrape = shape(hiss(n, 24), (0, 0), (500, .05), (1100, .6), (1250, 1), (1420, .5), (3000, .06)) * (.5 + .5 * np.sin(2 * np.pi * .43 * t)) ** 2
    boom = ringing(np.clip(t - 1.9, 0, None), (41, 1, 1.3), (62, .5, 1.9)) * (t > 1.9)
    return e * out / out.std() + .2 * e * scrape / scrape.std() + 2.8 * boom


def static(seconds=2.0):
    n = int(RATE * seconds)
    a = shape(hiss(n, 25), (0, 0), (200, .1), (700, .8), (2200, 1), (4200, .5), (6500, 0))
    r = np.random.default_rng(26)
    pops = np.zeros(n)
    pops[r.integers(0, n, 60)] = r.normal(0, 14, 60)
    return a / a.std() * (1 + .4 * np.sin(2 * np.pi * np.round(3.5 * seconds) / seconds * np.arange(n) / RATE)) + shape(pops, (0, 0), (300, .5), (2500, 1), (6000, .4))


if __name__ == '__main__':
    out = Path(sys.argv[1]) / 'HungerRedux/sound/ride'
    for name, x, *more in (('idle', car.idle(), True, .7), ('engine', car.pulling(), True, .7), ('road', road(), True, .6), ('starter', car.starter(), False), ('start', car.start(), False),
                           ('key', car.key(), False, .6), ('button', car.button(), False, .5), ('shift', car.shift(), False, .8), ('thump', thump(), False, .98), ('scratch1', scratch(31), False, .5), ('scratch2', scratch(41, .7), False, .5), ('scratch3', scratch(51, .4), False, .5),
                           ('steps', steps(61), False, .8), ('wipe', wipers(), False, .14), ('strike', strike(), False, .99), ('splash', splash(), False, .95), ('sting', sting(), False, .9),
                           ('static', static(), True, .45)):
        save(out / f'{name}.wav', x, *more)
        s = np.abs(np.fft.rfft(x - x.mean())) ** 2
        f = np.fft.rfftfreq(len(x), 1 / RATE)
        print(f'{name:9} {len(x) / RATE:4.1f} s, loudest around {f[np.argmax(s)]:5.0f} Hz, half of it below {f[np.searchsorted(np.cumsum(s), s.sum() / 2)]:5.0f} Hz')
