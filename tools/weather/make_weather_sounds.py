"""Weather sounds: rain loops, thunder, storm wind.
Writes HungerRedux/sound/weather/*.wav into the content repo. Loops carry a cue point, which is
what makes GoldSrc/Xash loop a sample.

Rain and wind are synthesized. Thunder is cut from a recording (sound/weather/source/
thunder-sound-effect.mp3) with ffmpeg: close claps, distant rolls (slower, low-passed, echoing),
and muffled ones for indoors."""
import os, struct, subprocess, wave
import numpy as np

ROOT = os.path.join(os.path.dirname(__file__), '..', '..', 'repos', 'content', 'HungerRedux', 'sound', 'weather')
SR = 22050

def onepole(x, a):
    # y[n] = y[n-1] + a (x[n] - y[n-1]), vectorised by blocks via lfilter-free recursion
    y = np.empty_like(x); acc = 0.0
    for i in range(0, len(x), 4096):
        blk = x[i:i + 4096]
        out = np.empty_like(blk)
        for j, v in enumerate(blk):
            acc += a * (v - acc); out[j] = acc
        y[i:i + 4096] = out
    return y

def lp(x, a, passes=1):
    for _ in range(passes):
        x = onepole(x, a)
    return x

def hp(x, a):
    return x - lp(x, a)

def norm(x, peak=0.9):
    return x / max(1e-9, np.abs(x).max()) * peak

def write(name, x, loop=False):
    os.makedirs(ROOT, exist_ok=True)
    pcm = (np.clip(x, -1, 1) * 32767).astype('<i2').tobytes()
    path = os.path.join(ROOT, name)
    with wave.open(path, 'wb') as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(SR); w.writeframes(pcm)
    if loop:
        # append a cue chunk at sample 0: the engine loops the whole sample
        data = open(path, 'rb').read()
        cue = b'cue ' + struct.pack('<I', 28) + struct.pack('<I', 1) + struct.pack('<II4sIII', 1, 0, b'data', 0, 0, 0)
        riff_size = len(data) - 8 + len(cue)
        data = data[:4] + struct.pack('<I', riff_size) + data[8:] + cue
        open(path, 'wb').write(data)

def seamless(x, fade):
    """crossfade the tail into the head so the loop has no seam"""
    n = int(fade * SR)
    head, tail = x[:n].copy(), x[-n:]
    w = np.linspace(0, 1, n)
    x = x[:-n].copy()
    x[:n] = head * w + tail * (1 - w)
    return x

def noise_pats(n, rng, per_sec, lmin, lmax, lp_a, amp=(0.15, 1.0)):
    """short broadband noise bursts: natural rain patter on ground/leaves/roof (no tonal sine pings)"""
    out = np.zeros(n)
    for _ in range(int(n / SR * per_sec)):
        q = rng.integers(0, n - lmax - 1)
        L = rng.integers(lmin, lmax)
        env = np.exp(-np.arange(L) / (L / 4.0))
        burst = lp(rng.standard_normal(L), lp_a) * env * rng.uniform(*amp)
        out[q:q + L] += burst
    return out

def rain(seconds, rng, indoor):
    n = int(seconds * SR)
    hiss = rng.standard_normal(n)
    if indoor:
        body = lp(hiss, 0.05, 2) * 3.0                       # a muffled roar through the roof
        pats = lp(noise_pats(n, rng, 140, 80, 320, 0.18), 0.18)
    else:
        body = hp(lp(hiss, 0.50), 0.02) * 0.9 + lp(hiss, 0.12) * 0.65
        pats = hp(noise_pats(n, rng, 420, 40, 180, 0.45), 0.04)
    # slow swells
    t = np.arange(n) / SR
    swell = 0.88 + 0.12 * np.sin(2 * np.pi * t / seconds * 2) * np.sin(2 * np.pi * t / seconds * 3 + 1)
    x = (body + pats * (0.35 if indoor else 0.25)) * swell
    return seamless(norm(x, 0.8), 0.8)

def soft_rain(seconds, rng, roof):
    """very gentle distant rain air bed (sits quietly behind spatialized 3D droplets)"""
    n = int(seconds * SR)
    hiss = rng.standard_normal(n)
    if roof:
        body = lp(hiss, 0.035, 3) * 1.6
        return seamless(norm(body, 0.45), 0.6)
    # Warm, smooth, low-passed rain air — no harsh hiss, no tonal pings
    body = hp(lp(hiss, 0.18, 2), 0.015) * 0.8 + lp(hiss, 0.06, 2) * 0.5
    t = np.arange(n) / SR
    swell = 0.92 + 0.08 * np.sin(2 * np.pi * t / seconds * 2 + 0.7)
    return seamless(norm(body * swell, 0.45), 0.7)

