"""Sounds of the new enemies that no existing file covers:   python sounds.py

mosquito/wings_loop.wav     whine, loops through its cue marker
executioner/axe_swing1/2    a heavy blade through the air
mutantdog/*                 the hound's voice through mutate(), and panting for the run with the same treatment
"""
import os
import struct
import wave

import numpy as np

from source import CONTENT

RATE = 22050


def save(path, x, loop=None, peak=.8):
    data = (np.clip(x / np.abs(x).max() * peak, -1, 1) * 32767).astype("<i2").tobytes()
    chunks = b"fmt " + struct.pack("<IHHIIHH", 16, 1, 1, RATE, RATE * 2, 2, 16) + b"data" + struct.pack("<I", len(data)) + data
    if loop is not None:
        chunks += b"cue " + struct.pack("<II", 28, 1) + struct.pack("<II4sIII", 1, loop, b"data", 0, 0, loop)
    path = os.path.join(CONTENT, "HungerRedux", "sound", path)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(b"RIFF" + struct.pack("<I", 4 + len(chunks)) + b"WAVE" + chunks)
    print(path)


def band(x, lo, hi):
    """noise between two frequencies, seamless when repeated"""
    s, f = np.fft.rfft(x), np.fft.rfftfreq(len(x), 1 / RATE)
    return np.fft.irfft(s * np.exp(-np.clip(lo - f, 0, None) / (lo * .25)) * np.exp(-np.clip(f - hi, 0, None) / (hi * .25)), len(x))


def wings():
    dur, rng = 2.0, np.random.default_rng(3)
    t = np.arange(int(RATE * dur)) / RATE
    w = lambda n: 2 * np.pi * n * t / dur          # n whole periods over the loop, so it closes
    out = np.zeros_like(t)
    for wing, (cycles, wobble) in enumerate(((760, 3), (772, 5))):
        phase = w(cycles) + 2.2 * np.sin(w(wobble)) + .9 * np.sin(w(11 + wing * 4) + 1)
        for h in range(1, 9):
            out += np.sin(phase * h + h * h * .7) / h ** 1.15 * (.8 if h % 2 else 1)
    out *= 1 + .22 * np.sin(w(47)) + .12 * np.sin(w(31) + 2)
    return out + .35 * band(rng.standard_normal(len(t)), 1500, 4000)


def swing(seed, dur, low, high):
    rng = np.random.default_rng(seed)
    t = np.linspace(0, 1, int(RATE * dur))
    noise = rng.standard_normal(len(t))
    env = np.sin(np.pi * t ** .8) ** 3
    # the band rises with the blade's speed
    out = band(noise, low, low * 2.2) * (1 - env) * env * 2 + band(noise, low * 2, high) * env ** 2 * 1.5
    return out + .5 * np.sin(2 * np.pi * np.cumsum(55 + 50 * env) / RATE) * env


def load(path):
    """an existing game sound at RATE, peak 1"""
    with wave.open(os.path.join(CONTENT, "HungerRedux", "sound", path)) as w:
        raw, rate, wide = w.readframes(w.getnframes()), w.getframerate(), w.getsampwidth() == 2
    x = np.frombuffer(raw, "<i2").astype(float) if wide else np.frombuffer(raw, np.uint8) - 128.0
    x = x - x.mean()
    return speed(x / np.abs(x).max(), rate / RATE)


def speed(x, k):
    """k < 1: slower and deeper"""
    return np.interp(np.arange(0, len(x) - 1, k), np.arange(len(x)), x)


def smooth(x, seconds):
    n = max(int(RATE * seconds), 1)
    k = np.hanning(n + 2)[1:-1]
    return np.convolve(x, k / k.sum(), "same")


def wander(rng, n, seconds):
    """slow random curve, about -1..1"""
    x = smooth(rng.standard_normal(n + 2 * RATE), seconds)[RATE:RATE + n]
    return x / (np.abs(x).max() + 1e-9)


