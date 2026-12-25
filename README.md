# Skies of Jupiter

Physics-first multiplayer space combat in the Jovian system. You fly the SJ-2 "Metis",
a gimballed-pod fighter, in low orbit around Io. Design notes: [docs/design-notes.md](docs/design-notes.md).

## Build

Requires CMake 3.21+, a C++20 compiler, and Qt 6.5+ (Core, Gui, OpenGL, Network), with OpenGL 3.3.
Qt Multimedia is optional: with it you get sound, without it the game builds silent.

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build        # simulation-core tests
./build/skies
```

`-DSJ_BUILD_APP=OFF` builds only the Qt-free simulation core and its tests.

## Layout

- `src/core/` — simulation: rigid-body ship, flight computer, thruster allocation, gravity. Plain C++20, no Qt, so a headless server can reuse it.
- `src/app/` — Qt client: OpenGL renderer, HUD, input.
- `docs/mockups/` — browser mockups of the ship designs.

Press F1 in game for controls and a legend of every HUD marker.

## Multiplayer (LAN)

Start the game on several machines on the same network. The first one started hosts; games
started afterwards join it automatically. Press **N** for the network panel (list of games, join,
leave) and **K** for the scoreboard.

- `--pilot NAME` sets your name; `--connect HOST[:PORT]` joins a host directly (e.g. over a VPN).
- `--no-autojoin` stays a host at startup; `--offline` disables networking.
- Ports: UDP 47800 (discovery broadcasts) and UDP 47801+ (game traffic). Allow them through local firewalls.
- Voice callouts are regenerated with `tools/make_voice.sh` (needs espeak-ng; players need nothing).

## Testing helpers

`./build/skies --screenshot out.png --frames 150 --hold W [--cockpit] [--no-help]` simulates at a fixed 60 Hz with keys held, saves a frame, and exits.
On Wayland the client runs through XWayland (mouse capture needs cursor warping).
