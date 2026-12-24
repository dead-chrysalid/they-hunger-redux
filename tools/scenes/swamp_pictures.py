"""Pixel textures of the mosquito control station:   python swamp_pictures.py OUTPUT_FOLDER [SHEET.png]"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

sys.path.insert(0, str(Path(__file__).resolve().parent))
from kit import draw, font, noise, pixels, rng, tint      # noqa: E402


def worn(im, seed, amount=1.0, rust=(74, 44, 26)):
    """dirt that runs down, chipped edges, rust"""
    a = np.asarray(im.convert('RGB'), float)
    h, w = a.shape[:2]
    n = noise(max(h, w), 5, seed)[:h, :w]
    streaks = np.repeat(noise(w, 14, seed + 1)[:1], h, 0) * np.linspace(.3, 1, h)[:, None]
    dirt = np.clip((n * .6 + streaks * .7 - .45) * 1.7 * amount, 0, .85)[..., None]
    a = a * (1 - dirt) + np.array(rust, float) * dirt * (.6 + .5 * n[..., None])
    chips = noise(max(h, w), 18, seed + 2, .7)[:h, :w] > .74 - .05 * amount
    a[chips] = np.array(rust) * .8
    return a


def words(d, at, text, size, color, name='arialbd.ttf'):
    d.text(at, text, font=font(size, name), fill=color, anchor='mm')


def main(out):
    out.mkdir(parents=True, exist_ok=True)
    made = {}

    im, d = draw((256, 128), (206, 198, 168), 1, 5)
    d.rectangle((5, 5, 250, 122), outline=(40, 58, 44), width=4)
    words(d, (128, 25), 'COUNTY HEALTH DEPT.', 17, (40, 58, 44))
    words(d, (128, 54), 'MOSQUITO', 32, (134, 26, 20), 'impact.ttf')
    words(d, (128, 84), 'CONTROL', 32, (134, 26, 20), 'impact.ttf')
    words(d, (128, 110), 'STATION 4  -  AUTHORIZED BOATS ONLY', 11, (40, 58, 44))
    made['sw_sign1'] = worn(im, 5).reshape(128, 256, 3)

    im, d = draw((128, 128), (212, 178, 44), 2, 6)
    d.rectangle((4, 4, 123, 123), outline=(24, 22, 18), width=4)
    d.polygon([(70, 10), (42, 52), (62, 52), (50, 84), (88, 40), (66, 40), (80, 10)], fill=(24, 22, 18))
    words(d, (64, 97), 'HIGH VOLTAGE', 15, (24, 22, 18))
    words(d, (64, 114), 'KEEP CLEAR OF TOWER', 9, (24, 22, 18))
    made['sw_sign2'] = worn(im, 9)

    im, d = draw((128, 64), (150, 118, 78), 3, 6)                      # painted by hand on a board, in a hurry
    for y in (21, 43):
        d.line((0, y, 127, y), fill=(70, 50, 32))
    red = (150, 20, 14)
    words(d, (60, 18), "Don't", 31, red, 'segoescb.ttf')
    words(d, (70, 45), 'Open', 31, red, 'segoescb.ttf')
    made['sw_sign3'] = worn(im, 13, .35)

    # drums: olive, a label with a skull, ribs
    im, d = draw((128, 64), (88, 92, 48), 4, 6)
    for y in (2, 21, 42, 61):
        d.line((0, y, 127, y), fill=(126, 130, 78))
        d.line((0, y + 1, 127, y + 1), fill=(44, 46, 26))
    d.rectangle((40, 12, 88, 52), fill=(202, 190, 150))
    d.ellipse((55, 15, 73, 31), fill=(24, 22, 20))
    d.rectangle((59, 29, 69, 35), fill=(24, 22, 20))
    for x in (58, 66):
        d.rectangle((x, 21, x + 3, 25), fill=(202, 190, 150))
    words(d, (64, 43), 'D.D.T.', 13, (146, 22, 16), 'impact.ttf')
    made['sw_drum'] = worn(im, 17, 1.1)
    im, d = draw((64, 64), (78, 82, 44), 5, 6)
    d.ellipse((3, 3, 60, 60), outline=(122, 126, 76), width=2)
    d.ellipse((38, 14, 48, 24), fill=(30, 30, 22))
    made['sw_drumtop'] = worn(im, 21, 1.2)

    # tubes of the lamp, burning and dark
    x = np.abs(np.linspace(-1, 1, 16))[None].repeat(64, 0)
    n = noise(64, 6, 30)[:, :16]
    made['sw_tube'] = tint(1 - x * .75 + (n - .5) * .25, (70, 20, 190), (130, 90, 255), (225, 215, 255))
    made['sw_tubeoff'] = tint(1 - x * .8 + (n - .5) * .5, (14, 14, 20), (44, 44, 58), (92, 90, 104))

    # eggs: skin with veins, something dark curled up inside
    n, v = noise(64, 4, 40), np.abs(noise(64, 7, 41, .6) - .5) * 2
    egg = tint(n * .8 + .1, (120, 62, 14), (214, 132, 34), (250, 206, 98))
    egg *= (.45 + .55 * np.clip(v * 5, 0, 1))[..., None]
    yy, xx = np.mgrid[:64, :64] / 63 * 2 - 1
    r, a = np.hypot(xx, yy), np.arctan2(yy, xx)
    curl = np.abs(r - .3 - .035 * a) < .1
    egg[curl] *= .4
    made['sw_egg'] = egg

    made['sw_poison'] = tint(noise(64, 4, 50) * .7 + np.abs(noise(64, 8, 51) - .5), (34, 44, 8), (98, 126, 16), (178, 202, 40))

    # the inside of the hollow tree: rot in long fibres
    fibre = noise(128, 4, 60)[:, :] * .4 + np.repeat(noise(128, 40, 61)[:, :1], 128, 1) * .45 + noise(128, 24, 62) * .25
    wood = tint(fibre, (14, 12, 8), (40, 34, 20), (70, 60, 36), (92, 82, 54))
    wood[noise(128, 9, 63) > .66] *= .45
    made['sw_rot'] = wood

    # with holes: color key pictures
    s = 32
    yy, xx = np.mgrid[:s, :s]
    wire = (np.minimum((xx + yy) % 16, 16 - (xx + yy) % 16) < 1) | (np.minimum((xx - yy) % 16, 16 - (xx - yy) % 16) < 1)
    fence = np.zeros((s, s, 4))
    fence[wire] = (104, 100, 90, 255)
    fence[wire & (rng(70).random((s, s)) > .7)] = (92, 58, 34, 255)
    made['{sw_fence'] = fence

    im = Image.new('RGBA', (64, 64))
    d = ImageDraw.Draw(im)
    d.polygon([(32, 32), (30, 3), (14, 8), (4, 22), (4, 42), (16, 57), (34, 61), (52, 54), (60, 38), (57, 18), (44, 6)], fill=(46, 74, 26, 255))
    for p in ((14, 8), (4, 24), (4, 42), (16, 57), (34, 61), (52, 54), (60, 38), (57, 18)):
        d.line((32, 32, *p), fill=(78, 104, 44, 255))
    made['{sw_pad'] = np.asarray(im)

    for name, picture in made.items():
        p = pixels(picture if np.asarray(picture).shape[-1] == 4 else np.asarray(picture)[..., :3], 28)
        Image.fromarray(p).save(out / f'{name}.png')
    return list(made)


if __name__ == '__main__':
    names = main(Path(sys.argv[1]))
    if len(sys.argv) > 2:
        sheet = Image.new('RGB', (7 * 260, 3 * 262), (70, 0, 70))
        for i, n in enumerate(names):
            p = Image.open(Path(sys.argv[1]) / f'{n}.png').convert('RGBA')
            p = p.resize((p.width * 256 // max(p.size), p.height * 256 // max(p.size)), 0)
            sheet.paste(p, (i % 7 * 260, i // 7 * 262), p)
        sheet.save(sys.argv[2])
