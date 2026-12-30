#!/usr/bin/env python3
"""Turn annotated drawings (references/breakdowns.md) into pages: a drawing with numbered callouts, and a table saying what each one is.

usage: breakdown_sheet.py <folder>        every X-name.svg becomes pages/X-name.png
"""
import glob, html, os, re, subprocess, sys, textwrap
from concurrent.futures import ThreadPoolExecutor
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
from concept_sheet import DEFS, STYLE

MORE = """
.coil{fill:#d98a4a;stroke:#8f4f1f;stroke-width:1.5} .hotgas{fill:#e9dcf7;stroke:#8a3fd1;stroke-width:2} .wall{fill:none;stroke:#59616b;stroke-width:5}
.pipe-heat{fill:#f5cfc8;stroke:#d1462f;stroke-width:2} .pipe-water{fill:#d6e8fa;stroke:#2a7fd4;stroke-width:2} .pipe-cold{fill:#d3f0ee;stroke:#1f8f88;stroke-width:2}
.electric{fill:#fbeccb;stroke:#c98a00;stroke-width:2} .brain{fill:#dfe3f7;stroke:#4a58b5;stroke-width:2} .fuel{fill:#f7d9ea;stroke:#b8397f;stroke-width:2}
.box{fill:#fff;stroke:#4d555e;stroke-width:2} .big{font-size:15px;font-weight:bold} .lead{stroke:#22262b;stroke-width:1.2;fill:none}
.cold{fill:none;stroke:#1f8f88;stroke-width:4} .data{fill:none;stroke:#4a58b5;stroke-width:3;stroke-dasharray:3 4} .force{fill:none;stroke:#4d555e;stroke-width:7}
.fuelline{fill:none;stroke:#b8397f;stroke-width:3}
"""
KEY = [("hotgas", "plasma"), ("coil", "magnet"), ("pipe-water", "water"), ("pipe-heat", "hot coolant"), ("pipe-cold", "cold helium"), ("electric", "power"), ("fuel", "fuel"), ("brain", "control"), ("solid", "structure")]
COLS = [170, 285, 285]


def wrap(s, px): return textwrap.wrap(html.unescape(s.strip()), int(px / 7.0)) or [""]


def page(f, outdir):
    src = open(f, encoding="utf-8").read()
    head = dict(re.findall(r"<!--\s*(title|text|area|columns):\s*(.*?)\s*-->", src))
    parts = [[c.strip() for c in p.split("|")] for p in re.findall(r"<!--\s*part:\s*(.*?)\s*-->", src, flags=re.S)]
    finds = re.findall(r"<!--\s*finding:\s*(.*?)\s*-->", src, flags=re.S)
    if "title" not in head or not parts or any(len(p) != 4 for p in parts):
        sys.exit(f"{f}: needs a title, and parts written as 'x y bx by | name | does | shape'")
    aw, ah = map(int, head.get("area", "660 470").split())
    body = re.sub(r"<!--.*?-->", "", src, flags=re.S).strip()
    names = [c.strip() for c in head.get("columns", "Piece | What it does | So the part has").split("|")]
    top, tx = 78, aw + 40
    out, y = [], top + 6
    x = tx + 34
    for n, w in zip(names, COLS):
        out.append(f'<text class="note" x="{x}" y="{y}" style="font-weight:bold">{html.escape(n)}</text>'); x += w
    y += 10
    for i, (pos, *cells) in enumerate(parts, 1):
        lines = [wrap(c, w - 14) for c, w in zip(cells, COLS)]
        h = max(map(len, lines)) * 17 + 13
        out.append(f'<path d="M{tx} {y}h{34 + sum(COLS)}" stroke="#dde1e6"/><circle cx="{tx + 13}" cy="{y + 18}" r="11" fill="#22262b"/>'
                   f'<text x="{tx + 13}" y="{y + 23}" text-anchor="middle" style="font-size:13px;font-weight:bold;fill:#fff">{i}</text>')
        x = tx + 34
        for k, (ls, w) in enumerate(zip(lines, COLS)):
            for j, l in enumerate(ls):
                out.append(f'<text x="{x}" y="{y + 22 + 17 * j}" style="font-size:13.5px{";font-weight:bold" if k == 0 else ""}">{html.escape(l)}</text>')
            x += w
        y += h
        px, py, bx, by = map(float, pos.split())
        body += (f'<path class="lead" d="M{bx} {by}L{px} {py}"/><circle cx="{px}" cy="{py}" r="3" fill="#22262b"/><circle cx="{bx}" cy="{by}" r="11" fill="#22262b" stroke="#fff"/>'
                 f'<text x="{bx}" y="{by + 5}" text-anchor="middle" style="font-size:13px;font-weight:bold;fill:#fff">{i}</text>')
    y = max(y, top + ah + 34) + 8
    W = tx + 34 + sum(COLS) + 16
    if finds:
        ls = [(j == 0, l) for t in finds for j, l in enumerate(wrap(t, W - 90))]
        out.append(f'<rect x="16" y="{y}" width="{W - 32}" height="{len(ls) * 19 + 40}" rx="8" fill="#fff7e0" stroke="#e3c878"/><text class="big" x="32" y="{y + 24}">What this changes in the design</text>')
        for j, (first, l) in enumerate(ls):
            out.append(f'<text x="{34 if first else 48}" y="{y + 46 + 19 * j}" style="font-size:14px">{"&#8226; " if first else ""}{html.escape(l)}</text>')
        y += len(ls) * 19 + 48
    key, kx = "", 30
    for c, n in KEY:
        if re.search(rf'class="{c}"', body):
            key += f'<rect class="{c}" x="{kx}" y="{top + ah + 10}" width="14" height="14"/><text class="body" x="{kx + 20}" y="{top + ah + 22}">{n}</text>'; kx += 32 + 6.6 * len(n)
    H = y + 12
    svg = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}"><style>{STYLE}{MORE}</style><defs>{DEFS}</defs><rect width="{W}" height="{H}" fill="#f4f6f8"/>'
           f'<text x="20" y="34" style="font-size:24px;font-weight:bold">{html.escape(html.unescape(head["title"]))}</text><text class="body" x="20" y="56">{html.escape(html.unescape(head.get("text", "")))}</text>'
           f'<rect x="16" y="{top - 6}" width="{aw + 8}" height="{ah + 12}" rx="8" fill="#fff" stroke="#cfd5db"/><svg x="20" y="{top}" width="{aw}" height="{ah}" viewBox="0 0 {aw} {ah}">{body}</svg>{key}{"".join(out)}</svg>')
    path = os.path.join(outdir, os.path.basename(f)); png = path[:-3] + "png"
    open(path, "w", encoding="utf-8").write(svg)
    for cmd in (["rsvg-convert", "-o", png, path], ["inkscape", path, "-o", png], ["magick", path, png]):
        try:
            subprocess.run(cmd, check=True, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)
            os.remove(path); return png
        except (OSError, subprocess.SubprocessError):
            continue
    return path + " (no PNG: install inkscape or rsvg-convert)"


if __name__ == "__main__":
    if len(sys.argv) != 2: sys.exit(__doc__)
    files = sorted(glob.glob(os.path.join(sys.argv[1], "*.svg"))); out = os.path.join(sys.argv[1], "pages"); os.makedirs(out, exist_ok=True)
    if not files: sys.exit(f"no drawings (*.svg) in {sys.argv[1]}")
    with ThreadPoolExecutor(4) as ex:
        for p in ex.map(lambda f: page(f, out), files): print(p)
