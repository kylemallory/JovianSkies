#!/usr/bin/env python3
"""Print the carriage's diagrams (stages 1 and 2) next to this file. Then run concept_sheet.py and breakdown_sheet.py on the folders."""
import math, os
here = os.path.dirname(os.path.abspath(__file__))

def boom(px, py, deg, m, cls="fill:#fff;stroke:#22262b;stroke-width:2"):   # the boom from its shoulder at (px, py), m units to the metre; 1.6 m to the coupling's face
    r = lambda x, y: f"{px + x * math.cos(a) - y * math.sin(a):.1f} {py + x * math.sin(a) + y * math.cos(a):.1f}"
    a = -math.radians(deg); L, t, c = 1.6 * m, 0.065 * m, 0.165 * m
    tube = f'M{r(0, -t)}L{r(L - 0.1 * m, -t)}L{r(L - 0.1 * m, t)}L{r(0, t)}z'
    head = f'M{r(L - 0.12 * m, -c)}L{r(L, -c)}L{r(L, c)}L{r(L - 0.12 * m, c)}z'
    return f'<path d="{tube}{head}" style="{cls}"/><circle cx="{px}" cy="{py}" r="{0.08 * m:.1f}" style="fill:#22262b"/>'

# ---- Stage 1: each arrangement stowed (above) and out (below). The way out is to the right.
M, X = 92, 262      # units to the metre; the hull's face
hull = f'<path class="hull" d="M{X} 40h9v26h-9zM{X} 118h9v44h-9zM{X} 214h9v42h-9z"/>'
notes = '<text class="note" x="300" y="60">stowed</text><text class="note" x="345" y="225">out</text>'
A1, A2 = 92, 188
def rect(cls, x, y, w, h):
    if cls == "lock": return f'<rect style="fill:#22262b" x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}"/>'
    if cls == "sled": return f'<rect style="fill:#8fd3a8;stroke:#2f9a55;stroke-width:2" x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}"/>'
    return f'<rect class="{cls}" x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}"/>'
def cage(y): return "".join(rect("solid", X - 2.0 * M, y + s * 21 - 2.5, 2.0 * M, 5) for s in (-1, 1)) + rect("solid", X - 2.0 * M, y - 21, 4, 42)
def fan(px, py, a, b, r=62): return f'<path class="hidden" d="M{px + r * math.cos(math.radians(a)):.1f} {py - r * math.sin(math.radians(a)):.1f}A{r} {r} 0 0 1 {px + r * math.cos(math.radians(b)):.1f} {py - r * math.sin(math.radians(b)):.1f}"/>'
sketches = {
 "A-sled-in-a-cage": ("Fixed cage, sled inside", "The boom stands on a sled and stows dead straight in the cage.", "reaches everywhere in front of the hull", "about 2 m of depth behind the port", "any",
   cage(A1) + rect("sled", X - 1.98 * M, A1 - 18, 11, 36) + boom(X - 1.66 * M, A1, 0, M) + cage(A2) + rect("sled", X - 11, A2 - 18, 11, 36) + boom(X + 0.2 * M, A2, 32, M * 0.9) + fan(X + 0.2 * M, A2, 88, -88)),
 "B-cage-slides": ("The cage itself slides out", "The boom lies in a cage with one side open, and both go out.", "the boom is protected until it unfolds", "the cage sticks out 1.8 m and blocks half the reach", "",
   rect("solid", X - 1.8 * M, A1 + 17, 1.8 * M, 5) + rect("solid", X - 1.8 * M, A1 - 20, 5, 40) + boom(X - 1.62 * M, A1, 0, M)
   + rect("solid", X - 4, A2 + 17, 1.8 * M, 5) + rect("solid", X - 4, A2 - 20, 5, 40) + boom(X + 0.2 * M, A2, 42, M * 0.9) + fan(X + 0.2 * M, A2, 88, 2)),
 "C-side-mount": ("Sled on two rails, boom on its side", "No cage. The boom is bolted to the sled sideways and folds flat.", "fewest pieces", "reach leans to one side; the boom rides unprotected", "",
   rect("solid", X - 1.95 * M, A1 + 18, 1.95 * M, 5) + rect("sled", X - 1.8 * M, A1 + 10, 26, 8) + boom(X - 1.63 * M, A1 - 3, 0, M)
   + rect("solid", X - 1.95 * M, A2 + 18, 1.95 * M, 5) + rect("sled", X - 8, A2 + 10, 32, 8) + boom(X + 0.2 * M, A2 - 3, 48, M * 0.9) + fan(X + 0.2 * M, A2 - 3, 100, -14)),
 "D-ram": ("Pushed by a telescoping ram", "No cage. A ram behind the boom pushes it out.", "nothing beside the boom: a slim hole through the ship", "0.6 m deeper, and one thin ram takes the whole load", "",
   rect("solid", 8, A1 - 8, 0.62 * M, 16) + rect("sled", X - 1.88 * M, A1 - 18, 9, 36) + boom(X - 1.62 * M, A1, 0, M)
   + rect("solid", 8, A2 - 8, 0.62 * M, 16) + rect("solid", 8 + 0.62 * M, A2 - 5.5, 0.9 * M, 11) + rect("solid", 8 + 1.52 * M, A2 - 3.5, X - 11 - 8 - 1.52 * M, 7) + rect("sled", X - 11, A2 - 18, 11, 36) + boom(X + 0.2 * M, A2, 32, M * 0.9) + fan(X + 0.2 * M, A2, 88, -88)),
}
os.makedirs(f"{here}/1-arrangements", exist_ok=True); os.makedirs(f"{here}/2b-breakdown", exist_ok=True)
for name, (title, text, plus, minus, _, shape) in sketches.items():
    open(f"{here}/1-arrangements/{name}.svg", "w").write(f"<!-- title: {title} -->\n<!-- text: {text} -->\n<!-- plus: {plus} -->\n<!-- minus: {minus} -->\n{hull}\n{shape}\n{notes}\n")

