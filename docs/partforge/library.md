# Library

Components in `tools/partforge/parts/lib/`. Import the file, then `use` them. Defaults are in brackets.

A file brings its materials with it. Importing the same file twice, directly or through another, is fine.

## `controls.forge`: small controls and fixings

Each stands on the XY plane and faces +Z. For one that faces the pilot, use `rot=(0, 180, 0)`.

| Component | Params |
|---|---|
| `bolt` | `r` (3mm), `height` (2.6mm), `metal` (ControlMetal), `sides` (6) |
| `push-button` | `r` (4mm), `height` (3.4mm), `cap` (ControlRed), `sides` (8) |
| `trim-hat` | `r` (7mm), `height` (9mm), `sides` (8) |
| `ribbed-switch` | `r` (5mm), `height` (4.5mm), `ribs` (2), `sides` (8) |
| `four-way` | `r` (6mm), `height` (3.2mm), `sides` (8) |
| `status-light` | `w` (5mm), `h` (2.4mm) |

Materials: `ControlBlack ControlMetal ControlDark ControlRed StatusLight`.

## `housings.forge`: a plain display

`display-housing`: a boxy housing with its screen. The glass is at the origin, facing −Z.

Params: `display` (0), `w` (300mm), `h` (200mm), `bezel` (15mm), `depth` (62mm), `corner` (9mm), `hood` (22mm; 0 for none), `keys` (0), `mount` (1). It has a socket `arm` at the back.

Materials: `BezelBlack BezelEdge`.

## `side-display.forge`: the angular display

| Component | What | Params |
|---|---|---|
| `side-display` | the side screens' slab, visor and control spine | `display` (0), `side` (1: outboard is +X, −1: −X), `w` (387.5mm), `h` (242.5mm), `visor` (34mm), `keys` (5) |
| `rotary` | a selector knob, standing like the controls | `r` (9mm) |
| `clipped` | an outline: a rectangle with its corners cut | `W`, `H` (half sizes), `c` (9mm) |

`clipped` is points only, for use inside an `extrude`. Materials: `SlabGrey SlabDark KeyGlow`. It imports the two files above.

## `grips.forge`: finishes for hand controllers

Materials only: `StickGrip StickRubber StickEdge StickBase`.

## `pressure-hull.forge`: inside a crew compartment

About the Z axis. Radii are to the *corners* of the hull's section: `sides` says how many, and `turn` is the angle of one of them.

| Component | What | Params |
|---|---|---|
| `bulkhead` | a wall across the hull at z = 0, seen from +Z, with a hatch, beams, lockers and vents | `r` (1m), `sides` (8), `turn` (22.5), `hatch` (0.35m), `beams` (8), `beamturn` (22.5), `reach` (1m), `pad` (0.3m), `trim` (TrimYellow), `light` (0), `rails` (1) |
| `ring-frame` | a frame round the wall | `r` (1m), `z` (0), `sides` (8), `turn` (22.5), `deep` (45mm), `wide` (70mm), `metal` (RibDark) |
| `stringers` | pairs of ribs along each flat | `r0`, `r1` (1m), `z0` (0), `z1` (1m), `sides` (8), `turn` (22.5), `deep` (40mm), `wide` (45mm), `gap` (0.42m), `skip` (−1: a flat to leave bare) |
| `arc-rib` | a rib in a round hull | `r` (1m), `from` (0), `to` (90), `steps` (6), `t` (27mm), `w` (30mm), `metal` (RibDark) |
| `grab-rail` | a bent rail along +Y | `length` (0.3m), `trim` (TrimYellow) |

Materials: `TrimYellow TrimCyan TrimOrange RibDark HullPad WorkLight`.

## `boom.forge`: the resupply boom

+Z runs along the boom. `k=1` is the tip hinge's size.

| Component | What | Params |
|---|---|---|
| `hinge-fork` | the cheeks and hub, at the origin, with a collar behind (-Z) | `k` (1), `d` (78mm: hub to slab. More bends further: 100 degrees at 78, 105 or more at 94) |
| `hinge-tongue` | the half that bends in it, with a collar ahead (+Z) | `k` (1), `d` (78mm) |
| `hinge-collar` | a swivel collar | `k` (1), `d` (78mm) |
| `ring` | one band of an eight-sided outside, with a flat on top | `r0`, `z0` to `r1`, `z1` (60mm, 0 to 60mm, 10mm), `sides` (8), `metal` (BoomDark) |
| `lug` | a plate with a rounded end, about the origin; its square end is at z = -`to` | `r` (60mm), `half` (9mm: half its thickness), `to` (92mm), `metal` (BoomShell) |
| `tube` | an eight-sided telescoping tube with a lit end | `r` (70mm), `bore` (61mm: the next tube), `z0` (0), `z1` (1m), `line` (12mm: its lit end), `metal` (BoomTube) |
| `mount`, `head`, `last-tube` | the boom's own pieces | see the file |
| `petals` | three petals on a twelve-sided rim | `k` (1: a rim of 147 mm), `kz` (1: how far they reach), `face` (75mm) |
| `coupling` | the magnetic coupling | |

