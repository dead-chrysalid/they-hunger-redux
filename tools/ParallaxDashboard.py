"""Local dashboard for picking map textures that get parallax in the retro look.

    python tools/ParallaxDashboard.py [--runtime work/hybrid] [--extra-runtime work/hybrid-bench] [--port 8765]

Lists every texture the runtime's maps use, with its current state (parallax / old material / none).
"Preview" builds height maps in memory; "Generate" writes _n / _orm into the mat_dev work folder,
compiles them to KTX2, copies them into the runtimes' rt/mat and marks the textures
"retroParallax" (plus the chosen preset) in rt/data/textures.json. The game reloads both live.
"""

import argparse
import base64
import http.server
import io
import json
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import threading
import urllib.parse

import numpy as np
from PIL import Image

TOOLS = pathlib.Path(__file__).resolve().parent
ROOT = TOOLS.parent
sys.path.insert(0, str(TOOLS))
import AutoPbr as A  # noqa: E402

LOCK = threading.Lock()
PRESETS = ["@brick", "@stone", "@tile", "@tiles", "@wood", "@rock", "@concrete", "@plaster",
           "@metal_rusty", "@metal_painted", "@metal"]
KEYWORDS = {
    "brick": ["brick", "brk", "bric"],
    "stone": ["stone", "cobble", "cobl", "rock", "flag", "block", "cinder"],
    "wood": ["wood", "wd", "plank", "board", "crate", "barn", "fence"],
    "tile": ["tile", "tl", "flr", "floor"],
}


def bsp_texture_names(path):
    data = path.read_bytes()
    off, size = struct.unpack_from("<II", data, 4 + 2 * 8)
    if size == 0:
        return []
    count = struct.unpack_from("<I", data, off)[0]
    names = []
    for i in range(count):
        o = struct.unpack_from("<i", data, off + 4 + i * 4)[0]
        if o < 0:
            continue
        names.append(data[off + o:off + o + 16].split(b"\0")[0].decode("latin1").lower())
    return names


def canonical(name):
    return A.canonical_rule_name(A.material_name(name)).lower()


def guess_kind(name):
    for kind, words in KEYWORDS.items():
        if any(w in name for w in words):
            return kind
    return ""


