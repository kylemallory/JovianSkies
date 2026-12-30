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

### The resupply boom

`parts/boom/` makes two telescoping booms, the fighter's (1.66 to 5 m, from the base pivot to the coupling's face) and the supplier's (5.15 to 20 m), and the one magnetic coupling that ends both. Try them with their joints: `sj_partforge preview tools/partforge/parts/examples/resupply-boom.forge --part examples/fighter-boom`.

![The coupling](images/coupling.png)

The supply line is the hinge: rigid pipe with a swivel on each axis, as on a ship-loading arm. The bore is 50 mm at the tip. Every moving piece is a part, in one chain. This is the fighter's on the Metis, in place of its probe:

```json
{"id": "boom_mount", "parent": "body", "part": "boom/fighter-mount", "pos": [-2.75, 1.05, 0.6]},
{"id": "boom_stow", "parent": "boom_mount", "part": "boom/fighter-stow-arm", "socket": "stow", "joint": {"type": "revolute", "axis": [1, 0, 0], "channel": "boom.stow", "scale": 180, "min": -180, "max": 0, "offset": -180}},
{"id": "boom_yaw", "parent": "boom_stow", "part": "boom/fighter-cross", "socket": "pivot", "joint": {"type": "revolute", "axis": [0, 1, 0], "channel": "boom.base_yaw", "scale": 1, "min": -45, "max": 45}},
{"id": "boom_pitch", "parent": "boom_yaw", "part": "boom/fighter-tube-1", "joint": {"type": "revolute", "axis": [1, 0, 0], "channel": "boom.base_pitch", "scale": 1, "min": -45, "max": 10}},
{"id": "boom_tube_2", "parent": "boom_pitch", "part": "boom/fighter-tube-2", "joint": {"type": "prismatic", "axis": [0, 0, 1], "channel": "boom.extension", "scale": 0.835, "min": 0, "max": 0.835}},
{"id": "boom_tube_3", "parent": "boom_tube_2", "part": "boom/fighter-tube-3", "joint": {"type": "prismatic", "axis": [0, 0, 1], "channel": "boom.extension", "scale": 0.835, "min": 0, "max": 0.835}},
{"id": "boom_tube_4", "parent": "boom_tube_3", "part": "boom/fighter-tube-4", "joint": {"type": "prismatic", "axis": [0, 0, 1], "channel": "boom.extension", "scale": 0.835, "min": 0, "max": 0.835}},
{"id": "boom_tube_5", "parent": "boom_tube_4", "part": "boom/fighter-tube-5", "joint": {"type": "prismatic", "axis": [0, 0, 1], "channel": "boom.extension", "scale": 0.835, "min": 0, "max": 0.835}},
{"id": "boom_tip_yaw", "parent": "boom_tube_5", "part": "boom/tip-cross", "socket": "tip", "joint": {"type": "revolute", "axis": [0, 1, 0], "channel": "boom.tip_yaw", "scale": 1, "min": -60, "max": 60}},
{"id": "boom_tip_pitch", "parent": "boom_tip_yaw", "part": "boom/tip-fork", "joint": {"type": "revolute", "axis": [1, 0, 0], "channel": "boom.tip_pitch", "scale": 1, "min": -60, "max": 60}},
{"id": "boom_coupling", "parent": "boom_tip_pitch", "part": "boom/fighter-coupling", "socket": "coupling", "joint": {"type": "revolute", "axis": [0, 0, 1], "channel": "boom.tip_roll", "scale": 1, "min": -60, "max": 60}}
```

| | fighter | supplier |
|---|---|---|
| parts | `boom/fighter-...` | `boom/supplier-...`, but the same `boom/tip-cross` and `boom/tip-fork` |
| coupling | `boom/fighter-coupling` (`fuel`) | `boom/supplier-coupling` (25 kg/s), `boom/supplier-coupling-depot` (40 kg/s) |
| each tube's `scale` and `max` | 0.835 | 3.7125 |
| base pivot on the mount, deployed | (0, 0.2, 0.24) | (0, 0.36, 0.5) |
| mass | 60 kg | 400 kg |
| triangles | 5,380 | 5,382 |

- **The mount** sits on the hull at y = 0, with +Y away from it. The boom points along its +Z.
- **Stowing.** The fighter's folds back over the mount (`scale` 180, `offset` -180: up and over, not through the hull). It needs 2 m of clear hull behind the mount. The Carme's mount goes at (0, -0.95, -4.6) turned `[180, 0, 0]`; its `boom.stow` has `scale` -35, `min` -35, `max` 0. The depot's goes on `truss_aft` at (0, -1, 5), turned the same, with the stow joint fixed at -90: always lowered.
- **Signs:** + `base_pitch` and + `tip_pitch` turn the boom toward the mount's side (-Y); + yaw turns it to the left (+X).
- **Limits.** The pivots themselves are clear to 45 degrees at the base and 60 at the tip, both axes at once. The hulls are not: on the Metis `base_pitch` must stop at 10 (15 meets the nacelle), on the Carme at 30 (45 meets a drive nozzle). The depot is clear throughout. Swing the base only when `boom.stow` is 1.
- **Mating.** Two couplings meet face to face with one turned `[0, 180, 0]`. Locked, the three petals of one fill the gaps between the other's, so the roll must be within 1 degree of true, or of a third of a turn from it: turn the coupling on its last swivel with `boom.tip_roll` (60 degrees each way covers any roll). The petals' tips pass each other up to 38 degrees off when they first meet, 96 mm apart, and their sloped sides close on true from there, so ease the roll to zero over that last 96 mm.
- **Lights:** the magnet and the ring on the coupling's back are the material `BoomMagnet`, used nowhere else, so the game can light it by name.
- **The painted bands** on the tubes show only near full extension.
- **`--check-assets`** tries only the ends of each channel's range on a ship with this many, and takes several seconds more for each such ship. To test a boom's travel, make a copy of the ship with the other joints fixed.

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
