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

**The short booms** reach half as far. They use the same mount, fork, tip hinge and channels: swap only the tubes and the coupling, and set each tube's `scale` and `max`. The limits on the Metis and Carme are the same.

| | short fighter | short supplier |
|---|---|---|
| reach | 1.1 to 2.5 m | 3 to 10 m |
| parts | `boom/fighter-short-tube-1` to `-5`, `boom/fighter-short-coupling` | `boom/supplier-short-tube-1` to `-5`, `boom/supplier-short-coupling` (25 kg/s) |
| each tube's `scale` and `max` | 0.35 | 1.75 |
| mass | 49 kg | 293 kg |

### The fusion drives

`parts/thruster/drives.forge` makes three designs, each in three sizes; `nozzles.forge` makes one nozzle for each size, which any design takes.

| | small | medium | large |
|---|---|---|---|
| `thruster/torus-drive-` (a ring of plasma in magnets) | 780 triangles | 1,188 | 1,660 |
| `thruster/mirror-drive-` (a column of plasma between two heavy magnets) | 828 | 1,196 | 1,660 |
| `thruster/pulse-drive-` (a round chamber fired by laser barrels) | 764 | 1,332 | 2,044 |
| `thruster/field-nozzle-` | 256 | 504 | 832 |
| scale | 0.65 | 1 | 1.6 |
| length with the nozzle | 4.5 m | 6.9 m | 11.0 m |
| jet power | 7 GW | 19.5 GW | 58.5 GW |
| mass, drive and nozzle | 700 + 230 kg | 1,900 + 650 kg | 5,600 + 1,900 kg |

- **The medium ones replace `thruster/fusion` and `thruster/magnetic-nozzle`** with no other change: the same sockets, figures and room. Only the part ids in the ship file change. Tried in all three designs on the Metis, Carme, Himalia, Adrastea and Thebe (nozzle only).
- **The small and large ones are new sizes.** Their power and mass are proposals and haven't been flown. Their nozzle sockets are `nozzle.magnetic.small` and `.large`, and they attach to `drive.nacelle.small` and `.large`; no hull has those sockets yet.
- **Inboard is -X**, where the tungsten plate shades the crew.
- **Colours:** the armour is the game's `HullLight`, so liveries repaint it. The reactor's light is the material `DrivePlasma`, used nowhere else, so the game could brighten it with the throttle.

### The fusion kit

Blocks for new ships, in `parts/fusion/`. They all join at one plasma port, 0.8 m wide, which also carries coolant, power and data. How they were designed: `designs/fusion-power/brief.md`. No built-in ship uses them yet.

| Part | Triangles | Size | Mass | Joins on by | Others join at |
|---|---|---|---|---|---|
| `fusion/nozzle-small` | 1,199 | 2.4 m across | 650 kg | `fusion.mount` | `plasma`, `water` |
| `fusion/nozzle-big` | 1,488 | 4.8 m across, 3.2 m long | 2,400 kg | `fusion.mount` | `plasma`, `water` |
| `fusion/junction` | 1,163 | 2.8 m long | 900 kg | `fusion.plasma` | `front`, `top`, `bottom` |
| `fusion/duct` | 682 | 2.5 m long, 1.1 m across | 350 kg | `fusion.plasma` | `front` |
| `fusion/drum-core` | 1,771 | 1.1 m long, 2.6 m across | 1,900 kg | `fusion.plasma` | `front` |
| `fusion/spindle-core` | 1,786 | 3.7 m long, 1.6 m across | 1,900 kg | `fusion.plasma` | nothing: its front is closed |

- **Start from the nozzle** and work forward: nozzle, then a core, or a duct or junction with cores on it. No joint needs a `rot`; the services line up by themselves. Example ships: `designs/fusion-power/4-refined/bench/ships/`.
- **Each core declares 19.5 GW,** which the game adds up over the ship. None of this has been flown. The spindle's power and mass are copied from the drum; the big nozzle's and duct's masses are proposals.
- **Leave clear:** the exhaust, the drum's service pack (+Y) and the spindle's front, each facing a hatch. Cores have feet on -Y.
- **To check the services after a change:** `python3 docs/partforge/designs/fusion-power/4-refined/bench/ports.py`.

