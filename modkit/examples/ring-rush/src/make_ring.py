#!/usr/bin/env python3
# Makes assets/ring.glb: a ring with an opening of 1 m radius (the game makes it larger). Change a number, run it again:
#   python3 src/make_ring.py assets/ring.glb
# It needs Python 3 and nothing else. A model made in Blender does as well (export: glTF Binary). The
# folder src/ stays in your repository: it does not go into the mod.
#
# In a .glb: metres, x to the side, y up, and z is where it faces.
import json, math, struct, sys

OPEN, THICK, PARTS = 1.0, 0.16, 48  # its opening's radius, how thick it is, how many pieces round it

data, views, lists, meshes, nodes = b"", [], [], [], []


def numbers(values, code, kind, count, **more):
    global data
    raw = struct.pack("<%d%s" % (len(values), code), *values)
    views.append({"buffer": 0, "byteOffset": len(data), "byteLength": len(raw)})
    data += raw + b"\0" * (-len(raw) % 4)
    lists.append(dict(bufferView=len(views) - 1, componentType={"f": 5126, "H": 5123}[code], count=count, type=kind, **more))
    return len(lists) - 1


def add(name, quads, material):     # four corners each, seen from outside they go round against the clock
    places, ways, faces = [], [], []
    for q in quads:
        a, b, c = q[0], q[1], q[2]
        u, v = [b[i] - a[i] for i in range(3)], [c[i] - a[i] for i in range(3)]
        n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
        long = sum(x * x for x in n) ** 0.5
        k = len(places) // 3
        for corner in q:
            places += corner
            ways += [x / long for x in n]
        faces += [k, k + 1, k + 2, k, k + 2, k + 3]
    low, high = [min(places[i::3]) for i in range(3)], [max(places[i::3]) for i in range(3)]
    meshes.append({"primitives": [{
        "attributes": {"POSITION": numbers(places, "f", "VEC3", len(places) // 3, min=low, max=high), "NORMAL": numbers(ways, "f", "VEC3", len(ways) // 3)},
        "indices": numbers(faces, "H", "SCALAR", len(faces)), "material": material}]})
    nodes.append({"name": name, "mesh": len(meshes) - 1})


def band(outline):                  # that outline (how far out, how far to the front), once round the ring
    all = []
    for i in range(PARTS):
        s, c = [math.sin(2 * math.pi * k / PARTS) for k in (i, i + 1)], [math.cos(2 * math.pi * k / PARTS) for k in (i, i + 1)]
        for (r0, z0), (r1, z1) in zip(outline, outline[1:]):
            all.append([(r0 * c[0], r0 * s[0], z0), (r0 * c[1], r0 * s[1], z0), (r1 * c[1], r1 * s[1], z1), (r1 * c[0], r1 * s[0], z1)])
    return all


materials = [{"name": "frame", "pbrMetallicRoughness": {"baseColorFactor": [0.85, 0.88, 0.92, 1]}},
             {"name": "light", "pbrMetallicRoughness": {"baseColorFactor": [1, 1, 1, 1]}, "extensions": {"KHR_materials_unlit": {}}}]
R, T, H = OPEN, THICK, THICK / 2
add("frame", band([(R + T, -H / 2), (R + T, H / 2), (R + T * 0.7, H), (R + T * 0.3, H)]) + band([(R + T * 0.3, -H), (R + T * 0.7, -H), (R + T, -H / 2)]), 0)
add("light", band([(R + T * 0.3, H), (R, H / 2), (R, -H / 2), (R + T * 0.3, -H)]), 1)       # its inner edge
# What the quad flies through. An object named gate_... is not drawn: mode.pass is called for it.
add("gate_1", [[(0, 0, 0)] + [(R * math.cos(2 * math.pi * (i + k / 2) / 12), R * math.sin(2 * math.pi * (i + k / 2) / 12), 0) for k in range(3)] for i in range(12)], 0)

head = json.dumps({"asset": {"version": "2.0"}, "extensionsUsed": ["KHR_materials_unlit"], "scene": 0, "scenes": [{"nodes": list(range(len(nodes)))}],
                   "nodes": nodes, "meshes": meshes, "materials": materials, "accessors": lists, "bufferViews": views, "buffers": [{"byteLength": len(data)}]}).encode()
head += b" " * (-len(head) % 4)
with open(sys.argv[1], "wb") as f:
    f.write(struct.pack("<III", 0x46546C67, 2, 28 + len(head) + len(data)) + struct.pack("<II", len(head), 0x4E4F534A) + head + struct.pack("<II", len(data), 0x004E4942) + data)
