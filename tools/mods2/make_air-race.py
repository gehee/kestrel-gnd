#!/usr/bin/env python3
"""What the game mods2/air-race brings: its models (.glb) and pictures (.png), all worked out here.

    python3 tools/mods2/make_air-race.py mods2/air-race/assets

Nothing but Python's own library. The figures are those of the goggles' own drawing of this game (armod/kind_race.cpp,
ar/scene.cpp). A line there is brightest in its middle and gone at its edges; here too, by the cover of its corners.
A model's axes: glTF's, +Y up, and its front is +Z: what is drawn flat is seen as it is written here from there, x to
the right. The quads and their arrows are 1 from the middle to a propeller's end; the script gives the size.
"""
import json
import math
import os
import struct
import sys
import zlib

R = 3.0                                              # a gate's opening is 6 m across
GROUND = (0.0019, 0.0144, 0.0331)                    # the dark under the light (as glTF counts colours)
# How far off a line is still as wide as the goggles draw it: half the light's width and half its core's, metres, for
# a gate at each distance (hoops.luau has the distances).
RINGS = [(0.145, 0.032), (0.21, 0.046), (0.30, 0.067), (0.38, 0.09), (0.38, 0.125), (0.44, 0.18), (0.66, 0.265), (0.97, 0.39), (1.4, 0.57)]
# The same for the drawings in a gate: half a line's width, of a drawing with a radius of 1.
LINES = [0.027, 0.037, 0.05]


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


class Shape:
    """Corners with how much each covers, and triangles."""

    def __init__(self):
        self.pos, self.cover, self.uv, self.ix = [], [], [], []

    def corner(self, p, k, uv=(0, 0)):
        self.pos.append(p)
        self.cover.append(k)
        self.uv.append(uv)
        return len(self.pos) - 1

    def flat(self, pts, k, z):
        """A flat piece with these corners, all of it there."""
        first = [self.corner((x, y, z), k) for x, y in pts]
        for i in range(1, len(pts) - 1):
            self.ix += [first[0], first[i], first[i + 1]]

    def soft(self, pts, half, closed, z, k, dim=None):
        """A line through these places: k in its middle, nothing at its edges. dim: how much of k, at each."""
        n, rows = len(pts), []
        for i, (x, y) in enumerate(pts):
            a = pts[(i - 1) % n if closed else max(i - 1, 0)]
            b = pts[(i + 1) % n if closed else min(i + 1, n - 1)]
            dx, dy = b[0] - a[0], b[1] - a[1]
            l = math.hypot(dx, dy)
            nx, ny, c = -dy / l * half, dx / l * half, k * (dim[i] if dim else 1)
            rows.append((self.corner((x + nx, y + ny, z), 0), self.corner((x, y, z), c), self.corner((x - nx, y - ny, z), 0)))
        for i in range(n if closed else n - 1):
            a, b = rows[i], rows[(i + 1) % n]
            for s in (0, 1):
                self.ix += [a[s], a[s + 1], b[s], a[s + 1], b[s + 1], b[s]]


