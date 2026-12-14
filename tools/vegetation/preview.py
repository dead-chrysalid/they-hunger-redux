"""Software-rasterized side view of studio models with alpha masks, for a contact sheet."""
import sys, glob, numpy as np
from PIL import Image
sys.path.insert(0, '.')
import mdl10

def render(m, size=320, yaw=0.6):
    lo, hi = m.bounds()
    c = (lo + hi) / 2
    ext = max(hi - lo) * 0.55
    cy, sy = np.cos(yaw), np.sin(yaw)
    img = np.zeros((size, size, 3), np.float32) + 0.25
    zb = np.full((size, size), 1e9, np.float32)
    for mesh in m.meshes:
        tex = mesh.texture.rgba().astype(np.float32) / 255
        th, tw = tex.shape[:2]
        p = mesh.positions - c
        x = p[:, 0] * cy - p[:, 1] * sy
        dep = p[:, 0] * sy + p[:, 1] * cy
        sx = (x / ext * 0.5 + 0.5) * size
        sz = (0.5 - p[:, 2] / ext * 0.5) * size
        for t in mesh.tris:
            a, b, cc = t
            xs = np.array([sx[a], sx[b], sx[cc]]); ys = np.array([sz[a], sz[b], sz[cc]])
            x0, x1 = int(max(0, xs.min())), int(min(size - 1, xs.max() + 1))
            y0, y1 = int(max(0, ys.min())), int(min(size - 1, ys.max() + 1))
            if x1 <= x0 or y1 <= y0: continue
            gx, gy = np.meshgrid(np.arange(x0, x1) + 0.5, np.arange(y0, y1) + 0.5)
            den = (ys[1] - ys[2]) * (xs[0] - xs[2]) + (xs[2] - xs[1]) * (ys[0] - ys[2])
            if abs(den) < 1e-9: continue
            w0 = ((ys[1] - ys[2]) * (gx - xs[2]) + (xs[2] - xs[1]) * (gy - ys[2])) / den
            w1 = ((ys[2] - ys[0]) * (gx - xs[2]) + (xs[0] - xs[2]) * (gy - ys[2])) / den
            w2 = 1 - w0 - w1
            ins = (w0 >= 0) & (w1 >= 0) & (w2 >= 0)
            if not ins.any(): continue
            uv = mesh.uvs[[a, b, cc]]
            u = (w0 * uv[0, 0] + w1 * uv[1, 0] + w2 * uv[2, 0]).astype(int) % tw
            v = (w0 * uv[0, 1] + w1 * uv[1, 1] + w2 * uv[2, 1]).astype(int) % th
            z = w0 * dep[a] + w1 * dep[b] + w2 * dep[cc]
            col = tex[v, u]
            ok = ins & (col[..., 3] > 0.5)
            sub = zb[y0:y1, x0:x1]
            ok &= z < sub
            sub[ok] = z[ok]
            img[y0:y1, x0:x1][ok] = col[..., :3][ok]
    return Image.fromarray((img * 255).astype(np.uint8))

files = sorted(glob.glob(sys.argv[1] + '/*.mdl'))
ims = [render(mdl10.Model(f)) for f in files]
sheet = Image.new('RGB', (320 * len(ims), 340), (0, 0, 0))
from PIL import ImageDraw
dr = ImageDraw.Draw(sheet)
for i, (im, f) in enumerate(zip(ims, files)):
    sheet.paste(im, (i * 320, 20)); dr.text((i * 320 + 4, 4), f.replace('\\', '/').split('/')[-1], fill=(255, 255, 255))
sheet.save(sys.argv[2])
