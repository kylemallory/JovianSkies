# AGENTS.md

Guidance for AI coding agents (and humans) working on Jovian Skies.

## The project

Jovian Skies is a physics-first, multiplayer 3D space fighter. The battle is in low orbit around Io. The player flies the SJ-2 Metis, a gimballed-pod fighter.

- C++20, Qt 6 and CMake. Keyboard and mouse only.
- Shipped for Linux (AppImage), Windows (installer or zip) and macOS (.dmg), built by GitHub Actions.
- Repository: https://github.com/kylemallory/JovianSkies. Day-to-day work goes on `develop`.

**Read first:**
- `docs/roadmap.md`: the order of work. Start here.
- `docs/handoff-item1-ships.md`: the state of the work in progress (roadmap item 1) and its next steps.
- `docs/design-notes.md`: every design decision, newest first, plus parked ideas.
- `docs/journal/`: what happened each session.
- `docs/ship-parts.md`: the ship part and assembly formats, and the Blender workflow.
- `docs/handoff-autopilot-tuning.md`: the autopilot's state, how to test it, and the open tuning issues (parked 2026-12-28).
- `docs/displays.md`: how instruments are drawn (display tasks on HUD and cockpit-screen surfaces), and how to add one.

## Principles (decided; don't drift from them)

- **Physics is the primary rule.** Newtonian 6-DOF flight, real gravity (Io plus Jupiter's tide), finite propellant, waste heat, pilot g-limits.
  - Liberties are taken only in drive power, shields and weapons. The notes list each one.
  - The flight computer flies real actuators; it never bends physics.
- **Minimal dependencies.** CMake, C++20 and Qt 6 (Core, Gui, OpenGL, Network; Multimedia optional). Nothing else.
  - Write small dependency-free code (the OBJ reader, the JSON writer in the generator) before reaching for a library.
- **`src/core` has no Qt,** so a headless server can reuse it. The simulation is a fixed 240 Hz step with SI units throughout.
- **Tone:** about 3 on a 1 (hard science) to 10 (magic sci-fi) scale.
- **Scope discipline.** The ship workshop (component damage, debris, salvage, customisation, community content) sprawls easily.
  - Follow the scope guard in the design notes: each deferred item is its own milestone with its own design note.
  - Don't add format fields for future milestones early.

## Build, run, test

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build -L fast         # after every build: seconds
ctest --test-dir build                 # before committing: fast + commit tiers
ctest --test-dir build -C flight -L flight   # the autopilot trips (minutes, on screen): ONLY when the user asks
./build/jovian-skies --scenario europa-arrival   # one scenario on screen (scenario.list shows them; "all" for every one)
./build/jovian-skies --scenario qualify:thebe     # the qualification course (about 80 s) in one hull; comma-separate several
./build/jovian-skies                   # the game (LAN multiplayer by default; --offline to disable)
./build/jovian-skies --hangar          # ship viewer
./build/jovian-skies --check-assets    # validate assets/ (add --assets assets to read from disk)
./build/jovian-skies --local-assets local-assets   # lay a local ship folder over the built-in ships (docs/ship-parts.md)
./build/jovian-skies --profile-sheet ships.png     # every ship to scale on one contact sheet (--px-per-m, default 100 = 1 px/cm)
./build/jovian-skies --server [--port N]           # a dedicated server in a terminal: no display, no ship of its own; console on stdin
./build/jovian-skies --headless --connect host:port   # a pilot with no window, flown through its bus (--bus <socket>)
tests/net/test_net.py [test ...]                   # network tests: a server and headless pilots on this machine (ctest "net")
```

- **Headless and the client SDK:**
  - `--headless` and `--server` use Qt's offscreen platform: no window, GPU or sound. The console reads stdin; toasts go to the log.
  - `--no-announce` keeps a game off the LAN list; `--port N` picks its UDP port. Test fleets use both, so a game someone is playing never joins them.
  - `tools/sjclient.py` (Python 3, standard library) is the SDK for bots, agents and tests. `Fleet` starts a server and pilots with temporary settings; `Pilot.cmd()` runs console commands; `Pilot.state(topic)` reads bus topics (`resupply`, `ship.state`, `radar.contacts`...).
  - `SJ_DEBUG_INTERP=1` logs each remote pilot's interpolated position and each snapshot sample a guest receives.
  - `SJ_DEBUG_DRAW_HZ=<n>` draws only n frames a second, as a desktop does with a hidden window: the simulation must go on without frames.

- **Screenshots for checking visuals:**
  - `--screenshot out.png --frames N` renders at a fixed 60 Hz and exits. It starts in the cockpit (the default view); add `--chase` for the chase view. Combine it with `--hold W`, `--orbit-yaw`, `--offline` and `--no-drones`.
  - **This is a first-person game:** check every visual and ship change from the cockpit first.
  - In the hangar, combine it with `--hangar --ship <id> --skin <n>`.
  - **The hangar is the preferred way to look at ship detail** (anything but flight in space). Frame the subject so it fills the view: `--cmd "hangar.animate 0; hangar.camera <yaw> <pitch> <dist> [x y z | eye]"` places the camera at sub-metre distances (0.3 m up) round any point; `eye` looks into the cockpit. Don't crop a wide render instead.
  - A running game can be driven and watched through the ship bus: `tools/jsbus.py "<commands>"`, `tools/jsbus.py --sub ship.state`. Use `--bus <short path>` for a test instance (Unix socket paths must stay under ~100 characters).
  - Prefer `--cmd "..."` to drive the game: any console command, e.g. `--cmd "console; hangar.open thebe; video.preset low"`. Older testing flags (`--menu`, `--render-height`, `--msaa`, `--hold`, `--aim`) still work.
  - Screenshot runs never read or write the settings file (`~/.config/JovianSkies/JovianSkies.ini`).
  - For framing hero shots, add `--no-hud --window 1920x1080 --aim sun|jupiter|antisun --orbit-yaw/--orbit-pitch`, and `--epoch-hours` to change the lighting.
- **Sky and planet textures** come from `tools/make_sky_textures.sh <download-dir>` (public-domain NASA/USGS sources; credits in `assets/textures/CREDITS.md`).
- **New voice clips:** run `tools/make_voice.sh`, then re-run cmake so the clips get embedded.
  - With an ElevenLabs API key in `ELEVENLABS_API_KEY` or `~/.config/JovianSkies/elevenlabs.key` (never in the repo) it uses ElevenLabs: voice `SJ_ELEVENLABS_VOICE` (default Lily, a pre-made voice), model `SJ_ELEVENLABS_MODEL` (default `eleven_v4`).
  - Each line has a soft delivery cue (an `eleven_v4` audio tag) and a tempo. `tools/make_voice.sh <id>...` remakes single lines; `SJ_VOICE_OUT=<dir>` writes elsewhere to audition.
  - Without a key it falls back to espeak-ng.
  - `tools/voice_tidy.py` (run by the generator) applies the tempo (pitch unchanged), trims silences and levels every clip to −3 dBFS peak.
- **Sound effects:** `tools/make_sfx.sh [out-dir]` generates them with ElevenLabs (same key), heard through the hull as space is silent. The first trial was rejected (2026-12-28). Weapon shots use the user's own samples in `assets/sfx/weapons/` (`snd.plasma`, `snd.coilgun`); everything else is synthesised.
- **New or changed asset files** are picked up by cmake's glob on the next build. The game embeds `assets/`, so rebuild after editing them, or run with `--assets assets`.
- **Built-in ships:** `sj_partgen --out assets` writes them from code (`tools/partgen`). It keeps existing files unless given `--force`; never use `--force` on parts someone has edited by hand.
- **Sculpted parts:** `sj_partforge preview <file.forge>` builds a part from a definition, with sliders for triangle density (`tools/partforge`, `docs/partforge/`).
- **Releases:**
  - `.github/workflows/release.yml` builds, tests and packages all three platforms on every push to `develop` (and `ci/**` branches). Each job also launches the packaged game and uploads a 60-frame screenshot (`screenshot-<os>` artifacts), so every platform is seen to run.
  - Pushing a tag `v*` publishes a GitHub Release with the Windows installer and zip, the macOS .dmg and the AppImage, using `packaging/release-notes.md`. All come from one commit, so they share a build id and can play together.
  - Locally, `tools/make_appimage.sh` builds `dist/Jovian_Skies-<git describe>-x86_64.AppImage`. Keep only the newest AppImage in `dist/`.
  - Platform packaging lives in `packaging/` (Windows icon, resource script and Inno Setup script; the macOS Info.plist).
  - Nothing is code-signed or notarised. Qt 6.9 is the minimum (CI uses 6.10).

## Layout

| Path | What |
|---|---|
| `src/core/` | Simulation: ship, flight computer, thruster allocation, gravity, world, drones, factions (Qt-free) |
| `src/cmd/` | Command system: typed variables, commands, held actions, aliases, key binds (Qt Core only) |
| `src/bus/` | Ship bus: local socket (commands + topic subscriptions), protocol in `docs/ship-bus.md` |
| `src/assets/` | Shape library, OBJ/MTL, part and ship files, assembly, skins (Qt Core/Gui, no OpenGL) |
| `src/app/` | Qt client: renderer, HUD, input, `GameWindow`, LAN networking (`Net`), audio |
| `assets/` | `palette.json`, `parts/`, `ships/`, `voice/`. Embedded as Qt resources. |
| `tools/` | `partgen/` (ship generator), `partforge/` (part builder), `make_voice.sh`, `make_appimage.sh` |
| `tests/` | `test_core.cpp`, `test_assets.cpp` (plain asserts, no framework) |
| `docs/` | Design notes, journal, ship-parts reference, mockups |

## Conventions

- **Everything is a command.** New settings are console variables (`GameCommands.cpp`) with a description, limits and options; mark saved ones `Archive`. New player actions are commands or held actions with a default bind.
  - Menus build their rows from variables (`Menu::Item::var`), so the UI and the console never disagree.
  - Don't read keys directly: bind them.
- **Ship bus topics are a public interface** (`GameBus.cpp`, `docs/ship-bus.md`). Adding fields is fine. Removing or renaming one bumps `sj::bus::kProtocol`. Keep the doc in step with the code.
  - Mark commands and variables that fly the ship with `sj::cmd::Flight`, so `bus.flight_input` can limit apps.
- Match the surrounding style: 4-space indents, long lines are fine (~140 columns), `sj` namespace (`sj::asset` for assets).
- Comments explain *why*, or give a physical quantity and its unit.
- Every behaviour change in `src/core` or `src/assets` gets a test in `tests/`. Keep all tests passing.
  - Core tests have a tier in `tests/test_core.cpp`'s `main`: **fast** (keep the whole tier to seconds), **commit** (slower checks) or **flight** (autopilot trips).
  - `sj_core_tests <name>...` runs single tests; it prints each test's time.
  - **The flight tier runs only when the user explicitly asks for it.** It isn't part of routine verification, even after changing `src/core/Navigation*`. If a change seems to need it, ask first.
  - **Flight tests are scenarios** (`src/core/Scenarios.cpp`): a start, an end and a verdict. With a display they fly in the game, on screen, so people can watch; never run them hidden when someone could be watching. Headless (`SJ_HEADLESS=1`, or no display) is for servers.
- **Multiplayer:**
  - Games refuse to join a different build (git describe).
  - Changing the wire format means bumping the protocol magic in `src/app/Net.cpp` (currently `SJ16`).
- **Logging:** log lines are timestamped. Gameplay events worth analysing after a playtest go to the log (waves, kills, ejects and their reasons, propellant, hit-confirmation integrity).
- **Copy:** user-facing text (HUD, toasts, voice, docs) is plain and short.
- **Git:**
  - Commit and push only when asked. Work on `develop`.
  - Commit messages have a one-line summary, then a body explaining what and why.

## Documentation duties

- **Design decisions** go in `docs/design-notes.md` under a dated heading at the top of "Decisions". Ideas we're not doing yet go under "Parked ideas".
- **The journal must be updated every session.** Add or extend `docs/journal/YYYY-MM-DD.md` for the session date. Record:
  - what was built or changed, with commits;
  - playtest results and the numbers behind them;
  - decisions made and why, linking to the design notes rather than repeating them;
  - problems found and how they were fixed;
  - open issues and what's next.
  - Update `docs/journal/README.md` (the index) too. Do this before ending the session or committing the session's work.