class Glb:
    def __init__(self):
        self.bin = bytearray()
        self.j = {"asset": {"version": "2.0", "generator": "fpvOS make_air-race.py"}, "scene": 0, "scenes": [{"nodes": []}], "nodes": [], "meshes": [],
                  "materials": [], "accessors": [], "bufferViews": [], "extensionsUsed": ["KHR_materials_unlit"]}

    def view(self, data):
        while len(self.bin) % 4:
            self.bin.append(0)
        self.j["bufferViews"].append({"buffer": 0, "byteOffset": len(self.bin), "byteLength": len(data)})
        self.bin += data
        return len(self.j["bufferViews"]) - 1

    def add(self, name, shape, colour=(1, 1, 1), picture=None):
        """Seen through where its corners or its picture say so, and shining by itself."""
        m = {"pbrMetallicRoughness": {"baseColorFactor": [*colour, 1], "metallicFactor": 0}, "doubleSided": True, "alphaMode": "BLEND", "extensions": {"KHR_materials_unlit": {}}}
        if picture:
            self.j["images"] = [{"bufferView": self.view(picture), "mimeType": "image/png"}]
            self.j["samplers"] = [{"wrapS": 33071, "wrapT": 33071}]
            self.j["textures"] = [{"source": 0, "sampler": 0}]
            m["pbrMetallicRoughness"]["baseColorTexture"] = {"index": 0}
        self.j["materials"].append(m)

        def acc(data, kind, comp, n, more=None):
            self.j["accessors"].append({"bufferView": self.view(data), "componentType": comp, "count": n, "type": kind, **(more or {})})
            return len(self.j["accessors"]) - 1
        pos, n = shape.pos, len(shape.pos)
        at = {"POSITION": acc(b"".join(struct.pack("<3f", *p) for p in pos), "VEC3", 5126, n, {"min": [min(p[k] for p in pos) for k in range(3)], "max": [max(p[k] for p in pos) for k in range(3)]})}
        if picture:
            at["TEXCOORD_0"] = acc(b"".join(struct.pack("<2f", *p) for p in shape.uv), "VEC2", 5126, n)
        else:
            at["COLOR_0"] = acc(b"".join(struct.pack("<4f", 1, 1, 1, k) for k in shape.cover), "VEC4", 5126, n)
        ix = acc(b"".join(struct.pack("<H", i) for i in shape.ix), "SCALAR", 5123, len(shape.ix))
        self.j["meshes"].append({"name": name, "primitives": [{"attributes": at, "indices": ix, "material": len(self.j["materials"]) - 1}]})
        self.j["nodes"].append({"name": name, "mesh": len(self.j["meshes"]) - 1})
        self.j["scenes"][0]["nodes"].append(len(self.j["nodes"]) - 1)
        return self

    def file(self):
        while len(self.bin) % 4:
            self.bin.append(0)
        self.j["buffers"] = [{"byteLength": len(self.bin)}]
        t = json.dumps(self.j, separators=(",", ":")).encode()
        t += b" " * (-len(t) % 4)
        return struct.pack("<4sII", b"glTF", 2, 28 + len(t) + len(self.bin)) + struct.pack("<I4s", len(t), b"JSON") + t + struct.pack("<I4s", len(self.bin), b"BIN\0") + bytes(self.bin)

    def triangles(self):
        return sum(a["count"] for a in self.j["accessors"] if a["type"] == "SCALAR") // 3


# ---- the gates: circles of light (as AR Gates has them)

def tri(m, half):
    return max(0.0, 1 - m / half)


def lit(light, dark):
    """Light added to what is there, with dark under it, as one colour laid over it: (grey, cover)."""
    cover = max(1 - (1 - dark) * (1 - 0.5 * light), light)
    return (min(1.0, light / cover) if cover > 0 else 1.0), cover


def across(half, at, n=64):
    def px(x, y):
        g, a = lit(*at(abs(2 * x - 1) * half))
        return g, g, g, a
    return png(n, 4, px)


def ring(name, r, half, at, steps=48):
    """A circle's two strips: one flat in the gate's plane, one round it like a barrel's hoop."""
    s = Shape()
    for flat in (True, False):
        base = len(s.pos)
        for i in range(steps + 1):
            a = 2 * math.pi * i / steps
            for e in (-1, 1):
                rr = max(0.0, r + e * half) if flat else r
                s.corner((rr * math.cos(a), rr * math.sin(a), 0.0 if flat else e * half), 1, ((e + 1) / 2, 0.5))
        for i in range(steps):
            a = base + 2 * i
            s.ix += [a, a + 1, a + 3, a, a + 3, a + 2]
    return Glb().add(name, s, picture=across(half, at))


def pane():
    """The light in the opening: a disc, faint in the middle and brighter towards the hoop."""
    s, r, n = Shape(), 0.97 * R, 40
    rows = [(f, 0.12 + 0.88 * (max(0, 0.97 * f - 0.7) / 0.3) ** 2) for f in (0, 0.72, 0.8, 0.88, 0.94, 1)]
    mid = s.corner((0, 0, 0), rows[0][1])
    for f, k in rows[1:]:
        for i in range(n):
            a = 2 * math.pi * i / n
            s.corner((r * f * math.cos(a), r * f * math.sin(a), 0), k)
    for i in range(n):
        j = (i + 1) % n
        s.ix += [mid, 1 + i, 1 + j]
        for q in range(len(rows) - 2):
            a, b = 1 + q * n, 1 + (q + 1) * n
            s.ix += [a + i, b + i, b + j, a + i, b + j, a + j]
    return Glb().add("pane", s)


