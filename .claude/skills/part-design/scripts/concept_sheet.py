#!/usr/bin/env python3
"""Lay out a folder of concept sketches (references/concept-diagrams.md) on one sheet: sheet.svg and sheet.png.

usage: concept_sheet.py <folder> [--title "..."] [--columns N]
"""
import argparse, glob, html, os, re, subprocess, sys

W, H, TEXT, GAP, TOP = 480, 260, 92, 20, 56
COLOURS = {"power": ("#c98a00", "power"), "water": ("#2a7fd4", "water"), "plasma": ("#8a3fd1", "plasma"),
           "heat": ("#d1462f", "heat"), "hot": ("#d1462f", "radiation"), "people": ("#2f9a55", "crew")}
USES = {"core": "plasma", "ring": "plasma", "nozzle": "plasma", "tank": "water", "crew": "people", "radiator": "heat", "battery": "power"}
STYLE = """
text{font-family:sans-serif;fill:#22262b} .title{font-size:19px;font-weight:bold} .body{font-size:13px} .note{font-size:12px;fill:#59616b}
.hull{fill:#eef0f2;stroke:#8b949e;stroke-width:2} .solid{fill:#b9c0c8;stroke:#4d555e;stroke-width:2}
.hidden{fill:none;stroke:#8b949e;stroke-width:2;stroke-dasharray:6 5}
.people{fill:#d5efdd;stroke:#2f9a55;stroke-width:2} .hot{fill:#d1462f;fill-opacity:.18;stroke:none}
""" + "".join(f".{k}{{fill:none;stroke:{COLOURS[k][0]};stroke-width:4;marker-end:url(#a-{k})}}\n" for k in ("power", "water", "plasma", "heat"))
DEFS = "".join(f'<marker id="a-{k}" markerWidth="5" markerHeight="5" refX="2.5" refY="2.5" orient="auto"><path d="M0 0L5 2.5L0 5z" fill="{COLOURS[k][0]}"/></marker>'
               for k in ("power", "water", "plasma", "heat")) + """
<g id="core"><circle r="29" fill="#e9dcf7" stroke="#8a3fd1" stroke-width="3"/><circle r="12" fill="#8a3fd1"/></g>
<g id="ring"><rect x="-13" y="-50" width="26" height="28" rx="12" fill="#e9dcf7" stroke="#8a3fd1" stroke-width="3"/><rect x="-13" y="22" width="26" height="28" rx="12" fill="#e9dcf7" stroke="#8a3fd1" stroke-width="3"/><circle cy="-36" r="5" fill="#8a3fd1"/><circle cy="36" r="5" fill="#8a3fd1"/></g>
<g id="nozzle"><path d="M30 -14L-30 -40M30 14L-30 40" stroke="#4d555e" stroke-width="3" fill="none"/><path d="M26 -17V17M0 -28V28M-28 -40V40" stroke="#8a3fd1" stroke-width="4" fill="none"/></g>
<g id="tank"><rect x="-44" y="-19" width="88" height="38" rx="19" fill="#d6e8fa" stroke="#2a7fd4" stroke-width="3"/></g>
<g id="crew"><rect x="-29" y="-21" width="58" height="42" rx="9" fill="#d5efdd" stroke="#2f9a55" stroke-width="3"/><circle cx="4" cy="-6" r="6" fill="#2f9a55"/><path d="M-6 13a10 10 0 0 1 20 0z" fill="#2f9a55"/></g>
<g id="shield"><rect x="-5" y="-30" width="10" height="60" fill="#4d555e"/></g>
<g id="radiator"><rect x="-45" y="-4" width="90" height="8" fill="#f5cfc8" stroke="#d1462f" stroke-width="2"/></g>
<g id="battery"><rect x="-19" y="-12" width="38" height="24" fill="#fbeccb" stroke="#c98a00" stroke-width="3"/><path d="M2 -9L-6 2H0L-2 9L6 -2H0z" fill="#c98a00"/></g>
<g id="hinge"><circle r="9" fill="#fff" stroke="#22262b" stroke-width="3"/><circle r="2.5" fill="#22262b"/></g>
<g id="pilot" fill="#2f9a55"><circle cy="-30" r="6"/><rect x="-8" y="-23" width="16" height="28" rx="5"/><rect x="-7" y="5" width="6" height="31" rx="2"/><rect x="1" y="5" width="6" height="31" rx="2"/></g>
"""


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("folder"); ap.add_argument("--title"); ap.add_argument("--columns", type=int)
    a = ap.parse_args()
    files = sorted(f for f in glob.glob(os.path.join(a.folder, "*.svg")) if os.path.basename(f) != "sheet.svg")
    if not files:
        sys.exit(f"no sketches (*.svg) in {a.folder}")
    cols = a.columns or (len(files) if len(files) < 3 else 2 if len(files) in (3, 4) else 3)
    rows = -(-len(files) // cols)
    fw, fh = cols * (W + GAP) + GAP, TOP + rows * (H + TEXT + GAP) + 34
    cells, used = [], []
    for n, f in enumerate(files):
        src = open(f, encoding="utf-8").read()
        head = dict(re.findall(r"<!--\s*(title|text|plus|minus|ship|scale):\s*(.*?)\s*-->", src))
        if "title" not in head:
            sys.exit(f"{f}: needs a <!-- title: ... --> line")
        body = re.sub(r"<!--.*?-->", "", src, flags=re.S).strip()
        ids = set(re.findall(r'href="#([\w-]+)"', body)); unknown = [i for i in ids if f'id="{i}"' not in DEFS]
        if unknown:
            sys.exit(f"{f}: no ready-made piece called {', '.join(unknown)}")
        for k in [USES[i] for i in sorted(ids) if i in USES] + re.findall(r'class="(\w+)"', body):
            if k in COLOURS and k not in used:
                used.append(k)
        x, y = GAP + n % cols * (W + GAP), TOP + n // cols * (H + TEXT + GAP)
        out = [f'<g transform="translate({x} {y})"><rect width="{W}" height="{H + TEXT}" rx="8" fill="#fff" stroke="#cfd5db"/>',
               f'<svg width="{W}" height="{H}" viewBox="0 0 {W} {H}">{body}</svg>',
               f'<text class="title" x="14" y="26">{html.escape(os.path.basename(f)[0].upper())}. {html.escape(html.unescape(head["title"]))}</text>']
        if "scale" in head:
            out.append(f'<path d="M14 {H - 12}h{float(head["scale"])}" stroke="#22262b" stroke-width="3"/><text class="note" x="14" y="{H - 18}">1 m</text>')
        ty = H + 14
        for key, mark in (("text", ""), ("plus", "+ "), ("minus", "\u2212 "), ("ship", "Invites: ")):
            if key in head:
                line = mark + html.unescape(head[key])
                if len(line) > 72:
                    print(f"{f}: '{key}' is long ({len(line)} characters) and may run off the edge", file=sys.stderr)
                out.append(f'<text class="body" x="14" y="{ty}">{html.escape(line)}</text>'); ty += 20
        cells.append("".join(out) + "</g>")
    key, kx = [], GAP
    for k in used:
        c, name = COLOURS[k]
        if name in ("".join(key)): continue
        key.append(f'<rect x="{kx}" y="{fh - 28}" width="14" height="14" fill="{c}"/><text class="body" x="{kx + 20}" y="{fh - 16}">{name}</text>'); kx += 40 + 9 * len(name)
    title = a.title or os.path.basename(os.path.abspath(a.folder)).lstrip("0123456789-").replace("-", " ").capitalize()
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{fw}" height="{fh}" viewBox="0 0 {fw} {fh}"><style>{STYLE}</style><defs>{DEFS}</defs>'
           f'<rect width="{fw}" height="{fh}" fill="#f4f6f8"/><text x="{GAP}" y="36" style="font-size:24px;font-weight:bold">{html.escape(title)}</text>'
           f'<text class="note" x="{fw - GAP}" y="36" text-anchor="end">forward is right</text>{"".join(cells)}{"".join(key)}</svg>')
    path = os.path.join(a.folder, "sheet.svg"); png = path[:-3] + "png"
    open(path, "w", encoding="utf-8").write(svg)
    for cmd in (["rsvg-convert", "-z", "2", "-o", png, path], ["inkscape", path, "-d", "192", "-o", png], ["magick", "-density", "192", path, png]):
        try:
            subprocess.run(cmd, check=True, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)
            print(png); return
        except (OSError, subprocess.SubprocessError):
            continue
    print(f"{path}\n(no PNG: install inkscape or rsvg-convert)")


if __name__ == "__main__":
    main()
