"""The sounds of the car, made the way they come about in a real one. Used by sounds.py.

An engine is a row of pushes, each cylinder a little different, that go through a long pipe with a pot at its end and make
a whole car hum; between them hiss, chain and valves. A starter is a small motor on a toothed wheel that has to push
one cylinder after another over its compression: how fast it turns is worked out step by step. Keys and levers are short
knocks on small and big pieces of metal. What sounds here are always many resonances close to each other: a few
clean ones sound like a toy.
"""
import numpy as np

RATE = 22050


def rand(seed):
    return np.random.default_rng(seed)


def body(seconds, seed, count, low, high, decay, *weights, slope=0.0):
    """The answer of a thing to a knock: `count` resonances between low and high. decay: (seconds at low, seconds at high).
    weights: (frequency, gain), between them in a straight line over the octaves"""
    r, t = rand(seed), np.arange(int(RATE * seconds)) / RATE
    f = np.exp(r.uniform(np.log(low), np.log(high), count))
    k = np.log(f / low) / np.log(high / low)
    d = decay[0] * (decay[1] / decay[0]) ** k * r.uniform(.6, 1.5, count)
    g = r.normal(0, 1, count) * 2 ** (slope * np.log2(f / low))
    if weights:
        g *= np.interp(np.log(f), [np.log(w[0]) for w in weights], [w[1] for w in weights])
    out = np.zeros(len(t))
    for a, b, c, p in zip(f, g, d, r.uniform(0, 2 * np.pi, count)):
        out += b * np.exp(-t / c) * np.sin(2 * np.pi * a * t + p)
    out *= np.clip(t / .0004, 0, 1)
    return out / np.sqrt((out ** 2).sum())


def through(x, answer, around=False):
    n = len(x) if around else len(x) + len(answer) - 1
    if around and len(answer) > n:
        answer = answer[:n]
    return np.fft.irfft(np.fft.rfft(x, n) * np.fft.rfft(answer, n), n)[:len(x)]


def band(x, *points):
    f = np.fft.rfftfreq(len(x), 1 / RATE)
    return np.fft.irfft(np.fft.rfft(x) * np.interp(np.log(f + 1), [np.log(p[0] + 1) for p in points], [p[1] for p in points]), len(x))


def level(x):
    return x / max(x.std(), 1e-9)


def squeeze(x, hard):
    """like a small room and a tired ear: loud things are pressed together"""
    x = band(x, (0, 0), (18, 0), (34, 1))
    return np.tanh(x / x.std() * hard) / hard


# --- the engine ---------------------------------------------------------------------------------------

CYLINDER = np.array([0, .10, -.13, .05, -.07, .11])     # none is like the other: that is what makes it an old one


def firing(n, beats, load, seed, uneven, around):
    """the pressure in the pipe, and how strong the engine breathes at each moment"""
    r = rand(seed)
    push, breath = np.zeros(n), np.zeros(n)
    k = np.arange(int(RATE * .03)) / RATE
    for i, b in enumerate(beats):
        l = load[i] if np.ndim(load) else load
        g = (1 + CYLINDER[i % 6] * uneven * 3 + r.normal(0, .10 * uneven + .03)) * (.55 + .45 * l)
        late = r.normal(0, .0007 * uneven)
        rise, fall = .0011 - .0004 * l, .0046 - .0014 * l
        wave = (1 - np.exp(-k / rise)) * np.exp(-k / fall)
        wave -= .34 * np.exp(-((k - .013) / .004) ** 2)              # what comes back when the valve closes
        a = int(b + late * RATE)
        for target, w in ((push, wave * g), (breath, np.exp(-((k - .005) / .005) ** 2) * g)):
            at = a + np.arange(len(k))
            if around:
                np.add.at(target, at % n, w)
            else:
                ok = (at >= 0) & (at < n)
                np.add.at(target, at[ok], w[ok])
    return push, breath


