# Into the game

The formats are described in [ship-parts.md](../ship-parts.md). This page is the short way from a definition to a ship.

## 1. Try it without touching `assets/`

Parts in a local folder are laid over the built-in ones, with no rebuild. Export there:

```sh
./build/sj_partforge build tools/partforge/parts/weapons/plasma-claw.forge --out local-assets --force
./build/jovian-skies --local-assets local-assets --hangar --ship metis
```

`local-assets/` is ignored by git. A part whose id is already in the game is replaced by yours. For a new part, also copy the ship's file to `local-assets/ships/`, copy `assets/ships/skins/` beside it, and add the part there.

A changed ship is a different ship to other players: see "Local folders" in `ship-parts.md`.

## 2. Mount it

In the ship file, a node places a part:

```json
{"id": "repeater_L", "parent": "pod", "part": "weapons/plasma-claw", "socket": "repeater_L"},
{"id": "frames", "parent": "cab", "part": "cockpit/frames-himalia", "visible": "interior"}
```

- **On a socket:** the part's origin goes to the socket. Its `attach` should match the socket's type.
- **In the parent's own frame:** if the part was drawn around the hull's origin, as the wall frames are, it needs no position.
- **The other side:** add `"mirror": "x"`.

To replace a part, keep its `attach`, sockets, `spec` figures and general size. Then only the `part` value changes.

**Figures matter.** `spec` feeds the flight model, so a part that is only looks needs `mass_kg=0`. A gun fires from its `muzzle` socket.

**Screens.** `screen 0` shows whatever the ship file's `screens` puts on display 0. Match the glass to the shape of the image there.

### Controls that move

`cockpit/flight-seat` has the fixed bases of the controls. The grips and hands are parts of their own, so joints can show what is commanded. Everything goes under the cockpit `interior` node, with `"visible": "interior"`:

| node | parent | part | place and joint |
|---|---|---|---|
| seat | interior | `cockpit/flight-seat` | none |
| stick mount | interior | none | `pos [-0.33, -0.452, 0.25]`, `rot [0, 0, -3]`, `scale 0.8` |
| pitch | stick mount | none | `pos [0, 0.02, 0]`, revolute X, 8 degrees each way; + is forward |
| roll | pitch | none | revolute Z, 8 degrees |
| stick | roll | `cockpit/stick-grip` | revolute Y, 10 degrees: the yaw twist |
| glove | stick | `cockpit/glove` | none |
| sleeve | interior | `cockpit/sleeve` | none |
| throttle mount | interior | none | `pos [0.33, -0.452, 0.25]`, `rot [0, 0, 3]`, `scale 0.8` |
| throttle | throttle mount | `cockpit/throttle-lever` | `pos [0, 0.032, 0]`, prismatic Z, -0.056 to 0.056 |
| throttle arm | throttle | `cockpit/throttle-arm` | none |
| upper arm | interior | `cockpit/upper-arm` | none |

- **Twin sticks:** use `cockpit/flight-seat-twin`, and a second stick on the throttle's mount with `cockpit/stick-grip-left`, the glove and the sleeve, both with `"mirror": "x"`. It tilts for fore-aft and sideways and slides on Y for up and down.
- **Keep to these limits.** The cuffs and the elbow hide the breaks in the arms only that far.
- **The whole pilot** (`cockpit/pilot`, `cockpit/pilot-twin`) is one fixed pose for the hangar and outside views. Don't show it with the arms.
- **The old interior has its own seat, legs and armrests** (`cockpit/gimbal/interior`). They overlap the new seat and pilot, so take them out of a hull that gets these.

## 3. Check it

```sh
./build/sj_partforge build <file> --out assets
cmake --build build                                   # the game embeds assets/
./build/jovian-skies --check-assets                   # errors, budgets, CLIPS
./build/jovian-skies --offline --cmd "ship.hull metis" --screenshot seat.png --frames 100
```

- **From the seat first.** This is a first-person game. Is it hidden? Does it hide the gunsight, or anything to fly by?
- **Read the new `CLIPS` lines.** Compare with the list before your change: some overlaps are old, or meant.
- **From outside**, in the hangar. For a cockpit part, look in through the glass too.

A new part folder is picked up by the next CMake run; the build normally does this for you.

## 4. Commit

Commit the `.forge` file and the exported part together. Someone who finds the mesh reads "Made by sj_partforge from ..." at the top, and knows what to edit.
