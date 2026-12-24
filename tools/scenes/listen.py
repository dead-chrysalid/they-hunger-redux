"""Sounds as pictures and numbers, to compare made ones with recordings:   python listen.py TARGET.png a.wav b.wav ...

For each: the envelope, the spectrum over time (50 Hz to 8 kHz, logarithmic, 60 dB), the share of each octave, how pointed it is (crest), and the
strongest rhythm of the envelope (what an engine fires, how a starter labours).
"""
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw


def load(path):
    d = Path(path).read_bytes()
    at, fmt, data = 12, None, b''
    while at + 8 <= len(d):
        n = struct.unpack_from('<I', d, at + 4)[0]
        if d[at:at + 4] == b'fmt ':
            fmt = struct.unpack_from('<HHIIHH', d, at + 8)
        elif d[at:at + 4] == b'data':
            data = d[at + 8:at + 8 + n]
        at += 8 + n + (n & 1)
    kind, channels, rate, _, _, bits = fmt
    if kind == 2:                       # Microsoft ADPCM: not needed so far
        raise ValueError('ADPCM')
    x = np.frombuffer(data[:len(data) // (bits // 8 * channels) * (bits // 8 * channels)], {8: 'u1', 16: '<i2'}[bits]).astype(float)
    x = (x - 128) / 128 if bits == 8 else x / 32768
    return x.reshape(-1, channels).mean(1), rate


OCTAVES = [31, 62, 125, 250, 500, 1000, 2000, 4000, 8000]


def numbers(x, rate):
    x = x - x.mean()
    s = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2
    f = np.fft.rfftfreq(len(x), 1 / rate)
    share = [10 * np.log10(s[(f >= o / 2 ** .5) & (f < o * 2 ** .5)].sum() / s.sum() + 1e-9) for o in OCTAVES]
    step = max(rate // 1000, 1)
    e = np.sqrt(np.convolve(x ** 2, np.ones(step * 4) / step / 4, 'same')[::step])
    m = np.abs(np.fft.rfft((e - e.mean()) * np.hanning(len(e)), 16384))
    g = np.fft.rfftfreq(16384, step / rate)
    k = (g > 2) & (g < 120)
    top = g[k][np.argsort(m[k])[::-1]]
    beats = []
    for v in top:
        if all(abs(v - b) > max(1.5, b * .08) for b in beats):
            beats.append(v)
        if len(beats) == 4:
            break
    flat = np.exp(np.mean(np.log(s[(f > 60) & (f < 4000)] + 1e-12))) / np.mean(s[(f > 60) & (f < 4000)])
    return share, np.abs(x).max() / x.std(), beats, e.std() / e.mean(), flat


def picture(x, rate, w=900, h=230):
    im = np.zeros((h, w))
    n = 1024 if rate > 15000 else 512
    want = np.geomspace(50, 8000, h)
    for c in range(w):
        a = int(c / w * max(len(x) - n, 1))
        seg = x[a:a + n]
        s = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), 8192))
        im[::-1, c] = np.interp(want, np.fft.rfftfreq(8192, 1 / rate), s, right=0)
    im = 20 * np.log10(im / im.max() + 1e-6)
    return np.clip((im + 60) / 60 * 255, 0, 255).astype(np.uint8)


if __name__ == '__main__':
    files = sys.argv[2:]
    rows = []
    print(' ' * 30 + 'sec  crest  rough  flat  ' + ' '.join(f'{o:>5}' for o in OCTAVES) + '   beats of the envelope, Hz')
    for f in files:
        try:
            x, rate = load(f)
        except Exception as e:
            print(f, e)
            continue
        share, crest, beats, rough, flat = numbers(x, rate)
        print(f'{"/".join(Path(f).parts[-2:]):28} {len(x) / rate:5.1f} {crest:5.1f} {rough:6.2f} {flat:5.2f}  ' + ' '.join(f'{v:5.0f}' for v in share) + '   ' + ' '.join(f'{b:.1f}' for b in beats))
        im = Image.new('RGB', (900, 290), 'black')
        im.paste(Image.fromarray(picture(x[:int(rate * 6)], rate)), (0, 60))
        d, y = ImageDraw.Draw(im), x[:int(rate * 6)]
        k = np.linspace(0, len(y), 901).astype(int)
        for c in range(900):
            v = np.abs(y[k[c]:k[c + 1]]).max() if k[c + 1] > k[c] else 0
            d.line((c, 30 - 28 * v, c, 30 + 28 * v), fill=(90, 200, 120))
        d.text((4, 2), f'{"/".join(Path(f).parts[-2:])}  {min(len(x) / rate, 6):.1f} s', fill='yellow')
        for hz in (100, 200, 500, 1000, 2000, 5000):
            yy = 60 + 229 * (1 - np.log(hz / 50) / np.log(160))
            d.text((870, yy - 5), str(hz), fill='white')
        rows.append(im)
    out = Image.new('RGB', (1800, (len(rows) + 1) // 2 * 290))
    for i, r in enumerate(rows):
        out.paste(r, (i % 2 * 900, i // 2 * 290))
    out.save(sys.argv[1])
