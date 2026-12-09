"""Local library of CC0 scanned materials (ambientCG, Poly Haven) and a matcher for GoldSrc textures.

All library data lives in dependencies/material-library (git-ignored); converted materials are
written into the content repo's mat_dev. Run with the texture-tools venv (tools/.venv), which
has torch + open_clip.

Commands:
  catalog   fetch both catalogs and 256px previews
  fetch     download materials at a resolution (all, or the ones in picks/matches)
  embed     CLIP image/text embeddings of the previews
  match     rank library materials for each game texture -> matches.json (+ automatic picks)
  review    serve a local page to confirm or change picks -> picks.json
  import    convert picked materials into RTGL1 mat_dev textures and textures.json entries
"""

import argparse
import concurrent.futures
import hashlib
import http.server
import io
import json
import pathlib
import sys
import threading
import time
import urllib.parse
import zipfile

import numpy as np
import requests
from PIL import Image

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import AutoPbr  # noqa: E402

PROJECT_ROOT = pathlib.Path(__file__).resolve().parent.parent
DEFAULT_LIBRARY = PROJECT_ROOT / "dependencies" / "material-library"
USER_AGENT = "material-library-tool/1.0 (CC0 asset sync)"
# GoldSrc: 1 unit ~ 1 inch
UNITS_PER_CM = 1.0 / 2.54

session = requests.Session()
session.headers["User-Agent"] = USER_AGENT


def get(url, **kwargs):
    for attempt in range(4):
        try:
            r = session.get(url, timeout=120, **kwargs)
            if r.status_code == 200:
                return r
            if r.status_code in (404, 403):
                return None
        except requests.RequestException:
            pass
        time.sleep(2 * (attempt + 1))
    return None


# ---------------------------------------------------------------- catalog


def fetch_ambientcg():
    assets = []
    url = "https://ambientcg.com/api/v2/full_json?type=Material&limit=250&offset={}&include=tagData,displayData,dimensionsData,downloadData,previewData"
    offset = 0
    while True:
        r = get(url.format(offset))
        data = r.json()
        found = data.get("foundAssets", [])
        for a in found:
            downloads = {}
            for folder in (a.get("downloadFolders") or {}).values():
                cats = folder.get("downloadFiletypeCategories") or {}
                if not isinstance(cats, dict):
                    continue
                for d in (cats.get("zip") or {}).get("downloads", []):
                    downloads[d["attribute"]] = {"url": d["downloadLink"], "size": d.get("size", 0)}
            size_cm = a.get("dimensionX") or 0
            assets.append(
                {
                    "id": "acg_" + a["assetId"],
                    "source": "ambientcg",
                    "assetId": a["assetId"],
                    "name": a.get("displayName", a["assetId"]),
                    "category": a.get("displayCategory") or "",
                    "tags": a.get("tags", []),
                    "sizeCm": float(size_cm) if size_cm else None,
                    "preview": a.get("previewImage", {}).get("256-JPG-242424"),
                    "previewIsSphere": True,
                    "downloads": downloads,
                    "url": a.get("shortLink"),
                }
            )
        offset += len(found)
        print(f"> ambientCG {offset}/{data.get('numberOfResults')}")
        if not found or offset >= data.get("numberOfResults", 0):
            break
    return assets


def fetch_polyhaven():
    data = get("https://api.polyhaven.com/assets?t=textures").json()
    assets = []
    for asset_id, a in data.items():
        dims = a.get("dimensions") or [0, 0]
        assets.append(
            {
                "id": "ph_" + asset_id,
                "source": "polyhaven",
                "assetId": asset_id,
                "name": a.get("name", asset_id),
                "category": (a.get("category") or "").split("/")[0],
                "tags": sorted(set(a.get("tags", []) + a.get("categories", []))),
                "sizeCm": dims[0] / 10.0 if dims and dims[0] else None,
                "preview": f"https://cdn.polyhaven.com/asset_img/thumbs/{asset_id}.png?width=256&height=256",
                "previewIsSphere": False,
                "downloads": {},  # resolved per asset by fetch
                "url": f"https://polyhaven.com/a/{asset_id}",
            }
        )
    print(f"> Poly Haven {len(assets)}")
    return assets


def command_catalog(args):
    lib = pathlib.Path(args.library)
    (lib / "previews").mkdir(parents=True, exist_ok=True)
    assets = fetch_ambientcg() + fetch_polyhaven()
    (lib / "catalog.json").write_text(json.dumps(assets, indent=1), encoding="utf-8")

    def preview(a):
        path = lib / "previews" / f"{a['id']}.png"
        if path.exists() or not a["preview"]:
            return 0
        r = get(a["preview"])
        if r is None:
            return 0
        try:
            Image.open(io.BytesIO(r.content)).convert("RGB").save(path)
        except Exception:
            return 0
        return 1

    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        got = sum(pool.map(preview, assets))
    print(f"> catalog: {len(assets)} materials, {got} new previews")
    return 0