def drizzle(seconds, rng):
    """barely-there calm outdoor air bed for drizzle (spatialized 3D droplets do the rest)"""
    n = int(seconds * SR)
    hiss = rng.standard_normal(n)
    body = hp(lp(hiss, 0.22, 2), 0.03)
    t = np.arange(n) / SR
    body *= 0.90 + 0.10 * np.sin(2 * np.pi * t / seconds * 2)
    return seamless(norm(body, 0.35), 0.7)

def droplet_oneshot(rng, dur_ms, attack_ms, lp_a, hp_a, body_lp_a, body_mix, peak):
    """One soft, organic, non-tonal raindrop impact (leaf/soil/wood/roof pat)."""
    n = max(int(SR * dur_ms / 1000.0), 128)
    t = np.arange(n) / SR
    att = max(attack_ms / 1000.0, 0.001)
    tau = max((dur_ms / 1000.0) * 0.24, 0.003)
    env = np.minimum(1.0, t / att) * np.exp(-t / tau)
    # Fade tail smoothly to zero so there is never an end click
    tail = np.minimum(1.0, (n - 1 - np.arange(n)) / max(1.0, n * 0.15))
    env *= tail
    noise = rng.standard_normal(n)
    pat = hp(lp(noise, lp_a, 2), hp_a)
    body = lp(rng.standard_normal(n), body_lp_a, 2)
    x = (pat + body * body_mix) * env
    return norm(x, peak)

def write_droplets(rng):
    # 6 soft raindrop variants: gentle pats on leaves, wet grass, damp earth, wood
    soft_specs = [
        (36, 2.2, 0.24, 0.04, 0.07, 0.55, 0.55),  # soft leaf pat
        (28, 1.8, 0.30, 0.05, 0.09, 0.40, 0.52),  # light damp soil pat
        (42, 2.8, 0.18, 0.03, 0.06, 0.65, 0.50),  # warm muffled bush pat
        (24, 1.5, 0.34, 0.06, 0.10, 0.30, 0.48),  # crisp-soft wet pavement tick
        (32, 2.4, 0.22, 0.04, 0.08, 0.50, 0.52),  # gentle wood/bark pat
        (38, 2.6, 0.26, 0.04, 0.06, 0.45, 0.50),  # soft foliage pat
    ]
    for i, sp in enumerate(soft_specs, 1):
        write(f'drop_soft{i}.wav', droplet_oneshot(rng, *sp), loop=False)

    # 6 drizzle variants: ultra-delicate, tiny, calming micro-pats
    drizzle_specs = [
        (22, 1.8, 0.32, 0.07, 0.10, 0.25, 0.42),
        (18, 1.5, 0.38, 0.09, 0.11, 0.20, 0.40),
        (26, 2.2, 0.26, 0.06, 0.08, 0.30, 0.42),
        (20, 1.6, 0.35, 0.08, 0.09, 0.22, 0.38),
        (24, 2.0, 0.28, 0.07, 0.09, 0.28, 0.40),
        (16, 1.4, 0.40, 0.10, 0.12, 0.18, 0.38),
    ]
    for i, sp in enumerate(drizzle_specs, 1):
        write(f'drop_drizzle{i}.wav', droplet_oneshot(rng, *sp), loop=False)

    # 4 cozy muted roof tap variants (for soft rain overhead)
    roof_specs = [
        (46, 3.0, 0.10, 0.015, 0.04, 0.85, 0.55),
        (38, 2.5, 0.12, 0.020, 0.05, 0.75, 0.52),
        (52, 3.5, 0.08, 0.012, 0.035, 0.90, 0.55),
        (42, 2.8, 0.11, 0.018, 0.045, 0.80, 0.50),
    ]
    for i, sp in enumerate(roof_specs, 1):
        write(f'drop_roof{i}.wav', droplet_oneshot(rng, *sp), loop=False)

def thunder(rng, close):
    dur = 7.5 if close else 6.0
    n = int(dur * SR)
    t = np.arange(n) / SR
    noise = rng.standard_normal(n)
    # the rumble: brown-ish noise under a chain of rolling swells
    rumble = lp(noise, 0.006 if close else 0.004, 3)
    rumble = norm(rumble)
    swells = np.zeros(n)
    at = 0.0 if close else rng.uniform(0.1, 0.4)
    while at < dur - 1.0:
        amp = rng.uniform(0.4, 1.0) * np.exp(-at / (2.5 if close else 2.0))
        width = rng.uniform(0.3, 1.1)
        swells += amp * np.exp(-((t - at - width) / width) ** 2)
        at += rng.uniform(0.25, 0.9)
    env = np.minimum(1, t / (0.02 if close else 0.4)) * np.exp(-t / (2.6 if close else 2.2))
    x = rumble * (0.35 + swells) * env
    if close:
        # the crack: a bright tearing burst, then its echo
        crack_env = np.exp(-t / 0.09) * (t < 0.6)
        crack = hp(noise, 0.25) * crack_env * 1.4
        crackle = hp(noise * (rng.random(n) < 0.02), 0.3) * np.exp(-t / 0.35) * 2.0
        echo = np.roll(crack, int(0.21 * SR)) * 0.35
        x = x * 1.4 + crack + crackle + echo
    fade = np.minimum(1, (dur - t) / 0.6)
    x = norm(x * fade)
    if close:
        x = np.tanh(x * 4.0) / np.tanh(4.0)  # the rumble up under the crack
    return norm(x, 0.95 if close else 0.8)