### The carriage

`parts/carriage/` stores a mechanism inside the hull and slides it out through a port. The small one is made for the fighter's resupply boom, whose parts are unchanged. Design: `designs/carriage/brief.md`.

| Part | Triangles | Mass | Origin | Joins on by | Socket |
|---|---|---|---|---|---|
| `carriage/small-cage` (fixed) | 96 | 25 kg | the middle of the port, flush with the skin, +Z out | `carriage.port` | `sled`, at z = -1.86, where the sled sits when stowed |
| `carriage/small-sled` (slides) | 12 | 12 kg | the middle of its front face | `carriage.sled` | `mount` (`fuel.probe`), its +Y out of the port |

- **Travel: 1.86 m, along +Z.** Out, the sled fills the port, flush with the skin, and the boom's pivot is 0.20 m outside.
- **Room in the hull:** 0.52 x 0.52 m, 2.0 m deep. Inside the cage it is 0.40 m square.
- **Stowed, the boom is straight:** `base_bend` 0, extension 0, tip straight. The coupling's petals end 12 mm inside the skin, and 34 mm clear of the cage.
- **The carriage goes fully out before the boom moves, and the boom is stowed before it goes back.** The parts can't enforce this.
- **Limits when out:** `base_bend` 90 each way. On a flat hull the coupling meets the skin past 91. With `base_swivel` also 90 each way, that is everything in front of the port.
- **Supply lines** plug in at the port when the sled locks. They aren't drawn.
- **Other sizes:** give `carriage-cage` and `carriage-sled` in `lib/carriage.forge` another `bore`, `travel` and `sled` (its depth), and put the cage's `sled` socket at -travel.
- **Masses are proposals.** Example ships: `designs/carriage/bench/`; `bench/clear.py` measures the clearances.

```json
{"id": "boom_cage", "parent": "hull", "part": "carriage/small-cage", "pos": [0, 0, 0]},
{"id": "boom_sled", "parent": "boom_cage", "part": "carriage/small-sled", "socket": "sled", "joint": {"type": "prismatic", "axis": [0, 0, 1], "channel": "boom.carriage", "scale": 1.86, "min": 0, "max": 1.86}},
{"id": "boom_mount", "parent": "boom_sled", "part": "boom/fighter-mount", "socket": "mount"}
```

### The docking passage

`parts/docking/passage.forge` makes a way through for people between two ships, with a 0.72 m bore. Try it: `sj_partforge preview tools/partforge/parts/examples/docking-passage.forge`.

- **The small ship** has `docking/passage-collar`: a mating ring round a hatch, 0.2 m proud of the hull. 155 kg and 508 triangles with its door.
- **The large ship** has the same ring on six nested tubes: 0.9 m from the hull to the ring's face drawn in, 3 m extended. 683 kg and 2,028 triangles with its door. A pivot at each end tips 5 degrees each way about X and Y. Nothing swivels.
- **To dock:** extend, tip the ring to face the collar, let the magnets take hold, bring the tips back to 0, then retract to pull the ship in. The faces are then 0.9 m from the large hull and the two hulls 1.1 m apart.

This is the large side on the Elara, in place of its `docking/collar`:

