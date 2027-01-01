#!/usr/bin/env python3
# The five structures of Freestyle Playground (mods2/freestyle-playground/assets), made of figures: a chimney, a tower
# crane, an unfinished block, half a bridge and a mast with hoops; and the two pictures on them, concrete and painted
# metal. What is lit in them (the openings) and what stands under them, down to the ground, the script makes itself.
# Near the pilot the goggles cut every edge to a twelfth of the model's size, for the lens bends what is straight: a long
# thin bar of four sides costs hundreds of triangles there. So thin things are flat bars, posts are angle irons, and a
# slab is one sheet with a rim. All five together stay under 15,000.
#   make_freestyle-structures.py <mods2/freestyle-playground/assets>
# Here x is to the right, y the way a structure faces and z up, in metres, as in structures.luau; 0 is the ground when
# nothing is lifted, and 26 the top. In a glTF file y is up and the front is +z.
import json, math, struct, sys, zlib
import numpy as np

FOOT, TOP = 3.0, 26.0
TILE = 6.0                                               # metres a picture covers
CONCRETE, METAL = 0, 1
GREY, PALE, SOOT, OLD = (.62, .62, .60), (.80, .79, .75), (.17, .17, .18), (.46, .46, .45)
ORANGE, YELLOW, STEEL, DARK, RUST = (.88, .34, .08), (.93, .66, .10), (.38, .43, .48), (.13, .15, .17), (.42, .22, .12)
RED = (.70, .12, .09)


