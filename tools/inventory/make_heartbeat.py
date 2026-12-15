"""Synthesise sound/player/heartbeat.wav: one 'lub-dub', 22050 Hz mono 16-bit.
The client plays it once per beat; timing matches screen_fx.cpp (lub at 0.04 s, dub at 0.21 s, then silence).
usage: python make_heartbeat.py <out.wav>"""
import sys, wave, numpy as np

SR = 22050
dur = 0.5
t = np.arange(int(SR * dur)) / SR
rng = np.random.default_rng(7)

def thump(t0, f0, f1, decay, gain):
    x = np.clip(t - t0, 0, None)
    on = (t >= t0).astype(float)
    # pitch falls quickly: the chest wall
    freq = f1 + (f0 - f1) * np.exp(-x / 0.03)
    phase = 2 * np.pi * np.cumsum(freq) / SR
    env = (1 - np.exp(-x / 0.004)) * np.exp(-x / decay) * on
    body = np.sin(phase) * env
    # a soft, low-passed knock on top
    n = rng.standard_normal(len(t))
    k = np.exp(-np.arange(0, 60) / 12.0); k /= k.sum()
    knock = np.convolve(n, k, mode="same") * np.exp(-x / 0.012) * on * 0.6
    return gain * (body + knock)

# lub: deeper and longer; dub: shorter, a little higher and softer
sig = thump(0.04, 90, 45, 0.09, 1.0) + thump(0.21, 120, 60, 0.055, 0.6)
# muffled, as if heard from inside
k = np.exp(-np.arange(0, 40) / 6.0); k /= k.sum()
sig = np.convolve(sig, k, mode="same")
sig *= 0.85 / np.max(np.abs(sig))
fade = np.ones_like(sig); fade[-int(0.05 * SR):] = np.linspace(1, 0, int(0.05 * SR))
pcm = (sig * fade * 32767).astype(np.int16)

with wave.open(sys.argv[1], "wb") as w:
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes(pcm.tobytes())
