# Development journal

One file per session date (`YYYY-MM-DD.md`), newest at the top of this index. Each entry covers:

- what was built, with commits;
- playtest results, with numbers;
- decisions, linking to `../design-notes.md` for the full reasoning;
- problems and fixes;
- open issues and what's next.

Update it every session (see `AGENTS.md`).

| Date | Summary |
|---|---|
| [2026-12-31](2026-12-31.md) | Part forge: the fusion kit's spindle core; a carriage that stows the resupply boom inside the hull; the new Metis's mockup, accepted and cut to 31,700 triangles. |
| [2026-12-30](2026-12-30.md) | First hand-flown refuelling test (tank ran dry: the tanker couldn't be targeted); tankers and the depot made targetable, with rendezvous readouts, a drogue marker and a RENDEZVOUS page. Target commands by kind (next, prev, nearest, reticule); every mouse button and both wheels bindable; press-to-bind with confirm, retry and cancel, and key combinations. The resupply boom's parts. |
| [2026-12-29](2026-12-29.md) | Metis cockpit review, second run (the skill): eight rounds with fresh reviewers, from 5–5.5 to 6.5–7; one coilgun state vocabulary, the astern plate's single home, heat at the aim, the adaptive radar, harness and pivot rebuilds; the target of 8.5 not reached. Then: full screens restored in a stylized gauge look (SYSTEMS, NAVIGATION, strip), radiation and oxygen simulated, proposals for targeting, armaments and the ship diagram. Later: navigation and targeting split, number-pad screens, master caution strip, lean cyan HUD, README and hero shots (pushed to develop); a short four-round review of the other hulls (head turns about the eye, NO GUNS, glare closed). Part forge: sculpted parts from a declarative language, with a preview and density sliders; its stick, throttle, side displays, bulkheads, wall frames, Himalia barrel shroud and new guns (plasma claw, coil lance) mounted on the fleet. See-through canopy glass from outside. Hangar close-up shots with studio lights; the view from the seat measured (target 160 deg); part forge's seat, moving stick and throttle, pilot and reaction pods fitted. Damage settled as milestone 3; refuelling 2a built: fuel probes, a drone tanker and a depot, a tether that pulls, HUD and voice, multiplayer (SJ11). |
| [2026-12-28](2026-12-28.md) | Autopilot trip modes and propellant reserve; freeze when one scenario followed another (pose history); autopilot turns without roll; every burn named; burn preview shows the approach; departure burn solved ahead of ignition; time warp eases; gate ring fades at the end; Windows, macOS and Linux builds from GitHub Actions; every hull from its ship file; Lily voice and weapon samples; qualification course, all six hulls 12/12; ship agreement: local folders, conformance checks, remove and ban; callouts on their own channel with chimes; community ships through the host (SJ10); host teleport; remote ships drawn at the present, with a measured interpolation delay; phase 6: the SJ-7 Elara corvette and a local Rocinante; ship contact sheet; cockpits for five ships; Metis cockpit review, eight rounds with five reviewer agents (all 8.5); drone.place for staged shots. |
| [2026-12-27](2026-12-27.md) | Autopilot Io → Europa fixed end to end (departure ignition, single departure burn, moon aim offset, sane trims); 1000× warp at full speed; terrain crash under warp; HUD scaled with the window. |
| [2026-12-25](2026-12-25.md) | Ships assembled from components: OBJ/MTL, joints, skins, six hulls, hangar viewer. Renamed to Jovian Skies; GitHub repo. Esc menu with saved video, audio and control settings, render resolution, and the hangar in game. Real ephemeris, NASA/USGS sky and planet imagery, HDR lighting with shadows, eye adaptation, glare and lens flare; hero screenshots. Glare, iris and dust fixes from playtest recordings. Console and command system: every setting, action and key. The ship bus: local socket with commands and live topics. |
| [2026-12-24](2026-12-24.md) | From concept to playable LAN co-op: flight model, Metis, weapons, multiplayer, AI drones, waves, radar, factions. |
