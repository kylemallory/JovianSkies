#!/usr/bin/env python3
"""The conceptual mockup of the new Metis (stage 3): A4 with the shield, so the engines and all outside them are 0.2 m further out. Writes metis-2.forge from the
sketch's curves and, into <folder>, the built parts and two ships: `metis-2` for the hangar and, under fly/, a copy that stands in for `metis` in flight.
usage: make.py <folder>"""
import glob, copy, json, math, os, subprocess, sys
sys.dont_write_bytecode = True
here = os.path.dirname(os.path.abspath(__file__)); root = os.path.abspath(here + "/../../../../.."); sys.path.insert(0, here + "/.."); sys.path.insert(0, root + "/.claude/skills/part-design/scripts")
from outline import sample
E, EZ, TZ = 4.0, -2.25, -.55      # the engines' middle and port; the tanks' middle
AFT = (0, 1.67, -3.91)      # the rear thrusters: on the backs of the sight ring's two avionics bays, each on a tapered mount 0.3 m deep
TOOTH = (4.8, 0, 2.14)      # the front thruster, on the corner of the leading edge
mir = lambda p: p + [(a, -y, *c) for a, y, *c in p[::-1]]
# One blade with one straight leading edge, and three round bodies through it: two tanks and the engine. The engine and hull may run into each other.
LEAD = [(1.6, 1.055, "c"), (4.82, 2.09, "c")]; SWEEP = math.degrees(math.atan2(LEAD[1][1] - LEAD[0][1], LEAD[1][0] - LEAD[0][0]))
PLAN = [(1.9, .6), (1.98, 0), (1.94, -.85), (1.84, -1.6), (1.62, -2.25), (1.32, -2.8, "c"), (1.38, -3.46, "c"), (1.72, -3.3), (2.1, -2.8), (2.6, -2.42), (3.2, -2.28, "c"), (4.95, -2.28, "c"), (5.16, -1.9, "c"), (5.16, 1.72, "c")] + LEAD[::-1]      # from above
SECTION = mir([(1.2, .74, "c"), (3.0, .74, "c"), (4.35, .5, "c"), (5.16, .2, "c")])      # from the front: falling outboard
SIDE = mir([(-3.6, .26, "c"), (-3.0, .29), (-2.3, .44), (-1.5, .66), (-.6, .74), (.33, .74, "c"), (1.83, .21, "c"), (2.3, .045, "c")])      # from the side: the front slope is Kyle's green line, 19.5 degrees
WEDGE = mir([(0, .025, "c"), (-.883, .74, "c"), (-8, .74, "c")])      # square to the leading edge: a bevel at 39 degrees, from the edge up to the slope
CORE = [(z + EZ, r) for z, r in ((-.9, 0), (-.9, 1.02), (-.03, 1.02), (-.03, .71), (1.9, .70), (1.93, .80), (2.36, .80), (2.4, .76), (2.62, .76), (2.65, .78), (2.9, .78), (2.9, 0))]      # the slot the engine lies in; it ends inside the engine's front ring, so the hull closes straight onto the ring and all ahead of it
def pts(p, n=5): return "\n      ".join("; ".join(f"point {a:.3f} {b:.3f}" for a, b in q) for s in [sample(p, n=n)] for q in [s[i:i + 6] for i in range(0, len(s), 6)])
FORGE = f'''# The new Metis, conceptual mockup. Written by make.py from the sketch's curves: change them there.
component arm {{
  param bay=0      # 1: a mouth at the front, for the boom
  body Hull detail=20mm tolerance=3mm crease=20 {{
    extrude depth=2.6 rot=(90, 0, 0) {{
      {pts(PLAN)} }}
    common {{ extrude depth=12 {{
      {pts(SECTION)} }} }}
    common {{ extrude depth=14 rot=(0, -90, 0) {{
      {pts(SIDE)} }} }}
    common {{ extrude depth=16 at=({LEAD[1][0]}, 0, {LEAD[1][1]}) rot=(0, {-90 - SWEEP:.2f}, 0) {{
      {pts(WEDGE)} }} }}
    box size=(0.34, 0.32, 0.56) chamfer=50mm at=(4.8, 0, 1.76)      # the front thruster's seat
    if (bay) {{ box size=(0.62, 0.62, 1.1) chamfer=25mm at=(2.361, 0, 0.855) rot=(0, -10, 0) }}      # the boom's sleeve
    cut {{ sphere r=2.17 }}      # the gimbal rings' sweep, with a little room
    cut {{ revolve at=({E}, 0, 0) {{ {"; ".join(f"point {r:.3f} {z:.3f}" for z, r in CORE)} }} }}
    cut {{ use shield-room at=({E}, 0, 0) }}
    cut {{ capsule r=0.53 length=1.69 at=(2.6, 0.9, {TZ}); capsule r=0.53 length=1.69 at=(2.6, -0.9, {TZ}) }}
    if (bay) {{ cut {{ box size=(0.54, 0.54, 2.4) at=(2.449, 0, 0.348) rot=(0, -10, 0) }} }}
    if (1 - bay) {{ cut {{ box size=(0.54, 0.54, 1.84) at=(2.52, 0, -0.1) rot=(0, -10, 0) }} }}
  }}
}}
part "concept/metis-arm" {{ name "Metis 2 arm, left"; category structure; use arm }}
part "concept/metis-arm-boom" {{ name "Metis 2 arm, with the boom's bay"; category structure; use arm bay=1 }}
component shield-room {{ cylinder r=0.955 length=2.75 at=(0, 0, -0.675); common {{ box size=(3, 3, 6) at=(-1.90, 0, 0) }} }}
part "concept/metis-shield" {{   # a curved plate round the engine's inner side, the hull's backbone too
  name "Metis 2 shield"; category structure
  body Armor detail=20mm tolerance=3mm {{ cylinder r=0.95 length=3.0 at=(0, 0, -0.55); cut {{ cylinder r=0.87 length=8 }}; cut {{ extrude depth=6 rot=(0, -90, 0) {{ point 0.07 0.83; point 0.07 2; point 1.6 2; point 1.6 0.2; point 0.36 0.68 }}; extrude depth=6 rot=(0, -90, 0) {{ point 0.07 -0.83; point 0.36 -0.68; point 1.6 -0.2; point 1.6 -2; point 0.07 -2 }} }}; common {{ box size=(3, 3, 6) at=(-1.90, 0, 0) }} }}
  repeat 2 as=i {{ block HullLight size=(0.15, 0.05, 2.10) at=(-0.40, if(i, 0.74, -0.74), -1.0) rot=(0, 0, if(i, -62, 62)) }}      # its rims, closing the gap to the engine
}}
part "concept/metis-tank" {{   # 1,850 kg of water: 1.0 m across, 2.7 m long
  name "Metis 2 water tank"; category structure
  turn Foil sides=16 open=1 smooth=0 {{ point 0 -1.345; point 0.25 -1.28; point 0.433 -1.095; point 0.5 -0.845; point 0.5 0.845; point 0.433 1.095; point 0.25 1.28; point 0 1.345 }}
  repeat 2 as=i {{ turn Armor sides=16 open=1 at=(0, 0, i * 1.24 - 0.62) {{ point 0.49 -0.06; point 0.525 -0.05; point 0.525 0.05; point 0.49 0.06 }} }}
  turn Dark sides=10 open=1 at=(0, 0, -1.43) {{ point 0 0; point 0.11 0; point 0.13 0.02; point 0.13 0.12 }}      # the water outlet, and its pipe down into the hull
  loft Copper sides=8 steps=3 up=(1, 0, 0) {{ key at=(0, 0, -1.40) size=0.055; key at=(0, -0.03, -1.52) size=0.055; key at=(0, -0.15, -1.58) size=0.055; key at=(0, -0.55, -1.58) size=0.055 }}
}}
part "concept/metis-rcs-mount" {{   # holds a rear thruster off the back of an avionics bay
  name "Metis 2 rear thruster mount"; category structure
  loft Armor sides=4 power=20 flat=1 steps=1 up=(0, 1, 0) {{ key at=(0, 0, 0.02) size=(0.34, 0.195); key at=(0, 0, -0.04) size=(0.34, 0.195); key at=(0, 0, -0.28) size=(0.165, 0.15) }}
  block Dark size=(0.27, 0.25, 0.03) at=(0, 0, -0.29)      # the thruster's seat
}}
part "concept/metis-fittings" {{   # what joins the pieces, for the left arm
  name "Metis 2 fittings"; category structure
  turn Frame sides=12 at=(1.87, 0, 0) dir=(1, 0, 0) {{ point 0.11 0; point 0.11 0.27; point 0.2 0.29; point 0.2 0.36; point 0 0.36; point 0 0 }}      # the pod's pivot, on a square frame round the bay
  repeat 2 as=i {{ block Frame size=(0.62, 0.08, 0.5) at=(2.5, i * 0.7 - 0.35, 0) }}
  loft Armor sides=4 power=20 flat=1 steps=1 up=(0, 1, 0) {{ key at=(5.12, 0, -2.1) size=(0.1, 0.13); key at=(5.2, 0, -1.2) size=(0.07, 0.15); key at=(5.2, 0, 1.45) size=(0.07, 0.15); key at=(5.16, 0, 1.78) size=(0.07, 0.1) }}      # the edge rail
  block Dark size=(0.16, 0.12, 2.2) at=(5.22, -0.2, -0.9)      # the gun's recoil slide
  repeat 2 as=i {{ block Copper size=(0.5, 0.07, 0.07) at=(5.0, 0.12, -1.5 + i * 0.2) }}
  turn Frame sides=16 open=1 at=({E}, 0, {EZ} - 0.16) {{ point 0.86 0; point 1.06 0; point 1.06 0.12; point 0.86 0.12; point 0.86 0 }}      # the thrust ring
}}
part "concept/metis-life-support" {{
  name "Metis 2 life support"; category structure
  block HullLight size=(0.5, 0.5, 1.8) at=(0, 0, -0.95) chamfer=20mm
  block Dark size=(0.4, 0.4, 0.05) at=(0, 0, -0.04)
  repeat 5 as=i {{ block Frame size=(0.34, 0.025, 0.05) at=(0, i * 0.07 - 0.14, -0.02) }}
  block Accent size=(0.4, 0.03, 0.02) at=(0, 0.215, -0.03)
}}
'''.replace('  repeat 2 as=i { group mirror=if(i, y, "") { } }\n', "")
open(here + "/metis-2.forge", "w").write(FORGE)

