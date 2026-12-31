#!/usr/bin/env python3
"""Network tests: a dedicated server and headless pilots on this machine, flown through their ship buses (tools/sjclient.py).

    tests/net/test_net.py [--binary build/jovian-skies] [--keep] [test ...]

Each test starts its own fleet on private ports (not announced on the LAN). Exit code 0 when every test passes.
"""
import argparse
import math
import os
import sys
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "tools"))
from sjclient import Fleet  # noqa: E402

ARGS = None


def check(cond, what):
    if not cond:
        raise AssertionError(what)


def fleet():
    return Fleet(binary=ARGS.binary, keep=ARGS.keep, port=ARGS.port)


def burn(p, seconds):
    """Make room in the tank: the main drive for a few seconds (a full tank takes nothing)."""
    p.cmd("+thrust.forward")
    time.sleep(seconds)
    p.cmd("-thrust.forward")


def couple(f, a, b, gap=0.6):
    """Both booms out, b staged with its coupling facing a's, gap m apart; wait until both are linked."""
    a.cmd("resupply extend")
    b.cmd("resupply extend")
    a.wait(lambda: a.state("resupply")["boom_extended"] and b.state("resupply")["boom_extended"], 5, "both booms out")
    time.sleep(4)   # until both are fully out
    f.server_cmd(f"net.teleport {b.name} coupling {a.name} {gap}")
    a.wait(lambda: a.state("resupply")["link"] == "linked" and b.state("resupply")["link"] == "linked", 20, "both linked")


def test_join():
    """Pilots join a dedicated server, see each other, and the server flies no ship."""
    with fleet() as f:
        f.server()
        a, b = f.pilot("Alpha"), f.pilot("Bravo")
        f.server_cmd(f"net.teleport {b.name} near {a.name} 50")
        a.wait(lambda: a.contact("Bravo") and b.contact("Alpha"), 10, "each on the other's radar")
        pilots = f.server_cmd("net.pilots")
        check("Alpha" in pilots and "Bravo" in pilots, f"server lists both pilots: {pilots!r}")
        check(not any(c["name"] == "Server" for c in a.state("radar.contacts")["contacts"]), "the server has no ship to see")
        print(f"    Bravo at {a.contact('Bravo')['range_m']:.1f} m from Alpha")


def test_positions_agree():
    """Two guests see each other where each actually is: steady, both views equal (the relayed-position step bug)."""
    with fleet() as f:
        f.server()
        a, b = f.pilot("Alpha"), f.pilot("Bravo")
        f.server_cmd(f"net.teleport {b.name} near {a.name} 30")
        a.wait(lambda: a.contact("Bravo") and b.contact("Alpha"), 10, "each on the other's radar")
        time.sleep(1.5)   # let the interpolation settle after the jump
        views, truth = [], []
        end = time.time() + 3
        while time.time() < end:
            ca, cb = a.contact("Bravo"), b.contact("Alpha")
            sa, sb = a.state("ship.state"), b.state("ship.state")
            if ca and cb:
                views.append((ca["range_m"], cb["range_m"]))
                # each at its own sample time: carry b's to a's (they're ~1.7 km/s, so 20 ms apart is 33 m)
                bt = [p + v * (sa["time"] - sb["time"]) for p, v in zip(sb["origin_m"], sb["vel_ms"])]
                truth.append(math.dist(sa["origin_m"], bt) if abs(sa["time"] - sb["time"]) < 0.1 else None)
            time.sleep(0.033)
        diffs = [abs(x - y) for x, y in views]
        steps = [abs(views[i][0] - views[i - 1][0]) for i in range(1, len(views))]
        errs = [abs(v[0] - t) for v, t in zip(views, truth) if t is not None]
        print(f"    {len(views)} samples: views differ by up to {max(diffs):.3f} m, step up to {max(steps):.3f} m, "
              f"error vs truth up to {max(errs) if errs else float('nan'):.3f} m ({len(errs)} matched)")
        check(max(diffs) < 0.2, "both pilots see the same separation")
        check(max(steps) < 0.3, "no jumps between samples (they drift slowly apart)")
        check(not errs or max(errs) < 0.3, "each sees the other where it is")


