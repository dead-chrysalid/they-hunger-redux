"""Small z-buffer rasterizer for reviewing models and poses without a GPU or Blender.

    img = render(verts, tris, uvs, texid, textures, view=(yaw, pitch), size=(w, h))

Everything is in game space (X forward, Y left, Z up). Used by review.py and by the
pipeline steps when they need to look at their own output.
"""
import math

import numpy as np
from PIL import Image, ImageDraw


def camera(yaw, pitch):
    """Rows: right, up, towards-camera. yaw 0 looks at the model's front (+X side)."""
    y, p = math.radians(yaw), math.radians(pitch)
    to_cam = np.array([math.cos(y) * math.cos(p), math.sin(y) * math.cos(p), math.sin(p)])
    right = np.array([-math.sin(y), math.cos(y), 0.0])
    up = np.cross(to_cam, right)
    return np.stack([right, up, to_cam])


def render(verts, tris, uvs, texid, textures, view=(30, 10), size=(320, 320), center=None, scale=None,
           lines=None, ground=None, labels=None, bg=(52, 56, 64), flat=None):
    """verts (N,3); tris (T,3) vertex indices; uvs (T,3,2) in 0..1; texid (T,); textures list of HxWx3|4 uint8.
    lines: list of (p0, p1, color) drawn on top. flat: optional (T,3) colors instead of textures."""
    w, h = size
    R = camera(*view)
    if center is None:
        center = (verts.min(0) + verts.max(0)) / 2
    if scale is None:
        ext = (verts @ R.T)
        span = ext.max(0) - ext.min(0)
        scale = 0.9 * min(w / max(span[0], 1e-3), h / max(span[1], 1e-3))
    proj = lambda p: np.stack([((p - center) @ R[0]) * scale + w / 2, h / 2 - ((p - center) @ R[1]) * scale,
                               (p - center) @ R[2]], -1)
    img = np.empty((h, w, 3), np.float32)
    img[:] = bg
    zb = np.full((h, w), -1e9, np.float32)
    if ground is not None:  # checkered floor, drawn first
        ys, xs = np.mgrid[0:h, 0:w]
        dx, dy = (xs - w / 2) / scale, (h / 2 - ys) / scale
        base = center + dx[..., None] * R[0] + dy[..., None] * R[1]
        if abs(R[2][2]) > 1e-3:
            t = (ground - base[..., 2]) / R[2][2]
            hit = base + t[..., None] * R[2]
            chk = ((np.floor(hit[..., 0] / 16) + np.floor(hit[..., 1] / 16)) % 2).astype(bool)
            img[:] = np.where(chk[..., None], (70, 74, 80), (60, 64, 70))
            zb[:] = t
    s = proj(verts)
    P = s[tris]
    a, b, c = P[:, 0], P[:, 1], P[:, 2]
    area = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
    W = verts[tris]
    n = np.cross(W[:, 1] - W[:, 0], W[:, 2] - W[:, 0])
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-9)
    light = R[2] * 0.6 + np.array([0, 0, 0.7]) + R[0] * -0.4
    light /= np.linalg.norm(light)
    shade = 0.45 + 0.65 * np.clip(n @ light, 0, 1) + 0.1 * np.clip(-(n @ light), 0, 1)
    for i in range(len(tris)):
        if abs(area[i]) < 1e-9:
            continue
        x0 = max(int(math.floor(P[i, :, 0].min())), 0)
        x1 = min(int(math.ceil(P[i, :, 0].max())) + 1, w)
        y0 = max(int(math.floor(P[i, :, 1].min())), 0)
        y1 = min(int(math.ceil(P[i, :, 1].max())) + 1, h)
        if x0 >= x1 or y0 >= y1:
            continue
        xs = np.arange(x0, x1) + 0.5
        ys = (np.arange(y0, y1) + 0.5)[:, None]
        w0 = ((b[i, 0] - xs) * (c[i, 1] - ys) - (b[i, 1] - ys) * (c[i, 0] - xs)) / area[i]
        w1 = ((c[i, 0] - xs) * (a[i, 1] - ys) - (c[i, 1] - ys) * (a[i, 0] - xs)) / area[i]
        w2 = 1 - w0 - w1
        m = (w0 >= -1e-4) & (w1 >= -1e-4) & (w2 >= -1e-4)
        if not m.any():
            continue
        z = w0 * a[i, 2] + w1 * b[i, 2] + w2 * c[i, 2]
        m &= z > zb[y0:y1, x0:x1]
        if not m.any():
            continue
        if flat is not None:
            col = np.broadcast_to(np.asarray(flat[i], np.float32), m.shape + (3,))[m]
        else:
            t = textures[texid[i]]
            th, tw = t.shape[:2]
            uv = w0[..., None] * uvs[i, 0] + w1[..., None] * uvs[i, 1] + w2[..., None] * uvs[i, 2]
            tx = np.clip((uv[..., 0] * tw).astype(int), 0, tw - 1)[m]
            ty = np.clip((uv[..., 1] * th).astype(int), 0, th - 1)[m]
            col = t[ty, tx, :3].astype(np.float32)
        img[y0:y1, x0:x1][m] = col * shade[i]
        zb[y0:y1, x0:x1][m] = z[m]
    out = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8))
    d = ImageDraw.Draw(out)
    for p0, p1, col in lines or []:
        q = proj(np.stack([p0, p1]))
        d.line([tuple(q[0, :2]), tuple(q[1, :2])], fill=col, width=2)
        d.ellipse([q[0, 0] - 2, q[0, 1] - 2, q[0, 0] + 2, q[0, 1] + 2], fill=col)
    for p, text, col in labels or []:
        q = proj(np.asarray(p)[None])[0]
        d.text((q[0] + 3, q[1] - 5), text, fill=col)
    return out


def sheet(images, cols, titles=None):
    w, h = images[0].size
    rows = (len(images) + cols - 1) // cols
    out = Image.new("RGB", (cols * w, rows * h))
    d = ImageDraw.Draw(out)
    for i, im in enumerate(images):
        out.paste(im, (i % cols * w, i // cols * h))
        if titles and titles[i]:
            d.text((i % cols * w + 4, i // cols * h + 3), titles[i], fill=(255, 230, 120))
    return out


def _job(kw):
    return render(**kw)


def render_many(jobs):
    """jobs: list of render() keyword dicts -> list of images, on all cores."""
    import concurrent.futures as cf
    import os
    if len(jobs) < 4:
        return [render(**j) for j in jobs]
    with cf.ProcessPoolExecutor(max(1, min(len(jobs), (os.cpu_count() or 4) - 2))) as ex:
        return list(ex.map(_job, jobs, chunksize=max(1, len(jobs) // 60)))
