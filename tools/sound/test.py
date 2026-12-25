"""Is the sound right? Nobody here can hear it, so this measures.

    python tools/sound/test.py            the sound core alone: ears, walls, echo, clicks, speed. No game, a few seconds

What it asks: does it arrive earlier and louder at the near ear, is front different from behind, how much treble does a wall
take, how long is the echo and how loud, are there clicks when something moves, is cut off or changes, does it stay silent.
"""
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
RATE = 44100
VCVARS = r'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat'
FAILED = []


def check(what, good, value):
    print('ok ' if good else 'BAD', what, value, flush=True)
    if not good:
        FAILED.append(what)


def build(folder):
    bat = folder / 'build.bat'
    bat.write_text(f'@call "{VCVARS}" >nul\n@cl /nologo /O2 /W3 /D_CRT_SECURE_NO_WARNINGS "{HERE / "space_test.c"}" /Fe:"{folder / "space_test.exe"}" /Fo:"{folder / "space_test.obj"}"\n')
    r = subprocess.run(['cmd', '/c', str(bat)], capture_output=True, text=True, cwd=folder)
    if r.returncode:
        sys.exit(r.stdout + r.stderr)
    if 'warning' in r.stdout:
        print(r.stdout)
    return folder / 'space_test.exe'


class Core:
    def __init__(self, folder):
        self.folder, self.exe = folder, build(folder)

    def __call__(self, x, block=306, speakers=0, gain=1, cutoff=20000, send=0, direction=(1, 0, 0), to=None, wet=0, decay=1, bright=0.5, size=0.5,
                 under=0, echo=(0, 0), cut=0):
        np.asarray(x, np.float32).tofile(self.folder / 'in.raw')
        numbers = [len(x), block, speakers, gain, cutoff, send, *direction, *(to or direction), wet, decay, bright, size, under, *echo, cut]
        subprocess.run([str(self.exe), 'in.raw', 'out.raw', *map(str, numbers)], cwd=self.folder, check=True)
        return np.fromfile(self.folder / 'out.raw', np.float32).reshape(2, -1).astype(float)

    def speed(self, *more):
        return float(subprocess.run([str(self.exe), 'speed', *more], capture_output=True, text=True, check=True).stdout)


def db(x):
    return 20 * np.log10(np.sqrt(np.mean(np.square(x))) + 1e-12)


def band(x, low, high):
    f = np.fft.rfft(x * np.hanning(len(x)))
    hz = np.fft.rfftfreq(len(x), 1 / RATE)
    return 10 * np.log10(np.sum(np.abs(f[(hz >= low) & (hz < high)]) ** 2) / len(x) + 1e-20)


def lag(a, b, most=60):
    """by how many samples b comes later than a"""
    n = len(a) + most
    c = np.fft.irfft(np.conj(np.fft.rfft(a, 2 * n)) * np.fft.rfft(b, 2 * n))
    c = np.concatenate([c[-most:], c[:most + 1]])
    return int(np.argmax(c)) - most


