"""Water splash assets: ring texture + splash sounds.
Writes into the content repo (HungerRedux/sprites/fx, HungerRedux/sound/water)."""
import math, os, random, struct, sys, wave
import numpy as np
from PIL import Image

ROOT = os.path.join(os.path.dirname(__file__), '..', '..', 'repos', 'content', 'HungerRedux')

def ring_png(path, size=128):
    y, x = np.mgrid[0:size, 0:size].astype(np.float32)
    c = (size - 1) / 2
    r = np.hypot(x - c, y - c) / c
    rng = np.random.default_rng(3)
    ang = np.arctan2(y - c, x - c)
    wob = 0.025 * np.sin(ang * 7 + 1.3) + 0.015 * np.sin(ang * 13)
    ring = np.exp(-((r - 0.82 - wob) / 0.07) ** 2)          # bright crest
    inner = np.exp(-((r - 0.62 - wob) / 0.12) ** 2) * 0.35   # trailing ripple
    foam = (rng.random((size, size)) ** 3) * np.clip(1 - r, 0, 1) * 0.35
    a = np.clip(ring + inner + foam * (r < 0.8), 0, 1)
    a[r > 1] = 0
    img = np.zeros((size, size, 4), np.uint8)
    img[..., :3] = 255
    img[..., 3] = (a * 255).astype(np.uint8)
    Image.fromarray(img, 'RGBA').save(path)

def foam_png(path, size=128):
    rng = np.random.default_rng(7)
    y, x = np.mgrid[0:size, 0:size].astype(np.float32)
    c = (size - 1) / 2
    r = np.hypot(x - c, y - c) / c
    n = np.zeros((size, size), np.float32)
    for octave, amp in ((8, 0.5), (16, 0.3), (32, 0.2)):
        g = rng.random((octave + 1, octave + 1)).astype(np.float32)
        im = Image.fromarray((g * 255).astype(np.uint8)).resize((size, size), Image.BICUBIC)
        n += np.asarray(im, np.float32) / 255 * amp
    a = np.clip((n - 0.35) * 2.2, 0, 1) * np.clip(1 - r, 0, 1) ** 0.7
    img = np.zeros((size, size, 4), np.uint8)
    img[..., :3] = 255
    img[..., 3] = (a * 255).astype(np.uint8)
    Image.fromarray(img, 'RGBA').save(path)

SR = 22050

def write_wav(path, s):
    s = np.clip(s / max(1e-6, np.abs(s).max()) * 0.9, -1, 1)
    with wave.open(path, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes((s * 32767).astype('<i2').tobytes())

def lowpass(s, a):
    out = np.empty_like(s); y = 0.0
    for i, v in enumerate(s):
        y += a * (v - y); out[i] = y
    return out

def bubbles(n, dur, rng, f0, f1, decay):
    t = np.arange(int(dur * SR)) / SR
    out = np.zeros_like(t)
    for _ in range(n):
        st = rng.uniform(0, dur * 0.7)
        f = rng.uniform(f0, f1)
        k = t >= st
        tt = t[k] - st
        # a bubble chirps up as it resonates (Minnaert)
        out[k] += np.sin(2 * np.pi * f * (1 + 0.9 * tt / 0.05) * tt) * np.exp(-tt * decay) * rng.uniform(0.3, 1)
    return out

def splash(seed, size):
    """size 0: a bullet plink, 1: a body, 2: an explosion"""
    rng = np.random.default_rng(seed)
    dur = (0.35, 0.9, 1.8)[size]
    t = np.arange(int(dur * SR)) / SR
    noise = rng.standard_normal(len(t))
    att = (0.004, 0.012, 0.02)[size]
    env = np.minimum(1, t / att) * np.exp(-t * (14, 4.5, 2.2)[size])
    hiss = noise * env
    body = lowpass(noise, (0.25, 0.08, 0.04)[size]) * np.exp(-t * (20, 6, 2.5)[size]) * (0.5, 2.5, 4.0)[size]
    bub = bubbles((8, 22, 40)[size], dur, rng, *((900, 2600), (300, 1400), (150, 900))[size], (60, 30, 18)[size])
    s = hiss * (0.6, 0.5, 0.5)[size] + body + bub * (0.35, 0.25, 0.2)[size]
    if size == 2:
        # the column falls back: a second, softer wash
        t2 = np.clip(t - 0.55, 0, None)
        s += lowpass(rng.standard_normal(len(t)), 0.3) * np.minimum(1, t2 / 0.1) * np.exp(-t2 * 2.0) * (t > 0.55) * 0.8
    fade = np.minimum(1, (dur - t) / 0.05)
    return s * fade

def main():
    fx = os.path.join(ROOT, 'sprites', 'fx'); os.makedirs(fx, exist_ok=True)
    ring_png(os.path.join(fx, 'water_ring.png'))
    foam_png(os.path.join(fx, 'water_foam.png'))
    snd = os.path.join(ROOT, 'sound', 'water'); os.makedirs(snd, exist_ok=True)
    for i in range(4):
        write_wav(os.path.join(snd, 'bullet%d.wav' % (i + 1)), splash(10 + i, 0))
    for i in range(3):
        write_wav(os.path.join(snd, 'body%d.wav' % (i + 1)), splash(20 + i, 1))
    for i in range(2):
        write_wav(os.path.join(snd, 'blast%d.wav' % (i + 1)), splash(30 + i, 2))
    print('ok')

if __name__ == '__main__':
    main()
