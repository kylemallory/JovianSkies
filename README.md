# Jovian Skies

![A Metis fighter over Io's terminator, the Milky Way behind](docs/media/hero-milky-way.jpg)

Physics-first multiplayer space combat in the Jovian system. You fly the SJ-2 "Metis",
a gimballed-pod fighter, in low orbit around Io. Design notes: [docs/design-notes.md](docs/design-notes.md);
progress journal: [docs/journal/](docs/journal/).

| | |
|---|---|
| ![A Metis silhouetted against sunlit Io, the Sun a 6-arcminute point above](docs/media/hero-sun.jpg) | ![The galactic core through the Metis cockpit](docs/media/hero-cockpit.jpg) |
| ![Jupiter at half phase seen from low Io orbit](docs/media/hero-jupiter.jpg) | ![SJ-6 Carme, an armed tanker, in the hangar](docs/media/hero-hangar-carme.jpg) |

The Sun, Jupiter and Io follow a real ephemeris. The sky is NASA's Deep Star Maps 2020, and Io and Jupiter are USGS and Cassini maps ([credits](assets/textures/CREDITS.md)).

## Build

Requires CMake 3.21+, a C++20 compiler, and Qt 6.9+ (Core, Gui, OpenGL, Network), with OpenGL 3.3.
Qt Multimedia is optional: with it you get sound, without it the game builds silent.

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build        # simulation-core and asset tests
./build/jovian-skies
```

`-DSJ_BUILD_APP=OFF` builds only the Qt-free simulation core and its tests.

## Layout

- `src/core/` — simulation: rigid-body ship, flight computer, thruster allocation, gravity. Plain C++20, no Qt, so a headless server can reuse it.
- `src/assets/` — ship assembly: shape library, OBJ/MTL loading, part and ship files, skins (Qt Core/Gui, no OpenGL).
- `src/cmd/` — command system: variables, commands, actions, binds (Qt Core only).
- `src/bus/` — the ship bus: local socket carrying commands and topic subscriptions (Qt Network).
- `src/app/` — Qt client: OpenGL renderer, HUD, console, menus, networking, sound.
- `assets/` — palette, ship parts (OBJ + JSON), ship assemblies, skins, voice clips. Embedded in the binary.
- `tools/partgen/` — the generator that wrote the built-in ships out as part files.
- `docs/mockups/` — browser mockups of the ship designs.

## Ships and the hangar

Ships are assembled at startup from parts declared in `assets/` (format and Blender workflow:
[docs/ship-parts.md](docs/ship-parts.md)). `./build/jovian-skies --hangar` shows all six hulls with their
joints and skins; `--assets assets` loads parts from disk instead of the embedded copy, and
`--check-assets` validates them.

Press F1 in game for controls and a legend of every HUD marker, and Esc for the menu (settings, hangar).

## Console and commands

Press <kbd>`</kbd> for the console. Every setting is a variable and every action a command; keys are binds.

```
video.preset ultra              set a variable (Tab completes names and values)
toggle ui.hud                   flip a bool;  cycle view.ref;  inc video.fov_chase -5
hangar.open carme               commands take arguments
bind F6 "cycle video.preset"    bind keys (hangar:S binds in the hangar)
describe video.shadows          type, value, options and limits as JSON
list video / help bind / binds  find things
```

Apps can do the same through the **ship bus**, a local socket at `$XDG_RUNTIME_DIR/jovian-skies/bus.sock`. They can also subscribe to live streams (ship state, systems, radar, navigation, events) for companion displays. See [docs/ship-bus.md](docs/ship-bus.md); `tools/jsbus.py` is a reference client.

Settings and binds are saved to `~/.config/JovianSkies/config.cfg`. Put your own commands in `autoexec.cfg` next to it. `--cmd "a; b"` runs commands at startup.

## Multiplayer (LAN)

Start the game on several machines on the same network. The first one started hosts; games
started afterwards join it automatically. Press **N** for the network panel (list of games, join,
leave) and **K** for the scoreboard.

- `--pilot NAME` sets your name; `--connect HOST[:PORT]` joins a host directly (e.g. over a VPN).
- `--no-autojoin` stays a host at startup; `--offline` disables networking.
- Ports: UDP 47800 (discovery broadcasts) and UDP 47801+ (game traffic). Allow them through local firewalls.
- Voice callouts are regenerated with `tools/make_voice.sh` (needs espeak-ng; players need nothing).

## Testing helpers

`./build/jovian-skies --screenshot out.png --frames 150 --hold W [--cockpit] [--no-help]` simulates at a fixed 60 Hz with keys held, saves a frame, and exits.
On Wayland the client runs through XWayland (mouse capture needs cursor warping).

## History

Christmas Eve, 2026 hanging out at an AirBnB with my son, I wanted to play a simple space-shooter. As a teenager, I remember Novell shipped a simple game called "Netwars" with Novell Network. It was a 4-player space-shooter and ran over IPX. It was simple, dirty, fast, and fun. I wanted to play that with my son. In the moment, I probably should have spent a while digging the Internet archives, and trying to find a copy and then trying to make it work on modern Linux, with UDP, etc.  Or, I could unleash Claude-code on the problem, and see how long it would take.  We had a playable, multi-player version within 4 hours, and spend the next 2-3 hours destroying each other, and eventually waves of drones with increasing complexity.

Beyond NetWars, I've also wanted a Space-fighter simulator that genuinely -attempted- to model orbital space-flight dynamics, particularly in a complex environment like the Jovian system. This is the result of that, plus a flood of improvements and feature requests, improved rendering and a smattering of concepts, some borrowed, and hopefully a few original.

I hope you enjoy it. If you do, hit me up. I'd love to try and max-out the server's limit of 64 clients.  It would be an epic battle, assuming the server, network, and PCs could keep up.