def ship(src):
    s = copy.deepcopy(src); keep = {n["id"]: n for n in s["nodes"]}; out = []
    gone = ("arm_", "nacelle_", "nozzle_", "rcs_fore", "tank_", "coilgun_", "radiator_", "rcs_aft", "yoke_post", "fuel_probe")
    for n in s["nodes"]:
        if not n["id"].startswith(gone): out.append(n)
    new = []
    for k in "LR":
        a = f"arm_{k}"; new.append({"id": a, "parent": "body", "part": "concept/metis-arm" + ("-boom" if k == "R" else ""), **({"mirror": "x"} if k == "R" else {})})
        def add(i, part, pos, rot=None, parent=a): new.append({"id": f"{i}_{k}", "parent": parent, "part": part, "pos": pos, **({"rot": rot} if rot else {})})
        add("fittings", "concept/metis-fittings", [0, 0, 0]); add("shield", "concept/metis-shield", [E, 0, 0]); add("nacelle", "fusion/spindle-core", [E, 0, EZ]); add("nozzle", "fusion/nozzle-small", [E, 0, EZ])
        add("tank_dorsal", "concept/metis-tank", [2.6, .9, TZ]); add("tank_ventral", "concept/metis-tank", [2.6, -.9, TZ], [0, 0, 180]); add("coilgun", "weapons/coil-lance", [5.26, -.42, -.15]); add("rcs_fore", "rcs/reaction-pod", list(TOOTH))
        add("radiator", "cooling/droplet-emitter", [5.3, 0, -.05])
        for i in ("struts", "collector"): n = copy.deepcopy(keep[f"radiator_{i}_{k}"]); new.append(n)
    for i, k in (("top", 1), ("bottom", -1)):
        new.append({"id": "rcs_mount_" + i, "parent": "body", "part": "concept/metis-rcs-mount", "pos": [0, k * AFT[1], -3.46]})
        new.append({"id": "rcs_aft_" + i, "parent": "body", "part": "rcs/reaction-pod", "pos": [0, k * AFT[1], AFT[2]], "rot": [0, 90, 0]})      # mounting plate forward, against the mount
    new.append({"id": "life_support", "parent": "body", "part": "concept/metis-life-support", "pos": [2.367, 0, .8], "rot": [0, -10, 0]})
    J = lambda i, p, part, sock="", pos=None: new.append({"id": i, "parent": p, "part": part, **({"socket": sock} if sock else {}), **({"pos": pos} if pos else {})})
    new.append({"id": "boom_cage", "parent": "body", "part": "carriage/small-cage", "pos": [-2.265, 0, 1.397], "rot": [0, 10, 0]})
    J("boom_sled", "boom_cage", "carriage/small-sled", "sled"); J("boom_mount", "boom_sled", "boom/fighter-mount", "mount"); J("boom_base_fork", "boom_mount", "boom/fighter-fork", "pivot"); J("boom_tube_1", "boom_base_fork", "boom/fighter-tube-1")
    for i in range(2, 6): J(f"boom_tube_{i}", f"boom_tube_{i - 1}", f"boom/fighter-tube-{i}")
    J("boom_tip_fork", "boom_tube_5", "boom/tip-fork", "tip"); J("boom_tip_tongue", "boom_tip_fork", "boom/tip-tongue"); J("boom_coupling", "boom_tip_tongue", "boom/fighter-coupling", "coupling")
    at = next(i for i, n in enumerate(out) if n["id"] == "body") + 1; s["nodes"] = out[:at] + new + out[at:]; return s
