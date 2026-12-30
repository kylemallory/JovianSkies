# Jovian Skies

![A Metis fighter over Io's terminator, the Milky Way behind](docs/media/hero-milky-way.jpg)

Physics-first multiplayer space combat in the Jovian system. You fly a fighter such as the SJ-2 "Metis", a
gimballed-pod design, in low orbit around Io: real orbits, finite propellant, waste heat, g-limits and radiation.
Design notes: [docs/design-notes.md](docs/design-notes.md); progress journal: [docs/journal/](docs/journal/).

![The Metis cockpit in a fight: navigation, radar and armament screens, the repeaters firing](docs/media/hero-cockpit-screens.jpg)

| | |
|---|---|
| ![Heat at 90%: the gauges turn red, MASTER WARNING lights and the alarm sounds](docs/media/hero-cockpit-caution.jpg) | ![Jupiter at half phase through the Metis canopy](docs/media/hero-cockpit-jupiter.jpg) |
| ![A Metis silhouetted against sunlit Io, the Sun a 6-arcminute point above](docs/media/hero-sun.jpg) | ![SJ-6 Carme, an armed tanker, in the hangar](docs/media/hero-hangar-carme.jpg) |

The Sun, Jupiter and Io follow a real ephemeris. The sky is NASA's Deep Star Maps 2020, and Io and Jupiter are USGS and Cassini maps ([credits](assets/textures/CREDITS.md)).

## Download

Builds for Windows, macOS and Linux are on the [Releases](https://github.com/kylemallory/JovianSkies/releases) page
(how to install each: [packaging/release-notes.md](packaging/release-notes.md)). Everyone in a LAN game needs the same
release: games refuse to join a different build.

## Playing

Keyboard and mouse. Press **F1** in the game for the controls and a legend of every marker, and **Esc** for the menu.

- **The cockpit** is the default view (**Tab** for the chase view). Its screens are live instruments:
  - **SYSTEMS:** heat, hull, radiation dose and oxygen dials, g-load, propellant and Δv.
  - **TARGETING:** the locked ship drawn as you see it, with its range, closing speed and hull, and the other contacts.
    A tanker or a wingman shows a rendezvous page instead: relative speed, the closest approach, and the drogue.
  - **NAVIGATION:** your orbit about the body you're near, and the trip.
  - **ARMAMENT:** each weapon, its rounds or heat. **RADAR:** a wide scope. **SHIP:** your hull and pod against your aim.
  - The **status strip** overhead holds the master caution lamp, six caution tiles and the log of recent events.
- **Choosing screens:** the number pad (NumLock on) picks each screen's display, one column per screen.
  Left: 7 navigation, 4 targeting, 1 systems. Centre: 8 ship, 5 radar, 2 armament. Right: 9 navigation, 6 targeting,
  3 armament. F3 and F4 page the side screens.
- **Gauges** are cyan when normal, amber in caution and red when critical. Critical ones blink and an alarm repeats
  until it's fixed; `alarm.silence` (unbound) quiets it until the value worsens.
- **The HUD** over the gunsight is kept light: `hud.readouts` and `hud.target_label` are `lean` by default (`full` or
  `off` in the console).
- **Targets:** **T** locks the next ship by range, **Mouse 4** (back) the one under the reticule. In the console,
  `target.next`, `target.prev`, `target.nearest` and `target.reticule` each take `hostile`, `friendly` or `neutral`
  (none: any ship); `target.clear` releases. Bind them to any key, mouse button (`MOUSE1`–`MOUSE5` and up) or wheel notch
  (`MWHEELUP`, `MWHEELDOWN`, and a second wheel's `MWHEELLEFT`, `MWHEELRIGHT`), with modifiers if you like (`CTRL+T`).
- **Binding keys:** in the menu's Keys tab, pick an action and press what you want (a key, mouse button, wheel or
  combination), then confirm. In the console, `bind <command>` does the same; `bind <key> <command>` still works.
- **Resupply:** lock a tanker or the depot (`target.next neutral`) and press **L** (`resupply toggle`): the Metis puts its
  boom out straight ahead. Fly its coupling to the supplier's (marked, with range and speed): inside 1 m and under
  0.5 m/s the magnets take hold, pull the two together, turn the coupling to fit, and lock. The line carries water,
  coilgun rounds and oxygen and stays locked until you press **L** again (or pull it apart). `resupply request water 2000
  rounds` asks for only those (amounts optional). Hulls without a boom yet ask for a line and link after 3 s within reach
  and under 0.5 m/s.
- **Flying close:** **X** toggles relative dampeners: with a target locked you hold still against it, and thrust moves
  you relative to it. Within 500 m of a locked target, taps on the thrusters are fine nudges and longer holds ramp up to a
  gentle cap (`ship.proximity_assist`). The thrust limit (`ship.thrust_limit`, the second wheel or **[** **]**) shows on
  the HUD and the SHIP screen. Small moves go on the RCS jets alone, so the hull keeps its attitude.
- **Ships:** `ship.hull <id>` picks your hull (metis, thebe, adrastea, amalthea, carme, himalia, elara).
- **Navigation and autopilot:** **J** picks a destination (Jupiter or a moon), **U** flies there, and time warp
  (**.** and **,**) works when you're alone and no hostiles are near.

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
[docs/ship-parts.md](docs/ship-parts.md)), and each flies from its ship file: mass, inertia, drives, RCS, weapons
and cockpit all come from the parts.

- `./build/jovian-skies --hangar` shows all seven hulls with their joints and skins.
- `--profile-sheet ships.png` draws every ship to scale on one sheet.
- `--assets assets` loads parts from disk instead of the embedded copy, and `--check-assets` validates them.
- `--local-assets <dir>` adds your own ships. Fly one in a shared game and the host checks it and sends it to the
  other players (see "Community ships" in [docs/ship-parts.md](docs/ship-parts.md)).
- `--scenario qualify:<hull>` flies the qualification course (about 80 s) in one hull.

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
- Voice callouts are regenerated with `tools/make_voice.sh` (ElevenLabs with an API key, else espeak-ng; players need nothing).

## Testing helpers

`./build/jovian-skies --screenshot out.png --frames 150 [--chase] [--cmd "..."]` simulates at a fixed 60 Hz, saves a
frame, and exits; `--cmd` runs any console commands first (for example `drone.place 6 1800 -12; target.next` stages a
target). Screenshot runs never touch your settings. `SJ_SCREEN_DUMP=<dir>` also saves each cockpit screen as an image.
A running game can be driven and watched over the ship bus with `tools/jsbus.py`.
On Wayland the client runs through XWayland (mouse capture needs cursor warping).

## History

Christmas Eve, 2026 hanging out at an AirBnB with my son, I wanted to play a simple space-shooter. As a teenager, I remember Novell shipped a simple game called "Netwars" with Novell Network. It was a 4-player space-shooter and ran over IPX. It was simple, dirty, fast, and fun. I wanted to play that with my son. In the moment, I probably should have spent a while digging the Internet archives, and trying to find a copy and then trying to make it work on modern Linux, with UDP, etc.  Or, I could unleash Claude-code on the problem, and see how long it would take.  We had a playable, multi-player version within 4 hours, and spend the next 2-3 hours destroying each other, and eventually waves of drones with increasing complexity.

Beyond NetWars, I've also wanted a Space-fighter simulator that genuinely -attempted- to model orbital space-flight dynamics, particularly in a complex environment like the Jovian system. This is the result of that, plus a flood of improvements and feature requests, improved rendering and a smattering of concepts, some borrowed, and hopefully a few original.

I hope you enjoy it. If you do, hit me up. I'd love to try and max-out the server's limit of 64 clients.  It would be an epic battle, assuming the server, network, and PCs could keep up.
