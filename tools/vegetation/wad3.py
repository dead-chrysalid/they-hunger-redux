"""WAD3 / BSP miptex extraction to PIL images."""
import struct
from PIL import Image

def miptex_to_image(data, off=0):
    name, w, h, o0, o1, o2, o3 = struct.unpack_from('<16sII4I', data, off)
    name = name.split(b'\0')[0].decode('latin-1').lower()
    if o0 == 0:
        return name, None
    pix = data[off + o0: off + o0 + w * h]
    # palette after the 4 mips: 2-byte count then 256*3
    pal_off = off + o3 + (w // 8) * (h // 8)
    n = struct.unpack_from('<H', data, pal_off)[0]
    pal = data[pal_off + 2: pal_off + 2 + 768]
    img = Image.frombytes('P', (w, h), bytes(pix))
    img.putpalette(pal)
    rgba = img.convert('RGBA')
    if name.startswith('{'):
        px = rgba.load()
        for y in range(h):
            for x in range(w):
                if pix[y * w + x] == 255:
                    px[x, y] = (0, 0, 0, 0)
    return name, rgba

def wad_textures(path):
    d = open(path, 'rb').read()
    magic, num, diroff = struct.unpack_from('<4sii', d, 0)
    out = {}
    for i in range(num):
        filepos, disksize, size, typ, comp, pad1, pad2, name = struct.unpack_from('<iiibbbb16s', d, diroff + i * 32)
        if typ != 0x43:
            continue
        nm = name.split(b'\0')[0].decode('latin-1').lower()
        out[nm] = (d, filepos)
    return out
