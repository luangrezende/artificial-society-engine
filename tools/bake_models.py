"""Bake the Kenney CC0 models the viewer uses into one vertex-coloured pack (standard library only).

Each model becomes flat-shaded triangles with an sRGB colour per vertex: textured surfaces take the palette
colour under the triangle's centre, flat surfaces take their material colour remapped to the SA palette.
Houses are baked once per Kenney palette variation so roofs and walls differ across the village.

Pack layout (little endian): b"ASEM", u32 version, u32 model count, then per model:
u8 name length, name (ASCII), u32 vertex count, vertices of 3 f32 position, 3 f32 normal, 4 u8 RGBA.

Usage: python -I tools/bake_models.py --assets assets/kenney --out build/.../models.bin
"""

import argparse
import json
import math
import struct
import zlib
from pathlib import Path

NATURE = [
    "tree_default", "tree_oak", "tree_detailed", "tree_fat", "tree_pineDefaultA", "tree_pineRoundB", "tree_tall",
    "tree_cone", "tree_plateau", "plant_bushLarge", "plant_bushDetailed", "plant_bush", "rock_largeA", "rock_largeB",
    "rock_largeC", "rock_largeD", "rock_tallA", "rock_tallB", "rock_tallC", "grass_large", "grass", "grass_leafsLarge",
    "flower_redA", "flower_yellowA", "flower_purpleA", "flower_yellowB", "flower_redB", "crops_dirtRow",
    "crops_cornStageB", "crops_cornStageD", "crops_wheatStageA", "crops_wheatStageB", "stump_round", "log_stack",
    "log_stackLarge", "statue_obelisk",
]
CITY = ["tree-small"]
HOUSES = [f"building-type-{c}" for c in "abcdefghijklmnopqrstu"]
VARIATIONS = ["colormap", "variation-a", "variation-b", "variation-c"]

# Kenney's flat colours remapped to the map's natural palette, by material name.
PALETTE = {
    "leafsGreen": "56683A", "leafsDark": "3F5030", "woodBark": "5E4A38", "woodBarkDark": "4A3B2E",
    "woodInner": "B09A78", "woodDark": "4A3B2E", "grass": "66763E", "corn": "C2A75C", "colorRed": "A8574E",
    "colorYellow": "C9AA52", "colorPurple": "7F6C98", "stone": "A9A499", "stoneDark": "838078",
}
ROCK_PALETTE = {"dirt": "8E8A80", "grass": "66763E", "_defaultMat": "9E998F"}
CROP_PALETTE = {"dirt": "6E5840", "dirtDark": "58462F", "_defaultMat": "B79E58", "woodInner": "A88A4A"}


def read_png(path):
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", path
    pos, idat, palette, alpha = 8, b"", None, None
    width = height = depth = ctype = 0
    while pos < len(data):
        length, kind = struct.unpack(">I4s", data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        pos += 12 + length
        if kind == b"IHDR":
            width, height, depth, ctype, _, _, interlace = struct.unpack(">IIBBBBB", body)
            assert depth == 8 and interlace == 0, f"unsupported PNG {path}"
        elif kind == b"PLTE":
            palette = [tuple(body[i:i + 3]) for i in range(0, len(body), 3)]
        elif kind == b"tRNS":
            alpha = body
        elif kind == b"IDAT":
            idat += body
    channels = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ctype]
    raw = zlib.decompress(idat)
    stride = width * channels
    rows, prev = [], bytearray(stride)
    for y in range(height):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - channels] if i >= channels else 0
            b = prev[i]
            c = prev[i - channels] if i >= channels else 0
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + b) & 255
            elif f == 3:
                line[i] = (line[i] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append(bytes(line))
        prev = line

    def pixel(x, y):
        row = rows[y]
        if ctype == 3:
            r, g, b = palette[row[x]]
            return (r, g, b)
        if ctype in (2, 6):
            return tuple(row[x * channels:x * channels + 3])
        v = row[x * channels]
        return (v, v, v)

    return width, height, pixel


def to_srgb(c):
    return round(255 * (c * 12.92 if c <= 0.0031308 else 1.055 * c ** (1 / 2.4) - 0.055))


def hex_rgb(h):
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16))


