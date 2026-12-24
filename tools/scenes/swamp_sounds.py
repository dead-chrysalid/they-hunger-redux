"""Sounds of the mosquito control station, made of recordings that are in the game already:

    python swamp_sounds.py GAME_FOLDER OUTPUT_FOLDER        (work/lighting, mapsrc/ep1swamp/files/HungerRedux/sound/swamp)

The result is made of files of the mod: private content repository.
"""
import sys
import wave
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from sounds import RATE, hiss, ringing, save, shape, time        # noqa: E402


def load(path):
    w = wave.open(str(path))
    raw = np.frombuffer(w.readframes(w.getnframes()), {1: np.uint8, 2: '<i2'}[w.getsampwidth()]).astype(float)
    x = (raw - 128) / 128 if w.getsampwidth() == 1 else raw / 32768
    x = x.reshape(-1, w.getnchannels()).mean(1)
    n = int(len(x) * RATE / w.getframerate())
    return np.interp(np.linspace(0, len(x) - 1, n), np.arange(len(x)), x)


def played(x, speed):
    """the recording in a loop, with a speed for every sample"""
    return np.interp(np.cumsum(speed) % len(x), np.arange(len(x) + 1), np.r_[x, x[0]])


def main(game, out):
    mod, hl = game / 'HungerRedux/sound', game / 'valve/sound'
    diesel, wings = load(mod / 'thambs/diesel.wav'), load(mod / 'mosquito/wings_loop.wav')
    spark = [load(hl / f'buttons/spark{i}.wav') for i in range(1, 7)]
    zap = [load(hl / f'debris/zap{i}.wav') for i in range(1, 9)]
    r = np.random.default_rng(4)

    # the generator starts: three pulls that die, the fourth catches and runs up unevenly
    t = time(6.0)
    speed, loud = np.zeros(len(t)), np.zeros(len(t))
    for at in (0.1, 1.0, 1.9):
        k = np.clip(t - at, 0, None)
        on = (t > at) & (t < at + .7)
        speed[on] = (.75 * np.exp(-k * 3.2))[on]
        loud[on] = (.8 * np.minimum(k * 25, 1) * np.exp(-k * 3.6))[on]
    k = t - 2.9
    on = k > 0
    speed[on] = (.35 + .65 * (1 - np.exp(-k * 1.1)) + .07 * np.sin(k * 9) * np.exp(-k * .8))[on]
    loud[on] = np.minimum(.4 + k * .5, 1)[on]
    start = played(diesel, speed) * loud
    save(out / 'gen_start.wav', start)
    # and runs: some misfires, so that the loop is not a tone. A whole number of turns, for a loop without a click
    turns = 9
    n = turns * len(diesel)
    wobble = 1 + .025 * np.sin(2 * np.pi * np.arange(n) / n * 3)
    run = played(diesel, wobble / wobble.mean())
    for at in r.integers(0, n - 3000, 5):
        run[at:at + 1800] *= 1 - .55 * np.hanning(1800)
    save(out / 'gen_loop.wav', run, loop=True)

    # the lamp: transformer, and gas that crackles in the tubes
    t = time(3.0)
    hum = sum(a * np.sin(2 * np.pi * 120 * m * t + m) for m, a in ((1, 1), (2, .7), (3, .28), (4, .35), (6, .16), (9, .08)))
    hum *= 1 + .12 * np.sin(2 * np.pi * t * 2 / 3) + .06 * np.sin(2 * np.pi * t * 7 / 3)
    fizz = shape(hiss(len(t), 8), (0, 0), (1800, 0), (3500, .5), (7000, 1), (11025, .4)) * (.5 + .5 * np.sign(np.sin(2 * np.pi * 120 * t))) * .35
    save(out / 'lamp_hum.wav', hum + fizz, loop=True, peak=.6)
    # full power: a relay falls in, then every tube lights
    t = time(2.4)
    on = ringing(t, (62, 1.6, 7), (143, .8, 11), (890, .35, 26), (2310, .2, 40)) + .8 * hiss(len(t), 3) * np.exp(-t * 90)
    for i, at in enumerate((.12, .3, .43, .7, .8, .95, 1.25, 1.4)):
        s = spark[i % 6]
        a = int(at * RATE)
        m = min(len(s), len(t) - a)
        on[a:a + m] += s[:m] * (.5 + .4 * r.random())
    on += np.interp(t, (0, .3, 1.8, 2.4), (0, .1, .5, .0)) * np.sin(2 * np.pi * 120 * t + .7 * np.sin(2 * np.pi * 240 * t))
    save(out / 'lamp_on.wav', on, peak=.95)

    # a mosquito in the arc: the crack, the body that boils and pops, the wings that stop
    for i in range(3):
        t = time(1.1)
        x = np.zeros(len(t))
        crack = hiss(len(t), 20 + i) * np.exp(-t * 70) * 1.6
        s = zap[(i * 3 + 1) % 8]
        x[:min(len(s), len(x))] += s[:len(x)] * 1.1
        arc = shape(hiss(len(t), 30 + i), (0, 0), (300, .2), (1500, 1), (6000, .8), (11025, .2)) * (np.abs(np.sin(2 * np.pi * 60 * t)) > .55) * np.exp(-t * 4.5)
        for at in r.uniform(.12, .8, 7):
            a = int(at * RATE)
            m = min(500, len(x) - a)
            x[a:a + m] += hiss(m, int(at * 1e4)) * np.exp(-np.arange(m) / 45) * .7
        fall = played(wings, np.interp(t, (0, .5), (1.5, .25))) * np.exp(-t * 7) * .8
        save(out / f'zap{i + 1}.wav', x + crack + arc * .8 + fall, peak=.95)

    # the swarm, far away: many wings, none in step
    n = 4 * RATE
    swarm = np.zeros(n)
    for i in range(14):
        loops = max(1, round(n / len(wings) * r.uniform(.55, 1.05) * 2))        # whole loops: no seam
        swarm += np.roll(played(wings, np.full(n, loops * len(wings) / n)), r.integers(n)) * r.uniform(.4, 1) * (1 + .5 * np.sin(2 * np.pi * (np.arange(n) / n * r.integers(1, 4) + r.random())))
    save(out / 'swarm.wav', shape(swarm, (0, 0), (120, .5), (500, 1), (1800, .5), (5000, .08), (11025, 0)), loop=True, peak=.7)

    # an egg opens
    t = time(.9)
    flesh = load(hl / 'debris/bustflesh1.wav')
    x = ringing(t, (310, .5, 22), (740, .3, 30)) + hiss(len(t), 12) * np.exp(-t * 60)
    x[:min(len(flesh), len(x))] += flesh[:len(x)] * 1.2
    x += played(wings, np.interp(t, (0, .25, .9), (.05, .3, 1.2))) * np.interp(t, (0, .2, .7, .9), (0, .1, .8, 0))
    save(out / 'hatch.wav', x)


if __name__ == '__main__':
    main(Path(sys.argv[1]), Path(sys.argv[2]))