def pipe(x, around):
    """three metres of pipe with a pot: every push comes back a few times, upside down and duller"""
    out, now = x.copy(), x
    for turn, (ms, keep) in enumerate(((16.8, -.52), (16.8, -.5), (16.8, -.46), (16.8, -.4))):
        s = int(ms * RATE / 1000)
        now = np.roll(now, s) if around else np.concatenate([np.zeros(s), now[:-s]])
        now = keep * band(now, (0, 1), (150, 1), (500, .55), (1500, .12), (6000, 0))
        out = out + now
    return out


def engine(n, beats, load=0.0, seed=1, uneven=1.0, around=True):
    """heard from the driver's seat, behind the wall. load: 0 it only turns, 1 uphill"""
    push, breath = firing(n, beats, load, seed, uneven, around)
    r = rand(seed + 50)
    l = float(np.mean(load))
    blow = pipe(push, around) + .10 * breath * r.standard_normal(n)
    car = body(.2, 11, 170, 38, 1400, (.03, .007), (38, .3), (62, .7), (95, 1.0), (170, 1.0), (320, .8), (600, .5), (900, .3), (1400, .1))
    block = body(.09, 12, 160, 300, 5200, (.012, .003), (300, .5), (700, 1), (1500, .8), (2600, .45), (5200, .12))
    deep = through(blow, car, around)
    # the block itself: each push knocks on it, softly, and never twice the same way
    knock = np.diff(push, prepend=push[-1] if around else 0) * (1 + .5 * r.standard_normal(n))
    hard = through(knock, block, around)
    ticks = np.zeros(n)
    for i, b in enumerate(beats):
        for shift in (.21, .43, .62, .85):
            a = int(b + (shift + r.normal(0, .02)) * RATE * .02) % n
            ticks[a] += r.uniform(.2, 1) * (1.6 if (i + int(shift * 10)) % 6 == 2 else 1)
    valves = through(ticks, body(.05, 13, 120, 1300, 7500, (.004, .0012)), around)
    chain = band(r.standard_normal(n), (0, 0), (260, .1), (700, .8), (1500, 1), (3200, .5), (8000, .1)) * (1 + .5 * level(breath))
    hum = band(r.standard_normal(n), (0, 0), (35, .4), (75, 1), (190, .7), (420, .3), (900, .05)) * (1 + .3 * level(breath))
    out = level(deep) + (.30 + .16 * l) * level(hard) + .075 * level(valves) + (.15 + .07 * l) * level(chain) + .30 * level(hum)
    # what the floor and the wall let through, and what small speakers can play
    out = band(out, (0, 0), (28, .1), (50, .5), (90, .95), (180, 1.0), (400, 1.1), (900, 1.35), (2000, 1.5), (4000, 1.0), (9000, .5))
    return squeeze(out, .75)


def idle():
    """about 560 turns a minute, a little too rich: now and then it nearly dies"""
    cycles, n = 18, int(RATE * 18 * 2 / (560 / 60))
    r = rand(3)
    gap = 1 + .035 * np.sin(np.arange(cycles * 6) / 6 / cycles * 2 * np.pi * 2) + r.normal(0, .012, cycles * 6)
    for miss in (31, 32, 77):
        gap[miss] *= 1.12
    beats = np.cumsum(gap / gap.sum() * n) - gap[0]
    x = engine(n, beats, 0.0, 1, 1.5)
    slow = np.interp(np.arange(n), beats, np.sin(np.arange(cycles * 6) / 6 / cycles * 2 * np.pi * 2) * .12, period=n)
    return x * (1 + slow)


def pulling():
    """1500 turns a minute with the foot on the pedal"""
    cycles = 40
    n = int(RATE * cycles * 2 / (1500 / 60))
    r = rand(4)
    gap = 1 + r.normal(0, .008, cycles * 6)
    x = engine(n, np.cumsum(gap / gap.sum() * n) - gap[0], .8, 2, .8)
    t = np.arange(n) / RATE
    # the teeth of the gearbox sing under it
    teeth = np.zeros(n)
    for h, g in ((1, 1), (2, .5), (3, .22)):
        f = round(388 * h * n / RATE) * RATE / n
        teeth += g * np.sin(2 * np.pi * f * t + .5 * np.sin(2 * np.pi * round(25 * n / RATE) * t * RATE / n))
    return x + .035 * teeth


