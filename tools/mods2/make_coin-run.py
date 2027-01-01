#!/usr/bin/env python3
# The models of Coin Run (mods2/coin-run/assets), made of figures: a six-sided chip of light, its rim, the glow
# about it, and the small light of a coin far off. Nothing but Python's own library is needed.
#   make_coin-run.py <mods2/coin-run/assets>
# They are white, or nearly: the script gives them their colour. In glTF y is up and the front is +z.
import json, math, os, struct, sys, zlib


def png(w, h, alpha):
    """A white picture; alpha(x, y) says how much it covers, x and y from -1 to 1."""
    rows = b"".join(b"\0" + b"".join(
        bytes((255, 255, 255, round(255 * min(1, max(0, alpha((x + .5) / w * 2 - 1, (y + .5) / h * 2 - 1))))))
        for x in range(w)) for y in range(h))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))


class Glb:
    def __init__(self):
        self.bin = b""
        self.j = {"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}],
                  "meshes": [{"primitives": []}], "materials": [], "accessors": [], "bufferViews": [],
                  "extensionsUsed": ["KHR_materials_unlit"]}

    def view(self, data):
        self.bin += b"\0" * (-len(self.bin) % 4)
        self.j["bufferViews"].append({"buffer": 0, "byteOffset": len(self.bin), "byteLength": len(data)})
        self.bin += data
        return len(self.j["bufferViews"]) - 1

    def many(self, rows, kind):
        flat = [x for r in rows for x in r] if kind != "SCALAR" else rows
        a = {"bufferView": self.view(struct.pack("<%d%s" % (len(flat), "H" if kind == "SCALAR" else "f"), *flat)),
             "componentType": 5123 if kind == "SCALAR" else 5126, "count": len(rows), "type": kind}
        if kind == "VEC3":
            a["min"], a["max"] = [min(c) for c in zip(*rows)], [max(c) for c in zip(*rows)]
        self.j["accessors"].append(a)
        return len(self.j["accessors"]) - 1

    def part(self, pos, tri, rgba=(1, 1, 1, 1), uv=None, picture=None):
        """Seen from both sides, and without the light of the sun: it shines by itself."""
        m = {"pbrMetallicRoughness": {"baseColorFactor": rgba}, "doubleSided": True, "extensions": {"KHR_materials_unlit": {}}}
        if picture or rgba[3] < 1:
            m["alphaMode"] = "BLEND"
        if picture:
            self.j["images"] = [{"bufferView": self.view(picture), "mimeType": "image/png"}]
            self.j["textures"] = [{"source": 0}]
            m["pbrMetallicRoughness"]["baseColorTexture"] = {"index": 0}
        self.j["materials"].append(m)
        at = {"POSITION": self.many(pos, "VEC3")}
        if uv:
            at["TEXCOORD_0"] = self.many(uv, "VEC2")
        self.j["meshes"][0]["primitives"].append({"attributes": at, "indices": self.many(tri, "SCALAR"), "material": len(self.j["materials"]) - 1})

    def save(self, path):
        self.bin += b"\0" * (-len(self.bin) % 4)
        self.j["buffers"] = [{"byteLength": len(self.bin)}]
        t = json.dumps(self.j, separators=(",", ":")).encode()
        t += b" " * (-len(t) % 4)
        with open(path, "wb") as f:
            f.write(struct.pack("<III", 0x46546C67, 2, 28 + len(t) + len(self.bin)) + struct.pack("<II", len(t), 0x4E4F534A) + t
                    + struct.pack("<II", len(self.bin), 0x004E4942) + self.bin)
        print("%s: %d triangles, %d bytes" % (path, sum(self.j["accessors"][p["indices"]]["count"] // 3 for p in self.j["meshes"][0]["primitives"]), os.path.getsize(path)))


HEX = [(math.cos(k * math.pi / 3), math.sin(k * math.pi / 3)) for k in range(6)]
MITRE = 1 / math.cos(math.pi / 6)     # a side's width, along the line to its corner


def fan(alpha, side=128, sides=None):
    """A flat piece round the middle with a picture on it: a square, or with six corners. One unit to its edge."""
    g = Glb()
    ring = sides or [(-1, -1), (1, -1), (1, 1), (-1, 1)]
    n = len(ring)
    pos = [(0, 0, 0)] + [(x, y, 0) for x, y in ring]
    uv = [(.5 + x / 2, .5 - y / 2) for x, y, _ in pos]
    g.part(pos, [i for k in range(n) for i in (0, k + 1, (k + 1) % n + 1)], uv=uv, picture=png(side, side, alpha))
    return g


def rim():
    """A bar round the six sides, with a dark edge about it that keeps it apart from a bright sky."""
    g = Glb()
    w = .062 * MITRE                  # half as wide as the bar is
    pos, tri = [], []
    for x, y in HEX:                  # the bar has four edges: out, front, in, back
        pos += [(x * (1 + w), y * (1 + w), 0), (x, y, .062), (x * (1 - w), y * (1 - w), 0), (x, y, -.062)]
    for k in range(6):
        for e in range(4):
            a, b, c, d = 4 * k + e, 4 * k + (e + 1) % 4, 4 * ((k + 1) % 6) + e, 4 * ((k + 1) % 6) + (e + 1) % 4
            tri += [a, c, b, b, c, d]
    g.part(pos, tri)
    dark = [(x * r, y * r, 0) for x, y in HEX for r in (1 + w, 1.15)]
    lin = lambda c: ((c + .055) / 1.055) ** 2.4 if c > .04 else c / 12.92
    g.part(dark, [i for k in range(6) for i in (2 * k, 2 * k + 1, 2 * ((k + 1) % 6), 2 * ((k + 1) % 6), 2 * k + 1, 2 * ((k + 1) % 6) + 1)],
           rgba=(lin(.03), lin(.125), lin(.2), .6))
    return g


def chip(x, y):                       # the brightest in the middle, the least at its edge
    return .75 - .4 * min(1, max(abs(y) / math.sin(math.pi / 3), abs(x) + abs(y) / math.tan(math.pi / 3)))


def light(x, y):                      # a small round light in a glow
    r = math.hypot(x, y)
    glow, dot = .5 * max(0, 1 - r), .75 * min(1, max(0, (.29 - r) / .04))
    return 1 - (1 - glow) * (1 - dot)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("make_coin-run.py <mods2/coin-run/assets>")
    for name, model in (("chip", fan(chip, sides=HEX)), ("rim", rim()), ("glow", fan(lambda x, y: 1 - math.hypot(x, y))),
                        ("light", fan(light, 64))):
        model.save(os.path.join(sys.argv[1], name + ".glb"))
