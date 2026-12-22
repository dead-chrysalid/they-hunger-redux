"""Sounds of the new enemies that no existing file covers:   python sounds.py

mosquito/wings_loop.wav     whine, loops through its cue marker
executioner/axe_swing1/2    a heavy blade through the air
fatty/*                     battle cry, and what he runs into
mutantdog/*                 the hound's voice made deeper and more strained, see mutate(), and panting for the run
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


def bend(x, k):
    """speed() with a rate that changes over time: k has one value for each output sample"""
    at = np.cumsum(k) - k[0]
    return np.interp(at[at < len(x) - 1], np.arange(len(x)), x)


def pitch(x, k, seed=0):
    """Pitch by k at the same length: overlapping grains, each slid to where it fits the one before."""
    y = speed(x, k)
    grain, hop, slide = int(.05 * RATE), int(.0125 * RATE), int(.007 * RATE)
    win = np.hanning(grain)
    out, sums = np.zeros(len(x) + grain), np.full(len(x) + grain, 1e-3)
    y = np.pad(y, (slide, grain + slide))
    span = len(y) - grain - 2 * slide
    last = None
    for at in range(0, len(x), hop):
        src = slide + int(at / k) % max(span, 1)
        best = src
        if last is not None:
            tries = range(src - slide, src + slide, 4)
            best = max(tries, key=lambda q: float(y[q:q + grain - hop] @ last))
        g = y[best:best + grain]
        out[at:at + grain] += g * win
        sums[at:at + grain] += win
        last = y[best + hop:best + grain]
    return (out / sums)[:len(x)]


def throat(x, formants):
    """resonances of a mouth: [(Hz, width, gain)]"""
    f = np.fft.rfftfreq(len(x), 1 / RATE)
    g = sum(a * np.exp(-.5 * ((f - c) / w) ** 2) for c, w, a in formants)
    return np.fft.irfft(np.fft.rfft(x) * g, len(x))


def norm(x):
    return x / (np.sqrt(np.mean(x ** 2)) + 1e-9)


def mutate(x, seed, yelp, screech=.4, low=.86):
    """The dog's voice, all of it from the recording: a deeper body, the same cry strained upwards on top, a
    yelp that breaks through where he is loudest, and air. No oscillators: steady tones and ring modulation sound like machinery."""
    rng = np.random.default_rng(seed)
    n = int(len(x) / low)
    deep = bend(x, low * (1 + .05 * wander(rng, n, .16)))
    n = len(deep)
    env = smooth(np.abs(deep), .03)
    env /= env.max() + 1e-9
    # two strained voices that drift apart: close to a third and a sixth above
    high = pitch(deep, 1.75 + .1 * rng.random()) + .7 * pitch(deep, 2.6 + .2 * rng.random())
    high = band(bend(np.pad(high, (0, n // 8)), 1 + .035 * wander(rng, n, .07))[:n], 900, 5000)
    high = np.pad(high, (0, n - len(high)))
    air = throat(rng.standard_normal(n), [(1100, 350, 1), (2500, 600, .7), (3900, 700, .3)])
    y = bend(np.resize(yelp, 2 * n), .92 * (1 + .09 * wander(rng, n, .09)) * (.9 + .25 * smooth(env, .1)))[:n]
    y = np.pad(y, (0, n - len(y)))
    # loose vocal folds: uneven flutter, never a steady buzz
    flutter = 1 + .30 * wander(rng, n, .018) + .15 * wander(rng, n, .05)
    out = norm(deep) * flutter + screech * (norm(high) * env ** .6 + .9 * norm(y) * env ** 1.6) + .22 * screech * norm(air) * env
    out = np.tanh(out / np.abs(out).max() * 1.5)
    fade = int(.03 * RATE)
    out[-fade:] *= np.linspace(1, 0, fade)
    return out


def pant(seed, growl, dur=.50):
    """one stride of heavy breath: a hoarse push out, a thinner pull in, with a little of his growl in it"""
    rng = np.random.default_rng(seed)
    n = int(RATE * dur)
    t = np.arange(n) / n
    noise = rng.standard_normal(n)
    hump = lambda a, b, k=1.0: np.clip(np.sin(np.pi * np.clip((t - a) / (b - a), 0, 1) ** k), 0, 1)
    out, back = hump(.0, .52, .6) ** 1.3, hump(.57, .97, 1.2) ** 1.5
    d = 1 + .08 * rng.uniform(-1, 1)
    x = norm(throat(noise, [(480 * d, 170, 1), (1150 * d, 260, .7), (2300 * d, 500, .3)])) * out
    x += .5 * norm(throat(noise, [(900 * d, 260, 1), (1900 * d, 380, .8), (3200 * d, 600, .35)])) * back
    x *= 1 + .35 * wander(rng, n, .012)
    at = rng.integers(0, max(len(growl) - n, 1))
    g = np.resize(growl[at:at + n], n)
    x += .55 * norm(g) * out ** 1.5
    return np.tanh(x * .5) * np.minimum(1, np.minimum(np.arange(n), np.arange(n)[::-1]) / (.012 * RATE))


def over(n, *layers):
    """mixes (sound, level, delay in seconds) into n samples"""
    out = np.zeros(n)
    for x, level, delay in layers:
        at = int(delay * RATE)
        x = x[:max(n - at, 0)] / np.abs(x).max() * level
        out[at:at + len(x)] += x
    return out


def bellow(k, seed):
    """fatty's battle cry: a man's scream far too deep for a man, with a second throat below it"""
    rng = np.random.default_rng(seed)
    scream = load("thambs/manscream1.wav")
    n = int(len(scream) / k)
    x = over(n + int(.25 * RATE), (bend(scream, k * (1 + .03 * wander(rng, n, .12))), 1.0, 0),
             (speed(load("thambs/manscream2.wav"), k * .62), .75, .05), (speed(load("zombie/zo_alert30.wav"), .8)[int(.7 * RATE):], .5, .1))
    x = np.tanh(x * 1.6) * np.minimum(1, np.arange(len(x)) / (.05 * RATE))
    fade = int(.35 * RATE)
    x[-fade:] *= np.linspace(1, 0, fade) ** 1.5
    return x


def impact(stone):
    """half a ton of meat against a man, or against a wall"""
    n = int((1.3 if stone else .8) * RATE)
    slap = speed(load("debris/dismemberment/flesh3.wav"), .62)
    low = np.sin(2 * np.pi * np.cumsum(38 + 50 * np.exp(-np.arange(n) / (.04 * RATE))) / RATE) * np.exp(-np.arange(n) / (.14 * RATE))
    layers = [(low, 1.0, 0), (slap, .7, 0), (speed(load("zork/leftfoot2.wav"), .75), .7, .01)]
    if stone:
        layers += [(speed(load("thambs/bustconcrete2.wav"), .8), .7, .015)]
    return np.tanh(1.5 * over(n, *layers))


DOG = ("idle1", "idle2", "idle3", "alert1", "alert2", "alert3", "attack1", "attack3",
       "pain1", "pain3", "pain4", "pain5", "die1", "die2", "die3")


if __name__ == "__main__":
    save("mosquito/wings_loop.wav", wings(), loop=0, peak=.55)
    save("executioner/axe_swing1.wav", swing(1, .62, 160, 1100))
    save("executioner/axe_swing2.wav", swing(2, .74, 130, 900))
    save("fatty/charge1.wav", bellow(.80, 300), peak=.95)
    save("fatty/charge2.wav", bellow(.72, 301), peak=.95)
    save("fatty/ram.wav", impact(False), peak=.95)
    save("fatty/crash.wav", impact(True), peak=.95)
    yelp = load("houndeye/he_die1.wav")
    for i, k in enumerate(DOG):
        kind = k[:-1]
        save(f"mutantdog/{k}.wav", mutate(load(f"houndeye/he_{k}.wav"), 100 + i, yelp,
                                          screech={"idle": .15, "alert": .42, "attack": .5, "pain": .5, "die": .3}[kind]),
             peak=.5 if kind == "idle" else .85)
    growl = speed(load("houndeye/he_idle2.wav"), .8)
    for i in range(4):
        save(f"mutantdog/breath{i + 1}.wav", pant(200 + i, growl), peak=.5)