def test_exchange_ask():
    """Coupled pilots: nothing moves and nothing is 'done' until they agree; an accepted ask moves what was asked."""
    with fleet() as f:
        f.server()
        a, b = f.pilot("Alpha"), f.pilot("Bravo")
        burn(a, 6)
        couple(f, a, b)
        ra, rb = a.state("resupply"), b.state("resupply")
        check(ra["boom_phase"] == "locked" and rb["boom_phase"] == "locked", "both booms locked")
        time.sleep(1)
        check(not a.state("resupply")["done"] and not b.state("resupply")["done"], "coupled with no deal isn't done")
        check(not any(e and e.get("text") == "Resupply complete" for e in a.bus.events), "no 'Resupply complete' at coupling")
        pa0, pb0 = a.state("ship.systems")["propellant_kg"], b.state("ship.systems")["propellant_kg"]
        check(a.cmd("resupply request water 150") == "asked", "a pilot partner is asked")
        b.wait(lambda: (b.state("resupply")["deal_in"] or {}).get("kind") == "ask", 5, "Bravo sees the ask")
        check(b.cmd("resupply ack") == "accepted", "Bravo accepts")
        a.wait(lambda: a.state("resupply")["done"], 20, "the water to move")
        ra = a.state("resupply")
        time.sleep(0.5)
        pa, pb = a.state("ship.systems")["propellant_kg"], b.state("ship.systems")["propellant_kg"]
        print(f"    asked 150 kg: link moved {ra['water_kg']:.1f} kg; Alpha +{pa - pa0:.1f} kg, Bravo -{pb0 - pb:.1f} kg; "
              f"Bravo's books: given {b.state('resupply')['given']['water_kg']:.1f} kg")
        check(abs(ra["water_kg"] - 150) < 1, "150 kg over the link")
        check(abs(pa - pa0 - 150) < 3 and abs(pb0 - pb - 150) < 8, "the taker gains it and the giver loses it")
        check(a.state("resupply")["boom_phase"] == "locked", "still coupled after")


def test_exchange_refused():
    """An offer refused moves nothing, and the offer is cleared on both sides."""
    with fleet() as f:
        f.server()
        a, b = f.pilot("Alpha"), f.pilot("Bravo")
        burn(a, 4)
        couple(f, a, b)
        pa0 = a.state("ship.systems")["propellant_kg"]
        check(b.cmd("resupply give water 200") == "offered", "Bravo offers")
        a.wait(lambda: (a.state("resupply")["deal_in"] or {}).get("kind") == "offer", 5, "Alpha sees the offer")
        check(a.cmd("resupply nak") == "refused", "Alpha refuses")
        time.sleep(3)
        pa = a.state("ship.systems")["propellant_kg"]
        print(f"    refused: Alpha's propellant changed by {pa - pa0:+.1f} kg; deals {a.state('resupply')['deal_in']} / "
              f"{b.state('resupply')['deal_out']}")
        check(abs(pa - pa0) < 15 and a.state("resupply")["water_kg"] < 0.5, "nothing moved (holding still burns a little)")
        check(a.state("resupply")["deal_in"] is None and b.state("resupply")["deal_out"] is None, "the offer is gone on both sides")


