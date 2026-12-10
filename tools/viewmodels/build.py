"""Build the uniform-arms view models from a roster file.

    python tools/viewmodels/build.py <roster.json> [--only v_name.mdl ...]

roster.json (paths relative to its own folder):
{
  "studiomdl": "D:/Modding/theyhunger/studiomdl.exe",
  "canonical": "source/v_p228.mdl",          // hands and arms_* rig come from here
  "output": "../../HungerRedux/models/weapons/view",
  "arms": "v_arms.mdl",
  "weapons": [ { "source": "source/v_p228.mdl", "output": "v_colt1902.mdl", "mirror": true }, ... ]
}

"mirror" flips a left-handed source to right-handed (the arms keep their own handedness).
"muzzle_shift": {"0": 3.4} moves attachment 0 forward to the barrel end.

Each weapon gets the arms_* bones and loses its own hands; the arms model is
merged on at runtime by the renderer (r_viewmodel_arms). Intermediate SMD/QC
files go to <roster folder>/build/<name>/ for inspection.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

import rig_arms  # noqa: E402


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("roster")
    ap.add_argument("--only", nargs="*", default=[])
    args = ap.parse_args()

    root = os.path.dirname(os.path.abspath(args.roster))
    cfg = json.load(open(args.roster, encoding="utf-8"))
    rel = lambda p: os.path.normpath(os.path.join(root, p))
    studiomdl = cfg["studiomdl"]
    out_dir = rel(cfg["output"])
    build_dir = os.path.join(root, "build")
    os.makedirs(out_dir, exist_ok=True)

    canon = rig_arms.load_canonical(rel(cfg["canonical"]))
    if not args.only or cfg["arms"] in args.only:
        work = os.path.join(build_dir, os.path.splitext(cfg["arms"])[0])
        rig_arms.build_arms_model(canon, work, cfg["arms"], studiomdl)
        shutil.copy2(os.path.join(work, cfg["arms"]), os.path.join(out_dir, cfg["arms"]))
        print(f"{cfg['arms']}: arms model")

    for w in cfg["weapons"]:
        if args.only and w["output"] not in args.only:
            continue
        work = os.path.join(build_dir, os.path.splitext(w["output"])[0])
        r = rig_arms.convert_weapon(canon, rel(w["source"]), work, w["output"], studiomdl,
                                    scale=w.get("scale"), mirror=w.get("mirror", False),
                                    muzzle_shift=w.get("muzzle_shift"))
        shutil.copy2(os.path.join(work, w["output"]), os.path.join(out_dir, w["output"]))
        print(f"{w['output']}: from {r.name}, scale {r.scale:.3f}, {r.bones} bones, "
              f"hands removed {r.removed_textures}"
              + (f", mirrored {r.mirrored}" if any(r.mirrored.values()) else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