```json
{"id": "dock_mount", "parent": "hull", "part": "docking/passage-mount", "socket": "collar", "dir": [0, 1, 0]},
{"id": "dock_door", "parent": "dock_mount", "part": "docking/passage-door", "socket": "door"},
{"id": "dock_base_frame", "parent": "dock_mount", "part": "docking/passage-base-frame", "pos": [0, 0, 0.46], "joint": {"type": "revolute", "axis": [1, 0, 0], "channel": "dock.base_pitch", "scale": 1, "min": -5, "max": 5}},
{"id": "dock_tube_1", "parent": "dock_base_frame", "part": "docking/passage-tube-1", "joint": {"type": "revolute", "axis": [0, 1, 0], "channel": "dock.base_yaw", "scale": 1, "min": -5, "max": 5}},
{"id": "dock_tube_2", "parent": "dock_tube_1", "part": "docking/passage-tube-2", "joint": {"type": "prismatic", "axis": [0, 0, 1], "channel": "dock.extension", "scale": 0.42, "min": 0, "max": 0.42}},
{"id": "dock_tube_3", "parent": "dock_tube_2", "part": "docking/passage-tube-3", "joint": {"type": "prismatic", "axis": [0, 0, 1], "channel": "dock.extension", "scale": 0.42, "min": 0, "max": 0.42}},
{"id": "dock_tube_4", "parent": "dock_tube_3", "part": "docking/passage-tube-4", "joint": {"type": "prismatic", "axis": [0, 0, 1], "channel": "dock.extension", "scale": 0.42, "min": 0, "max": 0.42}},
{"id": "dock_tube_5", "parent": "dock_tube_4", "part": "docking/passage-tube-5", "joint": {"type": "prismatic", "axis": [0, 0, 1], "channel": "dock.extension", "scale": 0.42, "min": 0, "max": 0.42}},
{"id": "dock_tube_6", "parent": "dock_tube_5", "part": "docking/passage-tube-6", "joint": {"type": "prismatic", "axis": [0, 0, 1], "channel": "dock.extension", "scale": 0.42, "min": 0, "max": 0.42}},
{"id": "dock_tip_frame", "parent": "dock_tube_6", "part": "docking/passage-tip-frame", "pos": [0, 0, 0.25], "joint": {"type": "revolute", "axis": [1, 0, 0], "channel": "dock.tip_pitch", "scale": 1, "min": -5, "max": 5}},
{"id": "dock_ring", "parent": "dock_tip_frame", "part": "docking/passage-ring", "joint": {"type": "revolute", "axis": [0, 1, 0], "channel": "dock.tip_yaw", "scale": 1, "min": -5, "max": 5}}
```

- **The small side:** `{"part": "docking/passage-collar"}` with its origin on the hull and +Z outward, and `docking/passage-door` on its `door` socket.
- **Tilting the arm:** `base_pitch` turns about the mount's X, `base_yaw` about its Y. To face the ring squarely along the mount's axis again, give the tip the opposite angles: that moves the ring up to 0.2 m sideways without turning it. This is exact with one axis tilted, and within half a degree with both.
- **Limits.** 5 degrees on every axis is clear at both ends of the travel, all together. 6 clips.
- **Roll.** The rings mate as the boom's couplings do: within 1 degree of true or of a third of a turn from it, and the petals pass when up to 36 degrees off as the tips meet, 0.19 m apart. There is no roll joint, so the ship has to roll into line, or be turned by the petals.
- **The doors** hinge at their edge, about their own Y at the `door` socket, and swing into the ship from 0 to 110 degrees. For a door that opens, give its node a revolute joint about (0, 1, 0) on a channel of its own.
- **With the bulkheads.** The bore goes round any bulkhead's hatch, so put the collar on the hatch's axis. But the bulkheads stand inside the hull, with a space behind them, so the collar goes on the outer skin:

| hull | parent, position (turned `[0, 180, 0]`) | from the bulkhead to the skin | room behind |
|---|---|---|---|
| Himalia | `cab`, (0, 0, -1.6) | 0.56 m | clear |
| Adrastea | `turret`, (0, 0, -1.3) | 0.41 m | clear, with the turret facing forward |
| Amalthea | `pod`, (0, 0, 0) | 1.11 m | blocked by the spine and tanks |
| Carme | `pod`, (0, 0, 0) | 1.11 m | the collar fits, but the truss meets the large ship's mount |

"Clear" means the drawn-in passage misses the small ship. The rest of the large ship hasn't been tried. The hatches themselves are 0.7 m across on the Amalthea and Carme, and 0.56 and 0.54 m on the Himalia and Adrastea. The space between a bulkhead and the skin has no tunnel yet, and the bulkheads' own doors are part of their meshes and don't open.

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
