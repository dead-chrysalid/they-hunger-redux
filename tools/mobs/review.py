"""Contact sheets.   python review.py <asset> <out.png> [--clips a,b] [--n 8] [--view 30,10] [--bind]"""
import argparse
import importlib

import numpy as np

import raster
import rig as rg


def job(a, W, view=(35, 8), size=(260, 260), lines=False, span=None, bones=False, mesh=None, shift=0.0):
    m = mesh or a.mesh
    v = rg.skin(a.rig, m.pos, m.w, W)
    span = span or 100
    ls = [(W[p][:3, 3], W[i][:3, 3], (90, 255, 120)) for i, p in enumerate(a.rig.parent) if p >= 0] if bones else None
    return dict(verts=v.reshape(-1, 3), tris=np.arange(v.size // 3).reshape(-1, 3), uvs=m.uv, texid=m.tex,
                textures=[t[1] for t in a.textures], view=view, size=size, center=np.array([shift, 0, span * .42]),
                scale=min(size) / span, ground=0.0, lines=ls)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("asset"); ap.add_argument("out")
    ap.add_argument("--clips"); ap.add_argument("--n", type=int, default=8)
    ap.add_argument("--view", default="35,8"); ap.add_argument("--span", type=float, default=100)
    ap.add_argument("--size", type=int, default=260); ap.add_argument("--bones", action="store_true")
    ap.add_argument("--from", dest="t0", type=float, default=0); ap.add_argument("--to", dest="t1", type=float, default=1)
    o = ap.parse_args()
    view = [tuple(float(x) for x in q.split(",")) for q in o.view.split("/")]
    mod = importlib.import_module(o.asset)
    a = mod.build()
    jobs, titles = [], []
    if o.clips is None:
        for vw in view:
            jobs.append(job(a, np.array(a.rig.bind), vw, (o.size, o.size), span=o.span, bones=o.bones)); titles.append("bind")
        cols = len(jobs)
    else:
        mod.animate(a)
        cols = o.n
        for c in a.clips:
            if o.clips != "all" and c.name not in o.clips.split(","):
                continue
            for vw in view:
                for k in np.linspace(o.t0, o.t1, o.n):
                    f = int(round(k * (len(c.local) - 1)))
                    jobs.append(job(a, rg.local_to_world(a.rig, c.local[f]), vw, (o.size, o.size), span=o.span, bones=o.bones))
                    titles.append(f"{c.name} {f / c.fps:.2f}s")
    raster.sheet(raster.render_many(jobs), cols, titles).save(o.out)


if __name__ == "__main__":
    main()
