"""The sounds of fire and of the molotov, into HungerRedux/sound/fire of the content repository.

    python tools/fire/make_sounds.py <content repository>

Fire is noise: a low, fluttering roar and crackles of all sizes. The loops are made in a circle, so
their ends meet, and carry a cue point, which is what makes the engine loop them. Screams are made of
recordings the mod has (zombies, the nurse, the sheriff's deputies): stretched, bent and layered.
"""
import os
import struct
import sys
import wave

import numpy as np

RATE = 22050
content = os.path.abspath(sys.argv[1])
SOUND = os.path.join(content, 'HungerRedux', 'sound')
OUT = os.path.join(SOUND, 'fire')
rng = np.random.default_rng(1953)


def save(name, x, peak=0.9, loop=False):
    x = x / max(1e-9, np.abs(x).max()) * peak
    path = os.path.join(OUT, name)
    with wave.open(path, 'wb') as w:
        w.setnchannels(1), w.setsampwidth(2), w.setframerate(RATE)
        w.writeframes((np.clip(x, -1, 1) * 32767).astype('<i2').tobytes())
    if loop:
        data = open(path, 'rb').read()
        cue = b'cue ' + struct.pack('<I', 28) + struct.pack('<I', 1) + struct.pack('<II4sIII', 1, 0, b'data', 0, 0, 0)
        data = data[:4] + struct.pack('<I', len(data) - 8 + len(cue)) + data[8:] + cue
        open(path, 'wb').write(data)
    print(f'{name}: {len(x) / RATE:.2f} s')


def load(name):
    with wave.open(os.path.join(SOUND, name)) as w:
        raw, bits, rate = w.readframes(w.getnframes()), w.getsampwidth(), w.getframerate()
    x = (np.frombuffer(raw, np.uint8).astype(float) - 128) / 128 if bits == 1 else np.frombuffer(raw, '<i2').astype(float) / 32768
    x -= x.mean()
    return np.interp(np.arange(int(len(x) * RATE / rate)) * rate / RATE, np.arange(len(x)), x)


def band(x, low, high, soft=0.35):
    """Lets through what is between two frequencies; works in a circle."""
    f = np.fft.rfftfreq(len(x), 1 / RATE) + 1e-3
    gain = 1 / (1 + (low / f) ** (2 / soft)) if low else np.ones_like(f)
    if high:
        gain = gain / (1 + (f / high) ** (2 / soft))
    return np.fft.irfft(np.fft.rfft(x) * gain, len(x))


def wander(n, speed, low, high):
    """A curve without a period that ends where it began."""
    x = band(rng.standard_normal(n), 0, speed, 0.5)
    x = (x - x.min()) / (x.max() - x.min())
    return low + (high - low) * x