if __name__ == "__main__":
    out = os.path.abspath(sys.argv[1]); src = json.load(open(root + "/assets/ships/metis.ship.json"))
    for f, i, name in (("", "metis-2", "SJ-2 Metis, mockup"), ("/fly", "metis", "SJ-2 Metis")):
        os.makedirs(out + f + "/ships", exist_ok=True); s = ship(src); s["id"] = i; s["name"] = name; s.pop("shots", None); s["skins"] = []; json.dump(s, open(f"{out}{f}/ships/{i}.ship.json", "w"), indent=1)
    subprocess.run([root + "/build/sj_partforge", "build", here + "/metis-2.forge", "--out", out, "--palette", root + "/assets/palette.json", "--force", "--triangles", "0"], check=True, stdin=subprocess.DEVNULL)
    s = ship(src); s["id"] = "metis-2-open"; s["name"] = "SJ-2 Metis, mockup opened"; s["skins"] = []; s.pop("shots", None)      # the left arm's pieces drawn apart
    APART = {"shield_L": (1.5, 0, 0), "nacelle_L": (3.4, 0, 0), "nozzle_L": (3.4, 0, -1.2), "tank_dorsal_L": (0, 1.3, 0), "tank_ventral_L": (0, -1.3, 0), "coilgun_L": (4.6, 0, 0), "radiator_L": (4.0, 0, 0), "rcs_fore_L": (0, 0, .8), "life_support": (.35, 0, 2.3), "fittings_L": (0, 0, 0)}
    for n in s["nodes"]:
        if n["id"] in APART: n["pos"] = [p + q for p, q in zip(n["pos"], APART[n["id"]])]
    s["nodes"] = [n for n in s["nodes"] if not n["id"].startswith(("radiator_struts", "radiator_collector"))]
    json.dump(s, open(out + "/ships/metis-2-open.ship.json", "w"), indent=1)
    for i, drop in (("side", ("radiator_struts", "radiator_collector")), ("inner", ("radiator_struts", "radiator_collector", "life_support", "arm_L"))):      # for the side views: without the radiators' frames, and without the near arm
        s = ship(src); s["id"] = "metis-2-" + i; s["skins"] = []; s.pop("shots", None); gone = set()
        for n in s["nodes"]:
            if n["id"].startswith(drop) or n.get("parent") in gone: gone.add(n["id"])
        s["nodes"] = [n for n in s["nodes"] if n["id"] not in gone]; json.dump(s, open(f"{out}/ships/metis-2-{i}.ship.json", "w"), indent=1)
    s = json.load(open(out + "/fly/ships/metis.ship.json"))      # aft/: the same with the hull turned round, to photograph the view behind
    for n in s["nodes"]:
        if n.get("parent") == "body" and n["id"] != "gimbal_outer": n["parent"] = "turned"
    s["nodes"].insert(1 + next(i for i, n in enumerate(s["nodes"]) if n["id"] == "body"), {"id": "turned", "parent": "body", "rot": [0, 180, 0]})
    os.makedirs(out + "/aft/ships", exist_ok=True); json.dump(s, open(out + "/aft/ships/metis.ship.json", "w"), indent=1)
    for f in ("/fly/", "/aft/"): subprocess.run(["cp", "-r", out + "/parts", out + f], check=True)
    for f in ("/fly/", "/aft/"):      # stand-in figures, so the game flies the mockup's own file: without them it falls back to the built-in Metis, whose eye is somewhere else
        subprocess.run(["cp", "-r", root + "/assets/parts/fusion/nozzle-small", out + f + "parts/"], check=True); os.makedirs(out + f + "parts/fusion", exist_ok=True)
        subprocess.run(["rm", "-rf", out + f + "parts/fusion/nozzle-small"], check=True); os.rename(out + f + "parts/nozzle-small", out + f + "parts/fusion/nozzle-small")
        for p in glob.glob(out + f + "parts/concept/*/part.json") + [out + f + "parts/fusion/nozzle-small/part.json"]:
            d = json.load(open(p)); q = d.setdefault("specs", {})
            if "nozzle-small" in p: q.update(jet_power_W=1.95e10)
            elif not q.get("mass_kg"): q["mass_kg"] = 500
            json.dump(d, open(p, "w"), indent=1)
