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
- **Shared components** live in family folders: `cockpit/`, `weapons/`, `thruster/`, `rcs/`, `fuel/`, `cooling/`, `shields/`, `power/`, `sensors/`.
- **Components made for one ship** live under its name, e.g. `metis/crescent-arm`.
- **Complex components keep every piece together:** the gimbal cockpit is `cockpit/gimbal/` (pod, interior, outer-ring, yaw-yoke, yoke-post, sight-ring). A ship still mounts each piece as its own node; mounting a whole folder as one component is a later step.
- The older flat layout (`<family>/<name>.part.json`) still loads, for community content.

The game embeds `assets/` when it is built. To try changes without rebuilding, run:

```
jovian-skies --assets assets --hangar --ship <id>      # view it
jovian-skies --assets assets --check-assets            # validate everything and exit
```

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
- **Glass.** It is drawn only from outside (from the seat you look through it). Put glass in a separate OBJ and mark that piece `"visible": "exterior"`.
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

- `specs` is free-form and declared only. Nothing reads it yet except the hangar's mass total (`mass_kg`).
- `attach` is the socket type this part fits. Mounting a part on a socket of a different type is a warning, not an error. A real compatibility matrix comes with the workshop.

**Geometry pieces.** Each piece is either `"mesh": "<file>.obj"` or `"shape": "<type>"`. Optional fields:

- A transform (see below).
- `"material"`: required for shapes; for meshes it overrides every `usemtl`.
- `"visible"`: `always` (default), `exterior` or `interior`.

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

## The generator

`sj_partgen` wrote the built-in ships from code (`tools/partgen`). It keeps existing files unless given `--force`, so a re-run will not undo Blender edits. After hand-editing a part, treat the files as the source and stop regenerating that ship.