def load_catalog(lib):
    return json.loads((lib / "catalog.json").read_text(encoding="utf-8"))


# ---------------------------------------------------------------- material download

MAP_KEYS = {
    # canonical -> (ambientCG file suffixes, Poly Haven map keys)
    "color": (["_Color."], ["Diffuse"]),
    "normal_gl": (["_NormalGL."], ["nor_gl"]),
    "roughness": (["_Roughness."], ["Rough"]),
    "ao": (["_AmbientOcclusion."], ["AO"]),
    "height": (["_Displacement."], ["Displacement"]),
    "metalness": (["_Metalness."], ["Metal"]),
    "opacity": (["_Opacity."], []),
}


def material_dir(lib, asset_id):
    return lib / "materials" / asset_id


def is_downloaded(lib, asset_id):
    return (material_dir(lib, asset_id) / "material.json").exists()


def download_material(lib, asset, resolution):
    out = material_dir(lib, asset["id"])
    if is_downloaded(lib, asset["id"]):
        return "kept"
    out.mkdir(parents=True, exist_ok=True)
    files = {}
    if asset["source"] == "ambientcg":
        d = asset["downloads"].get(f"{resolution.upper()}-JPG") or asset["downloads"].get(f"{resolution.upper()}-PNG")
        if not d:
            return "no-download"
        r = get(d["url"])
        if r is None:
            return "failed"
        with zipfile.ZipFile(io.BytesIO(r.content)) as z:
            for name in z.namelist():
                for key, (suffixes, _) in MAP_KEYS.items():
                    if any(s in name for s in suffixes) and key not in files:
                        ext = pathlib.Path(name).suffix.lower()
                        (out / f"{key}{ext}").write_bytes(z.read(name))
                        files[key] = f"{key}{ext}"
    else:
        r = get(f"https://api.polyhaven.com/files/{asset['assetId']}")
        if r is None:
            return "failed"
        info = r.json()
        for key, (_, ph_keys) in MAP_KEYS.items():
            for ph in ph_keys:
                entry = info.get(ph, {}).get(resolution.lower(), {})
                f = entry.get("jpg") or entry.get("png")
                if not f:
                    continue
                img = get(f["url"])
                if img is None:
                    continue
                ext = pathlib.Path(urllib.parse.urlparse(f["url"]).path).suffix.lower()
                (out / f"{key}{ext}").write_bytes(img.content)
                files[key] = f"{key}{ext}"
                break
    if "color" not in files:
        return "incomplete"
    meta = {k: asset[k] for k in ("id", "source", "assetId", "name", "category", "tags", "sizeCm", "url")}
    meta.update({"resolution": resolution, "files": files, "license": "CC0 1.0"})
    (out / "material.json").write_text(json.dumps(meta, indent=1), encoding="utf-8")
    return "ok"


def command_fetch(args):
    lib = pathlib.Path(args.library)
    catalog = {a["id"]: a for a in load_catalog(lib)}
    if args.all:
        ids = list(catalog)
    elif args.ids:
        ids = args.ids
    else:
        ids = []
        for name in ("picks.json", "matches.json"):
            path = lib / name
            if path.exists():
                data = json.loads(path.read_text(encoding="utf-8"))
                for entry in data.values():
                    if name == "picks.json" and entry.get("material"):
                        ids.append(entry["material"])
                    elif name == "matches.json":
                        ids += [c["id"] for c in entry["candidates"][: args.top]]
        ids = list(dict.fromkeys(ids))
    todo = [i for i in ids if i in catalog and not is_downloaded(lib, i)]
    print(f"> {len(todo)} materials to download ({len(ids) - len(todo)} already present)")
    stats = {}

    def job(i):
        return download_material(lib, catalog[i], args.resolution)

    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for n, result in enumerate(pool.map(job, todo), 1):
            stats[result] = stats.get(result, 0) + 1
            if n % 25 == 0 or n == len(todo):
                print(f"> {n}/{len(todo)} {stats}", flush=True)
    return 0


# ---------------------------------------------------------------- CLIP


def load_clip():
    import open_clip
    import torch

    model, _, preprocess = open_clip.create_model_and_transforms("ViT-B-32", pretrained="laion2b_s34b_b79k")
    model.eval()
    tokenizer = open_clip.get_tokenizer("ViT-B-32")
    return model, preprocess, tokenizer, torch


