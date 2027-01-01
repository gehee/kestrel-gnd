#!/usr/bin/env python3
"""The courses AR Gates makes, seen from above and from the side, as one SVG a course.

    ar_gates_levels_test show 7 | tools/gates_course_picture.py OUT_DIR
"""
import math
import sys
from pathlib import Path

LEVELS = {1: "EASY", 2: "MEDIUM", 3: "HARD"}
SCALE, PAD = 7, 60


def colour(z, low, high):
    """Low: blue. High: orange."""
    k = (z - low) / max(1, high - low)
    a, b = (40, 120, 255), (255, 140, 20)
    return "#%02x%02x%02x" % tuple(round(a[i] + (b[i] - a[i]) * k) for i in range(3))


def draw(c, out):
    p, gates, names = c["p"], c["gates"], c["names"]
    xs = [q[0] for q in c["corner"]] + [0]
    ys = [q[1] for q in c["corner"]] + [-6]
    x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
    zs = [q[2] for q in p]
    low, high, top = min(zs), max(zs), max(zs) + 6
    X = lambda x: PAD + (x - x0) * SCALE
    Y = lambda y: 110 + (y1 - y) * SCALE
    floor = Y(y0) + 90 + top * SCALE
    Z = lambda z: floor - z * SCALE
    w = h = max(X(x1) + PAD, floor + 50)
    s = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{w:.0f}" height="{h:.0f}" font-family="Helvetica, Arial" fill="#e8eef4">',
         f'<rect width="100%" height="100%" fill="#10161d"/>',
         f'<text x="{PAD}" y="44" font-size="28" font-weight="bold">{LEVELS[c["level"]]} {c["number"]}</text>',
         f'<text x="{PAD}" y="74" font-size="17" fill="#9fb0c0">{len(gates)} gates, {c["long"]} m a lap, gates {min(g[2] for g in gates):.0f} to {max(g[2] for g in gates):.0f} m up.  '
         f'Above: from the sky. Below: from the pilot. Blue is low, orange is high.</text>']
    s.append('<polygon points="%s" fill="#16202a" stroke="#33475a" stroke-dasharray="6 6"/>' % " ".join(f"{X(a):.1f},{Y(b):.1f}" for a, b in c["corner"]))
    s.append(f'<line x1="{X(x0)}" y1="{Z(0)}" x2="{X(x1)}" y2="{Z(0)}" stroke="#4c6b45" stroke-width="3"/>')
    n = len(p)
    for V in (lambda q: (X(q[0]), Y(q[1])), lambda q: (X(q[0]), Z(q[2]))):
        for i in range(n):
            a, b = p[i], p[(i + 1) % n]
            (ax, ay), (bx, by) = V(a), V(b)
            s.append(f'<line x1="{ax:.1f}" y1="{ay:.1f}" x2="{bx:.1f}" y2="{by:.1f}" stroke="{colour(a[2], low, high)}" stroke-width="3" stroke-linecap="round"/>')
        for i in range(12, n, 26):     # which way
            (ax, ay), (bx, by) = V(p[i - 1]), V(p[(i + 1) % n])
            l = math.hypot(bx - ax, by - ay)
            if l < 4:
                continue
            ux, uy = (bx - ax) / l, (by - ay) / l
            mx, my = V(p[i])
            s.append(f'<polygon points="{mx+ux*9:.1f},{my+uy*9:.1f} {mx-ux*5-uy*6:.1f},{my-uy*5+ux*6:.1f} {mx-ux*5+uy*6:.1f},{my-uy*5-ux*6:.1f}" fill="#e8eef4"/>')
    seen = {}
    for k, (x, y, z, facing, pitch, size, of, twin) in enumerate(gates, 1):
        f, t = math.radians(facing), math.radians(pitch)
        side = (math.cos(f), -math.sin(f), 0)
        on = (math.sin(f) * math.cos(t), math.cos(f) * math.cos(t), math.sin(t))
        up = (side[1] * on[2] - side[2] * on[1], side[2] * on[0] - side[0] * on[2], side[0] * on[1] - side[1] * on[0])
        for V in (lambda q: (X(q[0]), Y(q[1])), lambda q: (X(q[0]), Z(q[2]))):
            ring = [V([(x, y, z)[i] + size / 2 * (side[i] * math.cos(a) + up[i] * math.sin(a)) for i in range(3)]) for a in (j * math.pi / 12 for j in range(24))]
            s.append('<polygon points="%s" fill="#b8ff1a22" stroke="#b8ff1a" stroke-width="3"/>' % " ".join(f"{a:.1f},{b:.1f}" for a, b in ring))
        at = (round(x), round(y))
        stack = seen[at] = seen.get(at, -1) + 1
        s.append(f'<text x="{X(x) + 9 + 24 * stack:.1f}" y="{Y(y) - 9:.1f}" font-size="17" font-weight="bold" fill="#b8ff1a">{k}</text>')
        s.append(f'<text x="{X(x) + (9 if not twin or k > twin else -24):.1f}" y="{Z(z) - 7:.1f}" font-size="15" font-weight="bold" fill="#b8ff1a">{k}</text>')
        if k == 1 or gates[k - 2][6] != of:
            s.append(f'<text x="{X(x) + 9:.1f}" y="{Y(y) + 19:.1f}" font-size="14">{names[int(of) - 1]}</text>')
    s.append(f'<circle cx="{X(0)}" cy="{Y(0)}" r="7" fill="#ffffff"/><text x="{X(0) + 12}" y="{Y(0) + 5}" font-size="15">PILOT</text></svg>')
    out.write_text("\n".join(s))


def main():
    to, all_, c = Path(sys.argv[1]), [], None
    for line in sys.stdin:
        w = line.split()
        if w[0] == "course":
            c = {"level": int(w[1]), "number": int(w[2]), "long": w[3], "corner": [], "p": [], "gates": [], "names": []}
            all_.append(c)
        elif w[0] == "name":
            c["names"].append(line[5:].strip())
        else:
            c[{"gate": "gates"}.get(w[0], w[0])].append([float(v) for v in w[1:]])
    for c in all_:
        draw(c, to / f'{LEVELS[c["level"]].lower()}-{c["number"]}-top.svg')


main()