def crackles(n, per_second, loud, sharp):
    out = np.zeros(n)
    for _ in range(int(per_second * n / RATE)):
        length = int(RATE * rng.uniform(0.002, 0.02) * (3 if rng.random() < 0.06 else 1))
        t = np.arange(length) / RATE
        burst = rng.standard_normal(length) * np.exp(-t * rng.uniform(250, 900))
        burst[: max(1, length // 3)] += rng.choice([-1, 1]) * rng.uniform(0.5, 1.6) * np.exp(-t[: max(1, length // 3)] * 1500)
        at = rng.integers(n)
        out[(at + np.arange(length)) % n] += burst * loud * rng.pareto(2.2)
    out = np.tanh(out)
    return band(out, 500 * sharp, 9000)


def roar(n, low, high, flutter):
    x = band(rng.standard_normal(n), low, high, 0.5)
    x /= np.abs(x).max()
    return x * wander(n, flutter, 0.35, 1.0) * wander(n, 1.3, 0.6, 1.0)


def fade(x, start, end):
    a, b = int(start * RATE), int(end * RATE)
    env = np.ones(len(x))
    env[:a] = np.linspace(0, 1, a) if a else 1
    if b:
        env[-b:] *= np.linspace(1, 0, b) ** 1.7
    return x * env


def bend(x, start, end):
    """Plays it at a speed that goes from one to the other: a rising or falling scream."""
    n = int(len(x) / ((start + end) / 2))
    speed = np.linspace(start, end, n)
    at = np.cumsum(speed)
    at = at[at < len(x) - 1]
    return np.interp(at, np.arange(len(x)), x)


def layer(*parts):
    n = max(int(delay * RATE) + len(x) for x, _, delay in parts)
    out = np.zeros(n)
    for x, gain, delay in parts:
        at = int(delay * RATE)
        out[at:at + len(x)] += x / max(1e-9, np.abs(x).max()) * gain
    return out


def rough(x, drive):
    return np.tanh(x / max(1e-9, np.abs(x).max()) * drive) / np.tanh(drive)


os.makedirs(OUT, exist_ok=True)

n = RATE * 7
save('loop_small.wav', 0.5 * roar(n, 90, 500, 9) + 0.12 * roar(n, 900, 5000, 14) + 1.1 * crackles(n, 26, 0.5, 1.6), 0.6, True)
n = RATE * 8
save('loop_large.wav', 1.0 * roar(n, 35, 260, 6) + 0.5 * roar(n, 200, 900, 11) + 0.16 * roar(n, 1500, 7000, 13) +
     0.9 * crackles(n, 38, 0.5, 1.0), 0.8, True)
n = RATE * 5
save('loop_body.wav', 0.8 * roar(n, 70, 600, 12) + 0.25 * roar(n, 900, 6000, 16) + 0.5 * crackles(n, 18, 0.5, 1.3), 0.7, True)

for i, (length, high) in enumerate(((1.1, 900), (0.9, 1300)), 1):
    n = int(RATE * length)
    t = np.arange(n) / RATE
    puff = band(rng.standard_normal(n), 45, high, 0.6) * (1 - np.exp(-t * 28)) * np.exp(-t * (4.6 + i))
    thump = band(rng.standard_normal(n), 25, 110, 0.5) * np.exp(-t * 9)
    save(f'ignite{i}.wav', fade(layer((puff, 1, 0), (thump, 0.8, 0.01), (crackles(n, 30, 0.4, 1.2) * np.exp(-t * 2.5), 0.3, 0.05)), 0.004, 0.3), 0.9)

n = int(RATE * 0.55)
t = np.arange(n) / RATE
save('rag_light.wav', fade(band(rng.standard_normal(n), 120, 1800, 0.6) * (1 - np.exp(-t * 60)) * np.exp(-t * 7) + 0.3 * crackles(n, 40, 0.3, 1.5) * np.exp(-t * 4), 0.002, 0.2), 0.55)

n = int(RATE * 1.3)
t = np.arange(n) / RATE
hiss = band(rng.standard_normal(n), 1800, 9000, 0.7) * np.exp(-t * 3.2) * wander(n, 30, 0.6, 1)
save('hiss1.wav', fade(layer((hiss, 1, 0), (band(rng.standard_normal(n), 200, 900) * np.exp(-t * 6), 0.4, 0)), 0.01, 0.4), 0.7)

for i in (1, 2):  # glass: many short rings that are not in tune, after a dull blow
    n = int(RATE * 1.0)
    out = np.zeros(n)
    t = np.arange(n) / RATE
    out += 1.2 * band(rng.standard_normal(n), 300, 3500) * np.exp(-t * 42) * 3
    for _ in range(46):
        at = int(RATE * min(0.75, rng.exponential(0.09)))
        f, decay, gain = rng.uniform(2300, 9500), rng.uniform(18, 90), rng.uniform(0.05, 0.4) * np.exp(-at / RATE * 3)
        k = np.arange(n - at) / RATE
        out[at:] += gain * np.sin(2 * np.pi * f * k + rng.uniform(0, 6)) * np.exp(-k * decay)
        out[at:at + 60] += gain * rng.standard_normal(60)
    splash = band(rng.standard_normal(n), 250, 2500, 0.6) * (1 - np.exp(-t * 60)) * np.exp(-t * 9)
    save(f'bottle_break{i}.wav', fade(layer((out, 1, 0), (splash, 0.35, 0.03)), 0, 0.3), 0.92)

# screams
z = lambda name: load(f'zombie/{name}.wav')
y = lambda name: load(f'zombienew/{name}.wav')
save('scream_zombie1.wav', fade(rough(layer((bend(z('zo_pain3'), 0.72, 1.12), 1, 0), (bend(z('zo_alert20'), 1.2, 0.9), 0.6, 0.12)), 1.8), 0.01, 0.3))
save('scream_zombie2.wav', fade(rough(layer((bend(y('zo_pain2'), 0.8, 1.2), 1, 0), (bend(z('zo_alert30'), 0.95, 1.25), 0.55, 0.2)), 1.8), 0.01, 0.3))
save('scream_zombie3.wav', fade(rough(layer((bend(y('zo_attack1'), 1.05, 0.8), 1, 0), (bend(z('zo_pain2'), 0.65, 0.95), 0.7, 0.1)), 1.8), 0.01, 0.3))
s = lambda i: load(f'znurse/scream{i}.wav')
b = lambda name: load(f'barney/{name}.wav')
save('scream_human1.wav', fade(rough(layer((bend(s(1), 0.62, 0.74), 1, 0), (bend(b('ba_pain2'), 0.95, 1.2), 0.8, 0.02)), 1.3), 0.01, 0.3))
save('scream_human2.wav', fade(rough(layer((bend(b('ba_die2'), 1.0, 1.25), 1, 0), (bend(s(2), 0.6, 0.68), 0.6, 0.15)), 1.3), 0.01, 0.3))
save('scream_human3.wav', fade(rough(layer((bend(s(3), 0.7, 0.6), 1, 0), (bend(b('ba_die1'), 0.9, 1.15), 0.9, 0.1)), 1.3), 0.01, 0.3))