def preview_crop(path, is_sphere):
    img = Image.open(path).convert("RGB")
    if is_sphere:
        # flat-ish center of the rendered sphere
        w, h = img.size
        img = img.crop((int(w * 0.3), int(h * 0.3), int(w * 0.7), int(h * 0.7)))
    return img


def game_texture_image(rgba):
    # 2x2 tiling shows the repeating pattern, like the surface in game
    rgb = Image.fromarray(rgba[..., :3])
    w, h = rgb.size
    tiled = Image.new("RGB", (w * 2, h * 2))
    for x in range(2):
        for y in range(2):
            tiled.paste(rgb, (x * w, y * h))
    return tiled.resize((224, 224), Image.BICUBIC)


def embed_images(model, preprocess, torch, images, batch=64):
    out = []
    with torch.no_grad():
        for i in range(0, len(images), batch):
            x = torch.stack([preprocess(im) for im in images[i : i + batch]])
            f = model.encode_image(x)
            out.append(torch.nn.functional.normalize(f, dim=-1).numpy())
    return np.concatenate(out) if out else np.zeros((0, 512), np.float32)


def material_text(a):
    tags = [t for t in a["tags"] if not t.isdigit() and not t.startswith(a["assetId"].lower()[:4])][:8]
    return f"a photo of {a['category'].lower()} texture, {', '.join(tags)}"


def command_embed(args):
    lib = pathlib.Path(args.library)
    catalog = load_catalog(lib)
    model, preprocess, tokenizer, torch = load_clip()
    ids, images = [], []
    for a in catalog:
        path = lib / "previews" / f"{a['id']}.png"
        if path.exists():
            ids.append(a["id"])
            images.append(preview_crop(path, a["previewIsSphere"]))
    print(f"> embedding {len(images)} previews")
    image_emb = embed_images(model, preprocess, torch, images)
    by_id = {a["id"]: a for a in catalog}
    with torch.no_grad():
        texts = [material_text(by_id[i]) for i in ids]
        text_emb = []
        for i in range(0, len(texts), 256):
            t = model.encode_text(tokenizer(texts[i : i + 256]))
            text_emb.append(torch.nn.functional.normalize(t, dim=-1).numpy())
        text_emb = np.concatenate(text_emb)
    mean_color = np.array([np.asarray(im.resize((16, 16))).reshape(-1, 3).mean(0) / 255.0 for im in images])
    np.savez(lib / "embeddings.npz", ids=np.array(ids), image=image_emb, text=text_emb, color=mean_color)
    print(f"> saved {len(ids)} embeddings")
    return 0


# ---------------------------------------------------------------- matching

# categories that never fit GoldSrc interiors/exteriors of this kind
EXCLUDED_CATEGORIES = {"facade", "ground", "grass", "snow", "leaves", "moss", "bark", "fingerprints", "smear", "candy"}


def load_game_textures(args):
    sources = {}
    for path in args.wad or []:
        sources.update(AutoPbr.read_wad(pathlib.Path(path)))
    for path in args.bsp or []:
        sources.update(AutoPbr.read_bsp(pathlib.Path(path)))
    wanted = set()
    for scene in args.scene or []:
        wanted |= AutoPbr.scene_texture_names(pathlib.Path(scene))
    if not wanted:
        wanted = set(sources)
    result = {}
    for name in sorted(wanted):
        if name.startswith(AutoPbr.SKIP_PREFIXES) or name not in sources:
            continue
        # light panels, signs, posters: keep the originals
        if name.startswith(("~", "+")) or any(k in name for k in ("sign", "poster", "light", "xray", "glass", "bottle")):
            continue
        result[name] = sources[name]
    return result


