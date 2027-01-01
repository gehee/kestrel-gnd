#!/usr/bin/env python3
# The models and the pictures of Worlds (mods2/worlds/assets), made of figures: what stands on the rock (pines,
# broad-leaved trees, bushes, boulders, houses, and what they are from afar), the stone of light at a find and the
# glow round it, a puff of spray or smoke, the arrow over the lit entrance, the sign where a world will be, the light
# round a mouth, and the streaks in the water. Nothing but Python's own library is needed.
#   make_worlds.py <mods2/worlds/assets>
# The light is in their colours: warm where the sun is, cool in the shade, as it is in those of the rock (util.luau).
# So they are always put up facing the same way, and there are several of each, turned.
# Here x is north, y east and z down, as in the makers of the worlds; in a glTF file y is up and the front is +z.
import json, math, os, random, struct, sys, zlib

UP = (0, 0, -1)
GRASS, MEADOW = (.34, .47, .26), (.53, .57, .32)
EARTH, CLAY = (.46, .31, .22), (.62, .45, .32)
ROCK, DEEP_ROCK = (.63, .57, .55), (.36, .33, .40)
CUT = (.88, .83, .74)
PINE, TRUNK = (.23, .48, .31), (.42, .28, .19)
PLASTER, ROOF, WOOD, LAMP = (.94, .90, .84), (.52, .25, .20), (.38, .25, .18), (1.0, .80, .42)
WHITE, BLACK = (1, 1, 1), (0, 0, 0)

