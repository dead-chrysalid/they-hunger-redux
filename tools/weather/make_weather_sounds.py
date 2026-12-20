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

def rain(seconds, rng, indoor):
    n = int(seconds * SR)
    hiss = rng.standard_normal(n)
    if indoor:
        body = lp(hiss, 0.05, 2) * 3.0                       # a muffled roar through the roof
    else:
        body = hp(lp(hiss, 0.55), 0.02) * 0.9 + lp(hiss, 0.12) * 0.6
    # drops: tiny clicks, many of them
    drops = np.zeros(n)
    count = int(seconds * (180 if indoor else 900))
    for _ in range(count):
        p = rng.integers(0, n - 400)
        L = rng.integers(40, 260 if not indoor else 400)
        env = np.exp(-np.arange(L) / (L / 5.0))
        f = rng.uniform(1500, 6000) if not indoor else rng.uniform(150, 700)
        drops[p:p + L] += np.sin(2 * np.pi * f * np.arange(L) / SR) * env * rng.uniform(0.1, 1.0)
    if indoor:
        drops = lp(drops, 0.2)
    # slow swells
    t = np.arange(n) / SR
    swell = 0.85 + 0.15 * np.sin(2 * np.pi * t / seconds * 2) * np.sin(2 * np.pi * t / seconds * 3 + 1)
    x = (body + drops * (0.5 if indoor else 0.35)) * swell
    return seamless(norm(x, 0.8), 0.8)

def drops_layer(n, rng, per_sec, fmin, fmax, lmin, lmax, amp=(0.1, 1.0)):
    out = np.zeros(n)
    for _ in range(int(n / SR * per_sec)):
        p = rng.integers(0, n - lmax - 1)
        L = rng.integers(lmin, lmax)
        env = np.exp(-np.arange(L) / (L / 5.0))
        f = rng.uniform(fmin, fmax)
        out[p:p + L] += np.sin(2 * np.pi * f * np.arange(L) / SR) * env * rng.uniform(*amp)
    return out

def soft_rain(seconds, rng, roof):
    """steady light rain: the patter of single drops over a gentle hiss"""
    n = int(seconds * SR)
    hiss = rng.standard_normal(n)
    if roof:
        knocks = lp(drops_layer(n, rng, 45, 120, 420, 200, 700), 0.25)
        return seamless(norm(knocks + lp(hiss, 0.04, 2) * 0.4, 0.6), 0.5)
    body = hp(lp(hiss, 0.35), 0.03) * 0.35
    patter = drops_layer(n, rng, 260, 900, 4200, 60, 380)
    # leaves: soft pats, a short noise burst each
    pats = np.zeros(n)
    for _ in range(int(seconds * 70)):
        q = rng.integers(0, n - 600)
        L = rng.integers(150, 550)
        pats[q:q + L] += lp(rng.standard_normal(L), 0.3) * np.exp(-np.arange(L) / (L / 4.0)) * rng.uniform(0.2, 1.0)
    x = body + patter * 0.55 + pats * 0.5
    return seamless(norm(x, 0.7), 0.6)

def drizzle(seconds, rng):
    """drizzle: hardly a sound, a fine airy hiss and now and then a drip"""
    n = int(seconds * SR)
    hiss = hp(lp(rng.standard_normal(n), 0.6), 0.15) * 0.25
    t = np.arange(n) / SR
    hiss *= 0.75 + 0.25 * np.sin(2 * np.pi * t / seconds * 3)
    drips = drops_layer(n, rng, 3.5, 1400, 3200, 900, 2600, (0.3, 1.0))
    return seamless(norm(hiss + drips * 0.6, 0.5), 0.6)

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
    write('wind_storm.wav', wind(10.0, rng), loop=True)
    thunder_from_recording()
    print('ok')

if __name__ == '__main__':
    main()