# material classes: CLIP prompts, texture-name hints, library categories that may serve them
CLASSES = {
    "plaster": (["a painted plaster wall", "a stucco wall texture", "a painted concrete wall"],
                ["wall", "plaster"], {"Painted Plaster", "Plaster", "Paint", "Concrete", "Wallpaper", "Surface Imperfections"}),
    "ceiling": (["acoustic ceiling tiles", "an office ceiling panel"],
                ["ceil"], {"Office Ceiling", "Acoustic Foam", "Painted Plaster", "Plaster", "Styrofoam", "Concrete"}),
    "concrete": (["a concrete floor", "a concrete surface", "cement"],
                 ["conc", "crete", "cement", "pave", "stp"], {"Concrete", "Asphalt", "Asphalt & Bitumen", "Plaster", "Surface Imperfections"}),
    "floor_tiles": (["floor tiles", "linoleum floor", "terrazzo floor", "ceramic tiles"],
                    ["flr", "floor", "tile"], {"Tiles", "Terrazzo", "Marble", "Ceramic", "Porcelain", "Plastic"}),
    "painted_metal": (["a painted metal panel", "a painted metal door", "a metal cabinet"],
                      ["dr", "door", "file", "trim", "elev", "truck", "cop"], {"Painted Metal", "Metal", "Sheet Metal", "Metal Plates", "Rust", "Corrugated Steel"}),
    "metal": (["a bare steel plate", "brushed metal", "a metal tank", "diamond plate"],
              ["metal", "mtl", "tnk", "vat", "pan", "duct", "pipe", "gad"], {"Metal", "Metal Plates", "Sheet Metal", "Diamond Plate", "Metal Walkway", "Rust", "Painted Metal", "Corrugated Steel", "Grate"}),
    "wood": (["wooden planks", "a wooden crate", "wood panel", "a wooden desk"],
             ["wood", "crate", "dsk", "fence", "plank"], {"Wood", "Wood Floor", "Planks", "Wood Siding", "Painted Wood", "Chipboard", "Plywood"}),
    "fabric": (["fabric", "carpet", "upholstery"],
               ["fabric", "carpet", "curtain"], {"Fabric", "Carpet", "Textiles & Leather", "Leather"}),
    "rock": (["natural rock", "a cliff face", "rocky ground"],
             ["rock", "cliff", "cave"], {"Rock", "Rocks", "Stone", "Ground", "Ground & Terrain", "Gravel"}),
    "ground": (["dirt ground", "grass", "gravel"],
               ["outside", "dirt", "grass", "ground"], {"Ground", "Ground & Terrain", "Gravel", "Grass", "Rock"}),
    "brick": (["a brick wall", "concrete blocks"],
              ["brick", "block"], {"Bricks", "Brick & Block", "Painted Bricks", "Paving Stones"}),
    # artwork that must stay as is: no material
    "decal": (["a sign with text", "a poster", "a label with writing", "a machine control panel with buttons"],
              ["sign", "poster", "hosp_0"], set()),
}

# detail layers add surface feel and must not bring a layout of their own (bricks, tiles, planks);
# per class: pattern-free categories that can serve as its detail
DETAIL_SURFACES = {
    "plaster": {"Plaster", "Painted Plaster", "Concrete", "Paint", "Surface Imperfections"},
    "ceiling": {"Plaster", "Painted Plaster", "Styrofoam", "Acoustic Foam", "Concrete"},
    "concrete": {"Concrete", "Plaster", "Asphalt", "Surface Imperfections"},
    "floor_tiles": {"Ceramic", "Porcelain", "Marble", "Terrazzo", "Plastic", "Surface Imperfections"},
    "painted_metal": {"Painted Metal", "Metal", "Rust", "Paint", "Surface Imperfections", "Scratches"},
    "metal": {"Metal", "Rust", "Scratches", "Surface Imperfections", "Painted Metal"},
    "wood": {"Wood", "Painted Wood", "Chipboard"},
    "fabric": {"Fabric", "Carpet", "Leather", "Textiles & Leather"},
    "rock": {"Rock", "Stone", "Concrete"},
    "ground": {"Ground", "Ground & Terrain", "Gravel"},
    "brick": {"Clay", "Concrete", "Plaster"},
    "decal": set(),
}

# uniform surfaces: the scan replaces the texture; structured art keeps itself and gets detail
REPLACE_CLASSES = {"plaster", "concrete", "rock", "ground", "fabric"}


def large_scale_structure(rgba):
    """Variation that survives a heavy blur, relative to brightness: stripes, wainscots, panels."""
    a = rgba[..., :3].astype(np.float32) / 255.0
    h, w = a.shape[:2]
    big = np.stack([AutoPbr.blur(a[..., c], max(h, w) / 12.0) for c in range(3)], -1)
    spread = np.sqrt(((big - big.reshape(-1, 3).mean(0)) ** 2).sum(-1).mean())
    return float(spread) / max(float(a.mean()), 0.05)


def classify(name, image_emb, class_text):
    """Returns (class, probabilities): CLIP zero-shot on the texture, biased by name hints."""
    logits = np.array([float((class_text[c] @ image_emb).max()) for c in CLASSES]) * 100.0
    lname = name.lower()
    for k, (_, hints, _) in enumerate(CLASSES.values()):
        if any(h in lname for h in hints):
            logits[k] += 4.0
    p = np.exp(logits - logits.max())
    p /= p.sum()
    return list(CLASSES)[int(p.argmax())], dict(zip(CLASSES, p.round(3).tolist()))


