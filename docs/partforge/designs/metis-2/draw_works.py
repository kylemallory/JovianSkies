#!/usr/bin/env python3
"""Stage 2 of the new Metis: 2A, what the hull connects, and 2B, what one arm is made of (cut open from above, drawn from A4's own outline and the finished
parts). Prints the loads it quotes. Then run breakdown_sheet.py on 2a-world and 2b-breakdown."""
import math, os, sys
sys.dont_write_bytecode = True
import draw as d, draw4
from draw import *

def half(w):      # half the ship at full thrust, cut through the arm's root at x 1.5; w: how full the tanks are
    side = [(240 + 3700 * w, 2.6), (950, 2.9), (1900, 4.0), (650, 4.0), (45, 4.93), (750, 5.26), (440, 5.3), (400, 3.3)]; pod, ring = 1665, 495
    T = 773e3; a = T / (sum(m for m, _ in side) + pod + ring)
    return T, pod * a, T * 2.5 - sum(m * a * (x - 1.5) for m, x in side) - pod * a * .45
for n, w in (("full", 1), ("dry", 0)): T, P, M = half(w); print(f"{n}: thrust {T / 1e3:.0f} kN a side, pod mount {P / 1e3:.0f} kN, root bending {M / 1e3:.0f} kN m")
print("gun: one shot is", 2 * 8000 / 1e3, "kN s; spread over a quarter of a second,", 2 * 8000 / .25 / 1e3, "kN")

def page(folder, name, title, text, area, parts, finds, body, columns=None):
    os.makedirs(f"{here}/{folder}", exist_ok=True); e = html.escape
    head = [("title", title), ("text", text), ("area", area)] + ([("columns", columns)] if columns else []) + [("part", p) for p in parts] + [("finding", f) for f in finds]
    open(f"{here}/{folder}/{name}.svg", "w").write("".join(f"<!-- {k}: {e(v)} -->\n" for k, v in head) + body + "\n")

# ---- 2A
def box(cls, x, y, w, h, t, note=""): return f'<rect class="{cls}" x="{x}" y="{y}" width="{w}" height="{h}" rx="8"/><text class="big" x="{x + w / 2}" y="{y + h / 2 + (0 if note else 5)}" text-anchor="middle">{t}</text>' + (f'<text class="note" x="{x + w / 2}" y="{y + h / 2 + 17}" text-anchor="middle">{note}</text>' if note else "")
def line(cls, p): return f'<path class="{cls}" d="{p}"/>'
w = box("solid", 250, 190, 200, 130, "Hull", "two arms") + box("coil", 20, 205, 130, 100, "Engines", "one each side") + box("pipe-water", 270, 25, 160, 60, "Water tanks", "four, 7.4 t")
w += box("people", 550, 205, 120, 90, "Pod", "pilot, own frame") + box("pipe-heat", 20, 25, 130, 60, "Radiators", "one each side") + box("solid", 550, 25, 120, 60, "Sight ring", "behind the pod")
w += box("solid", 20, 425, 130, 60, "Guns", "one each side") + box("box", 205, 425, 130, 60, "Boom", "right arm") + box("people", 380, 425, 130, 60, "Life support", "left arm") + box("brain", 550, 425, 120, 60, "Thrusters", "four groups")
w += line("force", "M150 232H250") + line("water", "M330 85V130H120V205") + line("force", "M390 85V190") + line("heat", "M60 205V85") + line("force", "M450 230H550") + line("data", "M450 262H550") + line("force", "M450 205L550 70") + line("force", "M85 425L250 305") + line("water", "M270 425V320") + line("power", "M430 320V425") + line("force", "M450 310L560 425") + '<path class="hidden" d="M150 285C300 385 440 385 550 285"/>'
page("2a-world", "A-hull", "2A. What the hull holds together", "Everything that joins the hull or passes through it. Not to scale: positions are only for reading.", "690 505", [
 "200 232 200 205 | Thrust | Each engine pushes with 770 kN, about 79 tonnes of force, 4 m out from the middle. | A heavy ring behind each engine, and a curved plate from it to everything else.",
 "390 140 415 140 | Tank weight | 3.9 t a side when full, 7 times heavier at full thrust. It drains to almost nothing. | Two saddles a tank, on the cradle.",
 "200 130 200 108 | Water | 16 kg a second to each nozzle, from both its tanks evenly. | A 50 mm pipe a side, and one across so all four drain together.",
 "60 150 88 150 | Heat | About 7 MW from each core, by hot liquid metal, out and back. | Two 60 mm pipes to the radiator's rail, short: core and rail are 0.4 m apart.",
 "500 230 500 205 | Pod | It hangs from two mounts: 115 kN on each when full, 170 kN when the tanks are dry and the ship is quickest. | A strong frame at the pivot, either side of the pod.",
 "500 262 500 290 | Air, power, data | Between the pod and the hull, while the pod turns freely. | Rotating joints in the pivots. Air on the left, where life support is.",
 "500 138 525 155 | Sight ring | The only thing that joins the two arms. At full thrust they try to fold together round the pod. | The arm's root resists 680 kN m of bending, so it needs width.",
 "160 370 135 390 | Gun recoil | One shot kicks as hard as an engine does in a fiftieth of a second, but all at once. | A slide that spreads it over a quarter of a second: then 64 kN.",
 "270 380 245 380 | Boom | Takes on water, and up to 16 kN while locked to another ship. | The port's frame, fixed to the cradle.",
 "350 360 350 392 | Radiation | X-rays and some neutrons from each core, 3 m from the pilot. Full tanks stop much of it; empty ones don't, and there's a gap between them. | The cradle between core and pod is thick enough to be the shield.",
], ["The two arms are joined only behind the pod. That sets how slim the roots can be: 0.45 m across is about the least, and A4's are close to it. Their height can shrink instead.",
    "A curved plate round each engine's inner side does most of the work, and is the radiation shield too. Allowed for: 400 kg a side, 10 cm thick. That is a guess at the weight, not a dose worked out.",
    "Each gun needs a recoil slide, so it sits on a rail along the arm's edge instead of being bolted on."], w, "Connection | What passes | So the hull needs")