def mat4_trs(node):
    t = node.get("translation", [0, 0, 0])
    x, y, z, w = node.get("rotation", [0, 0, 0, 1])
    s = node.get("scale", [1, 1, 1])
    r = [
        [1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
        [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
        [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)],
    ]
    m = [[r[i][j] * s[j] for j in range(3)] + [t[i]] for i in range(3)]
    return m + [[0, 0, 0, 1]]


def mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def apply(m, p):
    return tuple(m[i][0] * p[0] + m[i][1] * p[1] + m[i][2] * p[2] + m[i][3] for i in range(3))


def bake(path, texture_override=None):
    blob = path.read_bytes()
    jlen = struct.unpack("<I", blob[12:16])[0]
    doc = json.loads(blob[20:20 + jlen])
    bin_start = 20 + jlen + 8
    binary = blob[bin_start:]
    family = ROCK_PALETTE if path.stem.startswith("rock_") else CROP_PALETTE if path.stem.startswith("crops_") else {}
    images = {}

    def accessor(i):
        a = doc["accessors"][i]
        view = doc["bufferViews"][a["bufferView"]]
        fmt = {5126: "f", 5123: "H", 5125: "I", 5121: "B"}[a["componentType"]]
        n = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
        size = struct.calcsize(fmt)
        stride = view.get("byteStride", size * n)
        base = view.get("byteOffset", 0) + a.get("byteOffset", 0)
        return [struct.unpack_from("<" + fmt * n, binary, base + k * stride) for k in range(a["count"])]

    def image_for(material):
        info = material.get("pbrMetallicRoughness", {}).get("baseColorTexture")
        if info is None:
            return None
        src = doc["images"][doc["textures"][info["index"]]["source"]]["uri"]
        file = path.parent / src
        if texture_override:
            file = file.with_name(texture_override + ".png")
        if file not in images:
            images[file] = read_png(file)
        return images[file]

    out = []

    def walk(index, parent):
        node = doc["nodes"][index]
        m = mul(parent, mat4_trs(node))
        if "mesh" in node:
            for prim in doc["meshes"][node["mesh"]]["primitives"]:
                pos = accessor(prim["attributes"]["POSITION"])
                uv = accessor(prim["attributes"]["TEXCOORD_0"]) if "TEXCOORD_0" in prim["attributes"] else None
                idx = [i[0] for i in accessor(prim["indices"])] if "indices" in prim else list(range(len(pos)))
                material = doc["materials"][prim["material"]] if "material" in prim else {}
                name = material.get("name", "")
                factor = material.get("pbrMetallicRoughness", {}).get("baseColorFactor", [1, 1, 1, 1])
                flat = family.get(name) or PALETTE.get(name)
                base = hex_rgb(flat) if flat else tuple(to_srgb(c) for c in factor[:3])
                image = image_for(material)
                for t in range(0, len(idx) - 2, 3):
                    tri = [apply(m, pos[idx[t + k]]) for k in range(3)]
                    e1 = [tri[1][i] - tri[0][i] for i in range(3)]
                    e2 = [tri[2][i] - tri[0][i] for i in range(3)]
                    n = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
                    ln = math.sqrt(sum(c * c for c in n)) or 1.0
                    n = tuple(c / ln for c in n)
                    color = base
                    if image is not None and uv is not None:
                        w, h, pixel = image
                        u = sum(uv[idx[t + k]][0] for k in range(3)) / 3
                        v = sum(uv[idx[t + k]][1] for k in range(3)) / 3
                        texel = pixel(min(w - 1, max(0, int((u % 1.0) * w))), min(h - 1, max(0, int((v % 1.0) * h))))
                        color = tuple(min(255, texel[i] * base[i] // 255) for i in range(3))
                    for p in tri:
                        out.append((p, n, color))
        for child in node.get("children", []):
            walk(child, m)

    identity = [[1 if i == j else 0 for j in range(4)] for i in range(4)]
    for root in doc["scenes"][doc.get("scene", 0)]["nodes"]:
        walk(root, identity)
    return out


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--assets", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    jobs = [(n, args.assets / "nature-kit/models" / f"{n}.glb", None) for n in NATURE]
    jobs += [(n, args.assets / "city-kit-suburban/models" / f"{n}.glb", None) for n in CITY]
    jobs += [(f"{n}#{k}", args.assets / "city-kit-suburban/models" / f"{n}.glb", var)
             for n in HOUSES for k, var in enumerate(VARIATIONS)]
    pack = bytearray(b"ASEM" + struct.pack("<II", 1, len(jobs)))
    for name, path, var in jobs:
        verts = bake(path, None if var == "colormap" else var)
        pack += struct.pack("<B", len(name)) + name.encode("ascii") + struct.pack("<I", len(verts))
        for p, n, c in verts:
            pack += struct.pack("<6f4B", *p, *n, *c, 255)
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(bytes(pack))
    print(f"baked {len(jobs)} models into {args.out} ({len(pack) // 1024} KiB)")


if __name__ == "__main__":
    main()