def command_match(args):
    lib = pathlib.Path(args.library)
    catalog = {a["id"]: a for a in load_catalog(lib)}
    emb = np.load(lib / "embeddings.npz")
    ids = list(emb["ids"])
    keep = np.array([catalog[i]["category"].lower() not in EXCLUDED_CATEGORIES for i in ids])

    textures = load_game_textures(args)
    model, preprocess, tokenizer, torch = load_clip()
    names = list(textures)
    game_emb = embed_images(model, preprocess, torch, [game_texture_image(textures[n]) for n in names])

    with torch.no_grad():
        class_text = {}
        for c, (prompts, _, _) in CLASSES.items():
            t = model.encode_text(tokenizer(prompts))
            class_text[c] = torch.nn.functional.normalize(t, dim=-1).numpy()
    categories = np.array([catalog[i]["category"] for i in ids])
    pattern_words = ("brick", "tile", "plank", "pattern", "siding", "gate", "fence", "plate", "paving",
                     "panel", "grid", "parquet", "herringbone", "stripe", "checker", "block", "slat", "board",
                     "cobble", "pavement", "floor", "wall", "masonry", "mosaic")
    patterned = np.array([
        any(w in (catalog[i]["name"] + " " + " ".join(catalog[i]["tags"])).lower() for w in pattern_words)
        for i in ids
    ])

    review_dir = lib / "review" / "game"
    review_dir.mkdir(parents=True, exist_ok=True)
    matches = {}
    for n, g in zip(names, game_emb):
        rgb = textures[n][..., :3].reshape(-1, 3).mean(0) / 255.0
        color_dist = np.linalg.norm(emb["color"] - rgb, axis=1)
        score = emb["image"] @ g + 0.5 * (emb["text"] @ g) - 0.25 * color_dist
        cls, probs = classify(n, g, class_text)
        # weight each library category by the probability of the classes it can serve
        fit = np.zeros(len(ids))
        for c, (_, _, cats) in CLASSES.items():
            fit = np.maximum(fit, probs[c] * np.isin(categories, list(cats)))
        score = score + 0.6 * fit
        score = np.where(keep, score, -9)
        order = np.argsort(-score)[: args.top]
        surface = np.isin(categories, list(DETAIL_SURFACES.get(cls, set()))) & ~patterned
        detail_order = [i for i in np.argsort(-np.where(surface & keep, score, -9))[: args.top] if surface[i]]
        image_sim = emb["image"] @ g
        game_png = review_dir / f"{n}.png"
        Image.fromarray(textures[n][..., :3]).save(game_png)
        matches[AutoPbr.material_name(n)] = {
            "texture": n,
            "size": list(textures[n].shape[1::-1]),
            "meanColor": rgb.round(4).tolist(),
            "class": cls,
            "classConfidence": round(float(probs[cls]), 3),
            "structure": round(large_scale_structure(textures[n]), 3),
            "candidates": [
                {
                    "id": ids[i],
                    "score": round(float(score[i]), 4),
                    "similarity": round(float(image_sim[i]), 4),
                    "name": catalog[ids[i]]["name"],
                    "category": catalog[ids[i]]["category"],
                }
                for i in order
            ],
            "detailCandidates": [
                {
                    "id": ids[i],
                    "score": round(float(score[i]), 4),
                    "similarity": round(float(image_sim[i]), 4),
                    "name": catalog[ids[i]]["name"],
                    "category": catalog[ids[i]]["category"],
                }
                for i in detail_order
            ],
        }
    (lib / "matches.json").write_text(json.dumps(matches, indent=1), encoding="utf-8")

    picks_path = lib / "picks.json"
    picks = json.loads(picks_path.read_text(encoding="utf-8")) if picks_path.exists() else {}
    added = 0
    for texture in args.reset:
        name = AutoPbr.material_name(texture)
        if name in picks:
            picks[name]["auto"] = True
    for name, m in matches.items():
        if name not in picks or picks[name].get("auto"):
            if m["class"] == "decal":
                picks[name] = {"material": None, "mode": "detail", "auto": True}
            else:
                uniform = m.get("structure", 1.0) < 0.3
                mode = "replace" if m["class"] in REPLACE_CLASSES and uniform else "detail"
                if mode == "replace" and m["candidates"][0].get("similarity", 0) < 0.65:
                    mode = "detail"  # no close look-alike: keep the original art
                pool = m["candidates"] if mode == "replace" else m["detailCandidates"]
                confident = m.get("classConfidence", 0) >= 0.6
                picks[name] = {"material": pool[0]["id"] if pool and confident else None, "mode": mode, "auto": True}
            added += 1
    picks_path.write_text(json.dumps(picks, indent=1), encoding="utf-8")
    print(f"> {len(matches)} textures matched, {added} automatic picks added")
    return 0


