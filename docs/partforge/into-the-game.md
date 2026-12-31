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

`parts/boom/` makes two telescoping booms, the fighter's (1.6 to 5 m, from the base hinge to the coupling's face) and the supplier's (5.1 to 20 m), and the one magnetic coupling that ends both. Try them with their joints: `sj_partforge preview tools/partforge/parts/examples/resupply-boom.forge --part examples/fighter-boom`.

![The coupling](images/coupling.png)

There is a hinge at each end. Each one swivels on its collar, bends about its hub, and swivels again. The line runs through the collars and the hollow hub. Every moving piece is a part, in one chain. This is the fighter's on the Metis, in place of its probe:

```json
{"id": "boom_mount", "parent": "body", "part": "boom/fighter-mount", "pos": [-2.75, 1.05, 0.6]},
{"id": "boom_base_fork", "parent": "boom_mount", "part": "boom/fighter-fork", "socket": "pivot", "joint": {"type": "revolute", "axis": [0, 0, 1], "channel": "boom.base_swivel", "scale": 1, "min": -180, "max": 180}},
{"id": "boom_tube_1", "parent": "boom_base_fork", "part": "boom/fighter-tube-1", "joint": {"type": "revolute", "axis": [1, 0, 0], "channel": "boom.base_bend", "scale": 1, "min": -90, "max": 100}},
{"id": "boom_tube_2", "parent": "boom_tube_1", "part": "boom/fighter-tube-2", "joint": {"type": "prismatic", "axis": [0, 0, 1], "channel": "boom.extension", "scale": 0.85, "min": 0, "max": 0.85}},
{"id": "boom_tube_3", "parent": "boom_tube_2", "part": "boom/fighter-tube-3", "joint": {"type": "prismatic", "axis": [0, 0, 1], "channel": "boom.extension", "scale": 0.85, "min": 0, "max": 0.85}},
{"id": "boom_tube_4", "parent": "boom_tube_3", "part": "boom/fighter-tube-4", "joint": {"type": "prismatic", "axis": [0, 0, 1], "channel": "boom.extension", "scale": 0.85, "min": 0, "max": 0.85}},
{"id": "boom_tube_5", "parent": "boom_tube_4", "part": "boom/fighter-tube-5", "joint": {"type": "prismatic", "axis": [0, 0, 1], "channel": "boom.extension", "scale": 0.85, "min": 0, "max": 0.85}},
{"id": "boom_tip_fork", "parent": "boom_tube_5", "part": "boom/tip-fork", "socket": "tip", "joint": {"type": "revolute", "axis": [0, 0, 1], "channel": "boom.tip_swivel", "scale": 1, "min": -180, "max": 180}},
{"id": "boom_tip_tongue", "parent": "boom_tip_fork", "part": "boom/tip-tongue", "joint": {"type": "revolute", "axis": [1, 0, 0], "channel": "boom.tip_bend", "scale": 1, "min": -90, "max": 90}},
{"id": "boom_coupling", "parent": "boom_tip_tongue", "part": "boom/fighter-coupling", "socket": "coupling", "joint": {"type": "revolute", "axis": [0, 0, 1], "channel": "boom.tip_roll", "scale": 1, "min": -60, "max": 60}}
```

| | fighter | supplier |
|---|---|---|
| parts | `boom/fighter-mount`, `-fork`, `-tube-1` to `-5` | `boom/supplier-...`, but the same `boom/tip-fork` and `boom/tip-tongue` |
| coupling | `boom/fighter-coupling` (`fuel`) | `boom/supplier-coupling` (25 kg/s), `boom/supplier-coupling-depot` (40 kg/s) |
| each tube's `scale` and `max` | 0.85 | 3.725 |
| base hinge on the mount | (0, 0.2, 0) | (0, 0.4, 0) |
| mass | 60 kg | 400 kg |
| triangles | 1,068 | 1,080 |

- **The mount** sits on the hull at y = 0, with +Y away from it. At `base_bend` 0 the boom stands straight out from the hull (+Y); at 90 it points along the mount's +Z; at -90, along -Z.
- **Aiming.** To point the arm at a direction d in the mount's frame: bend = acos(d.y), swivel = atan2(d.x, d.z). Swivel + 180 with the bend's sign changed reaches the same place, so take whichever is nearer. Near straight the swivel hardly matters, so hold it there, or it will spin. The tip works the same way about the last tube: bend = acos(d.z), swivel = atan2(d.x, -d.y), with d in the last tube's frame.
- **Stowing** is just a pose. The fighter's boom folds back at `base_bend` -90 and swings up and over to 90. It needs 1.7 m of clear hull behind the mount.
- **The supplier's mount** has a plate that lies across the rails of `carme/truss-frame`. The Carme's goes at (0, -0.8, -4.6) turned `[180, 0, 0]`: stowed at `base_bend` 90, lowered at 55. The depot's goes on `truss_aft` at (0, -0.8, 5), turned the same, and hangs straight down at 0.
- **Limits.** The base hinge bends 105 degrees each way and the tip 90. The hulls stop the base sooner: 100 on the Metis (105 meets the nacelle), 45 on the depot (60 meets a tank). On the Carme, 10 to 85 is clear for swivels up to 45 each way.
- **Mating.** Two couplings meet face to face with one turned `[0, 180, 0]`. Locked, the three petals of one fill the gaps between the other's, so the roll must be within 1 degree of true, or of a third of a turn from it: turn the coupling with `boom.tip_roll` (60 degrees each way covers any roll). The petals' tips pass each other up to 38 degrees off when they first meet, 96 mm apart, so have the roll true by then.
- **Lights:** the magnet and the ring on the coupling's back are the material `BoomMagnet`, used nowhere else, so the game can light it by name. The hinges' and tubes' lines are `BoomField`.
- **`--check-assets`** tries only the ends of each channel's range on a ship with this many, and takes several seconds more for each such ship. It doesn't test a part against the one it is mounted on, so it can't see a hinge bent too far. To test a boom's travel, make a copy of the ship with the other joints fixed.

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
