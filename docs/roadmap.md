# Roadmap

The order of work, set by the user on 2026-12-28. Work top to bottom. Each numbered milestone gets its own design note
(`docs/design-notes.md`) before code, and the scope guard there applies: deferred pieces become their own milestones.

## The order

1. **All ships flyable.**
   - All seven hulls fly from their ship files (`ship.hull`), each with a cockpit; the qualification course flies each one. The Metis cockpit has had a full review; the others still need cleanup: parts, cockpits and displays.
   - Then they need to fly through the same physics, flight computer and autopilot.
   - Phases (design note "Every ship flies from its definition"): 1 ShipSpec in the core, 2 specs from ship files, 3 control styles, ship choice, drawing and the wire, 4 tests per hull, 5 ship agreement in multiplayer, 6 validation ships.
   - **Phase 5, ship agreement, is part of this item** (user): fingerprints, refusal of unknown hulls, conformance checks with notify, then ejecting the player from the server (disconnect) and banning, and community ship submission, validation, signing and distribution.
   - Current state and next steps: `docs/handoff-item1-ships.md`.
   - **Damage discussion: settled (2026-12-29),** now milestone 3 below. Design note "Damage: every part can be destroyed".
   - **Final validation** (user, 2026-12-28): once everything else is built and tested, model an Expanse-style corvette from scratch in the ship system.
     - What it is: about 46 m, crew decks stacked along the thrust axis, one powerful main drive, point-defence turrets, a keel spinal gun, docking collars and an airlock, and far more propellant than the current hulls.
     - Decided (user): an original design, committed, **plus** a local Rocinante definition that is never committed (in the git-ignored `local-assets/`, loaded with `--assets`).
     - New needs it brings, each a small decision then: turret-mounted point defence, and torpedo tubes (not simulated yet).
**v0.2.0** (Kyle, 2026-12-30): ships when three things are done, in this order: ship-to-ship exchange (2a2's follow-up below), docking (2b) and damage (3). The resupply booms are already in (`boom` merged 2026-12-30); the release notes have a "What's new in 0.2.0" section to extend as each lands. No tag until then.

2. **Refuelling support,** in phases (user, 2026-12-28):
   - **a. Rendezvous and hose:** match orbits, hold within ~50 m, and a boom or hose transfers water. Decided 2026-12-29 (design note "Refuelling 2a"): the Carme's boom (~15 m), flown by players or as a drone tanker trailing the fight at 10–15 km, and a simple depot with a 50 m hose. A tether that pulls and breaks away safely, an automatic link after 3 s in tolerance, water and coilgun rounds. Salvage canisters moved to the damage milestone.
     - Built 2026-12-29, all six steps: the link in the core, probes on every hull, the drone tanker and the depot, the HUD panel and voice, and multiplayer (SJ11). Next: a player-flown Carme as a supplier (a boom command), other pilots' lines drawn, the line as a lit tube, and a co-op playtest.
     - Played 2026-12-30: both suppliers refuelled by hand. Tankers and the depot became targetable (rendezvous readouts, drogue marker).
   - **a2. Booms and flight aids** (user, 2026-12-30; design note "Refuelling 2b"): every ship gets a telescoping resupply boom with two pivots (fighters ~5 m, suppliers up to 20 m); couplings within 1 m pull together and lock at 0.1 m; locked, the booms are one jointed line that breaks away under strain. Flight aids: relative dampeners, proximity thrust shaping, a thrust limit lever, fine moves on the RCS alone. The boom parts come from the part forge (`docs/handoff-resupply-boom.md`).
     - Next after this, its own milestone: **any two ships couple and exchange** water, oxygen and ammunition, with a UI to agree what moves; the path to salvage.
   - **b. Physical docking capability:** physics and collisions between ships, contact, and a latch, plus a common docking-collar part retrofitted into the current hulls. An **auto-dock** tests it. Docking will matter for more than refuelling, so it lands now.
   - **Deferred, its own effort:** the manual docking interface (approach displays). Docking shares refuelling 2b's way of flying in and its magnetic capture, without a boom.
   - Item 1's ship-definition architecture must already carry docking ports and refuelling points.
3. **Damage** (user, 2026-12-29; design note "Damage: every part can be destroyed"). Component damage, pulled forward from the workshop.
   - Structure from stated dry mass; every part has points and armour; destroyed parts break away and the ShipSpec is rebuilt from what remains.
   - High-energy parts (fusion cores, capacitors, charged coilguns) blast their neighbours. Death: structure gone or the cockpit destroyed.
   - Debris that collides (it reuses 2b's contact physics, hence after refuelling), the victim's damage diagram, hit and glance markers for the shooter. Repairs on respawn.
   - Open, decided in its plan: which new parts to add (a separate fusion core, life support, oxygen).
4. **Player settings and UI.** Ship selection, name, faction, display colours and HUD layout in menus, plus key remapping.
5. **Factions.**
   - Any number of factions, data-defined rather than tied to moons in code.
   - Each faction has a diplomacy rating towards every other faction. Stations and bases belong to a faction or are independent.
   - It ships with four, one per Galilean moon, and players can define their own.
   - See the design note "Factions are data, with diplomacy" (2026-12-28).
6. **What affects the pilot.** Radiation, heat, oxygen and other consumables, g-forces. See "Things that can kill you on a long trip" in the design notes.
7. **Chart plotter and advanced navigation planning.** See "Chart Plotter" in the design notes.
8. **Autopilot tuning.** Pick up from `docs/handoff-autopilot-tuning.md`.
9. **Ship workshop.** Salvage, customisation, community content. Each is its own milestone.

## Also on the list (not prioritised)

- **Cross-platform follow-up:**
  - Test v0.1.0 on a real Windows PC, plus LAN play between Windows and Linux.
  - Find someone with a Mac to run the .dmg.
  - Code signing or notarisation if players beyond friends arrive.
- **Housekeeping:** delete the merged `ci/cross-platform` branch; clear compiler warnings (`Navigation.cpp`: an unused variable, an unused label and missing parentheses; `Renderer.cpp`: unused `kIoAlbedo`).
- **Headless flight tier** for servers and CI.
- **Autopilot coast roll:** the body on a consistent side of the view (parked idea).
- **Procedural textures and terrain** for the moons and Jupiter, seeded by the host, with level of detail.
- **Texture packs:** small built-in textures, high-resolution packs downloaded in-game.
- **Jupiter travel gaps:** atmosphere entry and heating, and collision if not yet handled.
- **Interplanetary travel with planetary packs:** a solar-system model for any date, planet markers, one loadable pack per planetary system, and a seamless hand-off between them (design notes, Parked ideas, 2026-12-28). Its prerequisite, bodies as data, touches factions (4) and the chart plotter (6), so avoid hard-coding the Jovian system in new work.
- **Ship bus and console extras:** video capture (frames to disk or ffmpeg), and the question of whether bus apps may fly the ship in multiplayer.