def beam():
    """A piece of the racing line, along +Z: two soft strips that cross."""
    s, half, l = Shape(), 0.28, 1.45
    for flat in (True, False):
        rows = []
        for z in (-l, l):
            rows.append([s.corner((e * half, 0, z) if flat else (0, e * half, z), 1 - abs(e)) for e in (-1, 0, 1)])
        for k in (0, 1):
            a, b = rows
            s.ix += [a[k], a[k + 1], b[k], a[k + 1], b[k + 1], b[k]]
    return Glb().add("beam", s)


# ---- what a gate asks for: a quad seen from behind, or from above, and the arrow round it

RIM = 0.55                                           # how much the dark under a drawing covers


def rim_of(w, r):
    return w * 2.2 + 0.7 * r


def behind(r):
    """A quad seen from behind, level."""
    lines = [((-0.70, 0.00), (0.70, 0.00), 1.7),                                             # its arms
             ((-0.70, -0.06), (-0.70, 0.17), 1.5), ((0.70, -0.06), (0.70, 0.17), 1.5),       # motors
             ((-1.00, 0.20), (-0.40, 0.20), 1.1), ((0.40, 0.20), (1.00, 0.20), 1.1),         # propellers
             ((0.00, 0.10), (0.00, 0.52), 1.0)]                                              # its aerial: which way is up
    rim, glow, ink = Shape(), Shape(), Shape()
    for a, b, k in lines:
        w = r * k
        rim.soft([a, b], rim_of(w, r), False, -0.02, RIM)
        glow.soft([a, b], w * 2.6, False, -0.01, 0.3)
        ink.soft([a, b], w, False, 0, 1)
    ink.flat([(-0.24, 0.02), (-0.16, 0.13), (0.16, 0.13), (0.24, 0.02), (0.15, -0.15), (-0.15, -0.15)], 1, 0)
    return Glb().add("rim", rim, GROUND).add("glow", glow).add("quad", ink)


def above(r):
    """A quad seen from above, its nose up; the nose itself is a model of its own, as it has another colour."""
    k = 0.84                                         # (room for the arrow round it)
    rim, ink = Shape(), Shape()
    for x in (-0.52, 0.52):
        for y in (-0.52, 0.52):
            prop = [(k * (x + 0.30 * math.cos(2 * math.pi * j / 12)), k * (y + 0.30 * math.sin(2 * math.pi * j / 12))) for j in range(12)]
            rim.soft(prop, rim_of(r, r), True, -0.02, RIM)
            ink.soft(prop, r, True, 0, 1)
    for s in (-1, 1):
        arm = [(-0.52 * k, -0.52 * k * s), (0.52 * k, 0.52 * k * s)]
        rim.soft(arm, rim_of(1.7 * r, r), False, -0.02, RIM)
        ink.soft(arm, 1.7 * r, False, 0, 1)
    ink.flat([(k * x, k * y) for x, y in ((-0.17, 0.34), (0.17, 0.34), (0.17, -0.40), (-0.17, -0.40))], 1, 0)
    return Glb().add("rim", rim, GROUND).add("quad", ink)


def nose(r):
    k = 0.84
    rim, ink = Shape(), Shape()
    tip = [(k * x, k * y) for x, y in ((-0.27, 0.38), (0.27, 0.38), (0.00, 0.92))]
    rim.soft(tip, 1.2 * r, True, 0.01, RIM)
    ink.flat(tip, 1, 0.02)
    return Glb().add("rim", rim, GROUND).add("nose", ink)


