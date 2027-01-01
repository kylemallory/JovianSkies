# Ship parts and assemblies

How ships are described, and how to make or change parts in Blender. The design reasons and scope limits are in `design-notes.md` ("Ships assembled from components").

## Files

```
assets/
  palette.json                      shared materials
  parts/<family>/<component>/       one component (a "part"): everything it needs, in one folder
      part.json                     what it is, its geometry, sockets and specs
      mesh.obj                      its mesh (mesh.exterior.obj / mesh.interior.obj for view-only pieces)
      *.mtl, *.png                  its own materials and textures (optional)
      palette.mtl                   the palette, so Blender shows the right colours (generated)
  parts/<ship>/<component>/         a component made for one ship
  ships/<id>.ship.json              one ship: which parts, where, and how they move
  ships/skins/*.png                 skin textures
```

A part's id is its folder under `parts/`, e.g. `weapons/coil-gun`.
- **Shared components** live in family folders: `cockpit/`, `weapons/`, `thruster/`, `rcs/`, `fuel/`, `cooling/`, `shields/`, `power/`, `sensors/`, `docking/`.
- **Ships can be built from shapes alone:** the SJ-7 Elara's parts (`parts/elara/`) are all lathes, boxes and toruses, with no meshes.
- **Components made for one ship** live under its name, e.g. `metis/crescent-arm`.
- **Complex components keep every piece together:** the gimbal cockpit is `cockpit/gimbal/` (pod, interior, outer-ring, yaw-yoke, yoke-post, sight-ring). A ship still mounts each piece as its own node; mounting a whole folder as one component is a later step.
- The older flat layout (`<family>/<name>.part.json`) still loads, for community content.

The game embeds `assets/` when it is built. To try changes without rebuilding, run:

```
jovian-skies --assets assets --hangar --ship <id>      # view it
jovian-skies --assets assets --check-assets            # validate everything, print each ship's flight figures, and exit
jovian-skies --assets assets --profile-sheet ships.png # every ship to scale, side and top (--px-per-m, default 100)
```

`--check-assets` prints `CLIPS:` lines for parts that pass through each other (at rest, or anywhere in their joints' travel; a part and the one it's mounted on are not counted), and each ship's full mass, acceleration, turn rate and where its thrust line passes the centre of mass, full and dry. Keep that miss under about 5 cm (move the drive's socket), or the drive turns the ship as it burns. Add `--local-assets <dir>` to check a local ship.

**Local folders** add ships and parts without touching `assets/`. A local folder has the same layout (`parts/`, `ships/`; no palette) and is laid over the built-in library: a part or ship with an id that's already loaded replaces it, and new ships can use the built-in parts. Skin textures are found beside the ship file, so copy `ships/skins/` too if a ship uses them.

- `<app data>/local-assets/` is always added when it exists (Linux: `~/.local/share/JovianSkies/Jovian Skies/local-assets/`).
- `--local-assets <dir>` adds more (repeatable), e.g. the repository's git-ignored `local-assets/`.
- A changed copy of a built-in ship has a different fingerprint, so it's a different hull to everyone else.

**Community ships.** Fly a local ship in a shared game and the host is sent it (the ship file, its part folders and its textures). The host checks it fits the budgets and builds to the same figures, and its player approves it (`net.approve <n>`; `net.ship_approval auto` approves anything within budgets). Until then you fly the Metis; after, your ship from the next respawn. Other players get it from the host and keep it in `<app data>/ship-cache/`. File and folder names in a ship must be plain (letters, digits, `_`, `.`, `-`) to be sent.

## Axes and units

- Units are metres.
- Ship frame: +Z forward (the thrust direction), +Y up (dorsal), +X left. It is right-handed.
- Every part has its own origin, which should be its attach point. Sockets and nodes are placed relative to it.

**In Blender:**
- Model with the nose toward −Y, so it faces you in Front view (numpad 1), and up as +Z.
- Export OBJ with the default axes (Forward −Z, Up Y). Include normals and UVs. Apply modifiers.

## Materials and skins

