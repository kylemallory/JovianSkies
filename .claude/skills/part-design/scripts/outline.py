#!/usr/bin/env python3
"""True shapes for sketches: the outline of a finished part, traced from its mesh, and smooth curves through a few points. Needs numpy and Pillow.

As a module (all sizes in metres; `place` turns a point into sketch units):
  trace("fusion/spindle-core", "top")      loops of (x, z) points, holes too; "front" gives (x, y), "side" gives (z, y)
  path(loops, place)                       an SVG path for them; fill it with fill-rule:evenodd
  curve(points, place)                     a closed spline through the points; write a point as (x, z, "corner") to keep it sharp; closed=False for a line
  sample(points)                           points along that curve, for checking what a hull clears and covers
As a command: outline.py <part> [top|front|side] [units per metre]   prints a path centred on the part's origin."""
import collections, functools, math, os, subprocess, sys

ROOT = subprocess.run(["git", "-C", os.path.dirname(os.path.abspath(__file__)), "rev-parse", "--show-toplevel"], capture_output=True, text=True).stdout.strip()
VIEW = {"top": (0, 2), "front": (0, 1), "side": (2, 1)}

def _simplify(p, tol):      # Douglas-Peucker on an open run
    if len(p) < 3: return p
    (ax, ay), (bx, by) = p[0], p[-1]; dx, dy = bx - ax, by - ay; n = math.hypot(dx, dy)
    far = [abs(dy * (x - ax) - dx * (y - ay)) / n if n else math.hypot(x - ax, y - ay) for x, y in p]
    i = max(range(len(p)), key=far.__getitem__)
    return [p[0], p[-1]] if far[i] <= tol else _simplify(p[:i + 1], tol)[:-1] + _simplify(p[i:], tol)

@functools.lru_cache(None)
def trace(part, view="top", cell=0.012, assets=None):
    import numpy as np
    from PIL import Image, ImageDraw
    a, b = VIEW[view]; v, tri = [], []
    for line in open(os.path.join(assets or os.path.join(ROOT, "assets"), "parts", part, "mesh.obj")):
        w = line.split()
        if w and w[0] == "v": v.append((float(w[1 + a]), float(w[1 + b])))
        elif w and w[0] == "f": tri.append([int(i.split("/")[0]) - 1 for i in w[1:]])
    lo = [min(p[k] for p in v) - 3 * cell for k in (0, 1)]; size = [int((max(p[k] for p in v) - lo[k]) / cell) + 4 for k in (0, 1)]
    im = Image.new("1", size); d = ImageDraw.Draw(im)
    for t in tri: d.polygon([((v[i][0] - lo[0]) / cell, (v[i][1] - lo[1]) / cell) for i in t], fill=1, outline=1)
    g = np.array(im); nxt = collections.defaultdict(list)
    for j, i in zip(*np.nonzero(g)):      # the edges between filled and empty cells, all turning the same way
        if not g[j - 1, i]: nxt[(i, j)].append((i + 1, j))
        if not g[j, i + 1]: nxt[(i + 1, j)].append((i + 1, j + 1))
        if not g[j + 1, i]: nxt[(i + 1, j + 1)].append((i, j + 1))
        if not g[j, i - 1]: nxt[(i, j + 1)].append((i, j))
    loops = []
    while nxt:
        start = p = next(iter(nxt)); run = [p]
        while True:
            q = nxt[p].pop()
            if not nxt[p]: del nxt[p]
            run.append(q); p = q
            if p == start: break
        area = abs(sum(x0 * y1 - x1 * y0 for (x0, y0), (x1, y1) in zip(run, run[1:]))) / 2 * cell * cell
        if area < 0.002: continue
        half = len(run) // 2; pts = _simplify(run[:half + 1], 1.1)[:-1] + _simplify(run[half:], 1.1)[:-1]
        loops.append(tuple((lo[0] + x * cell, lo[1] + y * cell) for x, y in pts))
    return tuple(loops)

def path(loops, place):
    return "".join("M" + "L".join("%.1f %.1f" % place(*p) for p in l) + "z" for l in loops)

def _beziers(points, closed, tight=1 / 6):      # Catmull-Rom, as cubic Beziers; the ends of an open curve count as corners
    p = [q[:2] for q in points]; n = len(p); sharp = [len(q) > 2 or (not closed and i in (0, n - 1)) for i, q in enumerate(points)]
    tan = [(0, 0) if sharp[i] else ((p[(i + 1) % n][0] - p[i - 1][0]) * tight, (p[(i + 1) % n][1] - p[i - 1][1]) * tight) for i in range(n)]
    return [(p[i], (p[i][0] + tan[i][0], p[i][1] + tan[i][1]), (p[j][0] - tan[j][0], p[j][1] - tan[j][1]), p[j]) for i in range(n if closed else n - 1) for j in [(i + 1) % n]]

def curve(points, place, closed=True):
    b = _beziers(points, closed); return "M%.1f %.1f" % place(*b[0][0]) + "".join("C%.1f %.1f %.1f %.1f %.1f %.1f" % (*place(*c), *place(*d), *place(*e)) for _, c, d, e in b) + ("z" if closed else "")

def sample(points, closed=True, n=12):      # points along the curve, for checking what it clears and what it covers
    return [tuple(sum(w * q[k] for w, q in zip(((1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3), s)) for k in (0, 1)) for s in _beziers(points, closed) for t in (i / n for i in range(n))]

if __name__ == "__main__":
    if len(sys.argv) < 2: sys.exit(__doc__)
    k = float(sys.argv[3]) if len(sys.argv) > 3 else 40
    print(f'<path d="{path(trace(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else "top"), lambda x, y: (x * k, -y * k))}" fill-rule="evenodd"/>')