# ---------------------------------------------------------------- review page

REVIEW_HTML = """<!doctype html><html><head><meta charset="utf-8"><title>Material picks</title>
<style>
body{background:#1b1b1b;color:#ddd;font:13px sans-serif;margin:16px}
.row{display:flex;gap:8px;align-items:flex-start;margin:0 0 14px;padding:8px;background:#242424;border-radius:6px}
.game{width:150px}.game img,.cand img{width:128px;height:128px;image-rendering:pixelated;border:3px solid transparent;border-radius:4px}
.cand{width:134px;text-align:center;cursor:pointer;font-size:11px}.cand.sel img{border-color:#4caf50}
.cand.none img{opacity:.3}.mode{margin-top:6px}.mode label{display:block}
#bar{position:sticky;top:0;background:#1b1b1b;padding:8px 0;z-index:2}button{font-size:14px;padding:6px 14px}
.auto{color:#c90}.saved{color:#4caf50}
</style></head><body>
<div id="bar"><button onclick="save()">Save picks</button> <span id="status"></span>
 &nbsp;Click a candidate to pick it, click it again for "none". Mode: replace = scan becomes the texture (tinted to the original colour); detail = original texture + scan detail.</div>
<div id="rows"></div>
<script>
let matches={}, picks={};
async function load(){
 matches=await (await fetch('matches.json')).json(); picks=await (await fetch('picks.json')).json();
 const root=document.getElementById('rows');
 for(const [name,m] of Object.entries(matches)){
  const p=picks[name]||{material:null,mode:'detail'};
  const row=document.createElement('div');row.className='row';
  row.innerHTML=`<div class="game"><img src="game/${encodeURIComponent(m.texture)}.png"><div>${m.texture}<br>${m.size[0]}x${m.size[1]}</div>
   <div class="mode"><label><input type="radio" name="m_${name}" value="detail" ${p.mode!=='replace'?'checked':''}> detail</label>
   <label><input type="radio" name="m_${name}" value="replace" ${p.mode==='replace'?'checked':''}> replace</label></div>
   <div class="${p.auto?'auto':''}">${p.auto?'auto pick':''}</div></div>`;
  const wrap=document.createElement('div');wrap.style.display='contents';row.appendChild(wrap);
  const fill=()=>{wrap.innerHTML='';
  const list=modeOf(name)==='replace'?m.candidates:(m.detailCandidates||m.candidates);
  for(const c of list){
   const d=document.createElement('div');d.className='cand'+(p.material===c.id?' sel':'');
   d.innerHTML=`<img src="previews/${c.id}.png"><div>${c.name}<br>${c.category}</div>`;
   d.onclick=()=>{const cur=picks[name]||{};const sel=cur.material===c.id?null:c.id;
     picks[name]={material:sel,mode:modeOf(name)};wrap.querySelectorAll('.cand').forEach(e=>e.classList.remove('sel'));
     if(sel)d.classList.add('sel');row.querySelector('.auto').textContent='';status('unsaved');};
   d.className='cand'+((picks[name]||{}).material===c.id?' sel':'');
   wrap.appendChild(d);
  }};
  root.appendChild(row);
  fill();
  row.querySelectorAll('input[type=radio]').forEach(r=>r.onchange=()=>{picks[name]=Object.assign(picks[name]||{material:null},{mode:modeOf(name),auto:false});fill();status('unsaved');});
 }
}
function modeOf(name){return document.querySelector(`input[name="m_${CSS.escape(name)}"]:checked`).value}
function status(s){const e=document.getElementById('status');e.textContent=s;e.className=s==='saved'?'saved':'';}
async function save(){const r=await fetch('picks.json',{method:'POST',body:JSON.stringify(picks,null,1)});status(r.ok?'saved':'save failed');}
load();
</script></body></html>"""


def command_review(args):
    lib = pathlib.Path(args.library)
    (lib / "review").mkdir(parents=True, exist_ok=True)
    (lib / "review" / "index.html").write_text(REVIEW_HTML, encoding="utf-8")

    class Handler(http.server.SimpleHTTPRequestHandler):
        def translate_path(self, path):
            path = urllib.parse.unquote(urllib.parse.urlparse(path).path).lstrip("/")
            if path in ("", "index.html"):
                return str(lib / "review" / "index.html")
            if path.startswith("game/"):
                return str(lib / "review" / path)
            if path.startswith("previews/") or path in ("matches.json", "picks.json"):
                return str(lib / path)
            return str(lib / "review" / "404")

        def do_POST(self):
            if self.path != "/picks.json":
                self.send_error(404)
                return
            body = self.rfile.read(int(self.headers["Content-Length"]))
            data = json.loads(body)
            (lib / "picks.json").write_text(json.dumps(data, indent=1), encoding="utf-8")
            self.send_response(200)
            self.end_headers()

        def log_message(self, *a):
            pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    print(f"> review page: http://127.0.0.1:{args.port}/  (Ctrl+C to stop)", flush=True)
    server.serve_forever()


