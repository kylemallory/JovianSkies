#!/usr/bin/env python3
"""Follow a flight over the ship bus: one line per guidance change, plus a progress line every N seconds.

    tools/jsnav.py                 # follow until the autopilot finishes (or fails)
    tools/jsnav.py --every 10      # progress every 10 s
    tools/jsnav.py --forever       # keep following after it finishes

Reads the `nav` topic (docs/ship-bus.md). Uses tools/jsbus.py for the connection.
"""
import argparse
import json
import os
import subprocess
import sys
import time


def km(m):   # the game's distance rule: whole metres under 1 km, km under 1 Mm, then Mm
    if m is None:
        return "—"
    a = abs(m)
    return f"{m / 1e6:.3f} Mm" if a >= 1e6 else f"{m / 1e3:.3f} km" if a >= 1e3 else f"{m:.0f} m"


def hours(s):
    if s is None:
        return "—"
    s = max(0, s)
    return f"{int(s // 3600)}h{int(s % 3600 // 60):02d}m"


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--every", type=float, default=30, help="progress line interval, s (default 30)")
    ap.add_argument("--forever", action="store_true", help="don't stop when the autopilot finishes")
    ap.add_argument("--socket", help="bus socket path (default: the game's)")
    a = ap.parse_args()
    cmd = [sys.executable, "-u", os.path.join(os.path.dirname(__file__), "jsbus.py"), "--sub", "nav", "--hz", "1"]
    if a.socket:
        cmd += ["--socket", a.socket]
    p = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    last, last_t = None, 0.0
    try:
        for line in p.stdout:
            try:
                m = json.loads(line)
            except ValueError:
                print("bus:", line.strip()[:200], flush=True)
                continue
            d = m.get("data", m)
            n = d.get("nav_target")
            if not n:
                continue
            now = time.time()
            if n["status"] != last or now - last_t >= a.every:
                print(f"{n['status']:<46} alt {km(d.get('altitude_m'))} (peri {km(d.get('periapsis_alt_m'))}, apo {km(d.get('apoapsis_alt_m'))})"
                      f"  burn to go {n['burn_to_go_ms']:.0f} m/s  next burn {hours(n.get('next_burn_in_s'))}"
                      f"  prop {d.get('propellant_kg', 0):,.0f} kg  warp {d.get('time_warp')}x", flush=True)
                last, last_t = n["status"], now
            if not a.forever and n["phase"] in ("in orbit", "failed") and n["autopilot"] is False:
                print(f"END: {n['status']}", flush=True)
                break
    finally:
        p.terminate()


if __name__ == "__main__":
    main()