def wind(seconds, rng):
    n = int(seconds * SR)
    t = np.arange(n) / SR
    noise = rng.standard_normal(n)
    low = lp(noise, 0.02, 2)
    mid = lp(hp(noise, 0.05), 0.15)
    gust = 0.6 + 0.4 * np.sin(2 * np.pi * t / seconds * 2 + 0.5) * np.sin(2 * np.pi * t / seconds * 3)
    howl = np.zeros(n)
    for f0 in (180.0, 260.0, 410.0):
        f = f0 * (1 + 0.15 * np.sin(2 * np.pi * t / seconds * 2 + f0))
        howl += np.sin(np.cumsum(2 * np.pi * f / SR)) * lp(np.abs(noise), 0.003) * 0.6
    x = norm(low) * 0.8 + norm(mid) * 0.35 * gust + howl * 0.12 * gust
    return seamless(norm(x * gust, 0.8), 1.0)

THUNDER = [
    # name, ffmpeg filters before the fade-out
    ('thunder_close1', 'volume=1.0'),
    ('thunder_close2', 'asetrate=44100*0.9,aresample=44100,volume=1.1'),
    ('thunder_close3', 'asetrate=44100*0.82,aresample=44100,aecho=0.8:0.6:180|400:0.35|0.2,volume=1.1'),
    ('thunder_far1', 'asetrate=44100*0.86,aresample=44100,lowpass=f=700,lowpass=f=700,afade=t=in:d=0.35,aecho=0.8:0.7:300|700:0.4|0.25,volume=1.6'),
    ('thunder_far2', 'asetrate=44100*0.76,aresample=44100,lowpass=f=500,lowpass=f=500,afade=t=in:d=0.6,aecho=0.8:0.7:450|900:0.4|0.3,volume=1.8'),
    ('thunder_far3', 'asetrate=44100*0.94,aresample=44100,lowpass=f=900,afade=t=in:d=0.25,aecho=0.8:0.6:250:0.4,volume=1.5'),
    ('thunder_muffled1', 'asetrate=44100*0.9,aresample=44100,lowpass=f=260,lowpass=f=260,lowpass=f=260,volume=2.6'),
    ('thunder_muffled2', 'asetrate=44100*0.78,aresample=44100,lowpass=f=200,lowpass=f=200,lowpass=f=200,afade=t=in:d=0.3,volume=2.8'),
]

def thunder_from_recording():
    src = os.path.join(ROOT, 'source', 'thunder-sound-effect.mp3')
    for name, f in THUNDER:
        subprocess.run(['ffmpeg', '-v', 'error', '-y', '-ss', '0.45', '-i', src, '-ac', '1',
                        '-af', f + ',afade=t=out:st=5.6:d=0.9,alimiter=limit=0.95',
                        '-ar', '44100', '-c:a', 'pcm_s16le', os.path.join(ROOT, name + '.wav')], check=True)

def main():
    rng = np.random.default_rng(2026)
    out = rain(8.0, rng, False)
    write('rain_out.wav', out, loop=True)
    write('rain_in.wav', rain(8.0, rng, True), loop=True)
    # rain outside heard through doors and down corridors: the hiss gone, the roar left
    far = lp(out, 0.08, 3)
    write('rain_far.wav', seamless(norm(far + 0.35 * np.roll(far, int(0.07 * SR)), 0.8), 0.5), loop=True)
    # soft rain and drizzle: their own sounds, not a quieter storm
    soft = soft_rain(8.0, rng, False)
    write('rain_soft_out.wav', soft, loop=True)
    write('rain_soft_far.wav', seamless(norm(lp(soft, 0.07, 3), 0.7), 0.5), loop=True)
    write('rain_soft_in.wav', soft_rain(8.0, rng, True), loop=True)
    write('rain_drizzle_out.wav', drizzle(10.0, rng), loop=True)
    write_droplets(rng)
    write('wind_storm.wav', wind(10.0, rng), loop=True)
    thunder_from_recording()
    print('ok')

if __name__ == '__main__':
    main()
