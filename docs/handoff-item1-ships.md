# Hand-off: roadmap item 1, all ships flyable (in progress, 2026-12-28)

Read with: `docs/roadmap.md`, and in `docs/design-notes.md` the notes "Every ship flies from its definition: ShipSpec" and
"Every player and the host agree on ship specs". Session history: `docs/journal/2026-12-28.md`.

## Rules for this work (user)

- **No flight-tier runs** (`tools/flight_tests.sh`, `--scenario`, `ctest -C flight`) unless the user explicitly asks. Verify with `ctest --test-dir build` (fast + commit) and screenshots.
- **Commit and push** together with the next pushed work. Nothing since `3f7ad30` is committed (see below).
- Phase 5 (ship agreement) is part of this item, not a later milestone.

## Done (uncommitted, on `develop`)

- **Phase 1:**
  - `src/core/ShipSpec.{h,cpp}`: mass elements (Fixed, Tank, Pod; decoupled; radiator deploy; ammo), drives, RCS, thermal, weapons, flight computer, hull (`inHull`, `boundRadius`, `coreRadius`) and `ports`.
  - Generic `massProps(spec, prop, radExt, ammo)`.
  - A registry: `registerShipSpec`, `findShipSpec`, `defaultShipSpec` (the registered "metis", else the code-built one).
  - `Ship` holds `const ShipSpec* spec`; `Ship(spec)` and `setSpec`; `ammo` is a vector.
  - `World::hitsShip(..., spec, ...)`. `RemoteShip::spec` (always the default for now). `World::shotLife(kind)` uses the default spec (shots on the wire carry no weapon figures).
  - HUD, bus and window read `s.spec`.
  - `metis::spec()` in `core/ShipDesign.cpp` builds the Metis in code. `testShipSpecMatchesMetis` checks it bit for bit.
- **Phase 2:**
  - `src/assets/ShipSpecBuild.{h,cpp}`: `buildShipSpec(lib, model, out, problems)` builds a spec from standard part specs, node transforms and the ship's `flight` block. `ShipDef::flight` is parsed in `Assembly.cpp`.
  - The keys are documented in `docs/ship-parts.md`.
  - All six ships have a `flight` block. Magnetic nozzles have `"nozzle": true`. Weapon parts gained `life_s`, `heat_J` and `waste_W`.
  - Tests: `testMetisSpecFromData` (the data-built Metis against the code-built one: mass within 0.5%, inertia within 1–4%) and `testAllShipSpecs` (prints every hull).
- **The Metis flies from its ship file** (user, 2026-12-28): `GameWindow` builds and registers every hull's spec at start, then `world_.ship.setSpec(defaultShipSpec())`. The log says "ship: SJ-2 Metis, 21886 kg full, flight model from its ship file".
- Docs: roadmap, design notes, the journal, AGENTS.md (flight tier only on request), the autopilot hand-off, `.gitignore` (`local-assets/`).
- `.github/workflows/release.yml`: fetches real tags so builds are named after the tag.

## Next: phase 3 (control styles, ship choice, drawing, the wire)