def test_exchange_offer_stowed():
    """An offer accepted starts moving water; the giver stowing its boom mid-flow ends it for both, and each side's books agree."""
    with fleet() as f:
        f.server()
        a, b = f.pilot("Alpha"), f.pilot("Bravo")
        burn(a, 12)
        couple(f, a, b)
        check(b.cmd("resupply give water 400") == "offered", "Bravo offers")
        a.wait(lambda: (a.state("resupply")["deal_in"] or {}).get("kind") == "offer", 5, "Alpha sees the offer")
        check(a.cmd("resupply ack") == "accepted", "Alpha accepts")
        a.wait(lambda: a.state("resupply")["water_kg"] > 40, 10, "the water to start moving")
        b.cmd("resupply retract")
        a.wait(lambda: a.state("resupply")["link"] != "linked" and b.state("resupply")["link"] != "linked", 5, "both links to end")
        time.sleep(1)
        ra, rb = a.state("resupply"), b.state("resupply")
        print(f"    stowed mid-flow: Alpha got {ra['water_kg']:.1f} kg ({ra['last_end']}), Bravo gave {rb['given']['water_kg']:.1f} kg "
              f"({rb['last_end']}); Alpha done {ra['done']}")
        check(40 < ra["water_kg"] < 390, "some moved, not all")
        check(abs(ra["water_kg"] - rb["given"]["water_kg"]) < 2, "what Alpha got is what Bravo's books say it gave")
        check(not ra["done"], "a link cut short isn't 'complete'")
        check(ra["last_end"] == "released" and rb["last_end"] == "released", "both see it let go, not lost")


def test_exchange_coilgun_rounds():
    """Items other than water cross by name: Alpha fires two coilgun rounds and asks Bravo for them back."""
    with fleet() as f:
        f.server()
        a, b = f.pilot("Alpha"), f.pilot("Bravo")
        rounds = lambda p: sum(p.state("ship.systems")["coilgun_rounds"])
        full = rounds(a)
        for _ in range(2):
            n = rounds(a)
            a.cmd("coilgun.fire")
            a.wait(lambda: rounds(a) < n, 20, "the coilgun to fire")
        couple(f, a, b)
        ra0, rb0 = rounds(a), rounds(b)
        check(ra0 == full - 2, f"Alpha fired two ({ra0} of {full} left)")
        check(a.cmd("resupply request coilgun_rounds 2") == "asked", "Alpha asks for two coilgun rounds")
        b.wait(lambda: (b.state("resupply")["deal_in"] or {}).get("items", {}).get("coilgun_rounds") == 2, 5, "Bravo sees the ask, by name")
        check(b.cmd("resupply ack") == "accepted", "Bravo accepts")
        a.wait(lambda: rounds(a) == full, 20, "the rounds to move (one every 4 s)")
        time.sleep(1)
        given = b.state("resupply")["given"]
        print(f"    Alpha {ra0} -> {rounds(a)}; Bravo {rb0} -> {rounds(b)}; Bravo's books: {given}")
        check(rounds(b) == rb0 - 2 and given["coilgun_rounds"] == 2, "Bravo gave exactly two, and its books say so")
        check(a.state("resupply")["coilgun_rounds"] == 2 and a.state("resupply")["water_kg"] == 0, "the link moved two rounds and no water")


TESTS = [test_join, test_positions_agree, test_exchange_ask, test_exchange_refused, test_exchange_offer_stowed, test_exchange_coilgun_rounds]


def main():
    global ARGS
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument("--binary", default=None, help="the game binary (default build/jovian-skies)")
    p.add_argument("--port", type=int, default=47950, help="first UDP port (default 47950)")
    p.add_argument("--keep", action="store_true", help="keep each fleet's folder (logs, settings)")
    p.add_argument("tests", nargs="*", help="test names (default: all)")
    ARGS = p.parse_args()
    run = [t for t in TESTS if not ARGS.tests or t.__name__ in ARGS.tests or t.__name__[5:] in ARGS.tests]
    failed = 0
    for t in run:
        t0 = time.time()
        print(f"{t.__name__} ...", flush=True)
        try:
            t()
            print(f"{t.__name__} ok ({time.time() - t0:.1f} s)", flush=True)
        except Exception as e:   # one failure doesn't stop the rest
            failed += 1
            print(f"FAIL {t.__name__}: {type(e).__name__}: {e} ({time.time() - t0:.1f} s)", flush=True)
    print(f"{len(run) - failed} of {len(run)} network tests passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
