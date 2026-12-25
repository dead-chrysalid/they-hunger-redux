"""Calculates how a head changes a sound from every direction, and writes it as engine/engine/client/s_hrtf.h

    python tools/sound/hrtf.py

Nobody was measured for this. The head is a hard sphere (Duda and Martens 1998, "Range dependence of the response of a
spherical head model") with ears a little behind the middle. On top of it what the outer ear does, simplified: less treble
from behind, and a notch that rises with the height of the sound. The average over all directions is flat, so that nothing
sounds coloured as a whole. The time between the ears is separate: each filter has the shortest possible delay.

To use a measured set instead: write magnitude() so that it looks up the measurement, the rest stays.
"""
from pathlib import Path

import numpy as np

RATE, TAPS, N = 44100, 48, 1024
RADIUS, SPEED = 0.0875, 343.0
EAR = np.radians(100)                   # from the front
AZIMUTHS = np.arange(0, 360, 15)        # to the side of the ear
ELEVATIONS = np.arange(-45, 91, 15)
FREQS = np.fft.rfftfreq(N, 1 / RATE)


def smooth(x, low, high):
    x = np.clip((x - low) / (high - low), 0, 1)
    return x * x * (3 - 2 * x)


def direction(az, el):
    """forward, to the ear's side, up"""
    a, e = np.radians(az), np.radians(el)
    return np.array([np.cos(e) * np.cos(a), np.cos(e) * np.sin(a), np.sin(e)])


def incidence(az, el):
    return np.arccos(np.clip(direction(az, el) @ np.array([np.cos(EAR), np.sin(EAR), 0]), -1, 1))


def sphere(angles, distance=20.0, terms=110):
    """how loud it is on the surface, compared to the free field: [angle, frequency]"""
    mu = np.maximum(2 * np.pi * FREQS * RADIUS / SPEED, 1e-2)

    def hankel(x):
        h = [np.exp(1j * x) / (1j * x)]
        h.append(h[0] * (1 / x - 1j))
        for m in range(1, terms + 1):
            h.append((2 * m + 1) / x * h[m] - h[m - 1])
        return h

    far, near = hankel(mu * distance), hankel(mu)
    x = np.cos(angles)[:, None]
    p0, p1 = np.ones_like(x), x
    total = np.zeros((len(angles), len(mu)), complex)
    for m in range(terms):
        slope = m / mu * near[m] - near[m + 1]
        with np.errstate(all='ignore'):
            part = (2 * m + 1) * p0 * (far[m] / slope)[None]
        total += np.where(np.isfinite(part), part, 0)
        p0, p1 = p1, ((2 * m + 3) * x * p1 - (m + 1) * p0) / (m + 2)
    return np.abs(distance / mu * total)


def outer_ear(az, el):
    """in dB"""
    front, side, up = direction(az, el)
    f = np.maximum(FREQS, 1)
    behind = smooth(-front, -0.35, 0.9)
    db = -10 * behind * smooth(np.log2(f), np.log2(2200), np.log2(7000))
    db = db + 2.5 * (1 - behind) * np.exp(-((np.log2(f / 3800) / 0.55) ** 2))       # the shell of the ear faces forward
    notch = 7800 * 2 ** (np.degrees(np.arcsin(np.clip(up, -1, 1))) / 90)
    depth = 13 * (1 - smooth(up, 0.45, 0.95)) * (0.35 + 0.65 * smooth(front, -0.3, 0.7))
    return db - depth * np.exp(-((np.log2(f / notch) / 0.22) ** 2))


def shortest(db):
    """a filter with these magnitudes and the shortest delay"""
    log = np.maximum(db, -45) * np.log(10) / 20
    c = np.fft.irfft(log, N)
    c[1:N // 2] *= 2
    c[N // 2 + 1:] = 0
    h = np.fft.irfft(np.exp(np.fft.rfft(c)), N)[:TAPS].copy()
    fade = 16
    h[-fade:] *= 0.5 + 0.5 * np.cos(np.pi * (np.arange(fade) + 1) / (fade + 1))
    return h


def main():
    dirs = [(a, e) for e in ELEVATIONS for a in AZIMUTHS]
    angles = np.array([incidence(a, e) for a, e in dirs])
    db = 20 * np.log10(np.maximum(sphere(angles), 1e-3)) + np.array([outer_ear(a, e) for a, e in dirs])
    weight = np.array([max(np.cos(np.radians(e)), 0.02) for a, e in dirs])
    db -= 10 * np.log10((10 ** (db / 10) * weight[:, None]).sum(0) / weight.sum())
    # above 16 kHz nothing is known, and nobody hears it
    keep = smooth(FREQS, 15000, 20000)
    db = db * (1 - keep) + db[:, [np.searchsorted(FREQS, 15000)]] * keep
    filters = np.array([shortest(d) for d in db])
    filters /= filters.sum(1, keepdims=True)                                         # the bass is the same from everywhere
    delay = np.where(angles < np.pi / 2, -np.cos(angles), angles - np.pi / 2) * RADIUS / SPEED * RATE
    delay -= delay.min()

    out = Path(__file__).resolve().parents[2] / 'engine/engine/client/s_hrtf.h'
    lines = ['// Made by tools/sound/hrtf.py, do not edit. Filters of an ear for sounds from every direction: a calculated head', '#pragma once', '',
             f'#define HRTF_TAPS\t{TAPS}', f'#define HRTF_AZIMUTHS\t{len(AZIMUTHS)}\t// from the front to the side of the ear and around',
             f'#define HRTF_ELEVATIONS\t{len(ELEVATIONS)}', f'#define HRTF_LOWEST\t{ELEVATIONS[0]}.0f', f'#define HRTF_STEP\t{AZIMUTHS[1]}.0f',
             f'#define HRTF_MAXDELAY\t{int(np.ceil(delay.max())) + 1}', '',
             'static const float hrtf_delay[HRTF_ELEVATIONS][HRTF_AZIMUTHS] =\t// in samples', '{']
    grid = delay.reshape(len(ELEVATIONS), -1)
    lines += ['{ ' + ', '.join(f'{x:.2f}f' for x in row) + ' },' for row in grid]
    lines += ['};', '', 'static const short hrtf_filter[HRTF_ELEVATIONS][HRTF_AZIMUTHS][HRTF_TAPS] =\t// 8192 is 1', '{']
    for row in np.round(filters * 8192).astype(int).reshape(len(ELEVATIONS), len(AZIMUTHS), TAPS):
        lines += ['{'] + ['{ ' + ', '.join(map(str, r)) + ' },' for r in row] + ['},']
    out.write_text('\n'.join(lines + ['};', '']), newline='\n')

    mag = 20 * np.log10(np.abs(np.fft.rfft(filters, N)) + 1e-6)
    print('biggest value', np.abs(filters).max(), 'longest delay', delay.max())
    print('dB at' + ' ' * 22 + '  '.join(f'{f:>5}' for f in (200, 1000, 2000, 4000, 6000, 8000, 11000)))
    for a, e in ((0, 0), (45, 0), (90, 0), (135, 0), (180, 0), (270, 0), (0, 45), (0, 90), (0, -45)):
        i = dirs.index((a, e))
        print(f'azimuth {a:3} height {e:3}  ', '  '.join(f'{mag[i][np.searchsorted(FREQS, f)]:5.1f}' for f in (200, 1000, 2000, 4000, 6000, 8000, 11000)))


if __name__ == '__main__':
    main()
