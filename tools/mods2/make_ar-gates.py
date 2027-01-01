#!/usr/bin/env python3
"""What the game mods2/ar-gates brings: its models (.glb) and pictures (.png), all worked out here.

    python3 tools/mods2/make_ar-gates.py mods2/ar-gates/assets

Nothing but Python's own library. The figures are those of the goggles' own drawing of a course (ar/scene.cpp,
ar/ghost_lines.cpp): lines of light so many metres to each side, never thinner or thicker than so many pixels.
A line of light is two strips with a picture of its glow on them, one across the other, so it is seen from every side.
A model's axes: glTF's, +Y up, and its front is +Z.
"""
import json
import math
import os
import struct
import sys
import zlib

F = 866.0            # the lens the widths in pixels are worked out for: 1920 wide, 127 degrees
R = 3.0              # a gate's opening is 6 m across; the script sizes it for the others


def png(w, h, at):
    """at(x, y) with x, y from 0 to 1 gives (r, g, b, a), each 0 to 1."""
    raw = bytearray()
    for j in range(h):
        raw.append(0)
        for i in range(w):
            raw += bytes(max(0, min(255, round(255 * c))) for c in at((i + 0.5) / w, (j + 0.5) / h))

    def piece(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    return b"\x89PNG\r\n\x1a\n" + piece(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) + piece(b"IDAT", zlib.compress(bytes(raw), 9)) + piece(b"IEND", b"")


class Glb:
    def __init__(self):
        self.bin = bytearray()
        self.j = {"asset": {"version": "2.0", "generator": "fpvOS make_ar-gates.py"}, "scene": 0, "scenes": [{"nodes": []}], "nodes": [], "meshes": [],
                  "materials": [], "accessors": [], "bufferViews": [], "extensionsUsed": ["KHR_materials_unlit"]}

    def view(self, data):
        while len(self.bin) % 4:
            self.bin.append(0)
        self.j["bufferViews"].append({"buffer": 0, "byteOffset": len(self.bin), "byteLength": len(data)})
        self.bin += data
        return len(self.j["bufferViews"]) - 1

    def material(self, picture=None, colour=(1, 1, 1, 1), both=True):
        m = {"pbrMetallicRoughness": {"baseColorFactor": list(colour), "metallicFactor": 0}, "doubleSided": both, "extensions": {"KHR_materials_unlit": {}}}
        if picture:
            self.j.setdefault("images", []).append({"bufferView": self.view(picture), "mimeType": "image/png"})
            self.j.setdefault("samplers", [{"wrapS": 33071, "wrapT": 33071}])
            self.j.setdefault("textures", []).append({"source": len(self.j["images"]) - 1, "sampler": 0})
            m["pbrMetallicRoughness"]["baseColorTexture"] = {"index": len(self.j["textures"]) - 1}
            m["alphaMode"] = "BLEND"
        self.j["materials"].append(m)
        return len(self.j["materials"]) - 1

    def mesh(self, name, material, pos, uv, tri):
        def acc(data, kind, comp, n, more=None):
            self.j["accessors"].append({"bufferView": self.view(data), "componentType": comp, "count": n, "type": kind, **(more or {})})
            return len(self.j["accessors"]) - 1
        lo = [min(p[k] for p in pos) for k in range(3)]
        hi = [max(p[k] for p in pos) for k in range(3)]
        at = {"POSITION": acc(b"".join(struct.pack("<3f", *p) for p in pos), "VEC3", 5126, len(pos), {"min": lo, "max": hi})}
        if uv:
            at["TEXCOORD_0"] = acc(b"".join(struct.pack("<2f", *p) for p in uv), "VEC2", 5126, len(uv))
        ix = acc(b"".join(struct.pack("<H", i) for i in tri), "SCALAR", 5123, len(tri))
        self.j["meshes"].append({"name": name, "primitives": [{"attributes": at, "indices": ix, "material": material}]})
        self.j["nodes"].append({"name": name, "mesh": len(self.j["meshes"]) - 1})
        self.j["scenes"][0]["nodes"].append(len(self.j["nodes"]) - 1)

    def file(self):
        while len(self.bin) % 4:
            self.bin.append(0)
        self.j["buffers"] = [{"byteLength": len(self.bin)}]
        t = json.dumps(self.j, separators=(",", ":")).encode()
        t += b" " * (-len(t) % 4)
        return struct.pack("<4sII", b"glTF", 2, 28 + len(t) + len(self.bin)) + struct.pack("<I4s", len(t), b"JSON") + t + struct.pack("<I4s", len(self.bin), b"BIN\0") + bytes(self.bin)


# ---- pictures of light: how bright and how much it covers, so far from a line's middle

def tri(m, half):
    return max(0.0, 1 - m / half)


def lit(light, dark):
    """Light added to what is there, with dark under it, as one colour laid over it: (grey, cover)."""
    cover = max(1 - (1 - dark) * (1 - 0.5 * light), light)
    return (min(1.0, light / cover) if cover > 0 else 1.0), cover


def across(half, at, n=64):
    """A picture across a line: from one edge to the other, at(metres from its middle) = (light, dark)."""
    def px(x, y):
        g, a = lit(*at(abs(2 * x - 1) * half))
        return g, g, g, a
    return png(n, 4, px)


# ---- lines of light

def round_strips(pos, uv, ix, r, half, steps):
    """A circle's two strips: one flat in the gate's plane, one round it like a barrel's hoop."""
    for flat in (True, False):
        base = len(pos)
        for i in range(steps + 1):
            a = 2 * math.pi * i / steps
            for s in (-1, 1):
                rr = max(0.0, r + s * half) if flat else r
                pos.append((rr * math.cos(a), rr * math.sin(a), 0.0 if flat else s * half))
                uv.append(((s + 1) / 2, 0.5))
        for i in range(steps):
            a = base + 2 * i
            ix += [a, a + 1, a + 3, a, a + 3, a + 2]


def ring(name, r, half, at, steps=48):
    g = Glb()
    pos, uv, ix = [], [], []
    round_strips(pos, uv, ix, r, half, steps)
    g.mesh(name, g.material(across(half, at)), pos, uv, ix)
    return g.file()


def piece(name, length, half, picture, over=0.0, parts=1):
    """A straight piece of a line, its middle at 0, along +Z; `over`: so much longer, to close a bend."""
    g = Glb()
    pos, uv, ix = [], [], []
    l = length / 2 + over
    for flat in (True, False):
        base = len(pos)
        for k in range(parts + 1):
            f = k / parts
            for s in (-1, 1):
                pos.append((s * half, 0, -l + 2 * l * f) if flat else (0, s * half, -l + 2 * l * f))
                uv.append(((s + 1) / 2, f))
        for k in range(parts):
            a = base + 2 * k
            ix += [a, a + 1, a + 3, a, a + 3, a + 2]
    g.mesh(name, g.material(picture), pos, uv, ix)
    return g.file()


def pane():
    """The light in the opening: a disc, faint in the middle and brighter towards the hoop."""
    g = Glb()
    r = 0.97 * R

    def px(x, y):
        rho = 0.97 * math.hypot(2 * x - 1, 2 * y - 1)
        edge = 0 if rho < 0.7 else (min(rho, 0.97) - 0.7) / 0.3
        return 1, 1, 1, (0.12 + 0.88 * edge * edge if rho <= 0.985 else 0)
    pos, uv, ix = [(0, 0, 0)], [(0.5, 0.5)], []
    rows, n = (0.55, 0.8, 0.92, 1.0), 40
    for f in rows:
        for i in range(n):
            a = 2 * math.pi * i / n
            pos.append((r * f * math.cos(a), r * f * math.sin(a), 0))
            uv.append((0.5 + 0.5 * f * math.cos(a), 0.5 - 0.5 * f * math.sin(a)))
    for i in range(n):
        j = (i + 1) % n
        ix += [0, 1 + i, 1 + j]
        for k in range(len(rows) - 1):
            a, b = 1 + k * n, 1 + (k + 1) * n
            ix += [a + i, b + i, b + j, a + i, b + j, a + j]
    g.mesh("pane", g.material(png(128, 128, px)), pos, uv, ix)
    return g.file()


# ---- the quad that flies along: a light X with four rotors, and a dark rim round all of it

def rod(pos, ix, a, b, half, inside_out):
    ax = [b[k] - a[k] for k in range(3)]
    l = math.sqrt(sum(c * c for c in ax))
    ax = [c / l for c in ax]
    if inside_out is not None:
        a = [a[k] - ax[k] * inside_out for k in range(3)]
        b = [b[k] + ax[k] * inside_out for k in range(3)]
        half += inside_out
    side = [ax[2], 0, -ax[0]]                       # (they all lie flat)
    sl = math.hypot(side[0], side[2])
    side = [c / sl for c in side]
    base = len(pos)
    for p in (a, b):
        for u, v in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
            pos.append((p[0] + side[0] * half * u, p[1] + half * v, p[2] + side[2] * half * u))
    t = [0, 2, 1, 0, 3, 2, 4, 5, 6, 4, 6, 7]
    for i in range(4):
        j = (i + 1) % 4
        t += [i, j, 4 + j, i, 4 + j, 4 + i]
    # (which way round is out: by the first of its sides)
    p = [pos[base + k] for k in t[12:15]]
    e, f = [p[1][k] - p[0][k] for k in range(3)], [p[2][k] - p[0][k] for k in range(3)]
    n = [e[1] * f[2] - e[2] * f[1], e[2] * f[0] - e[0] * f[2], e[0] * f[1] - e[1] * f[0]]
    mid = [(a[k] + b[k]) / 2 for k in range(3)]
    out = sum(n[k] * (sum(q[k] for q in p) / 3 - mid[k]) for k in range(3)) > 0
    if out == (inside_out is not None):
        t = [t[i + k] for i in range(0, len(t), 3) for k in (0, 2, 1)]
    ix += [base + k for k in t]


def torus(pos, ix, c, r, half, inside_out, n=16, m=4):
    half += inside_out or 0
    base = len(pos)
    for i in range(n):
        a = 2 * math.pi * i / n
        for k in range(m):
            b = 2 * math.pi * k / m
            rr = r + half * math.cos(b)
            pos.append((c[0] + rr * math.sin(a), c[1] + half * math.sin(b), c[2] + rr * math.cos(a)))
    for i in range(n):
        for k in range(m):
            a, b = base + i * m + k, base + i * m + (k + 1) % m
            c2, d = base + (i + 1) % n * m + k, base + (i + 1) % n * m + (k + 1) % m
            t = [a, c2, d, a, d, b]
            if inside_out is not None:
                t = [a, d, c2, a, b, d]
            ix += t


def quad():
    g = Glb()
    for name, colour, rim in (("rim", (0.002, 0.014, 0.033, 1), 0.055), ("quad", (1, 1, 1, 1), None)):
        pos, ix = [], []
        rod(pos, ix, (0, 0, -0.3), (0, 0, 0.3), 0.12, rim)
        for s in (-1, 1):
            rod(pos, ix, (-0.7 * s, 0, -0.7), (0.7 * s, 0, 0.7), 0.055, rim)
        for x in (-0.7, 0.7):
            for z in (-0.7, 0.7):
                torus(pos, ix, (x, 0.12, z), 0.42, 0.045, rim)
        g.mesh(name, g.material(None, colour, False), pos, None, ix)
    return g.file()


# ---- figures: strokes in a cell 1 high, x from 0 to 0.6


def arc(cx, cy, rx, ry, a0, a1, n=14):
    return [(cx + rx * math.cos(math.radians(a0 + (a1 - a0) * i / n)), cy + ry * math.sin(math.radians(a0 + (a1 - a0) * i / n))) for i in range(n + 1)]


FIGURES = {
    "0": [arc(0.3, 0.5, 0.27, 0.5, 0, 360, 28)],
    "1": [[(0.1, 0.78), (0.34, 1), (0.34, 0)]],
    "2": [arc(0.3, 0.72, 0.26, 0.28, 160, -35) + [(0.04, 0), (0.58, 0)]],
    "3": [arc(0.28, 0.745, 0.25, 0.255, 150, -90), arc(0.28, 0.255, 0.29, 0.255, 90, -150)],
    "4": [[(0.45, 0), (0.45, 1), (0.02, 0.3), (0.6, 0.3)]],
    "5": [[(0.53, 1), (0.1, 1), (0.06, 0.55)] + arc(0.28, 0.32, 0.29, 0.32, 115, -145)],
    "6": [arc(0.3, 0.31, 0.27, 0.31, 0, 360, 24), [(0.47, 1), (0.2, 0.68), (0.045, 0.4)]],
    "7": [[(0.03, 1), (0.57, 1), (0.2, 0)]],
    "8": [arc(0.3, 0.75, 0.23, 0.25, 0, 360, 24), arc(0.3, 0.26, 0.28, 0.26, 0, 360, 24)],
    "9": [arc(0.3, 0.69, 0.27, 0.31, 0, 360, 24), [(0.13, 0), (0.4, 0.32), (0.555, 0.6)]],
}


def figure(strokes, n=64):
    lines = [(p, q) for s in strokes for p, q in zip(s, s[1:])]

    def px(x, y):
        u, v = (x - 0.5) * 1.3 + 0.3, 0.5 - (y - 0.5) * 1.3   # (the cell, with room round it)
        d = 9.0
        for (ax, ay), (bx, by) in lines:
            dx, dy = bx - ax, by - ay
            f = max(0.0, min(1.0, ((u - ax) * dx + (v - ay) * dy) / (dx * dx + dy * dy)))
            d = min(d, math.hypot(ax + dx * f - u, ay + dy * f - v))
        return 1, 1, 1, max(0.0, min(1.0, 0.5 + (0.085 - d) * n / 1.3))
    return png(n, n, px)


# How far off the lines are still as many pixels wide as the goggles draw them: for each distance, half the glow's
# width and half the core's, metres. The script takes the one for where the quad is (gates.luau has the same distances).
RINGS = [(0.145, 0.032), (0.21, 0.046), (0.30, 0.067), (0.38, 0.09), (0.38, 0.125), (0.44, 0.18), (0.66, 0.265), (0.97, 0.39), (1.4, 0.57)]


def main(to):
    os.makedirs(to, exist_ok=True)

    def keep(name, data):
        with open(os.path.join(to, name), "wb") as f:
            f.write(data)
        print(f"{name}: {len(data)} bytes")

    for k, (glow, core) in enumerate(RINGS, 1):
        dark = glow * 0.22 / 0.38
        steps = 48 if k <= 5 else 32
        keep(f"glow_{k}.glb", ring("glow", R, glow, lambda m, g=glow, d=dark: (0.5 * tri(m, g), 0.6 * tri(m, d)), steps))
        keep(f"core_{k}.glb", ring("core", R, core, lambda m, c=core: (tri(m, c), 0), steps))
    keep("pane.glb", pane())
    keep("slide.glb", ring("slide", R, 0.085, lambda m: (tri(m, 0.085), 0)))
    keep("heart.glb", ring("heart", 0.12 * R, 0.05, lambda m: (tri(m, 0.05), 0), 20))

    def dash(x, y):
        # (the bright part of each 2.4 m is the end that is ahead)
        k = 0.4 + 0.6 * max(0.0, min(1.0, (y - 0.43) / 0.06, (1.0 - y) / 0.03 + 0.2))
        return 1, 1, 1, 0.85 * k * tri(abs(2 * x - 1), 1)
    keep("dash.glb", piece("dash", 2.4, 0.32, png(32, 64, dash), 0, 4))
    # The lines of the last flights: light on dark. Short pieces near, where bends are seen; wide ones far off.
    for name, length, dark, core in (("near", 2 / 3, 0.16, 0.075), ("mid", 2.0, 0.16, 0.085), ("far", 4.0, 0.34, 0.17)):
        keep(f"trace_{name}.glb", piece("trace", length, dark, across(dark, lambda m, d=dark, c=core: (tri(m, c), 0.55 * tri(m, d))), 0.03, 3))
    keep("trail.glb", piece("trail", 1.0, 0.12, across(0.12, lambda m: (tri(m, 0.12), 0)), 0.03, 3))
    keep("quad.glb", quad())

    # The ring where the best lap was: 0.4 m to its middle, its glow 0.45 m to each side. The card is 1.8 m across.
    def best(x, y):
        m = abs(1.8 * math.hypot(x - 0.5, y - 0.5) - 0.4)
        return 1, 1, 1, 1 - (1 - 0.3 * tri(m, 0.45)) * (1 - 0.9 * tri(m, 0.08))
    keep("best.png", png(128, 128, best))
    keep("halo.png", png(64, 64, lambda x, y: (1, 1, 1, tri(math.hypot(2 * x - 1, 2 * y - 1), 1))))
    keep("plate.png", png(8, 8, lambda x, y: (1, 1, 1, 0.78)))
    for name, strokes in FIGURES.items():
        keep(f"figure_{name}.png", figure(strokes))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