# --- starting it ---------------------------------------------------------------------------------------

def cranking(seconds, stop, seed, weak=0.0):
    """A motor of a horsepower turns a cold engine through a toothed wheel. Returns its sound, and when each cylinder is over the top"""
    n, r = int(RATE * seconds), rand(seed)
    step = 1 / RATE
    turn, speed, wheel = .35, 0.0, 0.0                  # of the engine: turns, turns a second
    teeth, brush, over, tops = np.zeros(n), np.zeros(n), np.zeros(n), []
    last = 0
    for i in range(n):
        t = i * step
        on = .05 < t < stop
        phase = (turn * 3) % 1                          # three compressions each turn
        press = 28 * max(np.sin(np.pi * phase), 0) ** 3 * np.sign(.58 - phase) * (1 if phase < .58 else .5)
        pull = (34 - 9.5 * speed - weak * t * 5) if on else 0
        speed = max(speed + step * (pull - press - 3.2 - 1.2 * speed) * 1.15, 0 if on else speed * .9992 - step * 5, 0)
        turn += speed * step
        wheel = turn * 112                              # teeth of the flywheel
        if int(wheel) != last:
            last = int(wheel)
            teeth[min(i + int(abs(r.normal(0, 9))), n - 1)] += r.uniform(.2, 1.6) * min(speed / 2, 1.3) * (1.35 if last % 9 == 0 else 1)
        brush[i] = speed
        over[i] = max(np.sin(np.pi * phase), 0) ** 6
        if int(turn * 3 + .42) != int((turn - speed * step) * 3 + .42):
            tops.append(i)
    grind = through(teeth, body(.05, 21, 150, 380, 6500, (.009, .002), (380, .7), (800, 1), (1700, .9), (3200, .55), (6500, .15)))
    tone = np.sin(2 * np.pi * np.cumsum(brush * 112) / RATE + 60 * band(r.standard_normal(n), (0, 0), (20, 1), (60, 0)))
    winding = band(r.standard_normal(n), (0, 0), (300, .3), (900, 1), (2400, .7), (6000, .15)) * brush
    chuff = through(np.diff(over, prepend=0) * (brush > .02), body(.3, 22, 70, 42, 420, (.05, .02), (42, .8), (80, 1), (160, .7), (420, .2)))
    labour = brush / max(brush.max(), 1e-6)
    out = level(grind) + .10 * level(tone * labour) + .55 * level(winding) + .95 * level(chuff)
    # rr - rr - rr: loud when it gets over the top, choked before it
    out *= np.clip(labour * 1.25 - .18, 0, 1) ** 1.5
    # the relay throws the pinion in, and it falls back
    clack = body(.16, 23, 90, 130, 6000, (.03, .003), (130, 1), (400, .9), (1500, .6), (6000, .2))
    for at, g in ((.02, 6.5), (stop + .03, 4.0), (stop + .12, 1.8)):
        a = int(at * RATE)
        m = min(len(clack), n - a)
        if m > 0:
            out[a:a + m] += clack[:m] * g * 9
    return out, tops


def starter():
    """it turns, slower and slower, and does not start"""
    out, tops = cranking(2.1, 1.35, 31, 1.5)
    # one cylinder pops once: hope
    a = tops[min(4, len(tops) - 1)]
    pop = engine(len(out), [a, a + int(.05 * RATE)], .2, 5, 1, False)
    e = np.interp(np.arange(len(out)), [a, a + 200, a + int(.3 * RATE)], [0, 1, 0])
    return fade(squeeze(out, .6) + .55 * level(pop) * e, .12)