# ---- 2B: the right arm, forward to the right
got = {}; draw4.ship2 = lambda core, c, p, port, tz, top, up, seams, rad, gun, tooth, lid: got.update(top=top, rad=rad, gun=gun, tooth=tooth) or ""; draw4.spindles()
sys.path.insert(0, here + "/3-concept-models"); import make; got.update(top=make.PLAN, rad=(5.3, -.05), gun=(5.26, -.42, -.15), tooth=(4.93, 2.38))      # as the mockup has it: the engines 0.2 m further out, for the shield
k = 94; P = lambda x, z: (30 + (z + 3.75) * k, 40 + (x - .9) * k)
def at(x, z): return "%.0f %.0f" % P(x, z)
def bar(a, b, wd, style): (x0, z0), (x1, z1) = a, b; n = math.hypot(x1 - x0, z1 - z0); u, v = (z1 - z0) / n * wd / 2, -(x1 - x0) / n * wd / 2; return put(path([[(x0 + u, z0 + v), (x1 + u, z1 + v), (x1 - u, z1 - v), (x0 - u, z0 - v)]], P), style)
FRAME = f"fill:#8fa3b8;stroke:#3c4a5a;stroke-width:1.5;{L}"; HOT = "fill:none;stroke:#d1462f;stroke-width:4"; WET = "fill:none;stroke:#2a7fd4;stroke-width:4"; WIRE = "fill:none;stroke:#4a58b5;stroke-width:2.5;stroke-dasharray:3 3"
b = put(curve(got["top"], P), "fill:#eef1f5;stroke:#3c4a5a;stroke-width:5;stroke-linejoin:round")
b += part(P, "fusion/nozzle-small", "top", 4.0, -2.0, ENGINE) + part(P, "fusion/spindle-core", "top", 4.0, -2.0, ENGINE) + put(path([capsule(2.6, -.12, .5, 2.69)], P), SHOW_W if "SHOW_W" in globals() else f"fill:#cfe4fa;stroke:#1f6fc0;stroke-width:1.5;{L}")
b += put(path([[(3.0, -1.9), (3.1, -1.9), (3.1, 1.25), (3.0, 1.25)]], P), FRAME) + bar((3.05, -1.85), (1.62, -3.1), .3, FRAME) + bar((3.05, -2.04), (4.98, -2.04), .16, FRAME) + bar((3.05, 1.25), (4.98, 2.05), .1, FRAME)
b += put(path([[(4.98, -2.0), (5.1, -2.0), (5.1, 2.05), (4.98, 2.05)]], P), FRAME) + "".join(put(path([[(2.08, z - .06), (3.0, z - .06), (3.0, z + .06), (2.08, z + .06)]], P), FRAME) for z in (-.8, .62))
cg = [(-x, z) for x, z in tilted(2.3, 1.2, 10)]; b += put(path([cg], P), "fill:#fff;fill-opacity:.7;stroke:#d1462f;stroke-width:2;stroke-dasharray:5 3") + put(path([[(2.06, -.36), (2.2, -.36), (2.2, .36), (2.06, .36)]], P), FRAME) + bar((1.55, 0), (2.06, 0), .16, RING)
b += put(path([[(3.04, -1.9), (3.1, -1.9), (3.1, 1.25), (3.04, 1.25)]], P), "fill:#2e3238;stroke:none")
g = got["gun"]; b += part(P, "weapons/coil-lance", "top", g[0], g[2], GUN) + part(P, "cooling/droplet-emitter", "top", got["rad"][0], got["rad"][1], RAD) + part(P, "rcs/reaction-pod", "top", *got["tooth"], RCS)
b += part(P, "cockpit/gimbal/sight-ring", "top", 0, -3.15, RING) if False else put(path([[(.9, -3.46), (1.75, -3.46), (1.86, -2.75), (.9, -2.95)]], P), RING)
b += put("M%.0f %.0fL%.0f %.0fL%.0f %.0f" % (*P(2.98, -1.3), *P(2.98, -1.9), *P(3.4, -2.3)), WET) + "".join(put("M%.0f %.0fL%.0f %.0f" % (*P(4.8, z), *P(5.25, z)), HOT) for z in (-1.5, -1.3)) + put("M%.0f %.0fL%.0f %.0fL%.0f %.0fL%.0f %.0f" % (*P(2.13, -.36), *P(2.13, -1.5), *P(3.02, -1.75), *P(3.6, -1.75)), WIRE)
b += '<text class="note" x="660" y="20" text-anchor="end">forward</text><path d="M590 15h18m-6 -5l7 5l-7 5" class="lead"/><text class="note" x="%.0f" y="16" text-anchor="middle">the pod is this way</text>' % P(1, 0)[0]
page("2b-breakdown", "A-arm", "2B. Inside an arm", "The right arm of A4 cut open, from above. To scale: 6 m from the nozzle's plate to the front thruster.", "690 500", [
 f"{at(2.4, -2.5)} 130 60 | Root | Clasps the sight ring. Stops the arms folding together. | The thickest metal in the hull; 0.45 m across and shallow, so you can see over it.",
 f"{at(3.05, -.35)} 330 480 | Shield cradle | The backbone, and the shield: a thick curved plate round the engine's inner side. | The hull's crest runs along it; you see its edge beside the engine.",
 f"{at(3.6, -2.04)} 40 330 | Thrust ring | Takes the push from the nozzle's four feet. | A heavy frame round the engine's back end, and the hull's rear edge.",
 f"{at(2.55, -1.1)} 262 62 | Tank saddles | Two for each tank, one above and one below. | Straps you can see. The tanks lift off up and down.",
 f"{at(2.5, .2)} 400 62 | Bay | Holds the boom's cage here, life support in the left arm. | A square tunnel, open at the front, the same in both arms.",
 f"{at(2.13, .3)} 460 105 | Pivot frame | Hangs the pod, round the bay instead of through it. | A square ring with the bearing on its inner face. Replaces today's foot.",
 f"{at(4.4, 1.95)} 650 330 | Nose | Closes the front over the core, shields it from fire. | One smooth cover. It hinges up to change the fuel flask.",
 f"{at(5.04, .5)} 600 480 | Edge rail | Ties the outer ends together. Carries the gun's slide and the radiator. | A slim straight edge, with the gun under it and the radiator's rail on it.",
 f"{at(5.0, -1.4)} 215 480 | Coolant pipes | Out to the radiator and back. | Two short stubs under a small hatch by the rail.",
], ["The pod's mount goes round the bay as a square frame. That settles its clash with the boom's cage, and makes both arms the same part, mirrored.",
    "Every line on the hull's skin now has a reason: the crest is the cradle, the rear edge is the thrust ring, the outer edge is the rail.",
    "The bare strip of engine sits between cradle and rail, where nothing structural has to cross it. So it can stay open."], b)
