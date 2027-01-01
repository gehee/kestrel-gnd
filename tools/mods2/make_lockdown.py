#!/usr/bin/env python3
"""Makes the models of Lockdown (mods2/lockdown/assets): python3 tools/mods2/make_lockdown.py mods2/lockdown/assets

  scout.glb, warden.glb, overseer.glb   the machines: pieces that come together ("come"), go ("go") and fly apart ("down")
  gun.glb                               the quad's own
  glow.glb                              a soft light: a disc that covers less towards its rim
  hurt.glb                              red at the picture's edges, seen from its middle

All of it is worked out here, from figures; no file of anybody's. Needs Python 3 with numpy, and gives the same files every time.
A machine's own axes here: x to the right of who looks at it, y down, z away from them. glTF's: x right, y up, z to them.
"""
import json
import math
import struct
import sys
import zlib

import numpy as np

STEEL, DARK, GUNMETAL = (0.30, 0.33, 0.37), (0.085, 0.095, 0.11), (0.16, 0.175, 0.20)
SAND, RUST, OXIDE = (0.52, 0.50, 0.46), (0.62, 0.30, 0.10), (0.42, 0.10, 0.075)
RED, HOT, ORANGE, JET, BOLT = (1.0, 0.16, 0.06), (1.0, 0.85, 0.70), (1.0, 0.42, 0.10), (0.25, 0.60, 1.0), (0.35, 0.80, 1.0)
FRAMES_S = 30
DEG = math.pi / 180

# ---- the picture all of them share: four fields of 256, grey, to be multiplied with a side's own colour.
# 0: a plate of armour; 1: bare metal; 2: a casing, along its length; 3: plain.
SIDE, MEAN = 512, 0.86


def skin_picture():
    rng = np.random.default_rng(12)
    n = SIDE // 2
    y, x = np.mgrid[0:n, 0:n] / n

    def cloud(cells):                                  # soft patches, the same at each edge
        g = rng.random((cells, cells))
        u, v = x * cells, y * cells
        i, j = u.astype(int), v.astype(int)
        a, b = u - i, v - j
        a, b = a * a * (3 - 2 * a), b * b * (3 - 2 * b)
        at = lambda p, q: g[q % cells, p % cells]
        return (at(i, j) * (1 - a) + at(i + 1, j) * a) * (1 - b) + (at(i, j + 1) * (1 - a) + at(i + 1, j + 1) * a) * b

    def scratches(o, many, by):
        for _ in range(many):
            p, a, l = rng.random(2) * n, rng.random() * math.pi, rng.integers(8, 46)
            for k in range(l):
                q = (p + k * np.array([math.cos(a), math.sin(a)])).astype(int) % n
                o[q[1], q[0]] *= 1 + by * (1 - k / l)

    def line(o, d, half, by):                          # d: how far each place is from the line
        o *= 1 + (by - 1) * np.clip(1.5 - d / half, 0, 1)

    edge = np.minimum(np.minimum(x, 1 - x), np.minimum(y, 1 - y))
    grime = 0.90 + 0.14 * cloud(5) + 0.07 * cloud(19) - 0.05
    # a plate: worn bright along its rim, a groove inside it, a seam across, bolts in its corners
    plate = MEAN * grime.copy()
    wear = np.clip(1 - edge / (0.030 + 0.035 * cloud(11)), 0, 1)
    plate *= 1 + 0.17 * wear
    line(plate, np.abs(edge - 0.10), 0.008, 0.78)
    line(plate, np.where(edge > 0.10, np.abs(y - 0.62), 1), 0.006, 0.82)
    line(plate, np.where((y > 0.62) & (edge > 0.1), np.abs(x - 0.36), 1), 0.006, 0.84)
    for bx in (0.16, 0.84):
        for by in (0.16, 0.84):
            d = np.hypot(x - bx, y - by)
            plate[d < 0.022] = MEAN * 1.12
            line(plate, np.abs(d - 0.024), 0.007, 0.75)
    for k in range(4):                                 # (a vent)
        inside = (np.abs(y - 0.72 - 0.04 * k) < 0.010) & (x > 0.55) & (x < 0.80)
        plate[inside] *= 0.76
    scratches(plate, 60, 0.16)
    # bare metal: brushed
    metal = MEAN * (0.93 + 0.10 * cloud(4)) * (0.96 + 0.08 * np.repeat(rng.random((n, 1)), n, 1))
    scratches(metal, 70, 0.14)
    # a casing: bands round it
    casing = MEAN * grime.copy()
    for at in (0.14, 0.50, 0.86):
        line(casing, np.abs(y - at), 0.010, 0.8)
    scratches(casing, 50, 0.16)
    o = np.zeros((SIDE, SIDE))
    o[:n, :n], o[:n, n:], o[n:, :n], o[n:, n:] = plate, metal, casing, 1
    return np.clip(o * 255 + 0.5, 0, 255).astype(np.uint8)


