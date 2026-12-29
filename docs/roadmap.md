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
   - **Discussion due soon (user, 2026-12-28): how damage works.** Today every ship has 100 hit points, and slug damage scales with slug energy. Questions to settle:
     - Should damage scale with the target's mass and structure? A 34 t Carme and a 12 t Thebe take the same hits today.
     - Critical components: which parts can be disabled or destroyed (drives, tanks, RCS blocks, radiators, weapons, the cockpit), and what each loss does to the ShipSpec in flight (less thrust, leaking propellant, lost turning, overheating).
     - **Hit locations** (user): which part a shot strikes, and what that means. Hit tests already use per-part boxes (`hullKey`), so the struck part can be known. Open: whether hits show on the HUD and to the shooter, and whether location changes damage (glancing hits, the side facing the shot).
     - Penetration and armour, against energy and momentum.
     - How it fits the scope guard: "component damage" is a deferred workshop milestone, so the discussion decides what comes forward, and when.
   - **Final validation** (user, 2026-12-28): once everything else is built and tested, model an Expanse-style corvette from scratch in the ship system.
     - What it is: about 46 m, crew decks stacked along the thrust axis, one powerful main drive, point-defence turrets, a keel spinal gun, docking collars and an airlock, and far more propellant than the current hulls.
     - Decided (user): an original design, committed, **plus** a local Rocinante definition that is never committed (in the git-ignored `local-assets/`, loaded with `--assets`).
     - New needs it brings, each a small decision then: turret-mounted point defence, and torpedo tubes (not simulated yet).
2. **Refuelling support,** in phases (user, 2026-12-28):
   - **a. Rendezvous and hose:** match orbits, hold within ~50 m, and a boom or hose transfers water. Stations and tankers (SJ-6 Carme first) and salvage canisters (see "Refuelling: stations and salvage" in the design notes).
   - **b. Physical docking capability:** physics and collisions between ships, contact, and a latch, plus a common docking-collar part retrofitted into the current hulls. An **auto-dock** tests it. Docking will matter for more than refuelling, so it lands now.
   - **Deferred, its own effort:** the manual docking interface (piloting aids, approach displays).
   - Item 1's ship-definition architecture must already carry docking ports and refuelling points.
3. **Player settings and UI.** Ship selection, name, faction, display colours and HUD layout in menus, plus key remapping.
4. **Factions.**
   - Any number of factions, data-defined rather than tied to moons in code.
   - Each faction has a diplomacy rating towards every other faction. Stations and bases belong to a faction or are independent.
   - It ships with four, one per Galilean moon, and players can define their own.
   - See the design note "Factions are data, with diplomacy" (2026-12-28).
5. **What affects the pilot.** Radiation, heat, oxygen and other consumables, g-forces. See "Things that can kill you on a long trip" in the design notes.
6. **Chart plotter and advanced navigation planning.** See "Chart Plotter" in the design notes.
7. **Autopilot tuning.** Pick up from `docs/handoff-autopilot-tuning.md`.
8. **Ship workshop.** Component damage, debris, salvage, customisation, community content. Each is its own milestone.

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
