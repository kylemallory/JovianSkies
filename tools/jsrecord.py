#!/usr/bin/env python3
"""Record a flight from the ship bus to CSV: orbit, guidance and propellant, one row per `nav` sample.

    tools/jsrecord.py flight.csv                # until the autopilot finishes (or fails), 10 samples/s
    tools/jsrecord.py flight.csv --hz 5 --forever

Columns: game time (s from the first sample), altitude above the dominant body, periapsis, apoapsis, orbital
speed, eccentricity, the guidance phase/status, burning, burn to go, next burn in, propellant, time warp.
"""
import argparse
import csv
import json
import os
import subprocess
import sys


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out")
    ap.add_argument("--hz", type=float, default=10)
    ap.add_argument("--forever", action="store_true")
    ap.add_argument("--socket")
    a = ap.parse_args()
    cmd = [sys.executable, "-u", os.path.join(os.path.dirname(__file__), "jsbus.py"), "--sub", "nav", "--hz", str(a.hz)]
    if a.socket:
        cmd += ["--socket", a.socket]
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    cols = ["t_s", "alt_m", "peri_m", "apo_m", "speed_ms", "ecc", "orbit_body", "phase", "status", "burning", "burn_to_go_ms",
            "next_burn_in_s", "prop_kg", "warp", "speed_vs_target_ms", "range_m"]
    t0 = None
    n = 0
    with open(a.out, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(cols)
        try:
            for line in p.stdout:
                try:
                    d = json.loads(line).get("data", {})
                except ValueError:
                    continue
                nt = d.get("nav_target")
                if not nt or "julian_date" not in d:
                    continue
                t = d["julian_date"] * 86400.0
                t0 = t if t0 is None else t0
                w.writerow([round(t - t0, 2), d.get("altitude_m"), d.get("periapsis_alt_m"), d.get("apoapsis_alt_m"), d.get("orbital_speed_ms"),
                            d.get("eccentricity"), d.get("orbit_body"), nt["phase"], nt["status"], int(nt["burning"]), nt["burn_to_go_ms"],
                            nt.get("next_burn_in_s"), d.get("propellant_kg"), d.get("time_warp"), nt.get("speed_vs_target_ms"), nt.get("range_m")])
                n += 1
                if n % 50 == 0:
                    f.flush()
                if not a.forever and nt["phase"] in ("in orbit", "failed") and not nt["autopilot"]:
                    print(f"done: {nt['status']} ({n} samples)", flush=True)
                    break
        finally:
            p.terminate()


if __name__ == "__main__":
    main()