add = lambda a, b: tuple(x + y for x, y in zip(a, b))
sub = lambda a, b: tuple(x - y for x, y in zip(a, b))
mul = lambda a, k: tuple(x * k for x in a)
dot = lambda a, b: sum(x * y for x, y in zip(a, b))
mix = lambda a, b, k: tuple(x + (y - x) * k for x, y in zip(a, b))
cross = lambda a, b: (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
clamp = lambda x, a, b: max(a, min(b, x))


def unit(a):
    l = math.sqrt(dot(a, a))
    return mul(a, 1 / l) if l > 1e-12 else (0, 0, 1)


SUN = unit((-.52, .60, -.62))


def linear(x):
    return x / 12.92 if x <= .04045 else ((x + .055) / 1.055) ** 2.4


def shade(c, n):
    k = clamp(dot(n, SUN) * .78 + .24, 0, 1)
    up = max(0, -n[2]) * .10
    return tuple(min(1, x * (a + (b - a) * k + up)) for x, a, b in zip(c, (.44, .47, .60), (1.20, 1.05, .84)))


def vary(c, r, by):
    k, w = 1 + r.uniform(-by, by), r.uniform(-by, by) * .3
    return tuple(clamp(x * m, 0, 1) for x, m in zip(c, (k + w, k, k - w)))


def png(w, h, pixel):
    """pixel(x, y): red, green, blue and how much it covers, 0 to 1."""
    rows = b"".join(b"\0" + b"".join(bytes(round(255 * clamp(q, 0, 1)) for q in pixel(x, y)) for x in range(w)) for y in range(h))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


class Model:
    """Flat faces, each in its own colour, a little lighter or darker at each corner."""

    def __init__(self, both=False, clear=False):
        self.v, self.c, self.both, self.clear = [], [], both, clear

    def face(self, pts, colour, tones=None, away=None, alphas=None):
        """away: the face looks away from there. colour: in its light already."""
        n = cross(sub(pts[1], pts[0]), sub(pts[2], pts[0]))
        order = list(range(len(pts)))
        if away is not None and dot(n, sub(pts[0], away)) < 0:
            order.reverse()
        for i in range(1, len(order) - 1):
            for k in (order[0], order[i], order[i + 1]):
                t = tones[k] if tones else 1
                self.v.append(pts[k])
                self.c.append(tuple(min(1, x * t) for x in colour) + ((alphas[k] if alphas else 1),))

    def lit(self, pts, base, heart, r, by=.05, tones=None):
        n = unit(cross(sub(pts[1], pts[0]), sub(pts[2], pts[0])))
        if dot(n, sub(pts[0], heart)) < 0:
            n = mul(n, -1)
        self.face(pts, shade(vary(base, r, by), n), tones, heart)

    def save(self, path):
        pos = [(-e, -d, n) for n, e, d in self.v]
        body, views, acc = b"", [], []

        def put(data, kind, comp, count, extra=None, target=34962):
            nonlocal body
            body += b"\0" * (-len(body) % 4)
            views.append({"buffer": 0, "byteOffset": len(body), "byteLength": len(data), "target": target})
            body += data
            acc.append(dict({"bufferView": len(views) - 1, "componentType": comp, "count": count, "type": kind}, **(extra or {})))
        put(b"".join(struct.pack("<3f", *p) for p in pos), "VEC3", 5126, len(pos),
            {"min": [min(p[k] for p in pos) for k in range(3)], "max": [max(p[k] for p in pos) for k in range(3)]})
        # (a glTF's corner colours are linear light)
        put(b"".join(struct.pack("<4H", *(round(65535 * linear(x)) for x in c[:3]), round(65535 * c[3])) for c in self.c), "VEC4", 5123, len(pos), {"normalized": True})
        put(struct.pack("<%dH" % len(pos), *range(len(pos))), "SCALAR", 5123, len(pos), target=34963)
        mat = {"pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1]}, "doubleSided": self.both, "extensions": {"KHR_materials_unlit": {}}}
        if self.clear:
            mat["alphaMode"] = "BLEND"
        body += b"\0" * (-len(body) % 4)
        j = {"asset": {"version": "2.0"}, "extensionsUsed": ["KHR_materials_unlit"], "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}],
             "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "COLOR_0": 1}, "indices": 2, "material": 0}]}],
             "materials": [mat], "accessors": acc, "bufferViews": views, "buffers": [{"byteLength": len(body)}]}
        t = json.dumps(j, separators=(",", ":")).encode()
        t += b" " * (-len(t) % 4)
        with open(path, "wb") as f:
            f.write(struct.pack("<III", 0x46546C67, 2, 28 + len(t) + len(body)) + struct.pack("<II", len(t), 0x4E4F534A) + t
                    + struct.pack("<II", len(body), 0x004E4942) + body)
        print("%-12s %4d triangles %6d bytes" % (os.path.basename(path), len(pos) // 3, os.path.getsize(path)))


def spot(turn, u, v, up):
    a, b = (math.cos(turn), math.sin(turn)), (-math.sin(turn), math.cos(turn))
    return (a[0] * u + b[0] * v, a[1] * u + b[1] * v, -up)


ring = lambda n, r0, a0=0: [(a0 + 2 * math.pi * i / n, r0) for i in range(n)]


def trunk(m, r, thick, high):
    t = [spot(i % 4 * math.pi / 2, thick if i < 4 else thick * .7, 0, -.07 if i < 4 else high) for i in range(8)]
    k = [1.05] * 4 + [.65] * 4
    for i in range(4):
        q = [i, (i + 1) % 4, 4 + (i + 1) % 4, 4 + i]
        m.lit([t[x] for x in q], TRUNK, (0, 0, -.1), r, tones=[k[x] for x in q])


def pine(seed):
    """One metre high. Skirts of branches one over the other on a trunk."""
    r, m, n, wide = random.Random(seed), Model(), 8, .28
    base = vary(mix(PINE, GRASS, r.uniform(0, .25)), r, .06)
    off = (r.uniform(-.02, .02), r.uniform(-.02, .02), 0)
    trunk(m, r, .055, .24)
    for c in range(5):
        low, a0 = .13 + .155 * c, r.uniform(0, 6.28)
        f, k = [], []
        for i in range(n):
            gap = i & 1
            a = a0 + 2 * math.pi * (i + r.uniform(-.12, .12)) / n
            q = wide * (1 - .165 * c) * r.uniform(.92, 1.06) * (.74 if gap else 1)
            f.append(add(spot(a, q, 0, low + (.03 if gap else r.uniform(-.025, 0))), mul(off, c)))
            k.append((.72 if gap else 1.10) + .02 * c)
        heart = (0, 0, -(low + .3 * .29))
        tip = add((0, 0, -min(1, low + .29)), mul(off, c + 1.5))
        for i in range(n):
            j = (i + 1) % n
            m.lit([f[i], f[j], tip], mix(base, GRASS, .07 * c), heart, r, .06, [k[i], k[j], 1.12 if c == 4 else .66])
        under = shade(mix(base, TRUNK, .25), (0, 0, 1))
        for i in range(1, n - 1, 2):
            q = [0, i, i + 1] + ([i + 2] if i + 2 < n else [])
            m.face([f[x] for x in q], under, None, (0, 0, -9))
    return m


def leafy(seed):
    """One metre high: a crown on a trunk, that swells and draws in as it goes round."""
    r, m = random.Random(seed), Model()
    base = vary(mix(mix(PINE, GRASS, r.uniform(.45, 1)), MEADOW, r.uniform(0, .45)), r, .08)
    trunk(m, r, .065, .42)
    ups, wides, tones = (.30, .42, .58, .75, .90), (.50, .90, 1.0, .84, .50), (.60, .74, .92, 1.04, 1.12)
    of, p0, p1, heart = 11, r.uniform(0, 6), r.uniform(0, 6), (0, 0, -.62)
    at, k = [], []
    for c in range(5):
        at.append([]); k.append([])
        for i in range(of):
            a = 2 * math.pi * (i + .5 * (c & 1) + r.uniform(-.2, .2)) / of
            swell = math.sin(3 * a + p0 + 1.9 * c) * .6 + math.sin(2 * a + p1 - 1.4 * c) * .4
            at[c].append(spot(a, .40 * wides[c] * (1 + .17 * swell) * r.uniform(.93, 1.07), 0, ups[c] + r.uniform(-.035, .035)))
            k[c].append(tones[c] * (1 + .17 * swell))
    low, tip = (0, 0, -.27), (0, 0, -1)
    for i in range(of):
        j = (i + 1) % of
        m.lit([at[0][i], at[0][j], low], base, heart, r, .05, [k[0][i], k[0][j], .6])
        for c in range(4):
            q, o, a, b = at[c], at[c + 1], k[c], k[c + 1]
            if c & 1:
                m.lit([q[i], q[j], o[j]], base, heart, r, .07, [a[i], a[j], b[j]])
                m.lit([q[i], o[j], o[i]], base, heart, r, .07, [a[i], b[j], b[i]])
            else:
                m.lit([q[i], q[j], o[i]], base, heart, r, .07, [a[i], a[j], b[i]])
                m.lit([q[j], o[j], o[i]], base, heart, r, .07, [a[j], b[j], b[i]])
        m.lit([at[4][i], at[4][j], tip], base, heart, r, .05, [k[4][i], k[4][j], 1.14])
    return m


def dome(seed, stone):
    """A bush of two domes, or a boulder of one; one metre high."""
    r, m, n, wide = random.Random(seed), Model(), 8, .85
    base = vary(ROCK if stone else mix(PINE, GRASS, .45), r, .08)
    for c in range(1 if stone else 2):
        low = -.12 if stone else -.05 + .32 * c
        top, q0, a0 = .85 if stone else low + .72, wide * (1 - .30 * c), r.uniform(0, 6.28)
        f = [spot(a0 + 2 * math.pi * (i + r.uniform(-.12, .12)) / n, q0 * r.uniform(.92, 1.06), 0, low) for i in range(n)]
        g = [spot(a0 + 2 * math.pi * (i + .5 + r.uniform(-.2, .2)) / n, q0 * (.62 if stone else .6) * r.uniform(.8, 1.1), 0, low + (top - low) * r.uniform(.66, .86)) for i in range(n)]
        tip, heart = (r.uniform(-.17, .17), r.uniform(-.17, .17), -top), (0, 0, -(low + .3 * (top - low)))
        for i in range(n):
            j = (i + 1) % n
            m.lit([f[i], f[j], g[i]], base, heart, r, .07, [.76, .76, 1.03])
            m.lit([f[j], g[j], g[i]], base, heart, r, .07, [.76, 1.03, 1.03])
            m.lit([g[i], g[j], tip], base, heart, r, .07, [1.03, 1.03, 1.08])
    return m


HOUSE = 1.78     # its height, where half its length is one metre


def house(seed, turn):
    """Plaster between timbers on a stone foot, a door and windows, a roof laid in rows, a chimney. Its ridge along its length."""
    r, m, h = random.Random(seed), Model(), HOUSE
    l, w, wall, eave = 1, .78, h * .50, h * .46
    s_ = lambda x, y, up: spot(turn, x, y, up)
    heart = s_(0, 0, wall / 2)
    roof, plaster, wood, foot = vary(ROOF, r, .12), vary(PLASTER, r, .05), vary(WOOD, r, .08), mix(ROCK, DEEP_ROCK, .3)
    b = [s_(l if i & 1 else -l, w if i & 2 else -w, wall if i & 4 else -.6) for i in range(8)]
    kb = [.82 if i & 4 else 1.03 for i in range(8)]
    for q in ((0, 1, 5, 4), (2, 3, 7, 6), (0, 2, 6, 4), (1, 3, 7, 5)):
        m.lit([b[x] for x in q], plaster, heart, r, tones=[kb[x] for x in q])
    for q, x in (((4, 6), -l), ((5, 7), l)):
        m.lit([b[q[0]], b[q[1]], s_(x, 0, h * .93)], plaster, heart, r, tones=[.82, .82, .9])

    def pane(side, u0, u1, z0, z1, c, off, bright=False):       # on a long side (0, 1) or a gable (2, 3)
        o, s = (w if side < 2 else l) + off, 1 if side & 1 else -1
        on = lambda q, z: s_(q, o * s, z) if side < 2 else s_(o * s, q, z)
        pts = [on(u0, z0), on(u1, z0), on(u1, z1), on(u0, z1)]
        m.face(pts, c, None, heart) if bright else m.lit(pts, c, heart, r, .03)

    def window(side, u0, u1, z0, z1):
        pane(side, u0 - .045, u1 + .045, z0 - .045, z1 + .045, wood, .05)
        q = (u0 + u1) / 2
        pane(side, u0, q - .018, z0, z1, LAMP, .07, True)
        pane(side, q + .018, u1, z0, z1, LAMP, .07, True)
    for s in range(2):
        pane(s, -l, l, -.5, wall * .15, foot, .03)
        pane(s + 2, -w, w, -.5, wall * .15, foot, .03)
        for side, half in ((s, l), (s + 2, w)):
            pane(side, -half, -half + .06, wall * .15, wall, wood, .03)
            pane(side, half - .06, half, wall * .15, wall, wood, .03)
        pane(s + 2, -w, w, wall * .95, wall * 1.05, wood, .03)
        pane(s, -.17, .17, 0, wall * .73, mix(CUT, ROCK, .4), .05)
        pane(s, -.12, .12, 0, wall * .67, WOOD, .07)
        window(s, -.72, -.38, wall * .38, wall * .76)
        window(s, .38, .72, wall * .38, wall * .76)
        window(s + 2, -w * .24, w * .24, wall * .40, wall * .82)
    rows, el, ew, under = 4, l * 1.16, w * 1.24, s_(0, 0, eave + .3 * (h - eave))
    for s in (-1, 1):
        for i in range(rows):
            k0, k1 = i / rows, (i + 1) / rows + (.05 if i + 1 < rows else 0)
            on = lambda q, k, lift: s_(q, s * ew * (1 - k), eave + (h - eave) * k + lift)
            q = [on(-el, k0, .05), on(el, k0, .05), on(el, k1, 0), on(-el, k1, 0)]
            m.lit(q, roof, under, r, .09, [1.10, 1.10, .80, .80])
        q = [s_(-el, s * ew, eave), s_(el, s * ew, eave), s_(el, 0, h - .04), s_(-el, 0, h - .04)]
        m.face(q, shade(mix(roof, wood, .5), (0, 0, 1)), None, (0, 0, -99))       # (seen from under its eaves as well)
    cx, cw, cy = l * .45, .13, -w * .12
    c = [s_(cx + (cw if i & 1 else -cw), cy + (cw if i & 2 else -cw), h * 1.12 if i & 4 else h * .80) for i in range(8)]
    for q in ((0, 1, 5, 4), (2, 3, 7, 6), (0, 2, 6, 4), (1, 3, 7, 5)):
        m.lit([c[x] for x in q], mix(ROCK, CLAY, .4), s_(cx, cy, h), r, tones=[1.05 if x & 4 else .75 for x in q])
    m.lit([c[4], c[5], c[7], c[6]], WOOD, s_(cx, cy, h), r)
    return m


def far_tree(base, wide, belly, foot):
    """A tree from afar: five sides, up and down."""
    m, n = Model(), 5
    e = [spot(i * 2 * math.pi / n, wide, 0, belly) for i in range(n)]
    for i in range(n):
        j = (i + 1) % n
        m.face([e[i], e[j], (0, 0, -1)], shade(base, unit(add(spot((i + .5) * 2 * math.pi / n, 1, 0, 0), (0, 0, -.45)))), None, (0, 0, -belly))
        m.face([e[i], e[j], (0, 0, -foot)], mul(shade(base, unit(spot((i + .5) * 2 * math.pi / n, 1, 0, -.5))), .75), None, (0, 0, -(belly + .2)))
    return m


def far_house(turn):
    m, h, w = Model(), HOUSE, .78
    s_ = lambda x, y, up: spot(turn, x, y, up)
    heart, wall = s_(0, 0, h * .3), h * .5
    n_of = lambda x, y, up=0: unit(s_(x, y, up))
    for s in (-1, 1):
        m.face([s_(-1, s * w, 0), s_(1, s * w, 0), s_(1, s * w, wall), s_(-1, s * w, wall)], shade(PLASTER, n_of(0, s)), None, heart)
        m.face([s_(s, -w, 0), s_(s, w, 0), s_(s, w, wall), s_(s, 0, h * .93), s_(s, -w, wall)], shade(PLASTER, n_of(s, 0)), None, heart)
        m.face([s_(-.62, s * w * 1.03, wall * .35), s_(.62, s * w * 1.03, wall * .35), s_(.62, s * w * 1.03, wall * .72), s_(-.62, s * w * 1.03, wall * .72)], mix(LAMP, PLASTER, .3), None, heart)
        m.face([s_(-1.15, s * w * 1.2, wall * .95), s_(1.15, s * w * 1.2, wall * .95), s_(1.15, 0, h * .97), s_(-1.15, 0, h * .97)], shade(ROOF, n_of(0, s, .9)), None, heart)
    return m


def gem():
    """A cut stone of light, one metre from its middle to its tip. Nearly white: the script gives it its colour."""
    m, e = Model(), [spot(i * 2 * math.pi / 5, 1, 0, .18) for i in range(5)]
    for i in range(5):
        j = (i + 1) % 5
        for tip, k in (((0, 0, -1), (1.0, .90)), ((0, 0, 1.35), (.66, .78))):
            n = unit(cross(sub(e[j], e[i]), sub(tip, e[i])))
            n = n if dot(n, e[i]) > 0 else mul(n, -1)
            m.face([e[i], e[j], tip], mul(WHITE, k[i & 1] * (.86 + .14 * clamp(dot(n, SUN), 0, 1))), None, (0, 0, 0))
    return m


def disc(n, rings):
    """Flat, looking north, its corners less and less there: (how far out, how much it covers)."""
    m = Model(both=True, clear=True)
    p = lambda i, r: (0, r * math.sin(2 * math.pi * i / n), -r * math.cos(2 * math.pi * i / n))
    for (r0, a0), (r1, a1) in zip(rings, rings[1:]):
        for i in range(n):
            q = [p(i, r0), p(i + 1, r0), p(i + 1, r1), p(i, r1)] if r0 > 0 else [(0, 0, 0), p(i, r1), p(i + 1, r1)]
            m.face(q, WHITE, alphas=[a0, a0, a1, a1] if r0 > 0 else [a0, a1, a1])
    return m


def halo():
    """Light round an eight-sided mouth: its corners where those of a mouth are; one metre from side to side of the stones' edge."""
    m = Model(both=True, clear=True)
    p = lambda i, r: (0, r * math.cos((i + .5) * math.pi / 4), -r * math.sin((i + .5) * math.pi / 4))
    rings = ((.86, 0), (1.0, 1), (1.08, .45), (1.26, 0))
    for (r0, a0), (r1, a1) in zip(rings, rings[1:]):
        for i in range(8):
            m.face([p(i, r0), p(i + 1, r0), p(i + 1, r1), p(i, r1)], WHITE, alphas=[a0, a0, a1, a1])
    return m


def arrow():
    """Down at what is under its tip, flat, looking north, one metre high: dark, and the light on it, one half in the shade."""
    m = Model(both=True)
    at = lambda e, up, f: (f, e, -up)

    def flat(g, f, c0, c1):
        m.face([at(0, -1.6 * g, f), at(.46 + 1.8 * g, .5 + g, f), at(0, .5 + g, f)], c0)
        m.face([at(0, -1.6 * g, f), at(-.46 - 1.8 * g, .5 + g, f), at(0, .5 + g, f)], c1)
        m.face([at(0, .5 - g, f), at(.16 + g, .5 - g, f), at(.16 + g, 1 + g, f), at(0, 1 + g, f)], c0)
        m.face([at(0, .5 - g, f), at(-.16 - g, .5 - g, f), at(-.16 - g, 1 + g, f), at(0, 1 + g, f)], c1)
    dark = (.024, .125, .2)
    flat(.09, 0, dark, dark)
    flat(0, .02, WHITE, (.68, .68, .68))
    flat(0, -.02, WHITE, (.68, .68, .68))
    return m


def sign():
    """An open diamond, flat, looking north: where a world comes up."""
    m = Model(both=True)
    p = lambda i, r, f: (f, r * math.cos(i * math.pi / 2), -r * math.sin(i * math.pi / 2))
    for r0, r1, f, c in ((.74, 1.08, 0, (.024, .125, .2)), (.84, 1, .02, WHITE), (.84, 1, -.02, WHITE)):
        for i in range(4):
            m.face([p(i, r0, f), p(i + 1, r0, f), p(i + 1, r1, f), p(i, r1, f)], c)
    return m


def streaks():
    """Water that runs: light and dark drawn out along its way, without a seam at any side."""
    r, n, h = random.Random(5), 128, 256
    waves = [(r.randint(1, 9), r.randint(0, 3) * r.choice((-1, 1)), r.uniform(0, 6.28), r.uniform(.4, 1)) for _ in range(14)]
    fine = [(r.randint(9, 22), r.randint(1, 5) * r.choice((-1, 1)), r.uniform(0, 6.28), r.uniform(.3, .8)) for _ in range(12)]

    def pixel(x, y):
        a, b = 2 * math.pi * x / n, 2 * math.pi * y / h
        w = sum(k * math.sin(i * a + j * b + p + .7 * math.sin(b + p)) for i, j, p, k in waves) / 5
        f = sum(k * math.sin(i * a + j * b + p + .5 * math.sin(2 * b + p)) for i, j, p, k in fine) / 4
        v = clamp(.5 + .32 * w + .22 * f, 0, 1)
        v = .74 + .26 * v
        return (v, v, v, 1)
    return png(n, h, pixel)


def fall():
    """A piece of water that falls: two metres wide, FALL high, each fits on to the next; thin at its sides."""
    r, n, h, k = random.Random(9), 128, 128, 2 * math.pi
    waves = [(r.randint(2, 15), r.randint(-1, 1), r.uniform(0, 6.28), r.uniform(.4, 1)) for _ in range(16)]

    def pixel(x, y):
        a, b = x / n, y / h
        v = clamp(.5 + sum(q * math.sin(k * (i * a + j * b) + p + .8 * math.sin(k * b + p)) for i, j, p, q in waves) / 7, 0, 1)
        c = mix((.29, .58, .77), (.86, .95, 1.0), .12 + .88 * v)
        side = min(1, min(a, 1 - a) * (5.5 + 1.2 * math.sin(k * b)))
        return c + (side * side * (3 - 2 * side) * (.62 + .38 * v),)
    pts = [(0, 1, -FALL / 2), (0, -1, -FALL / 2), (0, -1, FALL / 2), (0, 1, FALL / 2)]
    return pts, [(0, 0), (1, 0), (1, 1), (0, 1)], png(n, h, pixel)


FALL = 1.5


def save_picture(path, pts, uv, picture):
    pos = [(-e, -d, nn) for nn, e, d in pts]
    parts = [struct.pack("<12f", *(q for p in pos for q in p)), struct.pack("<8f", *(q for p in uv for q in p)), struct.pack("<6H", 0, 1, 2, 0, 2, 3), picture]
    body, views = b"", []
    for p in parts:
        body += b"\0" * (-len(body) % 4)
        views.append({"buffer": 0, "byteOffset": len(body), "byteLength": len(p)})
        body += p
    body += b"\0" * (-len(body) % 4)
    j = {"asset": {"version": "2.0"}, "extensionsUsed": ["KHR_materials_unlit"], "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}],
         "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "TEXCOORD_0": 1}, "indices": 2, "material": 0}]}],
         "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}, "alphaMode": "BLEND", "doubleSided": True, "extensions": {"KHR_materials_unlit": {}}}],
         "textures": [{"source": 0}], "images": [{"bufferView": 3, "mimeType": "image/png"}],
         "accessors": [{"bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3", "min": [min(p[k] for p in pos) for k in range(3)], "max": [max(p[k] for p in pos) for k in range(3)]},
                       {"bufferView": 1, "componentType": 5126, "count": 4, "type": "VEC2"}, {"bufferView": 2, "componentType": 5123, "count": 6, "type": "SCALAR"}],
         "bufferViews": views, "buffers": [{"byteLength": len(body)}]}
    t = json.dumps(j, separators=(",", ":")).encode()
    t += b" " * (-len(t) % 4)
    with open(path, "wb") as f:
        f.write(struct.pack("<III", 0x46546C67, 2, 28 + len(t) + len(body)) + struct.pack("<II", len(t), 0x4E4F534A) + t + struct.pack("<II", len(body), 0x004E4942) + body)
    print("%-12s    2 triangles %6d bytes" % (os.path.basename(path), os.path.getsize(path)))


def main(to):
    os.makedirs(to, exist_ok=True)
    for i in range(3):
        pine(11 + i).save(to + "/pine%d.glb" % (i + 1))
    for i in range(2):
        leafy(24 + i).save(to + "/leafy%d.glb" % (i + 1))
        dome(41 + i, True).save(to + "/boulder%d.glb" % (i + 1))
    dome(31, False).save(to + "/bush1.glb")
    for i, turn in enumerate((.35, 1.40, 2.45)):
        house(51 + i, turn).save(to + "/house%d.glb" % (i + 1))
        far_house(turn).save(to + "/house%d-far.glb" % (i + 1))
    far_tree(mix(PINE, GRASS, .12), .25, .16, 0).save(to + "/pine-far.glb")
    far_tree(mix(mix(PINE, GRASS, .7), MEADOW, .2), .38, .60, .22).save(to + "/leafy-far.glb")
    gem().save(to + "/gem.glb")
    disc(12, ((0, .8), (.3, .42), (.65, .12), (1, 0))).save(to + "/glow.glb")
    disc(8, ((0, 1), (.6, .8), (1, 0))).save(to + "/puff.glb")
    halo().save(to + "/halo.glb")
    arrow().save(to + "/arrow.glb")
    sign().save(to + "/sign.glb")
    save_picture(to + "/fall.glb", *fall())
    with open(to + "/water.png", "wb") as f:
        f.write(streaks())
    print("water.png %d bytes" % os.path.getsize(to + "/water.png"))


main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../mods2/worlds/assets"))