Materials: `BoomShell BoomTube BoomDark BoomField BoomMagnet`.

## `passage.forge`: the docking passage

+Z points out of the hull. Twelve-sided, in `boom.forge`'s materials, and it imports that file.

| Component | What | Params |
|---|---|---|
| `mating-ring` | the magnetic ring and petals, the same on both ships | `face` (0.2m: where its face is), `deep` (0.1m) |
| `foot` | the flare on the hull | `r` (0.66m), `top` (0.1m) |
| `cheek` | a pivot's rounded cheek with its hub, at x | `x` (0.63m), `r` (90mm), `half` (25mm), `to` (0.12m) |
| `gimbal-frame` | the frame between a pivot's two axes | `rin` (0.53m), `rout` (0.58m), `half` (45mm) |
| `passage-tube` | a tube with an inside | `r` (0.5m), `bore` (0.485m), `z0`, `z1`, `metal` |
| `hatch` | a dished door with dogs and a handwheel | `r` (0.355m) |
| `band` | one band of a twelve-sided surface | `r0`, `z0` to `r1`, `z1`, `metal` |

## `drive.forge`: fusion drives

+Z is forward, inboard is -X. Drawn at the medium size; `s` is the number of sides (8, 12 or 16).

| Component | What | Params |
|---|---|---|
| `torus-body`, `mirror-body`, `pulse-body` | the three drives | `s` (12), `coils` (3, 5) or `rows` (2) |
| `nozzle-body` | the field nozzle | `s` (12), `coils` (3) |
| `drive-ends` | the nose, throat and shadow plate they share | `s` |
| `field-coil` | a square magnet round the axis, lit on its aft face | `rin`, `rout`, `z0`, `z1`, `s`, `outside` (BoomDark), `open` (1: draw the winding inside) |
| `spine` | a long armoured block with sloped ends, lying at x = `r` | `r`, `z0`, `z1`, `wide` (half its width), `high`, `slope`, `metal` (HullLight) |
| `drive-band` | one band of the surface | `r0`, `z0` to `r1`, `z1`, `s`, `metal` |

Materials: `DriveCoil DrivePlasma`, and `boom.forge`'s.

## `fusion.forge`: the fusion kit

+Z is forward. For the blocks in `parts/fusion/`.

| Component | What | Params |
|---|---|---|
| `fusion-port` | the plasma port, its face at z = 0 looking along +Z | `jaws` (1: something joins on to it; 0: the plain one, at a block's origin), `iris` (1), `depth` (0.13m), `s` (12) |
| `fband` | one band of the surface | `r0`, `z0` to `r1`, `z1`, `s` (24), `metal` |
| `fpipe` | a straight pipe with open ends | `a`, `b`, `r` (30mm), `s` (6), `metal` |
| `cold-unit`, `control-unit`, `fuel-flask` | the service boxes, standing on z = 0 | |

Materials, one for each service: `FusionCoolant` (orange), `FusionCold` (teal, helium), `FusionWater` (blue), `FusionFuel` (pink), `FusionPower` (yellow), `FusionData` (violet). Also `FusionPlasma FusionStatus FusionLeaf FusionCoil`.

## `carriage.forge`: cages and sleds

+Z is the way out, and the port is at z = 0.

| Component | What | Params |
|---|---|---|
| `carriage-cage` | the fixed cage: a port frame, four rails, a rear frame | `bore` (0.40m, clear inside), `travel` (1.86m), `sled` (0.12m, its depth), `rail` (36mm) |
| `carriage-sled` | the block that slides in it | `bore`, `sled` |
| `carriage-frame` | a square frame round a hole | `w` (half the hole), `rim`, `deep`, `metal` |
| `square-band` | one band of a square tube | `w0`, `z0` to `w1`, `z1` (half-widths), `metal` |

## `weapons.forge`: finishes for guns

`bar`: a straight bar along Z. Params: `z0` (0), `z1` (1m), `x`, `y` (0), `w`, `h` (20mm), `chamfer` (0), `metal` (GunDark).

Materials: `GunArmor GunDark GunEdge GunSteel GunCoil GunMark PlasmaCore PlasmaHot ChargeLamp`.

## Adding to it

Put a component here once a second part needs it. Say in a comment where its origin is and which way it faces, give every param a default, and don't name a param after a common word such as `light` unless you are ready to quote it.