# ---------------------------------------------------------------- import


def load_map(folder, files, key, mode="L", size=None):
    if key not in files:
        return None
    img = Image.open(folder / files[key])
    img = img.convert(mode) if mode else img
    if size:
        img = img.resize(size, Image.LANCZOS)
    return img


def to_array(img):
    return np.asarray(img).astype(np.float32) / (65535.0 if np.asarray(img).dtype == np.uint16 else 255.0)


def convert_material(lib, asset_id, size, tint=None, repeat=1):
    """Returns (albedo RGB uint8, normal RGB uint8, ORM RGBA uint8) at size x size."""
    folder = material_dir(lib, asset_id)
    meta = json.loads((folder / "material.json").read_text(encoding="utf-8"))
    files = meta["files"]
    sz = (size, size)

    tile = size // repeat
    sz_tile = (tile, tile)

    def tiled(img):
        if img is None or repeat == 1:
            return img
        img = img.resize(sz_tile, Image.LANCZOS)
        out = Image.new(img.mode, sz)
        for x in range(repeat):
            for y in range(repeat):
                out.paste(img, (x * tile, y * tile))
        return out

    def load(folder_, files_, key, mode="L", size_=None):
        img = load_map(folder_, files_, key, mode, None)
        if img is None:
            return None
        return tiled(img) if repeat > 1 else img.resize(sz, Image.LANCZOS)

    albedo = to_array(load(folder, files, "color", "RGB", sz))
    if tint is not None:
        # match the original's average colour (in linear space), keep the scan's variation
        lin = AutoPbr.srgb_to_linear(albedo)
        target = AutoPbr.srgb_to_linear(np.asarray(tint, np.float32))
        lin = lin * (target / np.maximum(lin.reshape(-1, 3).mean(0), 1e-4))
        lin = np.clip(lin, 0, 1)
        albedo = np.where(lin <= 0.0031308, lin * 12.92, 1.055 * lin ** (1 / 2.4) - 0.055)

    normal_img = load(folder, files, "normal_gl", "RGB", sz)
    if normal_img is not None:
        n = to_array(normal_img) * 2.0 - 1.0
        # OpenGL convention: +G = up (-v); RTGL1: +G = +v (image rows)
        n[..., 1] = -n[..., 1]
    else:
        n = np.zeros(sz + (3,), np.float32)
        n[..., 2] = 1

    rough = load(folder, files, "roughness", "L", sz)
    rough = to_array(rough) if rough is not None else np.full(sz, 0.8, np.float32)
    ao = load(folder, files, "ao", "L", sz)
    ao = to_array(ao) if ao is not None else np.ones(sz, np.float32)
    metal = load(folder, files, "metalness", "L", sz)
    metal = to_array(metal) if metal is not None else np.zeros(sz, np.float32)
    height = load(folder, files, "height", None, sz)
    if height is not None:
        h = to_array(height.convert("I;16") if height.mode.startswith("I") else height.convert("L"))
        lo, hi = np.percentile(h, 1), np.percentile(h, 99)
        h = np.clip((h - lo) / max(hi - lo, 1e-4), 0, 1)
    else:
        h = np.ones(sz, np.float32)

    albedo8 = np.clip(albedo * 255 + 0.5, 0, 255).astype(np.uint8)
    return albedo8, AutoPbr.encode_normal(n), AutoPbr.encode_orm(ao, rough, metal, h), meta


def merge_textures_json(path, entries):
    """Updates/creates entries in a compact textures.json without reformatting the rest."""
    raw = path.read_text(encoding="utf-8")
    decoder = json.JSONDecoder()
    for name, fields in entries.items():
        marker = '{"textureName":' + json.dumps(name) + ","
        at = raw.find(marker)
        if at >= 0:
            obj, end = decoder.raw_decode(raw, at)
            obj.update(fields)
            raw = raw[:at] + json.dumps(obj, separators=(",", ":")) + raw[end:]
        else:
            body = raw.rstrip()
            assert body.endswith("]}")
            obj = {"textureName": name, **fields}
            raw = body[:-2] + "," + json.dumps(obj, separators=(",", ":")) + "]}" + raw[len(body):]
    json.loads(raw)
    path.write_text(raw, encoding="utf-8", newline="")


