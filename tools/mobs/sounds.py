"""Sounds of the new enemies that no existing file covers:   python sounds.py

mosquito/wings_loop.wav     whine, loops through its cue marker
executioner/axe_swing1/2    a heavy blade through the air
"""
import os
import struct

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


if __name__ == "__main__":
    save("mosquito/wings_loop.wav", wings(), loop=0, peak=.55)
    save("executioner/axe_swing1.wav", swing(1, .62, 160, 1100))
    save("executioner/axe_swing2.wav", swing(2, .74, 130, 900))