def clicks(x):
    """How much sudden treble is in a sound that has none: the loudest above 6 kHz in 2 ms, against the whole"""
    f = np.fft.rfft(x)
    f[np.fft.rfftfreq(len(x), 1 / RATE) < 6000] = 0
    high = np.fft.irfft(f, len(x))[RATE // 20:-RATE // 20]
    n = 88
    return 10 * np.log10(np.max(np.convolve(high ** 2, np.ones(n) / n, 'valid')) + 1e-20) - db(x)


def core():
    rng = np.random.default_rng(1)
    noise = rng.normal(0, 0.1, RATE)
    tone = 0.3 * np.sin(2 * np.pi * 300 * np.arange(RATE) / RATE)
    with tempfile.TemporaryDirectory() as t:
        c = Core(Path(t))

        l, r = c(noise)
        check('in front: both ears the same', np.allclose(l, r), f'{db(l) - db(noise):.1f} dB against the file')
        check('in front: as loud as before', abs(db(l) - db(noise)) < 2.5, '')
        for angle in (30, 90, 150):
            a = np.radians(angle)
            l, r = c(noise, direction=(np.cos(a), np.sin(a), 0))
            later = lag(r, l)
            check(f'{angle} degrees to the right: earlier and louder right', later > 8 and db(r) > db(l) + 3, f'{later / RATE * 1000:.2f} ms, {db(r) - db(l):.1f} dB')
            l2, r2 = c(noise, direction=(np.cos(a), -np.sin(a), 0))
            check('   left is its mirror', np.allclose(l, r2) and np.allclose(r, l2), '')
        front, back, above = (c(noise, direction=d)[0] for d in ((1, 0, 0), (-1, 0, 0), (0, 0, 1)))
        check('behind: less treble than in front', band(front, 3000, 7000) - band(back, 3000, 7000) > 3, f'{band(front, 3000, 7000) - band(back, 3000, 7000):.1f} dB')
        check('behind: the same bass', abs(band(front, 50, 400) - band(back, 50, 400)) < 1, '')
        check('above is different from in front', abs(band(front, 7000, 9000) - band(above, 7000, 9000)) > 4, f'{band(above, 7000, 9000) - band(front, 7000, 9000):.1f} dB at 8 kHz')

        l, r = c(noise, speakers=1, direction=(0, 1, 0))
        check('loudspeakers: as before, all right, no delay', db(l) < -100 and np.allclose(r, noise, atol=1e-5), f'{db(r) - db(noise):.1f} dB')
        l, r = c(noise, speakers=1, gain=0.4, direction=(0, 1, 0))
        check('loudspeakers: a quiet one twice as loud on its side, as before', abs(db(r) - db(noise * 0.8)) < 0.1, '')

        wall = c(noise, cutoff=600)[0]
        check('behind a wall: treble gone, bass stays', band(front, 3000, 9000) - band(wall, 3000, 9000) > 20 and band(front, 50, 200) - band(wall, 50, 200) < 2,
              f'-{band(front, 3000, 9000) - band(wall, 3000, 9000):.0f} dB and -{band(front, 50, 200) - band(wall, 50, 200):.1f} dB')

        for decay in (0.4, 1.2, 3.0):
            for size in (0.0, 1.0):
                x = np.zeros(RATE * 5)
                x[:RATE // 10] = noise[:RATE // 10]
                l, r = c(x, gain=0, send=1, wet=0.5, decay=decay, size=size, bright=1)
                energy = np.cumsum((l ** 2)[::-1])[::-1]
                level = 10 * np.log10(energy / energy[0] + 1e-15)
                start, end = np.argmax(level < -5), np.argmax(level < -35)
                got = (end - start) / RATE * 2
                loud = 10 * np.log10(np.sum(l ** 2) / np.sum(x ** 2))
                same = np.corrcoef(l, r)[0, 1]
                # half as loud, and 4 dB of a noise are the treble that walls swallow
                check(f'echo of {decay} s, size {size}', abs(got / decay - 1) < 0.25 and -12 < loud < -9 and abs(same) < 0.3, f'{got:.2f} s, {loud:.1f} dB, ears alike {same:.2f}')
        x = np.zeros(RATE)
        x[100] = 1
        l, r = c(x, gain=0, send=1, echo=(0.3, 0.5))
        check('a single echo comes when it should', abs(np.argmax(np.abs(l)) - 100 - 0.3 * RATE) < 30, f'{(np.argmax(np.abs(l)) - 100) / RATE:.3f} s')

        base = clicks(c(tone)[0])
        check('no clicks: a sound that stays', base < -60, f'{base:.0f} dB')
        v = clicks(c(tone, direction=(1, 0, 0), to=(-1, 0.3, 0))[0])
        check('no clicks: it walks from the front to behind in a second', v < -55, f'{v:.0f} dB')
        whole = tone * 0.5
        l, r = c(whole, cut=22000)
        sharp = np.where(np.arange(RATE) < 22032, whole, 0)
        check('no clicks: cut off in the middle', clicks(l) < clicks(sharp) - 20, f'{clicks(l):.0f} dB, the old way {clicks(sharp):.0f} dB')

        above, below = c(noise)[0], c(noise, under=1)[0]
        check('under water: dull', band(above, 2000, 9000) - band(below, 2000, 9000) > 15, f'{band(above, 2000, 9000) - band(below, 2000, 9000):.0f} dB less treble')
        a, b = c(noise, block=306, direction=(0.5, 0.5, 0), send=0.5, wet=0.4), c(noise, block=1000, direction=(0.5, 0.5, 0), send=0.5, wet=0.4)
        check('the same at every frame rate', np.allclose(a, b, atol=1e-4), f'{np.abs(a - b).max():.1e}')
        check('silence stays silent', np.abs(c(np.zeros(RATE), send=1, wet=0.5)).max() == 0, '')

        still, turning = c.speed(), c.speed('turning')
        check('60 sounds in a frame of 144', turning < 0.5, f'{still:.3f} ms, while turning {turning:.3f} ms')


if __name__ == '__main__':
    core()
    print(f'{len(FAILED)} wrong' if FAILED else 'all as it should be')
    sys.exit(bool(FAILED))
