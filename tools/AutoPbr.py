"""Generate PBR maps for GoldSrc textures and a procedural detail-material library.

Writes RayTracedGL1 development textures (PNG) into a mat_dev folder; compile them with
CreateKTX2.py afterwards. Conventions (see RayTracedGL1 HitInfo.inl):

  <name>_n.png    tangent-space normal, R = +u, G = +v (image rows), encoded as n * 0.5 + 0.5
  <name>_orm.png  R = occlusion, G = roughness, B = metallic, A = height (1 - top, 0 - deepest)

Hand-authored files are never overwritten: every generated file is recorded with its hash in
<output>/autopbr-manifest.json, and a file that is missing from it (or was edited after
generation) is left alone unless --force is given.

Commands:
  textures  extract textures from WAD/BSP files and generate _n / _orm for them
  detail    generate the procedural detail library into <output>/detail
"""

import argparse
import hashlib
import json
import pathlib
import struct
import sys
import zlib

import numpy as np
from PIL import Image

MANIFEST_NAME = "autopbr-manifest.json"

# Generation parameters per textures.json preset ("@name"); "" is the default.
#   bump       normal-map strength
#   rough      mean roughness baked into _orm (a textures.json roughnessDefault replaces it)
#   roughVar   roughness variation from the albedo
#   metal      metallic baked into _orm
#   invert     height from brightness: False - bright is high, True - dark is high
#   masonry    bevel width in source texels: height from mortar/grout lines (bricks, blocks,
#              tiles) instead of brightness; mortar polarity (dark or light) is detected
GENERATION = {
    "": {"bump": 1.0, "rough": 0.85, "roughVar": 0.15, "metal": 0.0, "invert": False},
    "@concrete": {"bump": 1.4, "rough": 0.9, "roughVar": 0.1, "metal": 0.0, "invert": False},
    "@plaster": {"bump": 0.8, "rough": 0.85, "roughVar": 0.1, "metal": 0.0, "invert": False},
    "@tile": {"bump": 1.2, "rough": 0.35, "roughVar": 0.25, "metal": 0.0, "invert": False, "masonry": 0.75},
    "@rock": {"bump": 1.6, "rough": 0.9, "roughVar": 0.1, "metal": 0.0, "invert": False},
    "@metal": {"bump": 0.3, "rough": 0.4, "roughVar": 0.2, "metal": 1.0, "invert": False},
    "@metal_painted": {"bump": 0.45, "rough": 0.55, "roughVar": 0.25, "metal": 0.0, "invert": False},
    "@metal_rusty": {"bump": 0.9, "rough": 0.75, "roughVar": 0.2, "metal": 0.6, "invert": False},
    "@wood": {"bump": 1.0, "rough": 0.7, "roughVar": 0.15, "metal": 0.0, "invert": False},
    "@glass": {"bump": 0.2, "rough": 0.05, "roughVar": 0.02, "metal": 0.0, "invert": False},
    "@brick": {"bump": 1.3, "rough": 0.85, "roughVar": 0.1, "metal": 0.0, "invert": False, "masonry": 1.0},
    "@stone": {"bump": 1.5, "rough": 0.9, "roughVar": 0.1, "metal": 0.0, "invert": False, "masonry": 2.0},
    "@tiles": {"bump": 1.0, "rough": 0.35, "roughVar": 0.2, "metal": 0.0, "invert": False, "masonry": 0.75},
}

SKIP_PREFIXES = ("sky", "aaatrigger", "clip", "origin", "null", "hint", "skip", "!", "black")


# ---------------------------------------------------------------- GoldSrc texture sources