- **Palette names.** A `usemtl` name that matches a palette entry (`Hull`, `Armor`, `Gold`, `Copper`, `Glass`, …) uses the shared palette. Name your Blender materials after them to stay consistent with the other ships.
- **Your own materials.** Any other name must be defined in the part's `.mtl`, which Blender writes next to the OBJ:
  - `Kd`: base colour.
  - `Pr` / `Pm`: roughness and metalness. Turn on Blender's "PBR extensions" in the OBJ exporter. Without them, roughness comes from `Ns`.
  - `Ke`: emission.
  - `map_Kd`: an albedo texture. It multiplies `Kd`, so a white `Kd` shows the texture as painted.
  - Inside the game the material is named `<part id>/<name>`, e.g. `acme/wing/ScorchedPaint`.
- **See-through materials.** `opacity` in `palette.json` is the share of the light behind a pane that it blocks: `Glass` 0.35, `TintedGlass` 0.9 (light, not looks: blocking 90% of the light looks about 65% opaque). Leave it out for a solid material. Only palette materials can be see-through.
- **Canopy glass.** It is drawn only from outside (from the seat you look through it). Put glass in a separate OBJ and mark that piece `"visible": "exterior"`.
- **Cockpit screens.** `Display0`–`Display15` are live screens; the ship file's `"screens"` say which is which (below). Their UVs map the screen image (0..1). Interior-only geometry uses `"visible": "interior"`.
- **Skins** are declared per ship. Each one swaps materials and can define new ones with textures:

```json
"skins": [
  {"id": "worn", "name": "Battle-worn",
   "materials": [{"name": "HullWorn", "color": "#5d636b", "metal": 0.35, "rough": 0.7, "texture": "skins/wear.png"}],
   "swap": {"Hull": "HullWorn", "acme/wing/ScorchedPaint": "HullWorn"}}
]
```

Swap keys are a material's full name or its short name (`ScorchedPaint`). Texture paths are relative to the file that names them. The hangar's S key cycles skins.

## Part file

```json
{
  "format": "sj-part/1",
  "id": "weapons/coil-gun",
  "name": "Coilgun",
  "category": "weapon",
  "attach": "weapon.coilgun",
  "description": "What it is and does, for the hangar and, later, the workshop.",
  "specs": {"mass_kg": 750, "rounds": 24},
  "geometry": [
    {"mesh": "coilgun.obj"},
    {"mesh": "coilgun.exterior.obj", "visible": "exterior"},
    {"shape": "torus", "material": "Copper", "R": 0.15, "r": 0.04, "pos": [0, 0, 1.2]}
  ],
  "sockets": [{"id": "muzzle", "type": "muzzle", "pos": [0, 0, 3.0]}]
}
```

- `specs` holds the part's figures. The standard keys below are read to build the ship's flight model (`buildShipSpec`, `src/assets/ShipSpecBuild.cpp`). Other keys are declared only.

**Part specs read by the flight model:**

| key | on | meaning |
|---|---|---|
| `mass_kg` | every part with geometry | structure mass. Placed at the centre of the part's bounding box, with a solid box's moments. Use `0` for visual-only parts. |
| `capacity_kg` | tanks | water it holds. All tanks drain evenly; the ship's propellant is their total plus the cockpit jacket. |
| `jacket_water_kg` | the cockpit | water around the pod (radiation shielding), filled first and drained last |
| `jet_power_W` | fusion drives or a reactor | adds to the ship's jet power (thrust = 2 × power ÷ exhaust velocity) |
| `nozzle: true` | magnetic nozzles | a drive exit: thrust pushes along the part's +Z from its origin |
| `nozzles`, `thrust_N_each`, `exhaust_velocity_m_s` | RCS blocks | up to five nozzles 0.2 m out (up, down, outboard +X, fore, aft); mirroring the node flips outboard |
| `rate_hz`, `bolt_speed_km_s`, `life_s`, `waste_W` | plasma repeaters | fired from the `muzzle` socket |
| `slug_kg`, `muzzle_velocity_km_s`, `rounds`, `recharge_s`, `heat_J`, `life_s` | coilguns | fired from the `muzzle` socket; slugs left add mass |
| `rejection_W` | radiators | heat rejected when fully deployed (scaled by `radiator.extension`) |
| `port: "dock"`, `"fuel"` or `"fuel-supply"` | docking collars, fuel probes, booms and hoses | a port at the `face` socket (or the origin), facing the part's +Z. `fuel` takes water in (every flyable hull has one); `fuel-supply` gives it, with `reach_m` (the line's length) and `transfer_kg_s` (water per second). Ports on moving parts are measured in the working pose (every non-`control.` channel at its maximum: the boom lowered). |

