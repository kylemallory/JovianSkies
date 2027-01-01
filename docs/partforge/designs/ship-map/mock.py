#!/usr/bin/env python3
"""The SHIP screen with the map on it, in the screens' own colours and at their own size (400 x 318), in three states: sheet.svg and sheet.png."""
import json, math, os, subprocess
here = os.path.dirname(os.path.abspath(__file__)); M = json.load(open(here + "/metis.map.json")); P = {p["id"]: p for p in M["parts"]}
CY, AM, RD, WH, LBL, SUB, EDGE, EDGEHI, CELL = "#5fd8ff", "#ffb020", "#ff3b2f", "#dff6ff", "#b9dcea", "#7fb3c6", "#2b5a6e", "#4f8ea6", "#12262f"
W, H, K, CX, CZ = 400, 318, 23.4, 166, 146      # K: px per metre
X = lambda x: CX - x * K
Y = lambda z: CZ - z * K
def d(loops): return "".join("M" + "L".join(f"{X(a):.1f} {Y(b):.1f}" for a, b in l) + "z" for l in loops)
def text(x, y, s, px=9, c=SUB, a="middle", b=False, extra=""): return f'<text x="{x:.1f}" y="{y:.1f}" font-size="{px}" fill="{c}" text-anchor="{a}"{" font-weight=\"bold\"" if b else ""} {extra}>{s}</text>'
def mid(id): v = [q for l in P[id]["loops"][:1] for q in l]; xs, zs = [q[0] for q in v], [q[1] for q in v]; return X((min(xs) + max(xs)) / 2), Y((min(zs) + max(zs)) / 2)
NAMES = {"core": "CORE", "nozzle": "NOZZLE", "shield": "SHIELD", "arm": "ARM", "tank_dorsal": "TANK UP", "tank_ventral": "TANK LO", "coilgun": "COILGUN", "repeater": "PLASMA", "radiator": "RADIATOR", "rcs_fore": "RCS FORE"}
def name(id): return {"L": "L ", "R": "R "}.get(id[-1:] if id[-2:-1] == "_" else "", "") + NAMES.get(id[:-2], id.replace("rcs_aft_top", "RCS AFT UP").replace("rcs_aft_bottom", "RCS AFT LO").replace("_", " ").upper())
def screen(S):
    hp = S["hp"]; lv = lambda i: (lambda h: 3 if h <= 0 else 2 if h <= .3 else 1 if h <= .6 else 0)(hp.get(i, 1)); worst = max([lv(i) for i in P] + [2 if S["hull"] <= .3 else 1 if S["hull"] <= .5 else 0]); wl = min(worst, 2); tone = (CY, AM, RD)[wl]
    o = [f'<rect width="{W}" height="{H}" fill="#060d12"/><path d="' + "".join(f"M{x} 0V{H}" for x in range(16, W, 16)) + "".join(f"M0 {y}H{W}" for y in range(16, H, 16)) + '" stroke="#50aad2" stroke-opacity=".07"/>',
         f'<path d="M14 3H386L397 14V304L386 315H14L3 304V14Z" fill="none" stroke="{(EDGE, "#78602c", "#96342e")[wl]}" stroke-width="1.5"/>',
         f'<path d="M3 30V14L14 3H40M360 3H386L397 14V30M397 288V304L386 315H360M40 315H14L3 304V288" fill="none" stroke="{tone}" stroke-width="2.2" filter="url(#g)"/>',
         text(14, 28, "SHIP", 22, WH, "start", True), f'<path d="M12 40H71L79 33H388" fill="none" stroke="{EDGEHI}" stroke-width="1.5"/><rect x="12" y="38" width="59" height="3" fill="{tone}"/>', text(91, 27, "SJ-2 METIS", 9, EDGEHI, "start")]
    if wl: t = ("", "CAUTION", "MASTER CAUTION")[wl]; w = len(t) * 7.3 + 18; o.append(f'<rect x="{384 - w}" y="7" width="{w}" height="20" fill="{tone}" fill-opacity=".14" stroke="{tone}" stroke-width="1.5"/>' + text(384 - w / 2, 21, t, 12, tone, b=True))
    def part(i, fill=.10, stroke=1.1, base=CY, quiet=False, extra=""):
        l = lv(i); c = (base, AM, RD, RD)[l]; dd = d(P[i]["loops"])
        if l == 3:      # gone: a dashed ghost with a cross
            x, y = mid(i); r = 5; o.append(f'<path d="{d(P[i]["loops"][:1])}" fill="#1a0c0b" fill-opacity=".8" stroke="{RD}" stroke-opacity=".75" stroke-width="1" stroke-dasharray="3 2.4"/><path d="M{x - r} {y - r}l{2 * r} {2 * r}M{x + r} {y - r}l{-2 * r} {2 * r}" stroke="{RD}" stroke-width="2"/>'); return False
        if i in S["hit"]: o.append(f'<path d="{d(P[i]["loops"][:1])}" fill="{c}" stroke="{c}" stroke-width="5" opacity=".55" filter="url(#g)"/>')
        o.append(f'<path d="{dd}" fill="{c}" fill-rule="evenodd" fill-opacity="{(fill, .38, .55)[l]}" stroke="{c}" stroke-width="{stroke + .3 * l}" stroke-opacity="{(.55 if quiet else .95) if not l else 1}" stroke-linejoin="round"/>'); return True
    for k, s in (("L", 1), ("R", -1)):
        if part("radiator_" + k, 0 if not S["rad"] else .05, 1, quiet=True) and S["rad"]:      # the droplet sheet, by how hot it runs
            x0, x1 = sorted((X(s * 5.75), X(s * 6.65))); o.append("".join(f'<path d="M{x0 + 1:.1f} {Y(z / 10):.1f}H{x1 - 1:.1f}" stroke="#ff7832" stroke-width="2" stroke-opacity="{S["heat"]}"/>' for z in range(-16, 17, 3)))
        if S["burn"] and lv("nozzle_" + k) < 3 and lv("core_" + k) < 3: x = X(s * 4); L = 10 + 16 * S["burn"]; o.append(f'<path d="M{x - 24} {Y(-4.08):.1f}H{x + 24}L{x + 8} {Y(-4.08) + L:.1f}H{x - 8}Z" fill="url(#plume)"/>')
        part("nozzle_" + k, .14, .9)
        part("arm_" + k, .09, 1.5, EDGEHI)
        part("shield_" + k, .0, .8, EDGEHI, True); x = X(s * 4)
        o.append(f'<path d="{d(P["shield_" + k]["loops"])}" fill="#060d12" fill-opacity=".72"/>'); part("shield_" + k, 0, .9, EDGEHI)
        if part("core_" + k, .16, .8) and S["burn"]: o.append(f'<rect x="{x - 3}" y="{Y(1.0):.1f}" width="6" height="{3.1 * K:.1f}" rx="3" fill="{WH}" fill-opacity="{.35 + .5 * S["burn"]}" filter="url(#g)"/>')
        for t in ("tank_dorsal_", "tank_ventral_"):
            i = t + k; l = lv(i); v = P[i]["loops"][0]; zs = [q[1] for q in v]; f = 0 if l == 3 else S["water"] * (.25 if l == 2 else 1); top = min(zs) + (max(zs) - min(zs)) * f
            if part(i, .04, 1):
                cid = f'{S["id"]}{i}'; o.append(f'<clipPath id="{cid}"><path d="{d(P[i]["loops"])}"/></clipPath><rect clip-path="url(#{cid})" x="0" y="{Y(top):.1f}" width="{W}" height="{K * 3:.0f}" fill="{("#2f8fe0", AM, RD)[l]}" fill-opacity=".62"/>')
                x, y = mid(i); u = -1 if "dorsal" in t else 1; o.append(f'<path d="M{x - 3.2} {y - 2 * u}h6.4l-3.2 {4.6 * u}z" fill="{WH}"/>')
        part("coilgun_" + k, .25, .9); part("rcs_fore_" + k, .3, 1)
        if lv("coilgun_" + k) < 3: o.append(text(X(s * 5.33), Y(3.02), S["rounds"][k == "R"], 10, WH, b=True))
        if lv("core_" + k) < 3: o.append(text(X(s * 4), Y(.0) + 3, "CORE", 9, WH, b=True, extra='stroke="#060d12" stroke-width="2.6" paint-order="stroke"'))
    part("sight_ring", .12, 1.1, EDGEHI)
    for i, u in (("rcs_aft_top", -1), ("rcs_aft_bottom", 1)):
        if part(i, .25, 1): x, y = mid(i); o.append(f'<path d="M{x - 2.6} {y - 1.6 * u}h5.2l-2.6 {3.6 * u}z" fill="{WH}"/>')
    for i, t in (("life_support", "LIFE"), ("boom", "BOOM")):
        x, y = mid(i); o.append(f'<path d="{d(P[i]["loops"])}" fill="#060d12"/>')
        if part(i, .3 if i == "boom" and S["boom"] else .1, 1): o.append(text(x, y + 2.8, t, 8, WH, b=True))
    for j in S["jets"]: x, y = mid(j[0]); o.append(f'<path d="M{x + 5 * j[1]} {y + 5 * j[2]}l{9 * j[1] - 3 * j[2]} {9 * j[2] - 3 * j[1]}l{6 * j[2]} {6 * j[1]}z" fill="{AM}"/>')
    part("gimbal", .5, .8, EDGEHI)
    o.append(f'<g transform="rotate({S["aim"]} {CX} {CZ})">'); part("repeater_L", .4, .8); part("repeater_R", .4, .8); o.append(f'<path d="{d(P["pod"]["loops"])}" fill="#060d12"/>'); part("pod", .13, 1.5)
    o.append(f'<path d="M{CX} {CZ - 10}V{Y(3.45):.1f}" stroke="{AM}" stroke-width="1.6"/><path d="M{CX - 4} {Y(3.35):.1f}L{CX} {Y(3.75):.1f}L{CX + 4} {Y(3.35):.1f}z" fill="{AM}"/></g>'); o.append(f'<circle cx="{CX}" cy="{CZ}" r="3" fill="{WH}"/>')
    a = math.radians(S["aim"]); o.append(text(CX + 88 * math.sin(a) + (16 if a > 0 else -16) * math.cos(a), CZ - 84 * math.cos(a) + 16 * abs(math.sin(a)) * .5, "AIM", 9, AM, b=True) + text(18, 57, "L", 11, SUB, b=True) + text(314, 57, "R", 11, SUB, b=True))
    # Under the ship: the hull and the water, then the worst faults by name
    y = 266; o.append(f'<path d="M12 {y - 6}H316" stroke="{EDGE}"/>')
    for n, (t, f, v, c) in enumerate((("HULL", S["hull"], f'{100 * S["hull"]:.0f}%', CY if S["hull"] > .5 else AM if S["hull"] > .3 else RD), ("WATER", S["water"], f'{8 * S["water"]:.1f} t', "#2f8fe0"))):
        yy = y + 8 + n * 20; o.append(text(14, yy + 3, t, 10, LBL, "start") + f'<rect x="50" y="{yy - 5}" width="62" height="9" fill="{CELL}"/><rect x="50" y="{yy - 5}" width="{62 * f:.1f}" height="9" fill="{c}"/>' + text(154, yy + 4, v, 11, WH, "end", True))
    bad = sorted((i for i in P if lv(i)), key=lambda i: hp[i]); o.append(f'<path d="M163 {y}V{y + 40}" stroke="{EDGE}"/>')
    if not bad: o.append(text(240, y + 22, "ALL PARTS GOOD", 11, CY))
    for n, i in enumerate(bad[:3]): more = f" +{len(bad) - 3}" if n == 2 and len(bad) > 3 else ""; c = (CY, AM, RD, RD)[lv(i)]; o.append(text(171, y + 9 + n * 14, name(i) + more, 10, c, "start", True) + text(315, y + 9 + n * 14, "LOST" if lv(i) == 3 else f"{100 * hp[i]:.0f}%", 10, c, "end", True))
    o.append(text(357, 60, "THRUST", 10) + f'<rect x="346" y="68" width="22" height="174" fill="#10161a" stroke="{EDGE}" stroke-width="1.2"/><rect x="348" y="70" width="18" height="170" fill="{CY}" fill-opacity=".66"/>' + text(357, 262, "100%", 14, CY, b=True) + text(357, 284, "DAMP [X]", 10, SUB, b=True))
    return "".join(o)