def _read_miptex(data, offset):
    name = data[offset : offset + 16].split(b"\0", 1)[0].decode("latin-1").lower()
    width, height = struct.unpack_from("<II", data, offset + 16)
    offsets = struct.unpack_from("<4I", data, offset + 24)
    if offsets[0] == 0 or width == 0 or height == 0:
        return name, None  # external (WAD) texture referenced by a BSP
    pixels = np.frombuffer(data, np.uint8, width * height, offset + offsets[0]).reshape(height, width)
    palette_offset = offset + offsets[3] + (width // 8) * (height // 8) + 2
    palette = np.frombuffer(data, np.uint8, 768, palette_offset).reshape(256, 3)
    rgba = np.empty((height, width, 4), np.uint8)
    rgba[..., :3] = palette[pixels]
    rgba[..., 3] = 255
    if name.startswith("{"):
        rgba[pixels == 255, 3] = 0
    return name, rgba


def read_wad(path):
    data = path.read_bytes()
    magic, count, directory = struct.unpack_from("<4sII", data, 0)
    if magic != b"WAD3":
        raise ValueError(f"{path}: not a WAD3 file")
    result = {}
    for i in range(count):
        filepos, _, _, kind, compression = struct.unpack_from("<IIIBB", data, directory + i * 32)
        if kind != 0x43 or compression != 0:
            continue
        name, rgba = _read_miptex(data, filepos)
        if rgba is not None:
            result[name] = rgba
    return result


def read_bsp(path):
    data = path.read_bytes()
    version = struct.unpack_from("<I", data, 0)[0]
    if version != 30:
        raise ValueError(f"{path}: BSP version {version}, expected 30")
    lump_offset, lump_size = struct.unpack_from("<II", data, 4 + 2 * 8)
    if lump_size == 0:
        return {}
    count = struct.unpack_from("<I", data, lump_offset)[0]
    result = {}
    for i in range(count):
        miptex_offset = struct.unpack_from("<i", data, lump_offset + 4 + i * 4)[0]
        if miptex_offset < 0:
            continue
        name, rgba = _read_miptex(data, lump_offset + miptex_offset)
        if rgba is not None:
            result[name] = rgba
    return result


def material_name(texture_name):
    return f"#maps/{texture_name}.mip"


def canonical_rule_name(name):
    # same as RayTracedGL1 CanonicalTextureRuleName: -0..-9 random tiles share rules
    leaf = name.rfind("/") + 1
    if len(name) > leaf + 1 and name[leaf] == "-" and name[leaf + 1].isdigit():
        name = name[: leaf + 1] + "0" + name[leaf + 2 :]
    return name


# ---------------------------------------------------------------- image processing (tileable)


def blur(a, sigma):
    if sigma <= 0:
        return a
    h, w = a.shape
    fy = np.fft.fftfreq(h)[:, None]
    fx = np.fft.fftfreq(w)[None, :]
    kernel = np.exp(-2.0 * np.pi**2 * sigma**2 * (fx**2 + fy**2))
    return np.real(np.fft.ifft2(np.fft.fft2(a) * kernel))


def blur_aniso(a, sigma_x, sigma_y):
    h, w = a.shape
    fy = np.fft.fftfreq(h)[:, None]
    fx = np.fft.fftfreq(w)[None, :]
    kernel = np.exp(-2.0 * np.pi**2 * ((sigma_x * fx) ** 2 + (sigma_y * fy) ** 2))
    return np.real(np.fft.ifft2(np.fft.fft2(a) * kernel))


def upscale_tileable(rgb, factor):
    h, w = rgb.shape[:2]
    tiled = np.tile(rgb, (3, 3, 1))
    image = Image.fromarray(tiled).resize((w * 3 * factor, h * 3 * factor), Image.LANCZOS)
    big = np.asarray(image)
    return big[h * factor : 2 * h * factor, w * factor : 2 * w * factor]


def srgb_to_linear(c):
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


def normal_from_height(height, strength):
    # central differences with wrap; n = (-dh/du, -dh/dv, 1), v along image rows
    dhdu = (np.roll(height, -1, axis=1) - np.roll(height, 1, axis=1)) * 0.5
    dhdv = (np.roll(height, -1, axis=0) - np.roll(height, 1, axis=0)) * 0.5
    n = np.stack([-dhdu * strength, -dhdv * strength, np.ones_like(height)], axis=-1)
    n /= np.linalg.norm(n, axis=-1, keepdims=True)
    return n


def encode_normal(n):
    rgb = np.clip((n * 0.5 + 0.5) * 255.0 + 0.5, 0, 255).astype(np.uint8)
    rgb[..., 2] = 255  # unused by the renderer (BC5 keeps R, G)
    return rgb


def encode_orm(ao, rough, metal, height):
    orm = np.stack([ao, rough, metal, height], axis=-1)
    return np.clip(orm * 255.0 + 0.5, 0, 255).astype(np.uint8)


def normalize_signal(a):
    std = float(a.std())
    return (a - float(a.mean())) / std if std > 1e-6 else np.zeros_like(a)


def _erode(mask):
    """4-neighbour erosion with wrap-around (textures tile)"""
    return (
        mask
        & np.roll(mask, 1, axis=0)
        & np.roll(mask, -1, axis=0)
        & np.roll(mask, 1, axis=1)
        & np.roll(mask, -1, axis=1)
    )


def _line_score(mask):
    """how much a mask looks like straight mortar courses: mean of the densest rows / columns"""
    rows = np.sort(mask.mean(axis=1))[::-1]
    cols = np.sort(mask.mean(axis=0))[::-1]
    k = max(1, len(rows) // 20)
    return max(float(rows[:k].mean()), float(cols[:k].mean()))


def masonry_height(luma, upscale, bevel_texels):
    """Height of bricks / blocks / tiles: plateaus bevelled towards the mortar lines.

    Mortar is the darkest or the brightest ~20% of the band-passed luminance, whichever
    forms straighter lines. Returns (height in [0, 1], mortar mask)."""
    h, w = luma.shape
    band = blur(luma - blur(luma, 0.06 * max(h, w)), 0.4 * upscale)

    best = None
    for sign in (-1.0, 1.0):
        s = normalize_signal(band * sign)
        # mortar runs in straight lines: long horizontal courses, shorter vertical joints;
        # averaging along them suppresses specks and stains
        along_x = blur_aniso(s, 3.0 * upscale, 0.35 * upscale)
        along_y = blur_aniso(s, 0.35 * upscale, 1.5 * upscale)
        lines = np.maximum(along_x, along_y)
        mask = lines > max(float(np.percentile(lines, 80.0)), 0.35)
        mask = blur(mask.astype(np.float32), 0.5 * upscale) > 0.5
        score = _line_score(mask) * float(s[mask].mean() if mask.any() else 0.0)
        if best is None or score > best[0]:
            best = (score, mask)
    mortar = best[1]

    # distance to the mortar in texels, up to the bevel width
    steps = max(1, int(round(bevel_texels * upscale)))
    inside = ~mortar
    dist = np.zeros_like(luma)
    for _ in range(steps):
        dist += inside
        inside = _erode(inside)
    plateau = np.clip(dist / steps, 0.0, 1.0) ** 0.6

    # surface relief of the bricks themselves, and a rough mortar bed
    detail = normalize_signal(band)
    height = 0.12 + 0.76 * plateau + 0.06 * np.clip(detail, -2.0, 2.0) * plateau
    height = np.where(mortar, 0.05 + 0.04 * np.clip(detail, -2.0, 2.0), height)
    return np.clip(blur(height, 0.35 * upscale), 0.0, 1.0), mortar


def generate_maps(rgba, params, upscale):
    """Returns (normal RGB, ORM RGBA) at the upscaled resolution."""
    rgb = upscale_tileable(rgba[..., :3], upscale).astype(np.float32) / 255.0
    luma = rgb @ np.array([0.2126, 0.7152, 0.0722], np.float32)  # perceptual (sRGB) luma
    h, w = luma.shape

    # band-pass: drop baked large-scale shading, smooth the upscaled pixel steps
    band = luma - blur(luma, 0.12 * max(h, w))
    band = blur(band, 0.5 * upscale)
    signal = normalize_signal(band)
    if params["invert"]:
        signal = -signal
    height = np.clip(0.5 + signal / 5.0, 0.0, 1.0)
    mortar = None
    if params.get("masonry"):
        height, mortar = masonry_height(luma, upscale, params["masonry"])

    # bump strength in "height units per texel", independent of the upscale factor
    normal = normal_from_height(height, params["bump"] * 6.0 * upscale / 4.0)

    cavity = np.clip((blur(height, 2.0 * upscale) - height) * 3.0, 0.0, 1.0)
    ao = 1.0 - cavity * 0.4

    darkness = -normalize_signal(blur(luma, 0.5 * upscale))
    rough = params["rough"] + params["roughVar"] * np.clip(darkness * 0.5 + cavity * 1.5, -1.0, 1.0)
    rough = np.clip(rough, 0.02, 1.0)
    metal = np.full_like(height, params["metal"])

    if mortar is not None:
        ao = np.where(mortar, ao * 0.75, ao)
        rough = np.where(mortar, np.clip(rough + 0.1, 0.02, 1.0), rough)
        height_pom = height
    else:
        height_pom = blur(height, 0.75 * upscale)
    return encode_normal(normal), encode_orm(ao, rough, metal, height_pom)


# ---------------------------------------------------------------- procedural detail library


def spectral_noise(size, beta, rng, aniso=(1.0, 1.0)):
    fy = np.fft.fftfreq(size)[:, None] * aniso[1]
    fx = np.fft.fftfreq(size)[None, :] * aniso[0]
    f = np.sqrt(fx**2 + fy**2)
    f[0, 0] = 1.0
    amplitude = f ** (-beta / 2.0)
    amplitude[0, 0] = 0.0
    phase = rng.uniform(0, 2 * np.pi, (size, size))
    return normalize_signal(np.real(np.fft.ifft2(amplitude * np.exp(1j * phase))))


def detail_concrete(size, rng):
    grain = spectral_noise(size, 1.2, rng)
    blotch = spectral_noise(size, 3.0, rng)
    pits = (blur(rng.random((size, size)), 0.7) > 0.535).astype(np.float32)
    pits = blur(pits, 0.8)
    height = 0.5 + 0.12 * grain + 0.06 * blotch - 0.5 * pits
    albedo = 1.0 + 0.06 * blotch + 0.04 * grain - 0.35 * pits
    rough = 0.85 + 0.06 * grain - 0.05 * blotch + 0.1 * pits
    return albedo, rough, height, 2.5


def detail_plaster(size, rng):
    soft = spectral_noise(size, 3.5, rng)
    grain = spectral_noise(size, 0.8, rng)
    height = 0.5 + 0.2 * soft + 0.04 * grain
    albedo = 1.0 + 0.04 * soft + 0.02 * grain
    rough = 0.8 + 0.05 * grain
    return albedo, rough, height, 1.5


def detail_metal_brushed(size, rng):
    streaks = normalize_signal(blur_aniso(rng.standard_normal((size, size)), 40.0, 0.6))
    smudge = spectral_noise(size, 3.0, rng)
    scratches = (blur_aniso(rng.random((size, size)), 25.0, 0.4) > 0.53).astype(np.float32)
    height = 0.5 + 0.05 * streaks - 0.15 * scratches
    albedo = 1.0 + 0.04 * streaks + 0.05 * smudge + 0.1 * scratches
    rough = 0.35 + 0.05 * streaks + 0.12 * smudge - 0.1 * scratches
    return albedo, rough, height, 1.0


def detail_rust(size, rng):
    blotch = spectral_noise(size, 2.6, rng)
    grain = spectral_noise(size, 1.0, rng)
    rust = np.clip((blotch - 0.3) * 2.0, 0.0, 1.0)
    height = 0.5 + 0.15 * rust * grain + 0.05 * blotch
    albedo = 1.0 - 0.25 * rust + 0.05 * grain
    rough = 0.5 + 0.4 * rust + 0.05 * grain
    return albedo, rough, height, 1.5


DETAILS = {
    "concrete": detail_concrete,
    "plaster": detail_plaster,
    "metal_brushed": detail_metal_brushed,
    "rust": detail_rust,
}


# ---------------------------------------------------------------- output with manifest


class Writer:
    def __init__(self, root, force, dry_run, compiled=None):
        self.root = root
        self.compiled = compiled
        self.force = force
        self.dry_run = dry_run
        self.manifest_path = root / MANIFEST_NAME
        self.manifest = {}
        if self.manifest_path.is_file():
            self.manifest = json.loads(self.manifest_path.read_text(encoding="utf-8"))
        self.written = 0
        self.kept = []

    def can_write(self, relative):
        path = self.root / relative
        recorded = self.manifest.get(relative)
        if self.force:
            return True
        # a compiled texture without a generated source is hand-authored (its source may be gone)
        if recorded is None and self.compiled is not None:
            if (self.compiled / relative).with_suffix(".ktx2").exists():
                return False
        if not path.exists():
            return True
        return recorded is not None and recorded == sha256(path)

    def write(self, relative, array):
        if not self.can_write(relative):
            self.kept.append(relative)
            return
        if self.dry_run:
            self.written += 1
            return
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        Image.fromarray(array).save(path)
        self.manifest[relative] = sha256(path)
        self.written += 1

    def save(self):
        if not self.dry_run:
            self.root.mkdir(parents=True, exist_ok=True)
            self.manifest_path.write_text(
                json.dumps(dict(sorted(self.manifest.items())), indent=1) + "\n", encoding="utf-8"
            )


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


# ---------------------------------------------------------------- texture rules


def read_rules(paths):
    """textures.json files, later ones override earlier ones (field level)."""
    rules = {}
    for path in paths:
        if not path.is_file():
            continue
        for entry in json.loads(path.read_text(encoding="utf-8")).get("array", []):
            key = canonical_rule_name(entry.get("textureName", ""))
            rules.setdefault(key, {}).update(entry)
    return rules


def preset_of(name, rules):
    return rules.get(canonical_rule_name(name), {}).get("preset", "")


def scene_texture_names(gltf_path):
    data = json.loads(gltf_path.read_text(encoding="utf-8"))
    names = set()
    for image in data.get("images", []):
        uri = image.get("uri", "").replace("%23", "#")
        if "#maps/" in uri and uri.endswith(".mip.tga"):
            names.add(uri.split("#maps/", 1)[1][: -len(".mip.tga")].lower())
    return names


# ---------------------------------------------------------------- commands


def command_textures(args):
    sources = {}
    for path in args.wad or []:
        sources.update(read_wad(pathlib.Path(path)))
    # BSP-embedded textures take precedence, as the engine prefers them
    for path in args.bsp or []:
        sources.update(read_bsp(pathlib.Path(path)))
    if not sources:
        print("No textures found in the given WAD/BSP files", file=sys.stderr)
        return 2

    wanted = set()
    for scene in args.scene or []:
        wanted |= scene_texture_names(pathlib.Path(scene))
    wanted |= {n.lower() for n in args.name or []}
    if not wanted:
        wanted = set(sources)

    rules = read_rules([pathlib.Path(p) for p in args.rules or []])
    writer = Writer(
        pathlib.Path(args.output), args.force, args.dry_run, pathlib.Path(args.compiled) if args.compiled else None
    )
    missing = []
    for texture in sorted(wanted):
        if texture.startswith(SKIP_PREFIXES):
            continue
        rgba = sources.get(texture)
        if rgba is None:
            missing.append(texture)
            continue
        name = material_name(texture)
        preset = preset_of(name, rules)
        params = dict(GENERATION.get(preset, GENERATION[""]))
        params["bump"] *= args.bump_scale
        upscale = max(1, min(args.upscale, 1024 // max(rgba.shape[:2])))
        normal, orm = generate_maps(rgba, params, upscale)
        writer.write(f"{name}_n.png", normal)
        writer.write(f"{name}_orm.png", orm)
        print(f"> {name} ({preset or 'default'}, {rgba.shape[1]}x{rgba.shape[0]} -> x{upscale})")

    writer.save()
    print(f"> {writer.written} files written, {len(writer.kept)} hand-authored kept")
    for kept in writer.kept:
        print(f"  kept {kept}")
    if missing:
        print(f"> {len(missing)} textures not found in the sources: {', '.join(missing[:20])}")
    return 0


def command_detail(args):
    writer = Writer(
        pathlib.Path(args.output), args.force, args.dry_run, pathlib.Path(args.compiled) if args.compiled else None
    )
    for name, generator in DETAILS.items():
        if args.name and name not in args.name:
            continue
        rng = np.random.default_rng(zlib.crc32(name.encode()) if args.seed is None else args.seed)
        albedo, rough, height, bump = generator(args.size, rng)
        albedo = np.clip(albedo * 0.5, 0.0, 1.0)  # neutral = 0.5 linear; the renderer divides by the average
        albedo_srgb = np.where(albedo <= 0.0031308, albedo * 12.92, 1.055 * albedo ** (1 / 2.4) - 0.055)
        albedo_rgb = np.clip(np.repeat(albedo_srgb[..., None], 3, -1) * 255 + 0.5, 0, 255).astype(np.uint8)
        height = np.clip(height, 0.0, 1.0)
        normal = normal_from_height(height, bump * 4.0)
        orm = encode_orm(np.ones_like(height), np.clip(rough, 0.02, 1.0), np.zeros_like(height), height)
        writer.write(f"detail/{name}.png", albedo_rgb)
        writer.write(f"detail/{name}_n.png", encode_normal(normal))
        writer.write(f"detail/{name}_orm.png", orm)
        print(f"> detail/{name}")
    writer.save()
    print(f"> {writer.written} files written, {len(writer.kept)} hand-authored kept")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)

    textures = sub.add_parser("textures", help="generate _n / _orm for GoldSrc textures")
    textures.add_argument("--wad", nargs="*", help="WAD3 files with the textures")
    textures.add_argument("--bsp", nargs="*", help="BSP files (embedded textures)")
    textures.add_argument("--scene", nargs="*", help="limit to textures used by these glTF scenes")
    textures.add_argument("--name", nargs="*", help="limit to these texture names (without #maps/ and .mip)")
    textures.add_argument("--rules", nargs="*", help="textures.json files for presets (later wins)")
    textures.add_argument("--output", required=True, help="mat_dev folder")
    textures.add_argument("--compiled", help="mat folder: keep slots that already have a hand-made KTX2 there")
    textures.add_argument("--upscale", type=int, default=4)
    textures.add_argument("--bump-scale", type=float, default=1.0, help="multiplies the preset's normal strength")
    textures.add_argument("--force", action="store_true", help="overwrite hand-authored files too")
    textures.add_argument("--dry-run", action="store_true")
    textures.set_defaults(func=command_textures)

    detail = sub.add_parser("detail", help="generate the procedural detail library")
    detail.add_argument("--output", required=True, help="mat_dev folder; files go to <output>/detail")
    detail.add_argument("--name", nargs="*", choices=sorted(DETAILS))
    detail.add_argument("--compiled", help="mat folder: keep slots that already have a hand-made KTX2 there")
    detail.add_argument("--size", type=int, default=256)
    detail.add_argument("--seed", type=int)
    detail.add_argument("--force", action="store_true")
    detail.add_argument("--dry-run", action="store_true")
    detail.set_defaults(func=command_detail)

    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