def mutate(x, seed, shriek=.55, low=.66, top=1250.0):
    """The dog's voice: a deeper copy, a torn ring-modulated copy, and a shriek that rides on the loudness of
    the original and keeps cracking down an octave."""
    rng = np.random.default_rng(seed)
    deep = speed(x, low)
    n = len(deep)
    t = np.arange(n) / RATE
    body = np.interp(np.linspace(0, len(x) - 1, n), np.arange(len(x)), x)       # same length, brighter
    env = smooth(np.abs(body), .03)
    env /= env.max() + 1e-9
    ring = np.sin(2 * np.pi * np.cumsum(148 + 55 * wander(rng, n, .05)) / RATE)
    torn = np.tanh(3 * speed(np.pad(x, (0, len(x))), 1.22)[:n].copy()) if len(x) * 2 / 1.22 > n else np.tanh(3 * body)
    torn = np.pad(torn, (0, n - len(torn))) * ring

    # pitch climbs with the effort, shakes, and breaks into its subharmonic now and then
    f = top * (.62 + .55 * smooth(env, .06)) * (1 + .07 * wander(rng, n, .05) + .022 * np.sin(2 * np.pi * 27 * t))
    f *= np.where(wander(rng, n, .045) > .45, .5, 1.0)
    ph = 2 * np.pi * np.cumsum(f) / RATE
    cry = sum(np.sin(ph * h + .8 * np.sin(ph * .5)) / h ** .8 for h in (1, 2, 3, 4))
    cry *= .72 + .28 * np.tanh(2 * np.sin(2 * np.pi * np.cumsum(83 + 25 * wander(rng, n, .04)) / RATE))   # rasp
    cry = band(cry + .28 * rng.standard_normal(n), 900, 5200) * env ** 1.4
    norm = lambda y: y / (np.sqrt(np.mean(y ** 2)) + 1e-9)
    out = norm(deep) + .7 * norm(torn) + shriek * 1.9 * norm(cry)
    out = np.tanh(out / np.abs(out).max() * 2.6)
    # a short hard throat, no real room
    wet = np.pad(out, (0, int(.09 * RATE)))
    for d, g in ((.0031, .35), (.0083, -.28), (.021, .22), (.047, .14), (.081, .07)):
        k = int(d * RATE)
        wet[k:k + n] += g * out
    fade = int(.02 * RATE)
    wet[-fade:] *= np.linspace(1, 0, fade)
    return wet


def pant(seed, dur=.50):
    """one stride of heavy breath: out with a voiced wheeze, in with a thin whistle"""
    rng = np.random.default_rng(seed)
    n = int(RATE * dur)
    t = np.arange(n) / n
    noise = rng.standard_normal(n)
    hump = lambda a, b, k=1.0: np.clip(np.sin(np.pi * np.clip((t - a) / (b - a), 0, 1) ** k), 0, 1)
    out, back = hump(.0, .54, .6) ** 1.2, hump(.56, .97, 1.2) ** 1.3
    air = band(noise, 380, 1500) * out * 1.6 + band(noise, 1500, 4200) * (out * .5 + back)
    # loose flesh rattling in the throat
    rattle = .6 + .4 * np.sin(2 * np.pi * np.cumsum(38 + 14 * wander(rng, n, .05)) / RATE)
    voice = np.sin(2 * np.pi * np.cumsum(150 + 60 * out + 12 * wander(rng, n, .02)) / RATE)
    x = air / np.abs(air).max() * rattle + .45 * np.tanh(3 * voice) * out
    x = mutate(x / np.abs(x).max(), seed + 50, shriek=.34, low=.999, top=1000 + 90 * (seed % 4))
    return x[:n] * np.minimum(1, np.minimum(np.arange(n), np.arange(n)[::-1]) / (.012 * RATE))


DOG = ("idle1", "idle2", "idle3", "alert1", "alert2", "alert3", "attack1", "attack3",
       "pain1", "pain3", "pain4", "pain5", "die1", "die2", "die3")


if __name__ == "__main__":
    save("mosquito/wings_loop.wav", wings(), loop=0, peak=.55)
    save("executioner/axe_swing1.wav", swing(1, .62, 160, 1100))
    save("executioner/axe_swing2.wav", swing(2, .74, 130, 900))
    for i, k in enumerate(DOG):
        kind = k[:-1]
        save(f"mutantdog/{k}.wav", mutate(load(f"houndeye/he_{k}.wav"), 100 + i, low=.72, top=1500 if kind in ("pain", "die") else 1250,
                                          shriek={"idle": .32, "alert": .6, "attack": .6, "pain": .7, "die": .7}[kind]),
             peak=.55 if kind == "idle" else .9)
    for i in range(4):
        save(f"mutantdog/breath{i + 1}.wav", pant(200 + i), peak=.6)
