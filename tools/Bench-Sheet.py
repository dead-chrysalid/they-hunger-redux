"""Side-by-side crops of benchmark captures for visual comparison.

Usage: python tools/Bench-Sheet.py <out dir> <run dir> <run dir> [...] [--crop x,y,w,h] [--zoom 2]
For every spot captured by all runs, writes <out dir>/<spot>.png with the same
crop from each run next to each other (nearest-neighbour zoom keeps pixels honest),
and prints the mean absolute difference of each run against the first.
"""
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw


def main(argv):
    args = [a for a in argv[1:] if not a.startswith("--")]
    opts = dict(a[2:].split("=", 1) for a in argv[1:] if a.startswith("--") and "=" in a)
    if len(args) < 3:
        print(__doc__)
        return 1
    out = Path(args[0])
    runs = [Path(a) for a in args[1:]]
    out.mkdir(parents=True, exist_ok=True)
    zoom = int(opts.get("zoom", "2"))

    spots = sorted(set.intersection(*[{p.stem for p in r.glob("*.png")} for r in runs]))
    for spot in spots:
        images = [Image.open(r / f"{spot}.png").convert("RGB") for r in runs]
        w, h = images[0].size
        if "crop" in opts:
            x, y, cw, ch = (int(v) for v in opts["crop"].split(","))
        else:
            cw, ch = w // 5, h // 4
            x, y = (w - cw) // 2, (h - ch) // 2
        crops = [im.crop((x, y, x + cw, y + ch)).resize((cw * zoom, ch * zoom), Image.NEAREST) for im in images]

        label_h = 28
        sheet = Image.new("RGB", (cw * zoom * len(crops), ch * zoom + label_h), (20, 20, 20))
        draw = ImageDraw.Draw(sheet)
        base = np.asarray(images[0], dtype=np.float32)
        diffs = []
        for i, (run, crop, im) in enumerate(zip(runs, crops, images)):
            sheet.paste(crop, (i * cw * zoom, label_h))
            draw.text((i * cw * zoom + 8, 8), run.name, fill=(230, 230, 230))
            diffs.append(float(np.abs(np.asarray(im, dtype=np.float32) - base).mean()))
        sheet.save(out / f"{spot}.png")
        print(spot, " ".join(f"{r.name}: {d:.2f}" for r, d in zip(runs, diffs)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
