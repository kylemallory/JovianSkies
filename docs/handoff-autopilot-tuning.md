# Hand-off: autopilot tuning (parked 2026-12-28)

Where the autopilot stands, how to test it, and what's left, so a later session can pick it up cold. Design decisions are in
`docs/design-notes.md` (search "Autopilot"); session history is in `docs/journal/2026-12-2*.md`.

## How it works (src/core/Navigation.{h,cpp})

- **`Autopilot::engage(w, target, altitude)`** plans a trip with `planTransfer` (honouring `TripPrefs`: trip mode and reserve).
  It resets every per-trip member. The game reuses one autopilot across trips and scenarios; a missed reset caused the late-turn bug fixed on 28 Dec.
- **Phases:** Wait → Depart → Coast → Arrive → Done / Failed.
- **Burns are planned gates,** not reactive guidance.
  - `gates(w)` / `nextGate(w)` give the next burn: name, ignition and cut-off times, direction and Δv.
  - At ignition a burn is **frozen**: its direction and Δv are fixed, and it flies at full thrust, then eases off (acceleration = 0.8 × Δv left, cut-off at 0.3 m/s; `kBurnGain`, `kBurnCutoff`).
  - After each burn comes a 60 s cooldown, with the next burn held as a *pending* gate.
- **Departure:**
  - `pickDeparture` searches about one parking orbit ahead for the best ignition point, using a two-body escape-hyperbola estimate.
  - Inside 120 s of ignition it is re-solved every 10 s with full gravity (`shoot(..., t0 = tIgn)` from the predicted state at ignition). That removed a 5° jump at ignition.
- **`shoot()`** is a differential corrector. It adjusts the velocity until `predict()` reaches `aimJov`, the aim point relative to Jupiter at arrival.
- **Coast corrections** run Lambert plus `shoot` to `aimAt(w) = moon centre + aimB_`. `aimB_` is the B-plane offset that makes the pass skim at the orbit's height on the prograde side. It is first computed here, in Coast (around line 815).
- **Arrival manoeuvres** (`man_`): retro / capture, descent, periapsis trim, then the retro-burn into orbit. Each sets `burnName_`, and burns are named for the HUD ("departure", "course correction", "capture", ...).
- **Turning:** `orientDir_` is refreshed every 2 s of game time once ignition is under **90 s** away.
  - Turns bank onto the pitch axis, then pitch (Metis inertia: pitch 56,500, yaw 291,000, roll 245,000 kg·m²).
  - The user chose this over shortest-arc turns: 662 vs 726 kg on the same trip. It is slower, so it needs the 90 s lead. Keep that margin if turn logic changes.
- **Alarms** (`GameWindow`): OFF COURSE arms at T−30 s under the autopilot and T−60 s by hand. The autopilot must be lined up before that.
- **Time warp** (`core/TimeWarp.h`) eases down so it reaches 1× exactly at the 90 s lead-in.
- **`previewBurn`** feeds the burn-preview display: the path before and after the burn, the ship's position along it, and an impact case.

## How to test

- `ctest --test-dir build` (fast + commit).
  - Relevant tests: `testBurnNames`, `testTripModes`, `testAutopilotReusedAfterClockJump`, `testBurnPreview`, `testBurnCutoffCountdown`, `testTimeWarpEasing`.
  - Run one: `./build/sj_core_tests <name>`.
- **Flight tier, on screen, only when the user asks for a run:** `tools/flight_tests.sh <build dir>`, logged to `logs/flight-*.log`, ~15 min.
  - Copy the binary somewhere else first if you want to keep building while it flies.
  - Scenarios live in `src/core/Scenarios.cpp`: `europa-departure`, `europa-arrival`, `europa-headon`, `io-jupiter`. Each has a start, an end and a verdict.
  - `europa-arrival` / `europa-headon` also fail if the ship is more than 5° off the gate in a burn's last 25 s.
- **Baseline** (28 Dec, all PASS):

  | scenario | result | propellant |
  |---|---|---|
  | departure | PASS | 627 kg |
  | arrival | orbit 281 × 337 km | 606 kg |
  | headon | orbit 296 × 337 km | 786 kg |
  | io-jupiter | insertion −2.6 min from plan | 3,469 kg |

  Compare propellant against these after any change.
- **Watching a headed run:** start `./build/jovian-skies --bus /tmp/claude-1000/sjb.sock --offline --scenario <id>`, then sample with `tools/jsbus.py --socket ... --sub nav --count 1`.
  - `nav_target.gates[]` has `name`, `ignition_in_s`, `cutoff_in_s`, `dir` and `burning`.
  - `ship.state` has `body_forward` and `thrust_cmd`. `screenshot <file>` captures a frame.
- **Quick headless experiments:** a scratch `.cpp` linked against `build/libsj_core.a` with `-Isrc`. Make a scenario with `scenario::make(id)`, then `setup`, then a loop of `ap.control(w, c); w.step(1.0/240, c)`. Set `w.coastFast = true`.
- **Hangs:** launch under gdb (`ptrace_scope` = 1, so you can't attach later), then interrupt with `kill -INT`. That's how the pose-history freeze was found.

## Open issues, in suggested order

1. **The path hits Europa right after the departure burn,** and the preview shows IMPACT until the first correction.
   - Cause: `aimB_` is zero until the first Coast correction (see above), so the departure burn is solved for the moon's centre.
   - Fix: compute the B-plane offset during the departure pre-solve. The same formula needs v∞ from the Lambert solution, so iterate a couple of times as the Coast code does. Then pass `aimAt` with the offset into `shoot`.
   - Verify: no IMPACT after the departure in a headed `europa-departure`, and the first correction's Δv should drop. Record it.
2. **The departure burn drifts about 1.5 h later** after the scenario's fast-forward. `testBurnNames` had to switch to europa-arrival because of this.
   - `pickDeparture` looks one parking orbit ahead from `max(now, plan.tDepart − period/2)` and re-picks. After a clock jump the window centre moves.
   - Check whether it should keep the planned window when one is still reachable, or whether the plan's `tDepart` is stale.
3. **Departure windows ignore the orbital plane.** The burn point is chosen in-plane (`rot175` works in x–z), so inclination is fixed later at a cost.
   - Choose the burn point where the departure asymptote lies in the parking-orbit plane (or nearest to it), or price the plane change into the search.
4. **Smoother mid-course corrections:** fewer, better-timed trims.
   - Ideas: a dead-band on the miss distance scaled by time to go; correct at fixed fractions of the coast (e.g. 10%, 50%, 90%); merge corrections smaller than the RCS noise.
5. **"Course correction" name near departure ignition** (headed runs only). A headless trace (28 Dec) showed "departure" right up to burnNow.
   - Suspect the pending-gate / cooldown path (`pendingName_`) or the 0.2 s preview refresh in the game. Sample `nav` gate names every 0.1 s around ignition in a headed run.
6. **A headless flight tier** for servers and CI (today the flight tier assumes a display when one exists), plus pruning stale parked notes about the autopilot in the design notes.

## Parked, not tuning

- **Coast roll** so the body sits on a consistent side of the view (design notes, Parked ideas, 2026-12-28).

## Constraints the user has set

- Flight tests run visibly in the game when there's a display.
- Turns are roll-then-pitch, with ≥ 90 s lead. The autopilot is lined up before OFF COURSE arms (T−30 s).
- Physics is never bent: the autopilot flies real actuators.
- Every behaviour change in `src/core` gets a test. The flight tier runs only when the user explicitly asks for it (not after every Navigation change).