# ---- Stage 2: A, cut through the side, stowed above and out below
M, X = 200, 455; T, B = 150, 335; w = 0.2 * M
def side(y, sled):    # the sled's front face is at x = sled
    s = ""
    for k in (-1, 1): s += rect("solid", X - 2.0 * M, y + k * (w + 5) - 5, 2.0 * M, 10)
    s += rect("solid", X - 2.0 * M, y - w - 10, 8, 2 * w + 20) + f'<path class="electric" d="M{X - 2.0 * M + 8} {y + w - 9}H{X - 8}v5H{X - 2.0 * M + 8}z"/>'
    for k in (-1, 1): s += rect("wall", X, y + k * (w + 28) - 18, 10, 36) + rect("solid", X - 14, y + k * (w + 12) - 12, 24, 24)
    s += rect("sled", sled - 24, y - w + 2, 24, 2 * w - 12) + rect("solid", sled, y - 24, 6, 48)
    return s
out = side(T, X - 1.86 * M) + boom(X - 1.66 * M, T, 0, M) + side(B, X) + boom(X + 0.2 * M, B, 50, M * 0.62)
for k, c in ((-1, "pipe-water"), (1, "pipe-water")): out += f'<path class="{c}" d="M{X - 95} {B + k * (w + 26) - 5}h72v{-k * 24}h14v{k * 34}h-86z"/>'
out += rect("lock", X - 14, B - w - 4, 12, 10) + rect("lock", X - 14, B + w - 6, 12, 10) + rect("lock", X - 2.0 * M + 9, T - w - 4, 12, 10)
out += f'<path class="data" d="M{X - 2.0 * M + 12} {B - 14}H{X - 26}"/>'
out += f'<text class="note" x="250" y="30" text-anchor="middle">stowed</text><text class="note" x="250" y="{B + 5}" text-anchor="middle">out: the empty cage</text><text class="note" x="{X + 18}" y="{T - 62}">hull skin</text>'
parts = [
 (X - 1.86 * M - 12, T + 12, 71, 250, "Sled", "The one moving piece. Carries the boom's mount.", "A flat square block that fits the cage."),
 (210, T - w - 5, 150, 60, "Cage", "Four rails guide the sled and shelter the boom.", "Long, thin and square. 0.40 m clear inside, 2.0 m deep."),
 (X - 1.86 * M + 3, T - 20, 105, 60, "Boom mount", "The boom's own plate, facing out of the port.", "A socket on the sled's face. The boom stows straight."),
 (X - 60, T, 400, 60, "Coupling", "The boom's end sits just inside the port, like a cap.", "No door needed. A 3 to 5 cm gap shows round it."),
 (X - 2, B - w - 14, 520, 225, "Port frame and locks", "Fully out, the sled locks into it. The boom's pull goes into the skin, not down the rails.", "The heaviest piece: a thick square frame at the port."),
 (X - 60, B + w + 28, 395, 440, "Service plugs", "Water, oxygen, ammunition and power join only when the sled locks home.", "Pipes end at the port. No long hose to fold away."),
 (190, B + w - 6, 190, 440, "Drive", "A motor turns a long screw. It only moves the sled; the locks hold it.", "One screw along the cage. Too small to draw."),
 (150, B - 14, 150, 262, "Control cable", "A thin flat cable, for the drive and the locks.", "Nothing to see outside."),
 (X - 2.0 * M + 15, T - w, 55, 60, "Rear lock", "Holds the sled still when stowed, in hard turns.", "A square frame at the back, like the front one."),
]
esc = lambda s: s.replace("'", "&#39;")
head = "<!-- title: 2. How the carriage works -->\n<!-- text: Arrangement A, cut through the side, to scale (but the boom is drawn short when out). Sled travel 1.86 m. -->\n<!-- area: 670 480 -->\n"
head += "".join(f"<!-- part: {a:.0f} {b:.0f} {c:.0f} {d:.0f} | {n} | {esc(t)} | {esc(h)} -->\n" for a, b, c, d, n, t, h in parts)
for f in ("The lines needn't follow the sled. The boom only works when fully out, so they can plug in there. A 25 kg/s water hose that followed would need a loop about 0.5 m wide.",
          "The port frame must be strong: a full pull on a 5 m boom twists its shoulder with about 80 kN m. On the thin rails alone that would be four times the force it is on the frame.",
          "The mount faces out, not sideways, so the boom can reach the same distance every way."):
    head += f"<!-- finding: {esc(f)} -->\n"
open(f"{here}/2b-breakdown/A-carriage.svg", "w").write(head + out + "\n")