def command_import(args):
    lib = pathlib.Path(args.library)
    picks = json.loads((lib / "picks.json").read_text(encoding="utf-8"))
    matches = json.loads((lib / "matches.json").read_text(encoding="utf-8"))
    writer = AutoPbr.Writer(pathlib.Path(args.output), args.force, args.dry_run, pathlib.Path(args.compiled) if args.compiled else None)
    entries = {}
    used_details = set()
    sources = []
    for name, pick in sorted(picks.items()):
        asset_id = pick.get("material")
        if not asset_id or not is_downloaded(lib, asset_id):
            continue
        m = matches.get(name, {})
        mode = pick.get("mode", "detail")
        if mode == "replace":
            tex_w = (m.get("size") or [128, 128])[0]
            scan = json.loads((material_dir(lib, asset_id) / "material.json").read_text(encoding="utf-8"))
            scan_units = (scan["sizeCm"] or 100.0) * UNITS_PER_CM
            repeat = int(max(1, min(4, round(tex_w / scan_units))))
            size = int(min(1024, max(256, 2 ** round(np.log2(tex_w * 8)))))
            size -= size % repeat
            albedo, normal, orm, meta = convert_material(lib, asset_id, size, tint=m.get("meanColor"), repeat=repeat)
            writer.write(f"{name}.png", albedo)
            writer.write(f"{name}_n.png", normal)
            writer.write(f"{name}_orm.png", orm)
            # the scan is the material: no preset values or procedural detail on top
            entries[name] = {"preset": "", "parallaxDepth": 1.0, "detailStrength": 0.0}
        else:
            detail = f"detail/{asset_id}"
            if detail not in used_details:
                albedo, normal, orm, meta = convert_material(lib, asset_id, args.detail_size)
                writer.write(f"{detail}.png", albedo)
                writer.write(f"{detail}_n.png", normal)
                writer.write(f"{detail}_orm.png", orm)
                used_details.add(detail)
            meta = json.loads((material_dir(lib, asset_id) / "material.json").read_text(encoding="utf-8"))
            size_units = (meta["sizeCm"] or 100.0) * UNITS_PER_CM
            entries[name] = {"detailMaterial": detail, "detailSize": round(size_units, 1), "detailStrength": 0.6}
        sources.append({"texture": name, "material": asset_id, "mode": mode, "url": meta.get("url"), "license": "CC0 1.0"})
        print(f"> {name}: {mode} {asset_id}")
    writer.save()
    out = pathlib.Path(args.output)
    if not args.dry_run:
        (out / "material-sources.json").write_text(json.dumps(sources, indent=1), encoding="utf-8")
        pathlib.Path(args.entries).write_text(json.dumps(entries, indent=1), encoding="utf-8")
        for target in args.merge or []:
            merge_textures_json(pathlib.Path(target), entries)
            print(f"> merged into {target}")
    print(f"> {writer.written} files written, {len(writer.kept)} hand-authored kept; textures.json entries -> {args.entries}")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--library", default=str(DEFAULT_LIBRARY))
    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("catalog").set_defaults(func=command_catalog)

    p = sub.add_parser("fetch")
    p.add_argument("--all", action="store_true")
    p.add_argument("--ids", nargs="*")
    p.add_argument("--top", type=int, default=3, help="with matches.json: download the best N per texture")
    p.add_argument("--resolution", default="1k")
    p.add_argument("--jobs", type=int, default=4)
    p.set_defaults(func=command_fetch)

    sub.add_parser("embed").set_defaults(func=command_embed)

    p = sub.add_parser("match")
    p.add_argument("--wad", nargs="*")
    p.add_argument("--bsp", nargs="*")
    p.add_argument("--scene", nargs="*")
    p.add_argument("--top", type=int, default=8)
    p.add_argument("--reset", nargs="*", default=[], help="texture names whose manual picks become automatic again")
    p.set_defaults(func=command_match)

    p = sub.add_parser("review")
    p.add_argument("--port", type=int, default=8765)
    p.set_defaults(func=command_review)

    p = sub.add_parser("import")
    p.add_argument("--output", required=True, help="mat_dev folder")
    p.add_argument("--compiled", help="mat folder (protects hand-made KTX2)")
    p.add_argument("--entries", required=True, help="where to write the textures.json entries to merge")
    p.add_argument("--merge", nargs="*", help="textures.json files to merge the entries into")
    p.add_argument("--detail-size", type=int, default=512)
    p.add_argument("--force", action="store_true")
    p.add_argument("--dry-run", action="store_true")
    p.set_defaults(func=command_import)

    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