The hull for hits and contact is each part's exterior bounding box. Parts on joints driven by `radiator.extension` move with it, for the mass model.
- `attach` is the socket type this part fits. Mounting a part on a socket of a different type is a warning, not an error. A real compatibility matrix comes with the workshop.

**Geometry pieces.** Each piece is either `"mesh": "<file>.obj"` or `"shape": "<type>"`. Optional fields:

- A transform (see below).
- `"material"`: required for shapes; for meshes it overrides every `usemtl`.
- `"visible"`: `always` (default), `exterior`, `interior`, `first-person` or `pilot`.
  - `interior`: from the seat, and from outside when close enough to see in through the glass.
  - `first-person`: from the seat only (the pilot's arms).
  - `pilot`: only in the hangar and for your own ship in the chase view (the whole pilot). It is never drawn with the arms.

**Shapes (the shape library):**

| shape | parameters (defaults) |
|---|---|
| `box` | `size: [x, y, z]` |
| `cylinder` | `r` or `r0` (at −Z) and `r1` (at +Z), `length`, `segments` (24), `caps` (true). Along Z, centred. |
| `sphere` | `r`, `segments` (24), `rings` (12) |
| `torus` | `R`, `r`, `sides` (8), `segments` (32), `arc` (360, degrees). In the XY plane, around Z. |
| `quad` | `size: [width, depth]`, facing +Y |
| `annulus` | `rIn`, `rOut`, `segments` (48). XY plane. |
| `lathe` | `profile: [[radius, z], …]`, `segments` (24), `phiStart` and `phiLength` (degrees), `flat` (faceted shading) |

## Ship file

```json
{
  "format": "sj-ship/1",
  "id": "metis",
  "name": "SJ-2 Metis",
  "class": "Gimballed-pod fighter",
  "flyable": true,
  "description": "...",
  "channels": [{"name": "radiator.extension", "min": 0, "max": 1, "default": 1, "note": "0 stowed, 1 deployed"}],
  "skins": [],
  "nodes": [
    {"id": "body"},
    {"id": "arm_R", "parent": "body", "part": "metis/crescent-arm", "mirror": "x"},
    {"id": "coilgun_R", "parent": "arm_R", "part": "weapons/coil-gun", "socket": "coilgun"},
    {"id": "collector_R", "parent": "radiator_R", "part": "cooling/droplet-collector", "socket": "deploy",
     "joint": {"type": "prismatic", "axis": [1, 0, 0], "channel": "radiator.extension", "scale": 4.5, "min": 0, "max": 4.5}}
  ],
  "screens": [
    {"id": "cockpit.left", "display": 0, "size": [512, 320], "task": "systems"},
    {"id": "cockpit.top", "display": 3, "size": [1024, 192], "task": "status"}
  ]
}
```

- Exactly one node has no `parent`; it is the root, at the ship origin.
- `socket` places the node at a socket of its parent's part. The node's own transform is then an offset from that socket.
- Without a socket, the transform is relative to the parent node.
- A node without `part` is just a frame, for example an extra gimbal axis.
- `visible` on a node applies to its part and everything below it.

**Ship specs.** A ship's own `specs` (length, stated masses) are declared only, except `cargo_water_kg`: the part of its tanks' water it can give to others through a `fuel-supply` port (the Carme 18 t, the depot 72 t). What's left is its own propellant.

**Flight.** How the whole ship flies, for what isn't a part's figure (all optional except `cockpit`; defaults are the Metis's):

```json
"flight": {
  "control": "gimbal",            // gimbal (aim the pod; the body swings the drives), fixed (aim the hull) or turret;
                                  // or station: a supplier that never flies (the depot): no drives, cockpit or RCS needed, not offered as a hull
  "gimbal_root": "gimbal_outer",  // gimbal only: everything under this node rides the gimbal (mass, not body inertia)
  "cockpit": "pod",               // the cockpit node: carries the jacket, sets the pod size
  "eye": [0, 0, 0],               // pilot's eye, cockpit frame
  "g_limits": {"x_pos": 9, "x_neg": 4, "z_pos": 5, "z_neg": 2.5, "y": 3},
  "heat_capacity_J": 4e9, "waste_idle_W": 2e6, "waste_drive_W": 15e6, "body_reject_W": 4e5,
  "tvc_lever": 0.23, "roll_lever": 0.17,                 // N m of thrust-vector torque per N of thrust
  "pod_rate_deg_s": 300, "pod_accel_deg_s2": 1500, "body_rate_max_deg_s": 200, "align_tolerance_deg": 5,
  "coilgun_align_deg": 0.7, "coilgun_timeout_s": 4,
  "resupply_boom": {"stowed": {"boom.base_bend": -90}, "out": {"boom.base_bend": 90, "boom.extension": 0.8}}
                                  // the resupply boom's poses by channel (unnamed channels: their default): stowed, and out
                                  // (a fighter's straight ahead, a supplier's presented)
}
```

`sj_asset_tests` prints every ship's resulting mass, propellant, drives, RCS, guns and ports, and what each one lacks.

**Screens.** Each entry is a surface a display task can be drawn on (see "Displays are tasks drawn on surfaces" in the design notes):

- `id`: the surface's name (`surface.list`, `display.assign`).
- `display`: the material `Display<n>` (0–15) whose pieces show it. Two screens can't share one.
- `size`: texture pixels, `[width, height]` (default 512 × 320). Match the quad's aspect.
- `task`: the display task shown by default (`display.tasks` lists them).
- `transparent`: glass. Its light adds to what's behind it, instead of replacing it.
- `power` (`on`, `off` or `hidden`; default `on`): the screen's state at start. Off shows "OFFLINE" and runs no task; hidden is a dark, unpowered screen. Players change it with `surface.power`.
- `opacity` (0–1, default 1) and `brightness` (0–4, default 1): how the finished image is laid down. Below full opacity, an opaque screen shows its own material through the image; on glass, both scale the light it adds. The player can change them with `surface.set`.

**Joints.** A node's joint moves it, and everything below it, relative to its parent:

| type | what it does | joint value |
|---|---|---|
| `fixed` | nothing (the default) | — |
| `revolute` | rotates about `axis` through `pivot` | degrees |
| `prismatic` | slides along `axis` | metres |
| `stretch` | scales along `axis`, which must be X, Y or Z (telescoping struts) | factor |

- **Value:** joint value = channel × `scale` + `offset`, clamped to `min`/`max`. For example, a fin that folds 75° down when stowed uses `"scale": 75, "offset": -75`.
- **Channels** are the ship's named inputs. The game sets them (Metis: `gimbal.pitch`, `gimbal.yaw`, `gimbal.roll`, `radiator.extension`), and the hangar sweeps them through `min`–`max`.
- **The resupply boom:** `boom.base_swivel`, `boom.base_bend`, `boom.extension`, `boom.tip_swivel`, `boom.tip_bend` and `boom.tip_roll` pose it (the chain is in `docs/partforge/into-the-game.md`, "The resupply boom"). The game copies the chain from the coupling (a part with `port` and `boom_max_m` in its specs) back to the first joint not on a `boom.*` channel, and moves it to aim the coupling. A coupling with port `fuel` is a receiver's boom; `fuel-supply`, a supplier's. Give the channels limits that keep the boom off the hull (the Metis's swivel is ±60°).
  - **On a carriage:** mount the boom on a `carriage/` sled whose prismatic joint is on channel `boom.carriage` (0 in the hull, 1 out; the chain is in `docs/partforge/into-the-game.md`, "The carriage"). The game slides it fully out before the boom leaves its stowed pose, and back only once the boom is stowed, and aims the boom from the carriage's out position. Stow the boom straight down the bay (`stowed` all 0). Without one, the boom is mounted on the hull and moves at once.
- **Cockpit controls:** `control.pitch`, `control.roll` and `control.yaw` (−1..1) are the flight computer's commanded turn of the pilot's frame (the pod, or the hull with a fixed cockpit) over its top rate; `control.throttle` (0..1) is the main drive's throttle. They move the stick and throttle (see `docs/partforge/into-the-game.md`, "Controls that move"), on autopilot too. `cockpit.hold_controls "p r y t"` holds them still for checking.
- **Declared constraints:** `maxRate`, `maxTorque` (revolute) or `maxForce`, `stiffness` and `damping` (for torsion). They are recorded but not simulated yet.

**How it is drawn.** Everything fixed to the root, or to the same moving node, is merged into one mesh per material, so a ship is only a few draw calls. Each moving node starts its own merged group.

**Transforms**, used by pieces, sockets and nodes. All fields are optional:

| field | meaning |
|---|---|
| `pos` | `[x, y, z]` metres |
| `rot` | `[x, y, z]` degrees, applied about X, then Y, then Z |
| `dir` | `[x, y, z]`: points the local +Z this way (instead of `rot`) |
| `scale` | a number or `[x, y, z]` |
| `mirror` | `"x"`, `"y"` or `"z"`: mirrors in the local frame first (left and right copies of one part) |

**Components.** `"components"` is the ship map: what the SHIP screen draws, and what the damage milestone will point at. Each entry:

```json
{ "id": "core_L", "kind": "core", "nodes": ["nacelle_L"], "damageable": true,
  "outline": [ [[x, z], [x, z], ...], [[x, z], ...] ] }
```

- `id`: unique and stable. Damage state will be keyed by it, over the network too.
- `kind`: `drive`, `core`, `shield`, `tank`, `radiator`, `rcs`, `gun`, `gimbal`, `cockpit`, `life_support`, `boom` or `structure`.
- `nodes`: the assembly nodes that belong to it; each must exist. Hits come from these, never from the outline.
- `damageable`: it can take damage. It then needs `nodes` and an `outline`.
- `outline`: closed loops of `[x, z]` in the body frame (metres), seen from above, nose up. A component's loops are filled together as one even-odd path, so inner loops are openings. Components are drawn in the order listed, lowest first. Outlines are drawn for legibility: parts that hide each other from above may be moved apart or narrowed, and the radiators drawn short.
- **What moves:** the hull holds still. Components under the gimbal (or turret) turn in the map's plane to their heading and move to where their first node is. The boom is always drawn where it stows.
- The map is per ship, written by the ship's generator (the Metis's: `docs/partforge/designs/metis-2/4-refined/ship.py`). Hulls without one get the older diagram.

**Shots.** `"shots"` lists the hangar's close-up views of the ship, in order. Players step through them with Page Down / Page Up or 1–9; `hangar.shot <next|prev|n|id>` does the same from the console. Each shot fades in, eases from its `from` camera to its `to` camera over `seconds`, and holds there. In the hangar the lights and the exposure are fixed, so every shot is lit the same way.

```json
"shots": [
  {"id": "cockpit", "name": "Into the pod", "from": {"yaw": 0, "pitch": 4, "dist": 7, "look": "pod"},
   "to": {"yaw": -18, "pitch": 8, "dist": 2.6, "look": "pod"}, "seconds": 4},
  {"id": "gun", "name": "Coil lance", "from": {"yaw": -110, "pitch": 15, "dist": 3.5, "look": "coilgun_L"}}
]
```

| field | meaning |
|---|---|
| `id`, `name` | the shot's id (unique in the ship) and the name the hangar shows (default: the id) |
| `from` | the camera at the start |
| `to` | the camera at the end (optional: without it the shot holds still) |
| `seconds` | how long the move takes, 0–20 (default 3 when there is a `to`) |

A camera:

| field | meaning |
|---|---|
| `yaw` | degrees round the ship: 0 = from dead ahead, 90 = from its right, 180 = from behind |
| `pitch` | degrees, −89 to 89: positive looks down from above |
| `dist` | metres from the point looked at, 0.3–400 |
| `look` | what the camera looks at: a node id (its origin at rest, so the shot follows the part), `"eye"` (the pilot's eye), or `[x, y, z]` in the ship's frame. Default: the ship's origin |

To write one, open the hangar and use the console:
- `hangar.nodes` lists the nodes and where each sits.
- `hangar.camera <yaw> <pitch> <dist> [x y z | eye | node]` places the camera.
- `hangar.camera.print` prints the camera as JSON for a shot.
- `hangar.shots` lists the ship's shots.

## The generator

`sj_partgen` wrote the built-in ships from code (`tools/partgen`). It keeps existing files unless given `--force`, so a re-run will not undo Blender edits. After hand-editing a part, treat the files as the source and stop regenerating that ship.

`sj_partforge` builds single parts from written definitions, with blended and swept forms: see [partforge/](partforge/README.md).
