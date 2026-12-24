"""The decals of fire, into HungerRedux/sprites/fx of the content repository: burnt ground and fuel.

    python tools/fire/make_textures.py <content repository>

Coarse pixels and hard steps in alpha, like the textures of the maps.
"""
import os
import sys

import numpy as np
from PIL import Image

out = os.path.join(os.path.abspath(sys.argv[1]), 'HungerRedux', 'sprites', 'fx')
rng = np.random.default_rng(7)
N = 64


def noise(cells):
    small = (rng.random((cells, cells)) * 255).astype(np.uint8)
    return np.array(Image.fromarray(small).resize((N, N), Image.BICUBIC), np.float32) / 255


y, x = (np.mgrid[0:N, 0:N] + 0.5) / N * 2 - 1
r, a = np.hypot(x, y), np.arctan2(y, x)

# burnt: black in the middle, brown and torn outside, a little ash
n = 0.5 * noise(6) + 0.3 * noise(14) + 0.2 * rng.random((N, N))
alpha = np.clip((1.02 - r) * 1.9 + (n - 0.5) * 1.3, 0, 1)
alpha *= np.clip((1.0 - r) * 8, 0, 1)
alpha = np.round(alpha * 6) / 6
shade = np.clip(0.35 + (r - 0.35) * 0.9 + (n - 0.5) * 0.8, 0, 1)[..., None]
colour = np.array([9, 8, 7]) * (1 - shade) + np.array([44, 30, 20]) * shade
ash = (noise(20) > 0.8) & (r < 0.55) & (rng.random((N, N)) > 0.55)
colour[ash] = [70, 66, 62]
Image.fromarray(np.dstack([colour, alpha * 235]).clip(0, 255).astype(np.uint8), 'RGBA').save(os.path.join(out, 'scorch.png'))

# fuel: a dark, oily film with a sharp rim
wob = 0.74 + 0.10 * np.sin(a * 3 + 0.7) + 0.07 * np.sin(a * 5 + 2.0) + 0.05 * np.sin(a * 9)
inside = r < wob
rim = inside & (r > wob - 0.07)
film = noise(8)
alpha = np.where(inside, 0.62 + 0.1 * np.round(film * 3) / 3, 0)
colour = np.zeros((N, N, 3)) + np.array([30, 24, 16])
colour += np.round(film * 4)[..., None] / 4 * np.array([16, 12, 9])
colour[rim] = [66, 54, 36]
drops = np.zeros((N, N), bool)
for _ in range(9):
    aa, rr, s = rng.uniform(0, 6.28), rng.uniform(0.82, 0.93), rng.uniform(0.025, 0.055)
    drops |= np.hypot(x - rr * np.cos(aa), y - rr * np.sin(aa)) < s
alpha = np.where(drops, 0.7, alpha)
Image.fromarray(np.dstack([colour, alpha * 255]).clip(0, 255).astype(np.uint8), 'RGBA').save(os.path.join(out, 'fuel.png'))
print('sprites/fx/scorch.png, sprites/fx/fuel.png')


def hud_icon(root):
    """The outline of the bottle for the weapon list: white, with thin gaps around the label and the rag."""
    picture = Image.open(os.path.join(root, "gfx/inventory/molotov.png")).convert("RGBA")
    big = picture.crop(picture.getbbox()).resize((532, 171), Image.LANCZOS)
    a = np.array(big, np.float32)
    solid = a[..., 3] > 110
    light = a[..., :3].sum(axis=2) > 300          # label and rag, not the green of the glass
    edge = np.zeros_like(solid)
    green = np.array(Image.fromarray(((~light) & solid).astype(np.uint8) * 255).resize((133, 43), Image.BOX).resize((532, 171), Image.BICUBIC)) > 127
    for d in (1, 2, 3):
        edge[:, d:] |= green[:, d:] != green[:, :-d]
    out = np.zeros((304, 607, 4), np.uint8)
    out[..., :3] = 255
    out[66:237, 37:569, 3] = np.where(solid & ~edge, 255, 0)
    target = os.path.join(root, "sprites/HUD/weapons/molotov.png")
    Image.fromarray(out).save(target)
    print('sprites/HUD/weapons/molotov.png')


hud_icon(os.path.join(os.path.abspath(sys.argv[1]), 'HungerRedux'))