ok = dict(id="a", hp={}, hit=[], hull=1, water=.92, rounds=(24, 24), rad=1, heat=.45, burn=0, boom=0, jets=[], aim=0)
fight = dict(id="b", hp={"radiator_R": .45, "tank_ventral_L": .25, "coilgun_R": .55}, hit=["tank_ventral_L"], hull=.71, water=.6, rounds=(17, 15), rad=1, heat=.95, burn=.9, boom=0, jets=[("rcs_fore_L", 0, -1), ("rcs_aft_top", -1, 0)], aim=-22)
bad = dict(id="c", hp={"radiator_R": 0, "core_R": .18, "nozzle_R": .5, "coilgun_R": 0, "rcs_fore_R": 0, "tank_dorsal_R": .4, "arm_R": .28, "boom": .5}, hit=["core_R"], hull=.24, water=.28, rounds=(6, 0), rad=1, heat=1, burn=.5, boom=0, jets=[("rcs_fore_L", 0, 1)], aim=35)
E = 2.3; sw, sh = int(3 * (W * E + 30) + 30), int(H * E + 150)
svg = f'<svg xmlns="http://www.w3.org/2000/svg" width="{sw}" height="{sh}" font-family="DejaVu Sans Mono"><defs><filter id="g" x="-50%" y="-50%" width="200%" height="200%"><feGaussianBlur stdDeviation="2" result="b"/><feMerge><feMergeNode in="b"/><feMergeNode in="SourceGraphic"/></feMerge></filter><linearGradient id="plume" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#dff6ff" stop-opacity=".95"/><stop offset="1" stop-color="#5fd8ff" stop-opacity="0"/></linearGradient></defs><rect width="100%" height="100%" fill="#22272b"/>'
for n, (s, t) in enumerate(((ok, "All well"), (fight, "In a fight: a tank leaking, just hit"), (bad, "Badly hit: three parts gone, a core failing"))):
    svg += f'<g transform="translate({30 + n * (W * E + 30)} 70)"><text x="0" y="-22" font-size="26" fill="#e8eef2" font-family="DejaVu Sans">{t}</text><g transform="scale({E})">{screen(s)}</g></g>'
open(here + "/sheet.svg", "w").write(svg + "</svg>"); subprocess.run(["inkscape", here + "/sheet.svg", "-o", here + "/sheet.png"], capture_output=True)
