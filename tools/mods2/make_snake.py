#!/usr/bin/env python3
"""The models and pictures of Snake (mods2/snake/assets), made of figures: make_snake.py <assets folder>

All of it is white and grey: the script gives it the colours of the pilot's theme.

gem.glb    a pellet: a cut stone standing on its point, its edges in light, a white spark in it
halo.png   the glow round a pellet
skin.png   the tail's skin: across it one of its six sides with an edge in light at each hand, along it a light
           and a dark stretch of 2 m, each with a joint
"""
import json, math, struct, sys, zlib
import numpy as np

mix = lambda a, b, k: a + (b - a) * k


def png(px):
    """px: height x width x 3 or 4, 0 to 1"""
    a = (np.clip(px, 0, 1) * 255 + 0.5).astype(np.uint8)
    h, w, c = a.shape
    raw = b"".join(b"\0" + a[y].tobytes() for y in range(h))
    piece = lambda k, d: struct.pack(">I", len(d)) + k + d + struct.pack(">I", zlib.crc32(k + d))
    return b"\x89PNG\r\n\x1a\n" + piece(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6 if c == 4 else 2, 0, 0, 0)) + piece(b"IDAT", zlib.compress(raw, 9)) + piece(b"IEND", b"")


def glb(parts, picture):
    """parts: (corners, places in the picture or None, triangles, material)"""
    blob, views, accessors, prims = b"", [], [], []

    def put(data, target=None):
        nonlocal blob
        views.append({"buffer": 0, "byteOffset": len(blob), "byteLength": len(data), **({"target": target} if target else {})})
        blob += data + b"\0" * (-len(data) % 4)
        return len(views) - 1

    for p, uv, ix, mat in parts:
        p = np.array(p, np.float32)
        at = {"POSITION": len(accessors)}
        accessors.append({"bufferView": put(p.tobytes(), 34962), "componentType": 5126, "count": len(p), "type": "VEC3", "min": p.min(0).tolist(), "max": p.max(0).tolist()})
        if uv is not None:
            at["TEXCOORD_0"] = len(accessors)
            accessors.append({"bufferView": put(np.array(uv, np.float32).tobytes(), 34962), "componentType": 5126, "count": len(p), "type": "VEC2"})
        prims.append({"attributes": at, "indices": len(accessors), "material": mat})
        accessors.append({"bufferView": put(np.array(ix, np.uint16).tobytes(), 34963), "componentType": 5123, "count": len(ix), "type": "SCALAR"})
    image = put(picture)
    unlit = {"KHR_materials_unlit": {}}
    doc = {
        "asset": {"version": "2.0", "generator": "make_snake.py"}, "extensionsUsed": ["KHR_materials_unlit"],
        "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0, "name": "gem"}], "meshes": [{"primitives": prims}],
        "materials": [
            {"name": "facets", "alphaMode": "BLEND", "extensions": unlit, "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}},
            {"name": "spark", "extensions": unlit, "pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1]}}],
        "textures": [{"source": 0, "sampler": 0}], "samplers": [{"magFilter": 9729, "minFilter": 9987, "wrapS": 33071, "wrapT": 33071}],
        "images": [{"bufferView": image, "mimeType": "image/png"}],
        "bufferViews": views, "accessors": accessors, "buffers": [{"byteLength": len(blob)}]}
    j = json.dumps(doc, separators=(",", ":")).encode()
    j += b" " * (-len(j) % 4)
    return struct.pack("<III", 0x46546C67, 2, 28 + len(j) + len(blob)) + struct.pack("<II", len(j), 0x4E4F534A) + j + struct.pack("<II", len(blob), 0x004E4942) + blob


CELL = 128
FACET = 0.5                                                     # how light it is between its edges (pellets.luau makes up for it)
CORNERS = np.array([[0.06, 0.94], [0.94, 0.94], [0.5, 0.06]])   # of a facet, in its cell


def gem():
    """r = 1: its four corners round the middle; 1.35 up and down to its points"""
    px = np.zeros((2 * CELL, 4 * CELL, 4))
    y, x = (np.mgrid[0:CELL, 0:CELL] + 0.5) / CELL
    a, b, c = CORNERS
    away = np.full((CELL, CELL), 9.0)                           # from the nearest of its three sides, inside of it
    for p, q in ((a, b), (b, c), (c, a)):
        d = q - p
        n = np.array([-d[1], d[0]]) / np.hypot(*d)
        s = np.sign(np.dot((a + b + c) / 3 - p, n))
        away = np.minimum(away, ((x - p[0]) * n[0] + (y - p[1]) * n[1]) * s)
    line = np.clip(1.35 - np.maximum(away, 0) / 0.03, 0, 1)
    for k in range(4):                                          # lit from one side: it is seen to turn
        lit = 0.5 + 0.5 * math.cos((k + 0.5) * math.pi / 2 - 0.6)
        for low in range(2):
            alpha = 0.10 + 0.28 * lit if low else 0.20 + 0.45 * lit
            cell = px[low * CELL:(low + 1) * CELL, k * CELL:(k + 1) * CELL]
            cell[..., :3] = mix(FACET, 1.0, line[..., None])
            cell[..., 3] = mix(alpha, 1.0, line)
    p, uv, back, front = [], [], [], []
    for low in range(2):
        for k in range(4):
            a0, a1 = k * math.pi / 2, (k + 1) * math.pi / 2
            n = len(p)
            p += [(math.sin(a0), 0, math.cos(a0)), (math.sin(a1), 0, math.cos(a1)), (0, -1.35 if low else 1.35, 0)]
            uv += [((k + c[0]) / 4, (low + c[1]) / 2) for c in CORNERS]
            out, ins = [n, n + 1, n + 2], [n, n + 2, n + 1]
            front += ins if low else out
            back += out if low else ins
    # The far sides first, seen from within, then the near ones over them.
    q = 0.16
    s = [(q, 0, 0), (-q, 0, 0), (0, q, 0), (0, -q, 0), (0, 0, q), (0, 0, -q)]
    t = [0, 2, 4, 4, 2, 1, 1, 2, 5, 5, 2, 0, 4, 3, 0, 1, 3, 4, 5, 3, 1, 0, 3, 5]
    return glb([(p, uv, back + front, 0), (s, None, t, 1)], png(px))


def halo():
    y, x = (np.mgrid[0:128, 0:128] + 0.5) / 64 - 1
    px = np.ones((128, 128, 4))
    px[..., 3] = np.clip(1 - np.hypot(x, y), 0, 1) ** 1.6
    return png(px)


PANEL = 0.55                                                    # (tail.luau makes up for it)


def skin():
    w, h = 64, 128
    y, x = np.mgrid[0:h, 0:w] + 0.5
    band = np.where(y < h / 2, 1.0, 0.84)
    edge = np.clip(1.5 - np.minimum(x, w - x) / 1.6, 0, 1)
    along = np.minimum(y % (h / 2), h / 2 - y % (h / 2))
    joint = 0.45 * np.clip(1.5 - along / 1.2, 0, 1)
    v = mix(PANEL * band, 1.0, np.maximum(edge, joint))
    return png(np.repeat(v[..., None], 3, 2))


to = sys.argv[1]
for name, data in (("gem.glb", gem()), ("halo.png", halo()), ("skin.png", skin())):
    with open(f"{to}/{name}", "wb") as f:
        f.write(data)
    print(name, len(data), "bytes")