# ---- the pictures: light and dark only, for the colour is the corners'
def noise(n, cells, rng, ax=1, ay=1):
    """Soft spots that go on over the edge; ax, ay: so many times longer that way."""
    gy, gx = max(1, cells // ay), max(1, cells // ax)
    g = rng.random((gy, gx))
    y, x = np.mgrid[0:n, 0:n] / n
    y, x = y * gy, x * gx
    i, j = y.astype(int), x.astype(int)
    f, e = y - i, x - j
    f, e = f * f * (3 - 2 * f), e * e * (3 - 2 * e)
    at = lambda a, b: g[(i + a) % gy, (j + b) % gx]
    return (at(0, 0) * (1 - e) + at(0, 1) * e) * (1 - f) + (at(1, 0) * (1 - e) + at(1, 1) * e) * f


def cloud(n, rng, first=4, ax=1, ay=1):
    return sum(noise(n, first * 2 ** k, rng, ax, ay) / 2 ** (k + 1) for k in range(6)) / (1 - 2 ** -6)


def concrete(n=256):
    rng = np.random.default_rng(3)
    v = .80 + .30 * (cloud(n, rng) - .5) + .10 * (rng.random((n, n)) - .5)
    v -= .30 * np.clip(cloud(n, rng, 32, 1, 16) - .56, 0, 1) * 2          # where water runs down
    y, x = np.mgrid[0:n, 0:n]
    for lines in (y % (n // 4), x % (n // 2)):                            # the boards it was cast in
        v -= .20 * (lines < 1) - .06 * (lines == 1)
    for a in range(2):
        for b in range(4):                                                # and the holes of their ties
            for c in (.25, .75):
                d = np.hypot(x - (a + c) * n / 2, y - (b + .5) * n / 4)
                v -= .38 * (d < 2.2)
    v -= .25 * (np.abs(cloud(n, rng, 3) - .5) < .004)                     # cracks
    v = np.clip(v, 0, 1)
    return np.stack([v, v * .985, v * .96], -1)


def metal(n=256):
    rng = np.random.default_rng(8)
    v = .86 + .16 * (cloud(n, rng, 32, 1, 16) - .5) + .05 * (rng.random((n, n)) - .5)
    y, x = np.mgrid[0:n, 0:n]
    seam = x % (n // 4)
    v -= .25 * (seam < 1)
    v = np.where(np.hypot(seam - 5, (y % (n // 16)) - n // 32) < 1.5, .98, v)      # rivets along the seams
    worn = np.clip((cloud(n, rng, 6) - .60) * 9, 0, 1)[..., None]         # the paint gone, and rust there
    paint = np.stack([v, v, v], -1)
    rust = np.stack([.52 * v, .33 * v, .24 * v], -1)
    return np.clip(paint * (1 - worn) + rust * worn, 0, 1)


def png(px):
    b = (px * 255 + .5).astype(np.uint8)
    h, w = b.shape[:2]
    rows = b"".join(b"\0" + b[y].tobytes() for y in range(h))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")


# ---- shapes
add = lambda a, b, k=1: tuple(p + q * k for p, q in zip(a, b))
dot = lambda a, b: sum(p * q for p, q in zip(a, b))
cross = lambda a, b: (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def unit(a):
    l = math.sqrt(dot(a, a))
    return tuple(p / l for p in a)
linear = lambda x: x / 12.92 if x <= .04045 else ((x + .055) / 1.055) ** 2.4
polar = lambda r, a, z: (r * math.sin(a), r * math.cos(a), z)            # a: from the front, to the right


class Shape:
    def __init__(s): s.t = ([], [])

    # Corners against the clock, seen from outside; uv in metres; dark: how much light each corner keeps.
    def quad(s, look, colour, c, uv=None, dark=(1, 1, 1, 1)):
        n = unit(cross(add(c[1], c[0], -1), add(c[2], c[0], -1)))
        if uv is None:
            u = unit(cross((0, 0, 1), n)) if abs(n[2]) < .9 else (1, 0, 0)
            w = cross(n, u)
            uv = [(dot(p, u), -dot(p, w)) for p in c]
        for i in range(4): s.t[look].append((c[i], n, uv[i], tuple(linear(q * dark[i]) for q in colour)))

    def beam(s, look, colour, p, q, w, h=None, ends=True, up=(0, 0, 1), dark=(1, 1)):
        h = h or w
        d = unit(add(q, p, -1))
        if abs(dot(d, up)) > .95: up = (0, 1, 0)
        r = unit(cross(d, up)); u = cross(r, d); l = math.sqrt(dot(add(q, p, -1), add(q, p, -1)))
        at = lambda b, i, j: add(add(b, r, i * w / 2), u, j * h / 2)
        k = [(-1, -1), (1, -1), (1, 1), (-1, 1)]
        for i in range(4):
            a, b = k[i], k[(i + 1) % 4]
            wide = w if i % 2 == 0 else h
            s.quad(look, colour, [at(p, *a), at(p, *b), at(q, *b), at(q, *a)], [(0, 0), (wide, 0), (wide, l), (0, l)], (dark[0], dark[0], dark[1], dark[1]))
        if ends:
            s.quad(look, colour, [at(p, *k[i]) for i in (3, 2, 1, 0)], dark=(dark[0],) * 4)
            s.quad(look, colour, [at(q, *x) for x in k], dark=(dark[1],) * 4)

    # A flat bar, w wide towards side; cross: a second one across it, for what is seen from everywhere.
    def flat(s, look, colour, p, q, w, side=(0, 0, 1), cross_too=False):
        d = unit(add(q, p, -1))
        if abs(dot(d, side)) > .95: side = (1, 0, 0)
        r = unit(cross(d, side)); u = cross(r, d); l = math.dist(p, q)
        for k in (u, r) if cross_too else (u,):
            s.quad(look, colour, [add(p, k, -w / 2), add(p, k, w / 2), add(q, k, w / 2), add(q, k, -w / 2)], [(0, 0), (w, 0), (w, l), (0, l)])

    # A post of an angle iron: two flat sides, from its corner towards a and b.
    def angle(s, colour, p, q, a, b, w):
        l = math.dist(p, q)
        for k in (a, b): s.quad(METAL, colour, [p, add(p, k, w), add(q, k, w), q], [(0, 0), (w, 0), (w, l), (0, l)])

    def box(s, look, colour, a, b, dark=(1, 1)):
        m = ((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)
        s.beam(look, colour, (*m, a[2]), (*m, b[2]), b[0] - a[0], b[1] - a[1], up=(0, 1, 0), dark=dark)

    # A mast or a jib of three-sided figures: four corner posts and what goes across between them.
    def lattice(s, colour, p, q, w, step, thick):
        d = unit(add(q, p, -1)); l = math.sqrt(dot(add(q, p, -1), add(q, p, -1)))
        u, v = ((1, 0, 0), (0, 1, 0)) if abs(d[2]) > .9 else ((0, 1, 0), (0, 0, 1))
        k = [(-1, -1), (1, -1), (1, 1), (-1, 1)]
        at = lambda a, c: add(add(add(p, d, a), u, c[0] * w / 2), v, c[1] * w / 2)
        for c in k: s.angle(colour, at(0, c), at(l, c), tuple(-c[0] * x for x in u), tuple(-c[1] * x for x in v), thick * 2)
        n = max(1, round(l / step))
        for a in range(n):
            for i in range(4):
                x, y = k[i], k[(i + 1) % 4]
                if a % 2: x, y = y, x
                s.flat(METAL, colour, at(a * l / n, x), at((a + 1) * l / n, y), thick * 1.2, u if i % 2 == 0 else v)

    def rail(s, colour, a, b, high=1.1):
        l = math.dist(a, b); n = max(1, round(l / 2.7))
        for z in (high, high / 2): s.flat(METAL, colour, add(a, (0, 0, z)), add(b, (0, 0, z)), .1)
        for i in range(n + 1):
            p = add(a, add(b, a, -1), i / n)
            s.flat(METAL, colour, p, add(p, (0, 0, high)), .1, unit(add(b, a, -1)))

    def rebar(s, p, way, rng, n=4, long=1.2):
        for _ in range(n):
            a = add(p, tuple(rng.uniform(-.35, .35) for _ in range(3)))
            s.beam(METAL, RUST, a, add(a, unit(add(way, tuple(rng.uniform(-.3, .3) for _ in range(3)))), long * rng.uniform(.6, 1.2)), .08)

    # For afar: no pictures, but the colours as they are with them, all of it in one piece.
    def plain(s, light):
        t = [(p, n, (0, 0), tuple(q * k for q, k in zip(c, light[look]))) for look, one in enumerate(s.t) for p, n, _, c in one]
        s.t = (t, [])
        s.cut(.24)
        return s

    def save(s, path, pictures):
        if pictures: s.cut()
        b, views, acc, prim, mats, imgs = b"", [], [], [], [], []
        def view(data):
            nonlocal b
            b += b"\0" * (-len(b) % 4)
            views.append({"buffer": 0, "byteOffset": len(b), "byteLength": len(data)}); b += data
            return len(views) - 1
        for look, t in enumerate(s.t):
            if not t: continue
            a = {}
            for name, kind, col in (("POSITION", "VEC3", [(-p[0], p[2], p[1]) for p, *_ in t]), ("NORMAL", "VEC3", [(-n[0], n[2], n[1]) for _, n, *_ in t]),
                                    ("TEXCOORD_0", "VEC2", [(u[0] / TILE, u[1] / TILE) for _, _, u, _ in t]), ("COLOR_0", "VEC4", [(*c, 1) for *_, c in t])):
                q = np.asarray(col, np.float32)
                if name == "COLOR_0": q = np.clip(q * 255 + .5, 0, 255).astype(np.uint8)
                acc.append({"bufferView": view(q.tobytes()), "componentType": 5121 if name == "COLOR_0" else 5126, "count": len(q), "type": kind})
                if name == "COLOR_0": acc[-1]["normalized"] = True
                if name == "POSITION": acc[-1].update(min=q.min(0).tolist(), max=q.max(0).tolist())
                a[name] = len(acc) - 1
            faces = np.asarray([4 * i + k for i in range(len(t) // 4) for k in (0, 1, 2, 0, 2, 3)], np.uint16)
            acc.append({"bufferView": view(faces.tobytes()), "componentType": 5123, "count": len(faces), "type": "SCALAR"})
            skin = {"baseColorFactor": [1, 1, 1, 1]}
            if pictures:
                imgs.append({"bufferView": view(pictures[look]), "mimeType": "image/png"})
                skin["baseColorTexture"] = {"index": len(imgs) - 1}
            else: del a["TEXCOORD_0"]
            mats.append({"pbrMetallicRoughness": skin, "doubleSided": True})
            prim.append({"attributes": a, "indices": len(acc) - 1, "material": len(mats) - 1})
        b += b"\0" * (-len(b) % 4)
        j = {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}], "meshes": [{"primitives": prim}], "materials": mats,
             "images": imgs, "samplers": [{"wrapS": 10497, "wrapT": 10497}], "textures": [{"source": i, "sampler": 0} for i in range(len(imgs))], "bufferViews": views, "accessors": acc, "buffers": [{"byteLength": len(b)}]}
        if not imgs: del j["images"], j["samplers"], j["textures"]
        h = json.dumps(j, separators=(",", ":")).encode(); h += b" " * (-len(h) % 4)
        with open(path, "wb") as f:
            f.write(struct.pack("<III", 0x46546C67, 2, 28 + len(h) + len(b)) + struct.pack("<II", len(h), 0x4E4F534A) + h + struct.pack("<II", len(b), 0x004E4942) + b)
        count = sum(map(len, s.t)) // 2
        print(f"{path.split('/')[-1]}: {count} triangles, {28 + len(h) + len(b)} bytes")
        return count

    # Cut here, into as few pieces as have no edge the goggles would cut (modhost/model.cpp, make_levels): they halve what
    # is too long again and again, and make three times as many of a long strip.
    # A twelfth of its size near by; from afar a quarter does.
    def cut(s, part=.079):
        every = [c[0] for t in s.t for c in t]
        most = part * max(max(p[k] for p in every) - min(p[k] for p in every) for k in range(3))
        for look, t in enumerate(s.t):
            done = []
            for i in range(0, len(t), 4):
                c = t[i:i + 4]
                far = lambda p, q: math.dist(c[p][0], c[q][0])
                wide, high = max(far(0, 1), far(3, 2)), max(far(0, 3), far(1, 2))
                n, m = min(((n, m) for n in range(1, 40) for m in range(1, 40) if math.hypot(wide / n, high / m) <= most), key=lambda k: (k[0] * k[1], k))
                def at(x, y):
                    mix = lambda p: tuple((p[0][k] * (1 - x) + p[1][k] * x) * (1 - y) + (p[3][k] * (1 - x) + p[2][k] * x) * y for k in range(len(p[0])))
                    return (mix([q[0] for q in c]), c[0][1], mix([q[2] for q in c]), mix([q[3] for q in c]))
                for x in range(n):
                    for y in range(m): done += [at(x / n, y / m), at((x + 1) / n, y / m), at((x + 1) / n, (y + 1) / m), at(x / n, (y + 1) / m)]
            s.t[look][:] = done


# ---- the structures: their openings are those of structures.luau
def chimney():
    s, n, OUT, IN = Shape(), 20, 5.9, 5.2
    seg = lambda i: 2 * math.pi * (i - 2.5) / n                           # the front opening is segments 0 to 4, the one behind 10 to 14
    levels = [FOOT, 4, 12, 18, 20, 22, 24, TOP]
    for z0, z1 in zip(levels, levels[1:]):
        for i in range(n):
            if z0 == 4 and i % 10 < 5: continue
            a, b = seg(i), seg(i + 1)
            paint = (RED if z0 in (18, 22) else PALE) if z0 >= 18 else GREY
            d = [1 - .5 * max(0, (z - 23.5) / 2.5) for z in (z0, z1)]     # soot from the mouth
            u = [q * OUT for q in (a, b, b, a)]
            s.quad(CONCRETE, paint, [polar(OUT, b, z0), polar(OUT, a, z0), polar(OUT, a, z1), polar(OUT, b, z1)], list(zip((u[1], u[0], u[0], u[1]), (-z0, -z0, -z1, -z1))), (d[0], d[0], d[1], d[1]))
            s.quad(CONCRETE, SOOT, [polar(IN, a, z0), polar(IN, b, z0), polar(IN, b, z1), polar(IN, a, z1)], list(zip(u, (-z0, -z0, -z1, -z1))), (1.6, 1.6, 1.3, 1.3))
    for i in range(n):
        a, b = seg(i), seg(i + 1)
        s.quad(CONCRETE, OLD, [polar(IN, b, TOP), polar(IN, a, TOP), polar(OUT + .25, a, TOP), polar(OUT + .25, b, TOP)])
        s.quad(CONCRETE, OLD, [polar(OUT + .25, b, TOP - .7), polar(OUT + .25, a, TOP - .7), polar(OUT + .25, a, TOP), polar(OUT + .25, b, TOP)])
        s.quad(CONCRETE, DARK, [(0, 0, 3.9), polar(IN, b, 3.9), polar(IN, a, 3.9), (0, 0, 3.9001)])
        for z in (13.4,):                                                 # a walk round it, on brackets
            s.quad(METAL, STEEL, [polar(OUT, b, z), polar(OUT, a, z), polar(OUT + 1.3, a, z), polar(OUT + 1.3, b, z)])
            for h in (.55, 1.1): s.flat(METAL, YELLOW, polar(OUT + 1.25, a, z + h), polar(OUT + 1.25, b, z + h), .1)
            if i % 2 == 0:
                s.flat(METAL, YELLOW, polar(OUT + 1.25, a, z), polar(OUT + 1.25, a, z + 1.1), .1, (math.cos(a), -math.sin(a), 0))
                s.flat(METAL, STEEL, polar(OUT, a, z - 1.1), polar(OUT + 1.2, a, z), .18)
        for z in (16.4, 20.9): s.flat(METAL, DARK, polar(OUT + .06, a, z), polar(OUT + .06, b, z), .35)
    for first in (0, 10):                                                 # the cut walls round the openings
        for i, turn in ((first, 1), (first + 5, -1)):
            a = seg(i); c = [polar(IN, a, 4), polar(OUT, a, 4), polar(OUT, a, 12), polar(IN, a, 12)]
            s.quad(CONCRETE, OLD, c if turn > 0 else c[::-1])
        for i in range(first, first + 5):
            a, b = seg(i), seg(i + 1)
            s.quad(CONCRETE, OLD, [polar(IN, a, 4), polar(IN, b, 4), polar(OUT, b, 4), polar(OUT, a, 4)])
            s.quad(CONCRETE, OLD, [polar(IN, b, 12), polar(IN, a, 12), polar(OUT, a, 12), polar(OUT, b, 12)])
    for g in (-.06, .06): s.flat(METAL, STEEL, polar(OUT + .35, math.pi / 2 + g, FOOT), polar(OUT + .35, math.pi / 2 + g, TOP), .12, (0, 1, 0))
    for k in range(38): s.flat(METAL, STEEL, polar(OUT + .35, math.pi / 2 - .06, FOOT + .3 + .6 * k), polar(OUT + .35, math.pi / 2 + .06, FOOT + .3 + .6 * k), .08)
    return s


def crane():
    s, X = Shape(), -8.0
    s.lattice(YELLOW, (X, 0, FOOT), (X, 0, 18.6), 2.4, 2.6, .15)
    s.box(METAL, DARK, (X - 1.6, -1.6, 18.0), (X + 1.6, 1.6, 18.8))      # what it turns on
    s.lattice(YELLOW, (X, 0, 20), (17, 0, 20), 1.8, 2.5, .13)
    s.lattice(YELLOW, (X - 9, 0, 20), (X, 0, 20), 1.8, 2.25, .13)
    for a, b in ((-.9, 0), (.9, 0)):
        for x in (-1.1, 1.1): s.flat(METAL, YELLOW, (X + x, a, 20.9), (X, 0, 25.8), .3, (0, 1, 0), True)
    for x in (X - 8.4, X + 11, 15.5):                                     # the ties from its head
        for y in (-.12, .12): s.flat(METAL, DARK, (X, y, 25.7), (x, y * 6, 20.9), .11)
    for k in range(3): s.box(CONCRETE, GREY, (X - 8.9 + k * 1.05, -1.5, 16.6), (X - 7.95 + k * 1.05, 1.5, 20.6), (.8, 1))
    s.box(METAL, ORANGE, (X - 4.8, -1, 21), (X - 2.6, 1, 22.6))           # the winch
    s.box(METAL, PALE, (X + 1.5, -2.6, 16.6), (X + 3.7, -.6, 18.9))       # the cab, and its glass
    s.box(METAL, DARK, (X + 2.5, -2.68, 17.3), (X + 3.8, -.52, 18.6))
    s.rail(STEEL, (X - 8.6, -.95, 20.9), (X - 1.4, -.95, 20.9)); s.rail(STEEL, (X - 8.6, .95, 20.9), (X - 1.4, .95, 20.9))
    s.box(METAL, DARK, (5.8, -1.1, 18.6), (8.2, 1.1, 19.1))               # the trolley, the block and the ropes
    for x in (6.2, 7.8): s.flat(METAL, DARK, (x, 0, 18.7), (x, 0, 17.5), .1, cross_too=True)
    s.box(METAL, ORANGE, (6.0, -.5, 17.1), (8.0, .5, 17.9))
    for x in (1.2, 12.8): s.flat(METAL, DARK, (7, 0, 17.2), (x, 0, 16.4), .12)
    for a, b in (((.4, 16.4), (13.6, 16.4)), ((.4, 5.6), (13.6, 5.6)), ((.7, 5.6), (.7, 16.4)), ((13.3, 5.6), (13.3, 16.4))):   # a steel frame on the hook
        s.beam(METAL, STEEL, (a[0], 0, a[1]), (b[0], 0, b[1]), .75, .75, up=(0, 1, 0))
    return s


def block():
    import random
    rng, s, W, O = random.Random(5), Shape(), 10.0, 4.2
    slabs, posts = (3.4, 11.0, 18.6, 25.7), (-9.4, -4.75, 4.75, 9.4)
    ring = lambda r: [(-r, -r), (r, -r), (r, r), (-r, r)]
    for z in slabs:
        lid = z == slabs[0]                                               # (the lowest is closed: the shaft ends there)
        for p, q in ((((-W, -W), (W, W)),) if lid else (((-W, -W), (W, -O)), ((-W, O), (W, W)), ((-W, -O), (-O, O)), ((O, -O), (W, O)))):
            s.quad(CONCRETE, GREY, [(p[0], p[1], z), (q[0], p[1], z), (q[0], q[1], z), (p[0], q[1], z)])
        for r in (W,) if lid else (W, O):                                 # its rim, and a beam under the outer one
            for (x0, y0), (x1, y1) in zip(ring(r), ring(r)[1:] + ring(r)[:1]):
                low = z - (1.0 if r == W else .5)
                c = [(x0, y0, low), (x1, y1, low), (x1, y1, z + .08), (x0, y0, z + .08)]
                s.quad(CONCRETE, PALE if r == W else OLD, c if r == W else c[::-1], dark=(.75, .75, 1, 1))
    for z0, z1 in zip(slabs, slabs[1:]):
        for x in posts:
            for y in posts:
                if abs(x) < 5 and abs(y) < 5: continue
                s.beam(CONCRETE, GREY, (x, y, z0), (x, y, z1), .8, ends=False, up=(0, 1, 0), dark=(1, .7))
    for x in posts:                                                       # more was to come on top
        for y in posts:
            if abs(x) > 5 and abs(y) > 5: s.rebar((x, y, 25.8), (0, 0, 1), rng, 5, .5)
    # Walls begun here and there, never in the middle bays: those are flown through.
    for z0, z1, y in ((11.3, 14.2, W - .7), (18.9, 25.2, -W + .7), (3.7, 6.4, -W + .7)):
        s.box(CONCRETE, RUST, (-9, y - .15, z0), (-5.15, y + .15, z1)); s.box(CONCRETE, RUST, (5.15, -y - .15, z0), (9, -y + .15, min(z1, z0 + 2.4)))
    for z in slabs[1:3]:
        for k in (-1, 1):
            s.rail(ORANGE, (k * (W - .15), -9, z + .3), (k * (W - .15), -5.2, z + .3)); s.rail(ORANGE, (k * (W - .15), 5.2, z + .3), (k * (W - .15), 9, z + .3))
    for k in range(11):                                                   # stairs in a corner
        s.box(CONCRETE, OLD, (5.4 + .33 * k, 6.2, 11.3 + .62 * k), (5.8 + .33 * k, 8.2, 11.6 + .62 * k))
    for y in (-8.2, -6.2): s.flat(METAL, ORANGE, (W + .5, y, FOOT), (W + .5, y, TOP - .4), .28, (0, 1, 0), True)      # a hoist outside
    for k in range(8): s.flat(METAL, ORANGE, (W + .5, -8.2, FOOT + 2.7 * k), (W + .5, -6.2, FOOT + 2.7 * (k + 1)), .13)
    s.box(METAL, YELLOW, (W + .3, -8.4, 13), (W + 2.1, -6.0, 15.6))
    return s


def bridge():
    import random
    rng, s, L = random.Random(2), Shape(), 22.0
    leg = lambda z: 6.4 - (z - FOOT) * .085                               # how far out a leg of the pylon is
    for k in (-1, 1):
        for z0, z1 in ((FOOT, 12), (12, 19.6), (19.6, TOP)):
            s.beam(CONCRETE, PALE, (0, k * leg(z0), z0), (0, k * leg(z1), z1), 2.4 - (z0 - FOOT) * .03, 1.3, up=(0, 1, 0), dark=(.8, 1))
    for z, h in ((19.6, .8), (25.5, 1.0), (11.0, 1.2)): s.box(CONCRETE, PALE, (-1.0, -leg(z), z - h / 2), (1.0, leg(z), z + h / 2), (.75, 1))
    s.beam(CONCRETE, GREY, (-L, 0, 11.95), (L, 0, 11.95), 7.6, .5)        # the deck, a girder under it and its road
    s.beam(METAL, STEEL, (-L + .6, 0, 11.2), (L - .6, 0, 11.2), 4.4, 1.0)
    s.beam(CONCRETE, DARK, (-L + .8, 0, 12.22), (L - .8, 0, 12.22), 6.4, .08)
    for k in range(-5, 6):
        if k: s.box(CONCRETE, PALE, (4 * k - .9, -.12, 12.26), (4 * k + .9, .12, 12.30))
    for k in range(-10, 11): s.flat(METAL, DARK, (2 * k, -3.6, 11.5), (2 * k, 3.6, 11.5), .5)
    for y in (-3.7, 3.7):
        s.rail(STEEL, (-L + .5, y, 12.2), (-1.6, y, 12.2)); s.rail(STEEL, (1.6, y, 12.2), (L - .5, y, 12.2))
        for k in range(1, 6):
            for side in (-1, 1):
                s.flat(METAL, PALE, (side * 4 * k, y, 12.2), (0, math.copysign(leg(25), y), 19.2 + 1.25 * k), .15, cross_too=True)
    for side in (-1, 1):                                                  # it ends in the air: the next piece never came
        for y in (-3, -1.5, 0, 1.5, 3): s.rebar((side * (L - .3), y, 11.95), (side, 0, -.15), rng, 3)
        s.box(METAL, ORANGE, (side * (L - 1.7) - 1, -3.6, 12.3), (side * (L - 1.7) + 1, -2.4, 13.2))
    return s


def mast():
    s = Shape()
    s.lattice(STEEL, (0, 0, FOOT), (0, 0, TOP - .4), 1.7, 2.1, .13)
    for i in range(8):                                                    # (as in structures.luau)
        a, z = math.radians(60 * i), 22.3 - 2.25 * i
        c = polar(9.5, a, z)
        way = unit((math.cos(a), -math.sin(a), -.24)); out = (math.sin(a), math.cos(a), 0); up = cross(out, way)
        n = 14
        p = [add(add(c, out, 3.75 * math.cos(2 * math.pi * k / n)), up, 3.75 * math.sin(2 * math.pi * k / n)) for k in range(n)]
        for k in range(n): s.beam(METAL, ORANGE if k % 4 < 2 else PALE, p[k], p[(k + 1) % n], .5, .3, ends=False, up=way)
        near = add(c, out, -3.8)
        s.beam(METAL, STEEL, polar(.8, a, z), near, .35, ends=False)
        s.flat(METAL, DARK, polar(.8, a, z + 2.0), near, .14, cross_too=True)
    s.beam(METAL, RED, (0, 0, TOP - .4), (0, 0, TOP), .5)
    return s


def main(to):
    looks = [concrete(), metal()]
    pictures = [png(px) for px in looks]
    light = [np.where(px <= .04045, px / 12.92, ((px + .055) / 1.055) ** 2.4).mean((0, 1)) for px in looks]
    for name, px in zip(("concrete", "metal"), pictures):
        with open(f"{to}/{name}.png", "wb") as f: f.write(px)
    count = []
    for name, make in (("chimney", chimney), ("crane", crane), ("block", block), ("bridge", bridge), ("mast", mast)):
        count.append(make().save(f"{to}/{name}.glb", pictures))
        make().plain(light).save(f"{to}/{name}-far.glb", None)
    print(sum(count), "triangles, all of them")
    assert sum(count) < 15000


if __name__ == "__main__":
    if len(sys.argv) != 2: sys.exit(__doc__ or "make_freestyle-structures.py <mods2/freestyle-playground/assets>")
    main(sys.argv[1])
