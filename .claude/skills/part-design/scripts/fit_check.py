#!/usr/bin/env python3
"""Try parts on copies of the real ships and compare: triangles, and clips between moving parts. assets/ships isn't touched.

usage: fit_check.py --out <dir> --swap old/part=new/part [--swap ...] [ship ...]
       fit_check.py --out <dir> --keep        check the copies already there (after editing the -new files)
With no ships named, uses every ship that carries an old part. Only parts that move against each other are tested for clips.
"""
import argparse, collections, glob, json, os, re, shutil, subprocess, sys

ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
ap.add_argument("ships", nargs="*"); ap.add_argument("--out", required=True); ap.add_argument("--swap", action="append", default=[]); ap.add_argument("--keep", action="store_true")
a = ap.parse_args()
out = os.path.abspath(a.out)
os.chdir(subprocess.check_output(["git", "-C", os.path.dirname(os.path.abspath(__file__)), "rev-parse", "--show-toplevel"], text=True).strip())
if not a.keep:
    if not a.swap or any(s.count("=") != 1 for s in a.swap):
        ap.error("give --swap old/part=new/part, or --keep")
    swap = dict(s.split("=") for s in a.swap)
    for new in swap.values():
        if not os.path.exists(f"assets/parts/{new}/part.json"):
            sys.exit(f"no part assets/parts/{new}: build it first")
    os.makedirs(out + "/ships", exist_ok=True)
    if os.path.isdir("assets/ships/skins"):
        shutil.copytree("assets/ships/skins", out + "/ships/skins", dirs_exist_ok=True)
    made = 0
    for f in sorted(glob.glob("assets/ships/*.ship.json")):
        name = os.path.basename(f)[:-len(".ship.json")]; d = json.load(open(f))
        n = [x for x in d["nodes"] if x.get("part") in swap]
        if (a.ships and name not in a.ships) or not n:
            continue
        for kind in ("orig", "new"):
            if kind == "new":
                for x in n: x["part"] = swap[x["part"]]
            d["id"] = d["name"] = f"{name}-{kind}"; d.pop("shots", None)
            json.dump(d, open(f"{out}/ships/{name}-{kind}.ship.json", "w"), indent=1)
        made += 1
    if not made:
        sys.exit("no ship carries those parts")
r = subprocess.run(["./build/jovian-skies", "--assets", "assets", "--local-assets", out, "--check-assets"], stdin=subprocess.DEVNULL, capture_output=True, text=True, timeout=300)
ship, tri, clips, other = None, {}, collections.defaultdict(set), []
for l in (r.stdout + r.stderr).splitlines():
    m = re.match(r"  ([\w-]+)\s.*?(\d+) triangles,", l)
    if m: ship = m[1]; tri[ship] = int(m[2])
    elif re.match(r"  \S", l): ship = None
    if ship and "CLIPS" in l: clips[ship].add(l.split("CLIPS:")[-1].split("(")[0].strip())
    elif re.search(r"\b(error|unknown part|missing)\b", l, re.I) and "spa" not in l: other.append(l.strip())
names = sorted(s[:-4] for s in tri if s.endswith("-new"))
if not names:
    sys.exit("the check found none of the copies:\n" + (r.stdout + r.stderr)[-800:])
for s in names:
    o, n = s + "-orig", s + "-new"
    print(f"{s:12} {tri.get(o, 0):>7} -> {tri[n]:>7} triangles   new clips: {', '.join(sorted(clips[n] - clips[o])) or 'none'}")
for l in other[:10]: print("  " + l)