def png(grey):
    h, w = grey.shape
    rows = b"".join(b"\0" + grey[y].tobytes() for y in range(h))
    piece = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return b"\x89PNG\r\n\x1a\n" + piece(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0)) + piece(b"IDAT", zlib.compress(rows, 9)) + piece(b"IEND", b"")


def field_uv(cell, u, v):
    return ((cell % 2 + 0.03 + 0.94 * u) / 2, (cell // 2 + 0.03 + 0.94 * v) / 2)


# ---- shapes

def V(*a):
    return np.array(a, float)


def unit(a):
    l = np.linalg.norm(a)
    return a / l if l > 1e-12 else V(0, 0, 1)


def ease(x):
    x = min(1.0, max(0.0, x))
    return x * x * (3 - 2 * x)


class Maker:
    def __init__(self):
        self.pieces, self.c, self.lit, self.count = [], DARK, False, 0

    def piece(self, name):
        self.pieces.append({"name": name, "face": []})

    # A side of three or four corners, facing away from a place within. uv: a field of the picture and a place in it for each.
    def face(self, v, inside, uv=None):
        v = [np.asarray(p, float) for p in v]
        n = np.cross(v[1] - v[0], v[2] - v[0])
        if len(v) == 4:
            n = n + np.cross(v[2] - v[0], v[3] - v[0])
        if np.linalg.norm(n) < 1e-12:
            return
        n, mid = unit(n), sum(v) / len(v)
        if np.dot(n, mid - inside) < 0:
            n, v, uv = -n, v[::-1], uv[::-1] if uv else None
        if self.lit:
            uv = [(4.5, 0.5)] * len(v)                 # (the shader knows by this that it is alight)
        elif not uv:                                   # bare metal, some of it
            self.count += 1
            t = unit(v[1] - v[0])
            b = np.cross(n, t)
            p = [(np.dot(q - v[0], t) * 1.6, np.dot(q - v[0], b) * 1.6) for q in v]
            lo = [min(q[k] for q in p) for k in (0, 1)]
            span = max(max(q[k] for q in p) - lo[k] for k in (0, 1))
            s = min(1, 0.9 / max(span, 1e-9))
            free = 1 - s * span
            at = [free * ((self.count * r) % 1) for r in (0.618034, 0.754878)]
            uv = [field_uv(1, at[0] + s * (q[0] - lo[0]), at[1] + s * (q[1] - lo[1])) for q in p]
        self.pieces[-1]["face"].append((v, n, uv, self.c, self.lit))

    def cap(self, ring, inside):
        k = len(ring)
        i = 1
        while i + 1 < k:
            self.face([ring[0], ring[i], ring[i + 1]] + ([ring[i + 2]] if i + 2 < k else []), inside)
            i += 2

    def between(self, a, b, casing=None):              # casing: from so far along it to so far
        inside = (sum(a) / len(a) + sum(b) / len(b)) / 2
        n = len(a)
        for i in range(n):
            uv = None
            if casing:
                u0, u1, (v0, v1) = i / n, (i + 1) / n, casing
                uv = [field_uv(2, u0, v0), field_uv(2, u1, v0), field_uv(2, u1, v1), field_uv(2, u0, v1)]
            self.face([a[i], a[(i + 1) % n], b[(i + 1) % n], b[i]], inside, uv)

    @staticmethod
    def circle(o, along, r, n):
        along = V(*along)
        x = unit(np.cross(along, V(0, 1, 0) if abs(along[1]) < 0.9 else V(1, 0, 0)))
        y = np.cross(along, x)
        return [V(*o) + (x * math.cos(2 * math.pi * i / n + 0.2) + y * math.sin(2 * math.pi * i / n + 0.2)) * r for i in range(n)]

    def tube(self, a, b, r0, r1, n, front, back):
        a, b = V(*a), V(*b)
        d = unit(b - a)
        p, q = self.circle(a, d, r0, n), self.circle(b, d, r1, n)
        self.between(p, q)
        if front:
            self.cap(p, b)
        if back:
            self.cap(q, a)

    # A plate of a ball round the middle: th from its nose, az round it (degrees), r to r + thick, its rim cut off by bevel.
    def plate(self, r, th0, th1, az0, az1, thick, bevel, nu, nv):
        th0, th1, az0, az1 = (a * DEG for a in (th0, th1, az0, az1))
        at = lambda a, b, q: V(math.sin(a) * math.cos(b) * q, math.sin(a) * math.sin(b) * q, -math.cos(a) * q)
        ba, top, low = bevel / max(0.25, math.sin((th0 + th1) / 2)), r + thick, r + thick * 0.55
        A = lambda k, i: th0 + bevel + (th1 - th0 - 2 * bevel) * k if i else th0 + (th1 - th0) * k
        B = lambda k, i: az0 + ba + (az1 - az0 - 2 * ba) * k if i else az0 + (az1 - az0) * k
        own, o, mid = self.c, V(0, 0, 0), at((th0 + th1) / 2, (az0 + az1) / 2, r)
        rim, side_ = tuple(min(1, c * 1.35) for c in own), tuple(c * 0.6 for c in own)
        for i in range(nu):
            for j in range(nv):
                i0, i1, j0, j1 = i / nu, (i + 1) / nu, j / nv, (j + 1) / nv
                self.face([at(A(i0, 1), B(j0, 1), top), at(A(i0, 1), B(j1, 1), top), at(A(i1, 1), B(j1, 1), top), at(A(i1, 1), B(j0, 1), top)], o,
                          [field_uv(0, j0, i0), field_uv(0, j1, i0), field_uv(0, j1, i1), field_uv(0, j0, i1)])
        for s in (0, 1):
            for many, P in ((nu, lambda k, i: (A(k, i), B(s, i))), (nv, lambda k, i: (A(s, i), B(k, i)))):
                for i in range(many):
                    a, b = i / many, (i + 1) / many
                    self.c = rim
                    self.face([at(*P(a, 1), top), at(*P(b, 1), top), at(*P(b, 0), low), at(*P(a, 0), low)], o)
                    self.c = side_
                    self.face([at(*P(a, 0), low), at(*P(b, 0), low), at(*P(b, 0), r), at(*P(a, 0), r)], mid)
        self.c = own

    def eye(self, z, r):
        f, back = (0, 0, 1), V(0, 0, 1)
        self.c = DARK
        self.tube((0, 0, z), (0, 0, z + 0.06), r * 1.55, r * 1.75, 20, False, False)
        self.c = STEEL
        self.tube((0, 0, z - 0.012), (0, 0, z), r * 1.32, r * 1.5, 20, True, False)
        self.lit = True
        for d, k, n, c in ((0.016, 1.1, 18, tuple(q * 0.45 for q in RED)), (0.020, 0.7, 14, RED), (0.024, 0.34, 10, HOT)):
            self.c = c
            self.cap(self.circle((0, 0, z - d), f, r * k, n), back)
        self.lit = False


# A quick one: an arrow of a body and three blades.
def scout():
    k = Maker()
    sec = lambda z, r: [V(r * math.cos(i * math.pi / 5 + 0.3), 0.8 * r * math.sin(i * math.pi / 5 + 0.3), z) for i in range(10)]
    k.piece("body")
    s = [sec(0.26, 0.03), sec(0.16, 0.085), sec(0, 0.125), sec(-0.12, 0.10), sec(-0.155, 0.07)]
    along = [0, 0.25, 0.62, 0.92, 1]
    for i, c in enumerate((GUNMETAL, RUST, STEEL, GUNMETAL)):
        k.c = c
        k.between(s[i], s[i + 1], (along[i], along[i + 1]))
    k.cap(s[4], s[0][0])
    k.piece("eye")
    k.eye(-0.15, 0.036)
    for a in (-90, 30, 150):
        d, z = V(math.cos(a * DEG), math.sin(a * DEG), 0), V(0, 0, 1)
        n = V(-d[1], d[0], 0)

        def cut(q):
            w, sw, th = 0.10 - 0.14 * (q - 0.1), 0.55 * (q - 0.1), 0.016 * (1 - 0.7 * (q - 0.1) / 0.36)
            return [d * q + z * (sw - w), d * q + z * sw + n * th, d * q + z * (sw + w), d * q + z * sw - n * th]
        k.piece("arm")
        k.c = GUNMETAL
        k.between(cut(0.10), cut(0.24))
        k.cap(cut(0.24), d * 0.1)
        k.piece("blade")
        k.c = RUST
        k.between(cut(0.25), cut(0.46))
        k.cap(cut(0.25), d)
        k.cap(cut(0.46), d * 0.2)
        p = d * 0.47 + z * 0.2
        k.c = STEEL
        k.tube(p - z * 0.09, p + z * 0.05, 0.008, 0.012, 6, False, True)
        k.lit, k.c = True, RED
        k.tube(p - z * 0.105, p - z * 0.09, 0.008, 0.009, 6, True, False)
        k.lit = False
    return k


# A heavy one: a ball of plates round one eye, and two pairs of guns. An overseer has a crown of vanes besides.
def warden(paint, crown):
    k = Maker()
    z, o = (0, 0, 1), V(0, 0, 0)
    k.piece("body")
    k.c = DARK
    r0, z0 = (0.0, 0.147, 0.238, 0.238, 0.147, 0.0), (-0.24, -0.20, -0.077, 0.077, 0.20, 0.25)
    for i in range(1, 4):
        k.between(k.circle((0, 0, z0[i]), z, r0[i], 12), k.circle((0, 0, z0[i + 1]), z, r0[i + 1], 12))
    k.cap(k.circle((0, 0, z0[1]), z, r0[1], 12), V(*z))
    for a in range(4):
        q = 45 + 90 * a
        k.piece("plate")
        k.c = GUNMETAL
        k.plate(0.255, 24, 31, q - 33, q + 33, 0.05, 0.02, 1, 5)
        k.c = paint
        k.plate(0.262, 34, 78, q - 38, q + 38, 0.045, 0.05, 4, 7)
        ball = lambda th, az: V(math.sin(th * DEG) * math.cos(az * DEG), math.sin(th * DEG) * math.sin(az * DEG), -math.cos(th * DEG))
        for b in (-22, 22):
            p = ball(70, q + b)
            k.c = DARK
            k.tube(p * 0.316, p * 0.306, 0.009, 0.011, 6, True, False)
        p, t = ball(56, q), V(-math.sin(q * DEG), math.cos(q * DEG), 0)
        e = np.cross(p, t)
        k.lit, k.c = True, RED
        k.face([p * 0.311 + t * 0.05 + e * 0.008, p * 0.311 - t * 0.05 + e * 0.008, p * 0.311 - t * 0.05 - e * 0.008, p * 0.311 + t * 0.05 - e * 0.008], o)
        k.lit = False
        k.piece("rear")
        k.c = STEEL
        k.plate(0.262, 84, 122, q - 40, q + 40, 0.03, 0.04, 2, 5)
    k.piece("eye")
    k.eye(-0.245, 0.062)
    for s in (-1, 1):
        k.piece("guns")
        k.c = GUNMETAL
        k.between([V(s * 0.29, *p) for p in ((-0.05, 0.06), (0.05, 0.06), (0.05, -0.06), (-0.05, -0.06))],
                  [V(s * 0.40, *p) for p in ((-0.035, 0.05), (0.035, 0.05), (0.035, -0.05), (-0.035, -0.05))])
        eight = ((-1, -0.5), (-0.5, -1), (0.5, -1), (1, -0.5), (1, 0.5), (0.5, 1), (-0.5, 1), (-1, 0.5))
        sec = lambda zz, w, h: [V(s * 0.44 + p[0] * w, p[1] * h + 0.01, zz) for p in eight]
        g = [sec(0.17, 0.03, 0.04), sec(0.12, 0.055, 0.07), sec(-0.08, 0.055, 0.07), sec(-0.13, 0.04, 0.05)]
        k.between(g[0], g[1])
        k.cap(g[0], g[3][0])
        k.c = paint
        k.between(g[1], g[2], (0, 1))
        k.c = GUNMETAL
        k.between(g[2], g[3])
        k.cap(g[3], g[0][0])
        for y in (-0.022, 0.042):
            x = s * 0.44
            k.c = DARK
            k.tube((x, y, -0.27), (x, y, -0.12), 0.015, 0.017, 10, False, False)
            k.c = STEEL
            k.tube((x, y, -0.305), (x, y, -0.27), 0.023, 0.023, 10, True, True)
            k.c = DARK
            k.cap(k.circle((x, y, -0.307), z, 0.013, 8), o)
    k.piece("fins")
    for x, h in ((-0.09, 0.16), (0, 0.216), (0.09, 0.16)):
        k.c = GUNMETAL
        k.between([V(x - 0.012, -0.27, 0.04), V(x + 0.012, -0.27, 0.04), V(x + 0.012, -0.27, 0.16), V(x - 0.012, -0.27, 0.16)],
                  [V(x - 0.004, -0.27 - h, 0.16), V(x + 0.004, -0.27 - h, 0.16), V(x + 0.004, -0.27 - h, 0.20), V(x - 0.004, -0.27 - h, 0.20)])
    k.piece("jet")
    k.c = GUNMETAL
    k.tube((0, 0.29, 0.02), (0, 0.35, 0.02), 0.09, 0.06, 12, False, True)
    k.lit, k.c = True, JET
    k.cap(k.circle((0, 0.353, 0.02), (0, 1, 0), 0.045, 12), o)
    k.lit = False
    for i in range(6 if crown else 0):
        a = (30 + 60 * i) * DEG
        if abs(math.sin(a)) < 0.1:
            continue
        d = V(math.cos(a), math.sin(a), 0)
        n = V(-d[1], d[0], 0)
        k.piece("vane")
        cut = lambda q, w, th, zz: [d * q - n * w + V(0, 0, zz), d * q + V(0, 0, zz - th), d * q + n * w + V(0, 0, zz), d * q + V(0, 0, zz + th)]
        a0, a1, a2 = cut(0.34, 0.05, 0.03, 0.02), cut(0.46, 0.075, 0.035, -0.04), cut(0.66, 0.006, 0.006, -0.16)
        k.c = GUNMETAL
        k.between(a0, a1)
        k.cap(a0, a2[0])
        k.c = paint
        k.between(a1, a2)
        k.lit, k.c = True, ORANGE
        g0, g1 = d * 0.47 + V(0, 0, -0.077), d * 0.60 + V(0, 0, -0.135)
        k.face([g0 - n * 0.008, g0 + n * 0.008, g1 + n * 0.003, g1 - n * 0.003], V(0, 0, 1))
        k.lit = False
    return k


# The quad's own, seen from over it: right, down, and ahead (here z is away from the pilot).
def gun():
    k = Maker()
    eight = ((-1, -0.45), (-0.55, -1), (0.55, -1), (1, -0.45), (1, 0.6), (0.6, 1), (-0.6, 1), (-1, 0.6))
    sec = lambda z, w, h: [V(p[0] * w, p[1] * h, z) for p in eight]
    k.piece("gun")
    s = [sec(-0.10, 0.075, 0.05), sec(0.05, 0.075, 0.05), sec(0.12, 0.055, 0.04), sec(0.30, 0.04, 0.032)]
    for i, (c, along) in enumerate(((SAND, (0.5, 0.86)), (GUNMETAL, None), (SAND, (0.14, 0.5)))):
        k.c = c
        k.between(s[i], s[i + 1], along)
    k.cap(s[3], s[0][0])
    for x in (-0.075, 0.075):
        k.c = GUNMETAL
        k.tube((x, 0, -0.05), (x, 0, 0.30), 0.022, 0.018, 12, False, False)
        k.c = STEEL
        k.tube((x, 0, 0.24), (x, 0, 0.34), 0.027, 0.025, 12, True, True)
        k.lit, k.c = True, BOLT
        k.tube((x, 0, 0.10), (x, 0, 0.13), 0.0262, 0.0262, 12, False, False)
        k.lit = False
    return k


# ---- the file

def linear(c):                                         # (glTF keeps colours so)
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


class Glb:
    def __init__(self):
        self.bin = bytearray()
        self.j = {"asset": {"version": "2.0", "generator": "fpvOS tools/mods2/make_lockdown.py"}, "scene": 0, "scenes": [{"nodes": []}],
                  "nodes": [], "meshes": [], "materials": [], "accessors": [], "bufferViews": []}

    def view(self, b):
        while len(self.bin) % 4:
            self.bin.append(0)
        self.j["bufferViews"].append({"buffer": 0, "byteOffset": len(self.bin), "byteLength": len(b)})
        self.bin += b
        return len(self.j["bufferViews"]) - 1

    def list(self, rows, kind, ints=False):
        a = np.asarray(rows, np.uint16 if ints else np.float32)
        acc = {"bufferView": self.view(a.tobytes()), "componentType": 5123 if ints else 5126, "count": len(a), "type": kind}
        if not ints:
            two = a.reshape(len(a), -1)
            acc["min"], acc["max"] = [float(q) for q in two.min(0)], [float(q) for q in two.max(0)]
        self.j["accessors"].append(acc)
        return len(self.j["accessors"]) - 1

    def material(self, name, picture=None, unlit=False, blend=False):
        m = {"name": name, "doubleSided": True, "pbrMetallicRoughness": {"metallicFactor": 0, "roughnessFactor": 1}}
        if picture:
            self.j["images"] = [{"bufferView": self.view(picture), "mimeType": "image/png"}]
            self.j["textures"] = [{"source": 0}]
            m["pbrMetallicRoughness"]["baseColorTexture"] = {"index": 0}
        if unlit:
            m["extensions"] = {"KHR_materials_unlit": {}}
            self.j["extensionsUsed"] = ["KHR_materials_unlit"]
        if blend:
            m["alphaMode"] = "BLEND"
        self.j["materials"].append(m)
        return len(self.j["materials"]) - 1

    def node(self, n):
        self.j["nodes"].append(n)
        self.j["scenes"][0]["nodes"].append(len(self.j["nodes"]) - 1)
        return len(self.j["nodes"]) - 1

    def save(self, path):
        while len(self.bin) % 4:
            self.bin.append(0)
        self.j["buffers"] = [{"byteLength": len(self.bin)}]
        t = json.dumps(self.j, separators=(",", ":")).encode()
        t += b" " * (-len(t) % 4)
        with open(path, "wb") as f:
            f.write(struct.pack("<III", 0x46546C67, 2, 28 + len(t) + len(self.bin)) + struct.pack("<II", len(t), 0x4E4F534A) + t
                    + struct.pack("<II", len(self.bin), 0x004E4942) + bytes(self.bin))


def flip(v):
    return (v[0], -v[1], -v[2])


# How its pieces are strewn, each its own way: off from the middle, and turned.
def strewn(i, mid, off, turn):
    u = unit(V(math.sin(i * 2.1), math.cos(i * 1.3), math.sin(i * 0.7 + 1)))
    s = math.sin(turn / 2)
    return flip(mid + unit(mid) * off * (0.7 + 0.13 * (i % 5))), (u[0] * s, -u[1] * s, -u[2] * s, math.cos(turn / 2))


def moves(heavy):
    come = lambda x: (0.35 * (1 - ease(x)), 1.2 * (1 - ease(x)))
    apart = 0.5 if heavy else 0.7
    # (the one that falls apart is a file of its own: how far a model reaches with all it plays is what its shader is charged for)
    return (("come", 1.1, come), ("go", 0.5, lambda x: come(1 - x))), (("down", 0.9, lambda g: (apart * (1 - (1 - g) ** 3), 0.1 + 2.6 * g)),)


def save(maker, path, picture, clips=()):
    g = Glb()
    paint, alight = g.material("armour", picture), g.material("alight", unlit=True)
    kept, triangles = [], 0
    for p in maker.pieces:
        mid = sum(sum(f[0]) / len(f[0]) for f in p["face"]) / len(p["face"]) if clips else V(0, 0, 0)
        prim = []
        for lit, mat in ((False, paint), (True, alight)):
            pos, nor, uv, col, index = [], [], [], [], []
            for v, n, t, c, is_lit in p["face"]:
                if is_lit != lit:
                    continue
                at = len(pos)
                shade = c if lit else tuple(min(1, q / MEAN) for q in c)
                for q, w in zip(v, t):
                    pos.append(flip(q - mid))
                    nor.append(flip(n))
                    uv.append(w)
                    col.append([linear(q) for q in shade])
                # (turned by half about x, not mirrored: the corners keep their order. Seen from outside they go round against the clock)
                order = [0, 1, 2] + ([0, 2, 3] if len(v) == 4 else [])
                index += [at + q for q in order]
            if not index:
                continue
            triangles += len(index) // 3
            prim.append({"attributes": {"POSITION": g.list(pos, "VEC3"), "NORMAL": g.list(nor, "VEC3"), "TEXCOORD_0": g.list(uv, "VEC2"), "COLOR_0": g.list(col, "VEC3")},
                         "indices": g.list(index, "SCALAR", True), "material": mat})
        g.j["meshes"].append({"primitives": prim})
        kept.append((g.node({"name": p["name"], "mesh": len(g.j["meshes"]) - 1, "translation": list(map(float, flip(mid)))}), mid))
    for name, secs, how in clips:
        n = round(secs * FRAMES_S)
        clock = g.list([k / n * secs for k in range(n + 1)], "SCALAR")
        a = {"name": name, "samplers": [], "channels": []}
        for i, (node, mid) in enumerate(kept):
            rows = [strewn(i, mid, *how(k / n)) for k in range(n + 1)]
            for path_, kind, k in (("translation", "VEC3", 0), ("rotation", "VEC4", 1)):
                a["samplers"].append({"input": clock, "output": g.list([r[k] for r in rows], kind), "interpolation": "LINEAR"})
                a["channels"].append({"sampler": len(a["samplers"]) - 1, "target": {"node": node, "path": path_}})
        g.j.setdefault("animations", []).append(a)
    g.save(path)
    print(f"{path}: {triangles} triangles, {len(kept)} pieces")


# Plain colour that covers less here and more there: corners with their alpha.
def soft(path, corners, index):
    g = Glb()
    m = g.material("soft", unlit=True, blend=True)
    g.j["meshes"].append({"primitives": [{"attributes": {"POSITION": g.list([c[0] for c in corners], "VEC3"), "COLOR_0": g.list([c[1] for c in corners], "VEC4")},
                                          "indices": g.list(index, "SCALAR", True), "material": m}]})
    g.node({"mesh": 0})
    g.save(path)
    print(f"{path}: {len(index) // 3} triangles")


def glow(path):
    rings, n = (0, 0.18, 0.40, 0.68, 1.0), 20
    corners, index = [((0, 0, 0), (1, 1, 1, 1))], []
    for r in rings[1:]:
        for i in range(n):
            a = 2 * math.pi * i / n
            corners.append(((r * math.cos(a), r * math.sin(a), 0), (1, 1, 1, 1 - r)))
    at = lambda k, i: 1 + (k - 1) * n + i % n
    for i in range(n):
        index += [0, at(1, i), at(1, i + 1)]
        for k in range(1, len(rings) - 1):
            index += [at(k, i), at(k + 1, i), at(k + 1, i + 1), at(k, i), at(k + 1, i + 1), at(k, i + 1)]
    soft(path, corners, index)


# The picture's edges as the usual lens has them, one metre from the eye; it looks along -z.
RADIAN, HALF_W, HALF_H = 780.0, 960.0, 540.0           # pixels of a picture 1080 high


def hurt(path):
    corners, index = [], []

    def ray(x, y):
        r = math.hypot(x, y)
        a = r / RADIAN
        return (x / r * math.sin(a), -y / r * math.sin(a), -math.cos(a))
    round_ = [(-1 + k / 6, -1) for k in range(12)] + [(1, -1 + k / 4) for k in range(8)] + [(1 - k / 6, 1) for k in range(12)] + [(-1, 1 - k / 4) for k in range(8)]
    steps = ((-260, 1.0), (0, 1.0), (75, 0.5), (150, 0.0))
    for x, y in round_:
        for d, a in steps:
            corners.append((ray(x * (HALF_W - d), y * (HALF_H - d)), (*(linear(c) for c in RED), a)))
    n, s = len(round_), len(steps)
    for i in range(n):
        for k in range(s - 1):
            a, b, c, d = i * s + k, ((i + 1) % n) * s + k, ((i + 1) % n) * s + k + 1, i * s + k + 1
            index += [a, d, c, a, c, b]
    soft(path, corners, index)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    to, skin = sys.argv[1], png(skin_picture())
    for name, machine, heavy in (("scout", scout(), False), ("warden", warden(SAND, False), True), ("overseer", warden(OXIDE, True), True)):
        alive, falls = moves(heavy)
        save(machine, f"{to}/{name}.glb", skin, alive)
        save(machine, f"{to}/{name}_down.glb", skin, falls)
    save(gun(), to + "/gun.glb", skin)
    glow(to + "/glow.glb")
    hurt(to + "/hurt.glb")