def start():
    """it turns, coughs, catches, runs up and falls back into its idle"""
    seconds = 4.2
    out, tops = cranking(seconds, 1.12, 32)
    n = len(out)
    beats, load, at = [], [], tops[3] / RATE
    speed = 260.0
    r = rand(33)
    while at < seconds + .1:
        beats.append(int(at * RATE))
        t = at - tops[3] / RATE
        if t < .5:                                      # some fire, some do not
            speed = 270 + 480 * t + r.normal(0, 40)
            load.append(r.choice([.1, .9, 1.0]))
        else:                                           # up, and down again
            speed = 560 + 1150 * np.exp(-((t - 1.05) / .42) ** 2) + 90 * np.exp(-((t - 2.1) / .3) ** 2)
            load.append(float(np.clip(.9 - abs(t - .85), 0, 1)))
        at += 60 / speed / 3 * (1 + r.normal(0, .02))
    run = level(engine(n, beats, np.array(load), 6, 1.2, False))
    t = np.arange(n) / RATE
    a = tops[3] / RATE
    swell = np.interp(t, [a - .01, a + .02, a + .5, a + 1.0, a + 1.5, a + 2.3], [0, .8, 1.0, 1.55, 1.05, .8])
    return fade(squeeze(out, .6) * 1.05 + run * swell, .5)


def fade(x, seconds):
    k = int(RATE * seconds)
    x = x.copy()
    x[-k:] *= np.linspace(1, 0, k) ** 1.5
    return x


# --- small metal ------------------------------------------------------------------------------------------

def knocks(seconds, events, seed, noise=.0):
    """events: (when, gain, kind). kinds: pin, ring, lock, box, rod"""
    kinds = {'pin': dict(count=40, low=2100, high=9500, decay=(.004, .0015)),
             'ring': dict(count=16, low=2600, high=9800, decay=(.05, .02)),
             'lock': dict(count=90, low=190, high=6500, decay=(.016, .002)),
             'box': dict(count=110, low=70, high=3800, decay=(.045, .003)),
             'rod': dict(count=70, low=240, high=5200, decay=(.03, .003))}
    n, r = int(RATE * seconds), rand(seed)
    out = np.zeros(n)
    for i, (at, gain, kind) in enumerate(events):
        x = body(.2, seed * 100 + i, slope=-.35 if kind in ('box', 'lock', 'rod') else -.1, **kinds[kind])
        # nothing hits only once
        hit = np.zeros(len(x))
        for _ in range(3):
            hit[int(r.exponential(.0016) * RATE)] += r.uniform(.3, 1)
        x = through(hit, x) * gain
        a = int(at * RATE)
        m = min(len(x), n - a)
        out[a:a + m] += x[:m]
    if noise:
        out += noise * band(r.standard_normal(n), (0, 0), (900, .3), (3000, 1), (7000, .6)) * np.interp(np.arange(n) / RATE, [e[0] for e in events] + [seconds], [abs(e[1]) for e in events] + [0]) * .02
    return squeeze(out, .16)


def key():
    """turned in the lock: the ring jingles, two pins, the click of the contact"""
    return knocks(.62, [(.0, .30, 'pin'), (.028, .22, 'ring'), (.055, .34, 'pin'), (.105, .5, 'pin'), (.150, 1.5, 'lock'), (.158, .6, 'pin'), (.205, .16, 'ring'), (.262, .55, 'lock'),
                        (.33, .12, 'ring'), (.41, .07, 'ring')], 41, .8)


def button():
    """a knob of the radio: one small click with its spring"""
    return knocks(.25, [(.0, .5, 'pin'), (.012, 1.0, 'lock'), (.07, .3, 'lock')], 42)


def shift():
    """the lever: out of its place, across, and in, with the long rod below it"""
    return knocks(.95, [(.0, .35, 'rod'), (.03, .8, 'lock'), (.09, .3, 'rod'), (.27, .35, 'rod'), (.30, .3, 'pin'), (.42, 1.1, 'rod'), (.445, 2.3, 'box'), (.475, .6, 'rod'), (.52, .35, 'box'), (.6, .2, 'rod')], 43, 1.2)
