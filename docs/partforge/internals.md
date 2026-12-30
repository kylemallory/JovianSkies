# How it works

For anyone changing the forge. It is C++20 and Qt 6 (Core and Gui), with no other dependencies.

```
.forge text --Lang--> statements --Build--> PartModel --Field, Mesher, Skin--> Built --> Export (files)
                                                                                     \-> Preview (picture) --> Window
```

| File | Job |
|---|---|
| `Lang` | The grammar, and evaluating values. It knows no statement by name |
| `Build` | What the statements mean. `Program` loads files; `Runner` runs one part; `meshPart` turns a `PartModel` into triangles |
| `Field` | Shapes as signed distance fields, and how they combine |
| `Mesher` | A field to a low-poly mesh |
| `Skin` | Turns and lofts, meshed directly |
| `Export` | `part.json`, `.obj`, `.mtl`; and reading an `.obj` for the sheet |
| `Preview` | The four-panel picture: a small software renderer with the game's surface model |
| `Window` | The preview window |

## Running a definition

A part is run from the top several times.

1. **Anchors.** `@name` may come before the thing that places it, so the part is run until every anchor stays put (at most seven runs).
2. **Inverse kinematics.** Each joint of the chain in turn swings the tip toward the target, and the anchors settle again. This repeats up to 60 times, or until the tip is within 0.01 mm.
3. **The final run** is strict: a name that is still unknown is an error.

`Args` reads a statement's settings. When it finishes, any setting nobody asked for is an error, which is how misspellings are caught.

## A body to a mesh

1. **Field.** Every shape gives a distance: negative inside, positive outside. Joining takes the smaller of two, and a blend rounds off the switch between them. `facet` mixes in a second field made of flat planes.
2. **Dual contouring** on a grid of `detail`. Each cell that the surface crosses gets a vertex where the planes of the crossings meet, so sharp edges stay sharp. A cell with two separate sheets of surface gets two vertices, which keeps thin gaps clean.
3. **Seams.** Triangles are split where a paint region's surface crosses them.
4. **Simplifying.** Edges are collapsed, cheapest first (quadric error). Each collapse is checked against the *field*, not the previous mesh, so errors don't add up. It is refused if it strays past `tolerance`, turns a face over, makes a sliver, or moves a seam off its line.
5. **Normals** come from the field, a little in from each corner. That is why few triangles still shade smoothly.

Bodies are meshed side by side. For a part over its budget, every body's tolerance is multiplied by 1.25 and simplified further, up to eight times.

The grid is limited to 90 million cells.

## The window

Building and drawing each have a thread of their own, so the window always answers. While you drag, only the three-quarter panel is redrawn, plainly; the full picture follows when you let go. If work is asked for faster than it can be done, only the latest request is kept.

## Adding things

**A shape:**
1. Write a `Field` in `Field.cpp`: `d()`, and a `box` that encloses it. The distance should be near true close to the surface; the mesher corrects small errors by the gradient.
2. Declare a `make...` function in `Field.h`.
3. In `Build.cpp`, add its name to `kShapes` and read its settings in `solidStatement`.
4. Add a test, an entry in [shapes.md](shapes.md), and an example in `showcase.forge`.

**A statement:** `Runner::statement` in `Build.cpp`. Read every setting before calling `done()`.

**A function:** the end of `eval` in `Lang.cpp`.

Keep the scope guard in mind: the forge makes one static part. Moving parts, textures and ship files belong elsewhere.

## Tests

`tests/test_forge.cpp`: `forge` covers the language, meshing, joints and export; `forge_parts` builds every definition in the folders under `parts/`, and fails on warnings and open meshes.

```sh
ctest --test-dir build -R forge
```

## The pictures on these pages

They come from `examples/showcase.forge` and `examples/floodlight.forge`. To renew one, make the sheet and crop its three-quarter panel:

```sh
./build/sj_partforge sheet tools/partforge/parts/examples/showcase.forge --angle 12,24 --panel 1400 --png show.png
```