1. **(Done: core and tests; the autopilot's use of fixed and turret is unflown.) Control styles in `Ship::step`** (`src/core/Ship.cpp`). Today every ship flies as `gimbal`: the pod slews to the aim, and the body swings its drives onto the thrust (roll-then-pitch basis `fromBasis(X, cross(T, X), T)`).
   - `fixed`: the cockpit is the body, so `qPod` follows `q`. The aim commands the body attitude, like `gimbalLocked` today. Thrust off the nose is done by RCS translation, or the body turns first when burning.
   - `turret` (Adrastea): the aim drives `turret.yaw` and `turret.pitch` within the channel limits (yaw ±150°, pitch −20/+25°). When the aim leaves them, the hull turns. The guns ride the turret.
   - Add a core test per style.
2. **(Done.) Choosing a ship:**
   - A console variable (e.g. `ship.hull`, Archive) and a bus field. It calls `setSpec` on respawn.
   - Replace the hard-coded `lib_.ship("metis")` in `GameWindow.cpp` (surfaces for the flown ship's screens) and `GameCommands.cpp:328`.
   - The hangar already lists all ships.
3. **(Done. The droplet sheet stays Metis-only: it is that hull's radiator design. Other hulls get a dotted outline from inHull in the aim panel.) Drawing:** `src/app/Renderer.cpp` draws Metis-specific effects (`MetisInst`, `metis::rcsThrusters()`, `metis::kDrivePos`, the radiator sheet).
   - Draw the flown and remote hulls from their `ShipModel`. Take plumes and RCS from `spec->drives` and `spec->rcs`.
   - Drive the channels from the ship state: gimbal angles, `radiator.extension`, turret angles.
4. **(Done: SJ08, tested with two local games.) The wire** (`src/app/Net.cpp`): add each player's hull id plus a spec fingerprint (a hash of the canonical ShipSpec; write `specFingerprint` in core), and set `RemoteShip::spec` from it. Bump the magic.
5. **(Partly done. Thrust lines: vectoring now covers Amalthea's and Thebe's 0.1–0.16 m offsets. Adrastea's RCS: fixed in the allocator (slides on axis). Himalia's and Amalthea's guns have figures, Himalia's propellant is fixed. Carme's cargo waits for item 2; Amalthea's lasers aren't simulated.) Hull clean-up** (`sj_asset_tests` prints the list):
   - Amalthea: weapons lack figures; lasers aren't simulated.
   - Himalia: its tanks hold 5,550 kg against 9,000 declared.
   - Carme: its 18 t of cargo water counts as propellant (cargo vs. own tanks is item 2).
   - Check each hull's eye point, RCS placement and g-limits, and look at each one in screenshots.
6. **(Done: shot life and damage come from the shooter's hull.) Remaining Metis-only spots:** `World::shotLife` and `plasmaBloom` use the default spec. Per-hull weapons need the shot to carry its life.

## Then

- **Phase 4 (built; all six hulls pass 12/12 as of 2026-12-28):** the **qualification course** (design note "A qualification course for any ship"): one generic course, at most 2 minutes (aim for 1), derived from any ShipSpec, flying through drive, turns, RCS, aim tracking, weapons, thermal, gates and a stop, with a report card.
  - The user said I may build and fly these myself ("feel empowered"), within the time limit.
  - **Built:** `src/core/Qualify.cpp`, run with `--scenario qualify:<hull>`. It is also in `scenario::ids()` as `qualify`, so it's part of the flight tier. The first Metis run passed 10 of 12 legs in 77 s; the two failures were course bugs (the roll settle check, and the weapons leg aiming into the own-hull inhibit), now fixed.
  - **Six-hull run and the hull-grid fix:** see the journal. Still open, from the course:
    1. (Done: aim-rate feed-forward, aim targets only.) Hull tracking now passes on Himalia (0.49°). Thebe is just over at 0.78° against 0.7°: tune it, or look at Thebe's inertia and RCS.
    2. The off-centre thrust line on Thebe and Amalthea (RCS fighting it during burns).
    3. Adrastea's RCS layout (side force while translating).
  - Re-run with `--scenario qualify:metis,qualify:amalthea,qualify:thebe,qualify:adrastea,qualify:himalia,qualify:carme` (about 6 min, on screen).
  - Per-hull unit tests already exist (`testEveryHullFlies`, the control-style tests).
- **Phase 5: ship agreement** (in-band through the host, user 2026-12-28; plan in the design note "Ship agreement, phase 5").
  - Done: fingerprints and refusal of unknown hulls (SJ08).
  - **Done, 5d: local folders** (`Library::load(root, overlays)`, `--local-assets`, `<app data>/local-assets`; `docs/ship-parts.md`). Test `testOverlayFolders`.
  - **Done, 5a: conformance** (`core/Conformance`): the host checks every guest state and shot against the hull's physics: acceleration (support function of drives at 50 km/s plus RCS, dry), position against velocity, hull turn rate, cockpit or turret (fixed alignment, turret stops, slew rate), Δv per life, fire rate, shot speed and origin, ammunition. Heat isn't observable. Tests: `testConformanceCheats` (fast), `testConformanceHonest` (commit; the course in three control styles), and `testConformanceEveryHull` (asset tests; all six hulls, zero flags).
  - **Done, 5b: responses** (SJ09): one strike per failing message; every failure goes to everyone (`HostNotice`). `net.conformance notify|remove|ban` (default notify) acts at 3 strikes in 60 s. `net.pilots`, `net.remove`, `net.ban`, `net.unban`, `net.bans`. A removed guest isn't auto-joined to that host again; a ban covers name and address for the host's session. Ship states carry a life number, so spawns (including the one on joining) start a new history.
  - **Done, 5c: community ships in-band** (SJ10). Registry by id and fingerprint (`registerForeignSpec`); packages (`assets/ShipPackage`: strict paths, size limits, budgets, fingerprint check; test `testShipPackages`); `app/CommunityShips` (offer, approve, install, cache under `<app data>/ship-cache`); TCP on the game's port number in `Net` (upload from a guest, fetch by other guests, only from pilots in the game); `net.ships`, `net.approve`, `net.reject`, `net.ship_approval ask|auto`; `Renderer::addForeignShip`. A guest with a refused hull joins in the Metis and flies its own from the respawn after approval. Guests keep to the host's clock by simulating extra or fewer steps (`takeClockDebt`), not by nudging the clock.
    - Tested with three local games (upload, approve, respawn in it, fetch, cache), and seen drawn on the host's screen (placed with `net.teleport Guesty near Hosty`). **Still to do:** a co-op session over the LAN.
    - Not done (deliberately): packages aren't re-checked when a guest later changes its local folder mid-game (the fingerprint changes, so it's a new offer); the host doesn't keep approvals between sessions.
- **Done, phase 6: validation ships** (design note "Phase 6 validation ships").
  - **SJ-7 Elara** (committed): original 41 m corvette, all shape-based part files under `assets/parts/elara/`, plus a shared `docking/collar`. Course 12/12.
  - **Rocinante** in `local-assets/` (git-ignored, never committed): 46 m. Course 12/12 with `--local-assets local-assets --scenario qualify:rocinante`. It's the user's custom ship for co-op (phase 5c path), not yet tried with other players.
  - Item 1 is complete apart from a co-op session to try community ships (the Rocinante) over the LAN.
- **Item 2** (refuelling) is next on the roadmap: a hose first, then physical docking with collisions, contact, a latch and a common collar part. Ports are already in ShipSpec.

## Open

- **Voices:** regenerated with ElevenLabs (Lily, soft per-line cues and tempos; see `tools/make_voice.sh`). The key lives in `~/.config/JovianSkies/elevenlabs.key`.

- **europa-arrival lineup:** in one on-screen run it failed its lineup check (21.9°) on an otherwise identical flight. Unexplained, and investigating it needs a flight run, so only on request.
- **Data-Metis feel:** the data-built Metis has slightly different inertia (1–4%) and centre of mass (0.17 m aft). Not yet flown in a scenario.