class State:
    def __init__(self, runtime, extra, workdir):
        self.runtime = runtime
        self.runtimes = [runtime] + extra
        self.workdir = workdir
        self.dev = workdir / "mat_dev"
        self.compiled = workdir / "mat"
        self.sources = {}
        for game in ("valve", "HungerRedux"):
            for wad in sorted((runtime / game).glob("*.wad")):
                try:
                    self.sources.update(A.read_wad(wad))
                except Exception:
                    pass
        self.usage = {}
        for bsp in sorted((runtime / "HungerRedux" / "maps").glob("*.bsp")):
            try:
                self.sources.update(A.read_bsp(bsp))
                for n in set(bsp_texture_names(bsp)):
                    self.usage.setdefault(n, []).append(bsp.stem)
            except Exception as e:
                print(f"skip {bsp.name}: {e}")
        self.thumbs = {}

    def textures_json(self, runtime):
        return runtime / "rt" / "data" / "textures.json"

    def rules(self):
        d = json.loads(self.textures_json(self.runtime).read_text(encoding="utf-8"))
        rules = {}
        for e in d.get("array", []):
            rules.setdefault(A.canonical_rule_name(e.get("textureName", "")).lower(), {}).update(e)
        return rules

    def listing(self):
        rules = self.rules()
        mat = {p.name.lower() for p in (self.runtime / "rt" / "mat" / "#maps").glob("*.ktx2")}
        seen = {}
        for name, maps in self.usage.items():
            if (name.startswith(A.SKIP_PREFIXES) or name.startswith(("+", "!", "{", "~")) or name == "sky"
                    or name not in self.sources or not re.fullmatch(r"[a-z0-9_\-#]+", name)):
                continue
            key = canonical(name)
            if key in seen:
                seen[key]["maps"] = sorted(set(seen[key]["maps"]) | set(maps))
                continue
            entry = rules.get(key, {})
            preset = entry.get("preset", "")
            pentry = rules.get(preset.lower(), {}) if preset else {}
            depth = entry.get("parallaxDepth", pentry.get("parallaxDepth", 0))
            keep = entry.get("retroKeepPbr", pentry.get("retroKeepPbr", False))
            par = entry.get("retroParallax", pentry.get("retroParallax", False))
            base = f"{name}.mip".lower()
            has_n = f"{base}_n.ktx2" in mat
            has_orm = f"{base}_orm.ktx2" in mat
            has_albedo = f"{base}.ktx2" in mat
            if (par or keep) and depth > 0 and has_orm:
                status = "parallax" if par else "pbr"
            elif has_orm or has_n or has_albedo:
                status = "material"
            else:
                status = "none"
            rgba = self.sources[name]
            seen[key] = {
                "name": name, "maps": sorted(maps), "w": int(rgba.shape[1]), "h": int(rgba.shape[0]),
                "status": status, "preset": preset, "depth": depth, "kind": guess_kind(name),
                "hasAlbedo": has_albedo, "hasOrm": has_orm,
                "generated": (self.dev / "#maps" / f"{name}.mip_orm.png").is_file(),
            }
        return sorted(seen.values(), key=lambda t: t["name"])

    def png(self, arr, scale=1):
        im = Image.fromarray(arr)
        if scale != 1:
            im = im.resize((im.width * scale, im.height * scale), Image.NEAREST)
        b = io.BytesIO()
        im.save(b, "PNG")
        return b.getvalue()

    def thumb(self, name):
        if name not in self.thumbs:
            rgba = self.sources[name]
            self.thumbs[name] = self.png(rgba[:, :, :3].copy())
        return self.thumbs[name]

    def height_png(self, name):
        p = self.dev / "#maps" / f"{name}.mip_orm.png"
        if not p.is_file():
            return None
        a = np.asarray(Image.open(p).convert("RGBA"))[:, :, 3]
        return self.png(np.ascontiguousarray(a))

    def preview(self, name, preset):
        rgba = self.sources[name]
        params = dict(A.GENERATION.get(preset, A.GENERATION[""]))
        upscale = max(1, min(4, 1024 // max(rgba.shape[:2])))
        _, orm = A.generate_maps(rgba, params, upscale)
        return self.png(np.ascontiguousarray(orm[:, :, 3]))

    def generate(self, items):
        rules = self.rules()
        mat = {p.name.lower() for p in (self.runtime / "rt" / "mat" / "#maps").glob("*.ktx2")}
        log, written = [], []
        out = self.dev / "#maps"
        out.mkdir(parents=True, exist_ok=True)
        for it in items:
            name, preset = it["name"], it["preset"]
            base = f"{name}.mip"
            old = f"{base}_orm.ktx2".lower() in mat and not (out / f"{base}_orm.png").is_file()
            if old and not it.get("replace"):
                log.append(f"{name}: kept its existing material maps (tick 'replace' to regenerate)")
            else:
                rgba = self.sources[name]
                params = dict(A.GENERATION.get(preset, A.GENERATION[""]))
                upscale = max(1, min(4, 1024 // max(rgba.shape[:2])))
                normal, orm = A.generate_maps(rgba, params, upscale)
                Image.fromarray(normal).save(out / f"{base}_n.png")
                Image.fromarray(orm).save(out / f"{base}_orm.png")
                written.append(base)
                log.append(f"{name}: generated ({preset})")
        if written:
            comp = ROOT / "dependencies" / "CompressonatorCLI-4.5.52" / "compressonatorcli.exe"
            r = subprocess.run([sys.executable, str(TOOLS / "CreateKTX2.py"), "--input", str(self.dev),
                                "--output", str(self.compiled), "--cache", str(self.workdir / "ktx2-cache.json"),
                                "--compressor", str(comp)], capture_output=True, text=True)
            if r.returncode != 0:
                log.append("KTX2 compile failed:\n" + r.stdout[-2000:] + r.stderr[-2000:])
            for rt in self.runtimes:
                dst = rt / "rt" / "mat" / "#maps"
                for base in written:
                    for suf in ("_n", "_orm"):
                        src = self.compiled / "#maps" / f"{base}{suf}.ktx2"
                        if src.is_file():
                            shutil.copy2(src, dst / src.name)
        for rt in self.runtimes:
            self.update_json(rt, {canonical(i["name"]): i for i in items}, add=True)
        return log

    def update_json(self, rt, items, add):
        path = self.textures_json(rt)
        d = json.loads(path.read_text(encoding="utf-8"))
        found = set()
        for e in d["array"]:
            key = A.canonical_rule_name(e.get("textureName", "")).lower()
            if key in items:
                found.add(key)
                self.apply(e, items[key], add)
        if add:
            for key, it in items.items():
                if key not in found:
                    e = {"textureName": A.canonical_rule_name(A.material_name(it["name"]))}
                    self.apply(e, it, add)
                    d["array"].append(e)
        tmp = path.with_suffix(".tmp")
        tmp.write_text(json.dumps(d, indent=2), encoding="utf-8")
        tmp.replace(path)

    @staticmethod
    def apply(e, it, add):
        if add:
            e["preset"] = it["preset"]
            e["retroParallax"] = True
            if it.get("depth"):
                e["parallaxDepth"] = float(it["depth"])
            else:
                e.pop("parallaxDepth", None)
        else:
            e.pop("retroParallax", None)

    def remove(self, names):
        for rt in self.runtimes:
            self.update_json(rt, {canonical(n): {"name": n} for n in names}, add=False)
        return [f"{n}: parallax off" for n in names]


PAGE = r"""<!doctype html><html><head><meta charset="utf-8"><title>Parallax textures</title>
<style>
body{margin:0;background:#16171a;color:#ddd;font:13px system-ui,sans-serif}
header{position:sticky;top:0;z-index:2;background:#1f2126;padding:10px 14px;border-bottom:1px solid #333;display:flex;flex-wrap:wrap;gap:10px;align-items:center}
header input,header select,header button{background:#2a2d33;color:#ddd;border:1px solid #444;border-radius:4px;padding:5px 8px;font:inherit}
header button{cursor:pointer}header button.primary{background:#3d6b45;border-color:#4f8a59}
header button:disabled{opacity:.4;cursor:default}
#grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(150px,1fr));gap:8px;padding:12px}
.card{background:#202227;border:2px solid #2b2e34;border-radius:6px;padding:6px;cursor:pointer;position:relative}
.card.sel{border-color:#6fb37b}
.card img{width:100%;aspect-ratio:1;object-fit:cover;image-rendering:pixelated;display:block;border-radius:3px;background:#000}
.card .h{position:absolute;top:6px;right:6px;width:46%;border:1px solid #000;display:none}
.card.showh .h{display:block}
.n{margin-top:4px;font-weight:600;word-break:break-all}.m{color:#888;font-size:11px}
.b{display:inline-block;font-size:10px;padding:1px 5px;border-radius:8px;margin-top:3px}
.parallax{background:#2f5d38}.pbr{background:#28507a}.material{background:#6a4a1d}.none{background:#3a3a3a}
#log{white-space:pre-wrap;font-size:12px;color:#9c9;max-height:90px;overflow:auto;flex-basis:100%}
label{display:flex;gap:4px;align-items:center}
</style></head><body>
<header>
 <input id="q" placeholder="search name / map" size="18">
 <select id="st"><option value="">all states</option><option value="none">no material</option><option value="material">old material only</option><option value="parallax">parallax (retro)</option><option value="pbr">full PBR kept</option><option value="todo">not parallax yet</option></select>
 <select id="kind"><option value="">all kinds</option><option>brick</option><option>stone</option><option>wood</option><option>tile</option></select>
 <select id="sort"><option value="name">sort: name</option><option value="maps">sort: most maps</option></select>
 <label><input type="checkbox" id="onlysel"> only selected</label>
 <span id="count"></span>
 <span style="flex:1"></span>
 preset <select id="preset"></select>
 depth <input id="depth" size="4" placeholder="preset">
 <label title="regenerate maps for textures that already have a material"><input type="checkbox" id="replace"> replace old maps</label>
 <button id="prev">Preview heights</button>
 <button id="gen" class="primary">Generate + apply</button>
 <button id="rem">Remove parallax</button>
 <button id="clr">Clear selection</button>
 <div id="log"></div>
</header>
<div id="grid"></div>
<script>
let T=[],sel=new Set(),prev={};
const $=id=>document.getElementById(id);
const PRESETS=__PRESETS__;
$('preset').innerHTML=PRESETS.map(p=>`<option>${p}</option>`).join('');
const label={none:'no material',material:'old material',parallax:'parallax',pbr:'full PBR'};
async function load(){T=await (await fetch('/api/textures')).json();render();}
function vis(t){const q=$('q').value.toLowerCase(),st=$('st').value,k=$('kind').value;
 if(q&&!t.name.includes(q)&&!t.maps.some(m=>m.includes(q)))return false;
 if(st==='todo'){if(t.status==='parallax'||t.status==='pbr')return false}else if(st&&t.status!==st)return false;
 if(k&&t.kind!==k)return false; if($('onlysel').checked&&!sel.has(t.name))return false; return true;}
function render(){const v=T.filter(vis);if($('sort').value==='maps')v.sort((a,b)=>b.maps.length-a.maps.length);$('count').textContent=`${v.length} shown, ${sel.size} selected`;
 $('grid').innerHTML=v.map(t=>{const h=prev[t.name]||(t.generated?`/height/${encodeURIComponent(t.name)}?${t.depth}`:'');
 return `<div class="card ${sel.has(t.name)?'sel':''} ${h?'showh':''}" data-n="${t.name}">
 <img loading="lazy" src="/img/${encodeURIComponent(t.name)}">${h?`<img class="h" src="${h}">`:''}
 <div class="n">${t.name}</div><div class="m">${t.w}×${t.h} · ${t.maps.length} map${t.maps.length>1?'s':''}: ${t.maps.slice(0,4).join(' ')}${t.maps.length>4?' …':''}</div>
 <span class="b ${t.status}">${label[t.status]}${t.preset?' · '+t.preset:''}${t.status==='parallax'||t.status==='pbr'?' · '+t.depth:''}</span></div>`}).join('');}
$('grid').onclick=e=>{const c=e.target.closest('.card');if(!c)return;const n=c.dataset.n;sel.has(n)?sel.delete(n):sel.add(n);c.classList.toggle('sel');$('count').textContent=`${T.filter(vis).length} shown, ${sel.size} selected`;};
['q','st','kind','onlysel','sort'].forEach(i=>$(i).oninput=render);
$('clr').onclick=()=>{sel.clear();render()};
async function post(url,body){const r=await fetch(url,{method:'POST',body:JSON.stringify(body)});return r.json();}
function items(){return [...sel].map(n=>({name:n,preset:$('preset').value,depth:parseFloat($('depth').value)||0,replace:$('replace').checked}));}
$('prev').onclick=async()=>{if(!sel.size)return;$('log').textContent='building previews…';
 const r=await post('/api/preview',items());for(const k in r)prev[k]=r[k];$('log').textContent=`${Object.keys(r).length} previews (top-right inset: white = high)`;render();};
$('gen').onclick=async()=>{if(!sel.size)return;$('gen').disabled=true;$('log').textContent='generating + compiling…';
 const r=await post('/api/generate',items());$('log').textContent=r.join('\n');$('gen').disabled=false;prev={};await load();};
$('rem').onclick=async()=>{if(!sel.size)return;const r=await post('/api/remove',[...sel]);$('log').textContent=r.join('\n');await load();};
load();
</script></body></html>"""


def make_handler(state):
    class H(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def send(self, body, ctype="application/json", code=200):
            if isinstance(body, (dict, list)):
                body = json.dumps(body).encode()
            elif isinstance(body, str):
                body = body.encode()
            self.send_response(code)
            self.send_header("Content-Type", ctype)
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

        def do_GET(self):
            u = urllib.parse.urlparse(self.path)
            p = urllib.parse.unquote(u.path)
            if p == "/":
                return self.send(PAGE.replace("__PRESETS__", json.dumps(PRESETS)), "text/html")
            if p == "/api/textures":
                with LOCK:
                    return self.send(state.listing())
            if p.startswith("/img/") and p[5:] in state.sources:
                return self.send(state.thumb(p[5:]), "image/png")
            if p.startswith("/height/"):
                b = state.height_png(p[8:])
                if b:
                    return self.send(b, "image/png")
            self.send({"error": "not found"}, code=404)

        def do_POST(self):
            body = json.loads(self.rfile.read(int(self.headers.get("Content-Length", 0))) or b"[]")
            p = urllib.parse.urlparse(self.path).path
            with LOCK:
                try:
                    if p == "/api/preview":
                        out = {}
                        for it in body:
                            b = state.preview(it["name"], it["preset"])
                            out[it["name"]] = "data:image/png;base64," + base64.b64encode(b).decode()
                        return self.send(out)
                    if p == "/api/generate":
                        return self.send(state.generate(body))
                    if p == "/api/remove":
                        return self.send(state.remove(body))
                except Exception as e:
                    return self.send([f"error: {e}"], code=500)
            self.send({"error": "not found"}, code=404)

    return H


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--runtime", default=str(ROOT / "work" / "hybrid"))
    ap.add_argument("--extra-runtime", nargs="*", default=[str(ROOT / "work" / "hybrid-bench")])
    ap.add_argument("--workdir", default=str(ROOT / "work" / "mat-hybrid"), help="holds mat_dev, mat, ktx2-cache.json")
    ap.add_argument("--port", type=int, default=8765)
    args = ap.parse_args()
    extra = [pathlib.Path(p) for p in args.extra_runtime if pathlib.Path(p).is_dir()]
    state = State(pathlib.Path(args.runtime), extra, pathlib.Path(args.workdir))
    print(f"{len(state.usage)} textures used by maps; http://localhost:{args.port}/")
    http.server.ThreadingHTTPServer(("127.0.0.1", args.port), make_handler(state)).serve_forever()


if __name__ == "__main__":
    main()
