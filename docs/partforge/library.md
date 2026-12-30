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

+Z runs along the boom. The supply line is the hinge: each pivot is a `cross` between two `loop`s of pipe, with both axes through the origin. `k=1` is the tip's size, a 50 mm bore.

| Component | What | Params |
|---|---|---|
| `loop` | pipe from the yaw swivel round to the axis behind the pivot. Turn it `(0, 180, 90)` for the other half | `k` (1), `tail` (17mm: straight pipe at its end) |
| `cross` | the elbow between the two swivels | `k` (1) |
| `swivel` | half a swivel: a ring round the pipe | `k` (1), `r` (38mm), `l` (10mm), `metal` (BoomPin) |
| `tube` | a telescoping tube with its collar | `r` (70mm), `bore` (61mm: the next tube), `z0` (0), `z1` (1m), `ring` (40mm), `lip` (6mm), `mark` (0: no painted band), `sides` (16) |
| `mount`, `stow-arm`, `head`, `last-tube`, `tip-fork` | the boom's own pieces | see the file |
| `coupling` | the magnetic coupling | |

Materials: `BoomTube BoomCollar BoomFork BoomPin BoomMark BoomMagnet`.

## `weapons.forge`: finishes for guns

`bar`: a straight bar along Z. Params: `z0` (0), `z1` (1m), `x`, `y` (0), `w`, `h` (20mm), `chamfer` (0), `metal` (GunDark).

Materials: `GunArmor GunDark GunEdge GunSteel GunCoil GunMark PlasmaCore PlasmaHot ChargeLamp`.

## Adding to it

Put a component here once a second part needs it. Say in a comment where its origin is and which way it faces, give every param a default, and don't name a param after a common word such as `light` unless you are ready to quote it.
