# Part forge

`sj_partforge` turns a written definition (`.forge`) into a finished part: `part.json`, `.obj` meshes and `materials.mtl`, as in `ship-parts.md`. It is a general part builder: controls, housings, structure, anything. It is separate from `sj_partgen`, which still writes the built-in ships.

```sh
./build/sj_partforge preview tools/partforge/parts/cockpit/side-stick.forge   # a window with sliders; exports on approval
./build/sj_partforge sheet   <file> --png sheet.png [--wire]                  # the same four-panel sheet, straight to a file
./build/sj_partforge build   <file> --out assets                              # writes assets/parts/<id>/
./build/sj_partforge check   <file>                                           # triangle counts, accuracy, joints
```

`build` and the window's Export keep any file that differs from what they would write, unless given `--force`. The game embeds `assets/`, so rebuild it afterwards.

## The preview window

Four panels: front, left, back and three-quarter. It reloads when a source file is saved.

- **Drag** turns the three-quarter view; the **wheel** zooms. **W** shows the triangles, **Tab** goes to the file's next part.
- **P** exports the sheet as a PNG. **Enter** exports the part to `--out`.
- **Sliders**: Density, Budget, Facets, then the params the part offers (`slider`). They don't change the definition: **C** copies the settings as lines to paste into the part. Exports use them.

## Tuning the triangles

| Control | In the file | Command line | What it does |
|---|---|---|---|
| Density | `density 1` | `--density 0.5` | Scales every surface: bodies' tolerances, and the sides of turns and lofts. 1 is as drawn. |
| Budget | `triangles 1700` | `--triangles 1000` | A ceiling. Bodies are loosened together until the part fits, up to about six times; then it warns. The file's figure scales with density. |
| One body | `tolerance=0.3mm` | | How far the mesh may stray from the true shape. |
| One turn or loft | `sides=12 steps=2` | | Drawn directly, so exact. `fixed=1` ignores density. |

Density isn't quite proportional: blocks, screens and small round things have a floor. The side-stick without a budget is 1,112 triangles at 0.25, 1,402 at 0.5, 2,262 at 1 and 4,210 at 2. To go lower, leave fittings out, as its `fine=0` does.

## Smooth or blocky

`facet 0` is smooth, as drawn; `facet 1` is cut in flat planes. It changes the form, not only the shading: sweeps become eight-sided facets from key to key, fillets and roundings become chamfers, and edges shade sharp. Values between blend the two. `--facet` or the Facets slider overrides the part's, and `facet=` on one body, turn or loft overrides it there.

With facets, each sweep key makes an edge, so fewer keys give larger, calmer planes. Cylinders and tori stay round. Faceted bodies take longer to build (the side-stick about twice as long).

## The language

A statement is `name values... key=value... { children }`. Statements end at a line break or `;`. `#` starts a comment.

- Lengths are metres: `12mm`, `3cm`, `0.4m`. Angles are degrees. Vectors are `(x, y, z)`; `v.x` takes a component.
- Arithmetic goes in parentheses: `size=(r * 2)`. Functions: `sin cos tan atan2 sqrt abs floor min max lerp if`.
- A word that isn't a variable is text. Quote text that matches a variable's name.
- Axes: +Z forward, +Y up, +X left. The pilot looks along +Z.

**In a file:** `import "path"`, `let a=1`, `material Name color="#25282c" metal=0.2 rough=0.5 [emissive="#fff" glow=1]`, `component name { }`, `part "folder/name" { }`. Materials come from the file or `assets/palette.json`.

**About a part:** `name`, `category`, `attach`, `description`, `spec key=value`, `density`, `triangles`, `slider "param" min= max= [step=]`.

**Structure**, in parts and components:

| Statement | Use |
|---|---|
| `param a=1` | An input, with its default. `--set a=2` overrides a part's. |
| `let`, `if (cond) { }`, `repeat n as=i { }` | Variables, choices, copies |
| `group at= rot= dir= scale=` | Places its children. `rot` is about X, then Y, then Z; `dir` points their +Z. |
| `mirror x { }` | The children, and their mirror image |
| `use component param=value as=name { }` | A nested definition. What is in `{ }` goes where the component says `children`. |
| `anchor name at=` | A named point, used as `@name`, or `@instance.name` |
| `joint name at= axis= min= max= rest= { }` | A bone: hinge, slide or ball. `--pose name=20` poses it. |
| `ik tip=@name target= joints=2` | Turns the joints above the tip so that it reaches the target |
| `socket name type= at= rot=` | Where another part attaches |

Joints and IK exist only in the definition. The mesh is baked in its pose, and nothing about them is exported.

**Surfaces:**

| Statement | Use for |
|---|---|
| `body Material detail= tolerance= { shapes }` | Sculpted, blended forms |
| `turn Material sides= { point radius height ... }` | Round things: knobs, flanges, nozzles |
| `loft Material sides= { key at= size= ... }` | Boxy housings, blades, bellows: a section carried through keys |
| `block Material size= chamfer=` | Plates, keys, ribs |
| `screen n size=(w, h) corner=` | Glass showing `Display<n>`, facing −Z |

`inside=1` on a turn or loft faces it inward (a well, a bore). `visible=exterior` or `interior` puts a surface in that mesh.

**Shapes in a body:** `box sphere ellipsoid cylinder capsule torus plane extrude revolve sweep`.

- Each joins what came before. `blend=8mm` fillets the join and `bevel=8mm` chamfers it.
- `cut { }` and `common { }` subtract and intersect, with the same `blend=` and `bevel=`.
- `sweep { key at= size= ... }` runs a spline through its keys. `size` is a radius, (side, up) or (side, front, back); `power` goes from round (2) to boxy (6).
- `paint Material { shapes }` gives the surface inside the shapes another material; `raise=` lifts it.
- `up=` on a sweep or loft says which way the section's front faces (+Z unless given). It must stand clear of the path.
- `groove`, `offset` and `shell` cut a line, grow the form and hollow it.

Use a `body` where forms flow together. Use a `loft`, `turn` or `block` for anything with long straight edges: it costs fewer triangles and the edges stay exact.

## How a body becomes a mesh

The shapes make a signed distance field. Dual contouring on a grid of `detail` keeps its edges sharp. Paint lines are cut in, then edges are collapsed for as long as the result stays within `tolerance` of the field. Normals come from the field, so few triangles still shade smoothly. `check` prints the worst error measured.

`detail` should be under half of the smallest feature.

## Files

`tools/partforge/`: `Lang` (parser), `Build` (statements to parts), `Field` (shapes), `Mesher` (bodies), `Skin` (turns, lofts), `Export`, `Preview` (the sheet), `Window`. Definitions are in `parts/`: `lib/` holds components to import, `cockpit/` the side-stick, throttle, displays, bulkheads and wall frames, `himalia/` the barrel shroud, `weapons/` the plasma claw and coil lance, `examples/` a landing leg with IK. Tests: `tests/test_forge.cpp`, which also builds every definition in `parts/`.
