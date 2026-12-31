# Handoff: ship-to-ship exchange (v0.2.0, milestone 1 of 3)

Decisions: design notes, "Ship-to-ship exchange: scope and first decisions" (2026-12-30). The rule that shapes everything:
**exchange is resupply.** The boom does one thing whoever it is coupled to. The only new layer is the agreement
(request, give, ack, nak) that says what moves and which way. A tanker or the depot is a partner that answers for itself.

## Where the code assumes a tanker today

- `World::supplierView`, `boomPartner`, `nearestSupplier`, `rendezvous`, `remoteFuel`, `stepFuel`: partners are `Tanker`
  entries (host) or neutral drone mirrors (guest); the host never views a remote player.
- `FuelLink` is receiver-only (`fuel.receiver = localId`); `stepFuel` debits a `Tanker` or a mirror's `cargo`; oxygen
  stock isn't tracked on the giving side.
- Port types split booms into `Fuel` (takes) and `FuelSupply` (gives); `hasBoom()` is true only for `Fuel`; the link rate
  comes from the partner's port (a player's boom port has none).
- Boom phase and partner aren't on the wire; only each pilot's boom pose (`vis.boomCh`) is.
- `supplierTarget` (the other boom meets ours, halfway once locked) runs only for tankers.

## State (2026-12-31)

- Done: steps 1–7, 9 and 10. The wire is now SJ14 (teleports carry their time).
  - Both bugs from Kyle's first test are fixed: "done" at coupling, and the link lost just after the lock (journal 2026-12-31).
  - The `resupply` bus topic (step 9) is in.
  - The network tests (`tests/net/test_net.py`, ctest `net`) fly the whole exchange between two headless pilots through a dedicated server: ask and ack, offer and nak, offer then stow mid-flow, and position agreement.
- Open: step 8 (display chips: OFFER / ASK, ACK [ENTER], NAK [BKSP]; REMOTE BOOM for a pilot partner).
- Testing alone:
  - Headless: `tools/sjclient.py` (`Fleet().server()`, `.pilot(name)`) needs no display.
  - With Kyle flying: run a second copy as a guest with `--pilot Wing --no-input --bus <short path>` and temp XDG dirs, `set bus.flight_input always` on it, and drive it with `tools/sjclient.py`'s `Bus` or `tools/jsbus.py --socket <path>`. Kyle's game should be the host (launch it first, Wing 10 s later).

## Plan

1. **One partner view.** `supplierView` becomes `partnerView`: any ship with a boom (tanker, depot, another pilot), on
   host and guest. `boomPartner`, `rendezvous`, `fuelEnds`, `couplingTooClose` and the HUD use it unchanged otherwise.
2. **One kind of boom port.** A boom port both gives and takes, with its rate on the port (default 40 kg/s, as the
   tankers'). `hasBoom()` means "has a boom". The probe/hose hulls keep working as now.
3. **Both booms meet, by the same rule.** Each pilot's boom runs `stepBoom` against the other's coupling (it already
   turns to face in the zone). Once locked, each side computes its half of the line between the mounts from the shared
   geometry, so they agree without chasing. The tanker's boom keeps its own controller (its "pilot"), with the same joints
   and coupling rules.
4. **The link flows either way.** `FuelLink` gets a giver and a taker per item, each capped by the agreed amounts. Each
   client keeps the books for its own ship (debits its own propellant, rounds and oxygen when giving, down to empty if
   that's what was agreed) and reports to the host, which reconciles and runs conformance for both sides.
5. **The agreement.** `resupply request [...]` asks the partner to give; `resupply give [...]` offers. The partner sees it
   and answers `ack`/`nak` (Enter / a Backspace tap). A tanker or the depot acks any request at once and refuses gives.
   Amounts are the giver's to set; none named means everything.
6. **Wire (SJ13).** Boom phase and partner in each pilot's visual; offer/ask/answer messages relayed through the host;
   the fuel block gains the giving role and oxygen. Both machines need the new build.
7. **Commands and binds.** `give`, `ack`, `nak` implemented; `bind ENTER "resupply ack"`; `+eject` tells a tap (under
   0.3 s, with an offer waiting: `nak`) from the 1.5 s hold.
8. **Display.** The RESUPPLY display shows the offer as status chips (OFFER / ASK with the items, ACK [ENTER], NAK
   [BKSP]); REMOTE BOOM from the partner's pose and phase; STOCK from what the partner offers.
9. **Log and bus.** Offers, answers, flows and totals in the log; ship-bus fields (boom phase, partner, link, totals,
   pending offer, oxygen) and events.
10. **Tests.** Two-world staging (each world mirrors the other pilot): two booms capture and lock; ask/offer/ack/nak;
    giver debited to empty; host reconciliation; tap vs hold. Then two game instances on one machine over the LAN,
    driven through the bus.

## Out of scope

Salvage from wrecks, AI drones trading, any economy, docking (next milestone).