def arrow(r, turns):
    """From upright round to so many degrees, right more than 0, an arrow at its end."""
    rim, ink, dark, tips, n, out = Shape(), Shape(), Shape(), Shape(), 14, 1.18
    for deg in turns:
        at = [(out * math.sin(math.radians(deg * i / n)), out * math.cos(math.radians(deg * i / n))) for i in range(n + 1)]
        dim = [0.25 + 0.75 * i / n for i in range(n + 1)]
        rim.soft(at, rim_of(r, r), False, -0.02, RIM, dim)
        ink.soft(at, r, False, 0, 1, dim)
        fx, fy = at[n][0] - at[n - 1][0], at[n][1] - at[n - 1][1]
        l, s = math.hypot(fx, fy), 7 * r
        fx, fy = fx / l, fy / l
        tx, ty = at[n][0] + fx * s * 0.7, at[n][1] + fy * s * 0.7
        bx, by, px, py, o, i = tx - fx * s, ty - fy * s, -fy * s * 0.6, fx * s * 0.6, 0.2 * s, 0.167 * s
        dark.flat([(tx + fx * o, ty + fy * o), (bx + px * 1.25 - fx * i, by + py * 1.25 - fy * i), (bx - px * 1.25 - fx * i, by - py * 1.25 - fy * i)], 0.75, 0.005)
        tips.flat([(tx, ty), (bx + px, by + py), (bx - px, by - py)], 1, 0.01)
    # (all that is dark is one part, and all that is light another)
    for a, b in ((rim, dark), (ink, tips)):
        n0 = len(a.pos)
        a.pos += b.pos
        a.cover += b.cover
        a.ix += [n0 + i for i in b.ix]
    return Glb().add("rim", rim, GROUND).add("arrow", ink)


def disc():
    s = Shape()
    s.flat([(math.cos(2 * math.pi * i / 40), math.sin(2 * math.pi * i / 40)) for i in range(40)], 1, 0)
    return Glb().add("disc", s)


def halo():
    s = Shape()
    mid = s.corner((0, 0, 0), 1)
    for i in range(28):
        s.corner((math.cos(2 * math.pi * i / 28), math.sin(2 * math.pi * i / 28), 0), 0)
    for i in range(28):
        s.ix += [mid, 1 + i, 1 + (i + 1) % 28]
    return Glb().add("halo", s)


def degree():
    """The sign of degrees, which the letters over a thing do not have: 1 is as high as the letters are."""
    rim, ink = Shape(), Shape()
    at = [(0.115 * math.cos(2 * math.pi * i / 20), 0.115 * math.sin(2 * math.pi * i / 20)) for i in range(20)]
    rim.soft(at, 0.15, True, -0.01, 0.9)
    ink.soft(at, 0.075, True, 0, 1)
    ink.soft(at, 0.05, True, 0.001, 1)
    return Glb().add("rim", rim, GROUND).add("degree", ink)


# ---- figures: strokes in a cell 1 high, x from 0 to 0.6 (as AR Gates has them)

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


def main(to):
    os.makedirs(to, exist_ok=True)

    def keep(name, what):
        data = what.file() if isinstance(what, Glb) else what
        with open(os.path.join(to, name), "wb") as f:
            f.write(data)
        print(f"{name}: {len(data)} bytes" + (f", {what.triangles()} triangles" if isinstance(what, Glb) else ""))

    for k, (glow, core) in enumerate(RINGS, 1):
        dark = glow * 0.22 / 0.38
        steps = 48 if k <= 5 else 32
        keep(f"glow_{k}.glb", ring("glow", R, glow, lambda m, g=glow, d=dark: (0.5 * tri(m, g), 0.6 * tri(m, d)), steps))
        keep(f"core_{k}.glb", ring("core", R, core, lambda m, c=core: (tri(m, c), 0), steps))
    keep("pane.glb", pane())
    keep("slide.glb", ring("slide", R, 0.085, lambda m: (tri(m, 0.085), 0)))
    keep("heart.glb", ring("heart", 0.12 * R, 0.05, lambda m: (tri(m, 0.05), 0), 20))
    keep("beam.glb", beam())
    for k, r in enumerate(LINES, 1):
        keep(f"behind_{k}.glb", behind(r))
        keep(f"above_{k}.glb", above(r))
        keep(f"nose_{k}.glb", nose(r))
        for name, turns in (("left45", [-45]), ("right45", [45]), ("left90", [-90]), ("right90", [90]), ("over", [-150, 150])):
            keep(f"{name}_{k}.glb", arrow(r, turns))
    keep("disc.glb", disc())
    keep("halo.glb", halo())
    keep("degree.glb", degree())
    keep("plate.png", png(8, 8, lambda x, y: (1, 1, 1, 0.78)))
    for name, strokes in FIGURES.items():
        keep(f"figure_{name}.png", figure(strokes))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
