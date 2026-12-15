"""Heart monitor traces for the HUD: gfx/hud/ecg_<state>.png.

    python tools/inventory/make_ecg.py <content>/HungerRedux/gfx/hud

Each strip is one sweep of the monitor (a whole number of beats, so the sweep
loops), drawn as a white core with a soft phosphor glow on transparent black;
the client tints it with the state colour and fades it behind the write head.
512 x 128, power of two so the engine uploads it unchanged.
The client (cl_dll/hud_inventory.cpp, ECG_*) must use the same sweep seconds.
"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

W, H, SS = 512, 128, 4

STATES = {
    # name: (beats per minute, beats per sweep, amplitude, irregular)
    "fine": (68, 3, 1.0, False),
    "caution": (96, 4, 0.85, False),
    "danger": (128, 5, 0.8, True),
}


def beat(p):
    g = lambda c, w, a: a * math.exp(-((p - c) / w) ** 2)
    return (g(0.12, 0.035, 0.11) + g(0.235, 0.010, -0.14) + g(0.262, 0.012, 1.0)
            + g(0.290, 0.013, -0.30) + g(0.48, 0.055, 0.24))


def trace(bpm, beats, amp, irregular):
    rng = np.random.default_rng(7)
    weak = [irregular and rng.random() > 0.75 for _ in range(beats)]
    scale = [0.85 + 0.15 * rng.random() if irregular else 1.0 for _ in range(beats)]
    ys = []
    for x in range(W * SS):
        b = x / (W * SS) * beats
        i = int(b)
        p = b - i
        a = amp * scale[i]
        if weak[i]:
            p, a = p * 0.85, a * 0.55
        v = beat(p) * a + 0.012 * math.sin(x / SS * 0.37) + 0.008 * math.sin(x / SS * 0.91)
        ys.append(v)
    return np.array(ys)


def render(ys):
    top, bottom = 0.14 * H, 0.70 * H  # 1.0 -> top, 0 -> baseline
    yy = (bottom - ys * (bottom - top)) * SS
    pts = [(x, float(y)) for x, y in enumerate(yy)]
    core = Image.new("L", (W * SS, H * SS), 0)
    ImageDraw.Draw(core).line(pts, fill=255, width=int(2.4 * SS), joint="curve")
    core = core.resize((W, H), Image.LANCZOS)
    glow = core.filter(ImageFilter.GaussianBlur(2.2))
    halo = core.filter(ImageFilter.GaussianBlur(6.0))
    c = np.asarray(core, np.float32) / 255
    g = np.asarray(glow, np.float32) / 255
    h = np.asarray(halo, np.float32) / 255
    alpha = np.clip(c + g * 0.9 + h * 0.6, 0, 1)
    # the core burns white, the glow keeps the tint (client multiplies by colour)
    white = np.clip(c * 1.0, 0, 1)
    rgb = np.clip(0.78 + 0.22 * white, 0, 1)
    out = np.dstack([rgb, rgb, rgb, alpha])
    return Image.fromarray((out * 255 + 0.5).astype(np.uint8), "RGBA")


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    for name, (bpm, beats, amp, irr) in STATES.items():
        render(trace(bpm, beats, amp, irr)).save(os.path.join(out, f"ecg_{name}.png"))
        print(f"ecg_{name}.png: {beats} beats, sweep {beats * 60 / bpm:.3f} s")


if __name__ == "__main__":
    main()
