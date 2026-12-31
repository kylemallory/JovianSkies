# Part forge

`sj_partforge` turns a short written definition (a `.forge` file) into a finished part for the game: `part.json`, `.obj` meshes and `materials.mtl`. It is a general part builder: controls, displays, weapons, housings, structure, anything that is one part.

![The four-panel sheet for the tutorial's floodlight](images/sheet.png)

## Where to look

| Page | Read it when |
|---|---|
| [Designs](designs/) | you want the thinking behind a part: briefs, concept diagrams, decisions (made with the `part-design` skill) |
| [Tutorial](tutorial.md) | you are new: build the floodlight above in four steps |
| [The tool](tool.md) | you want the commands, options or preview window keys |
| [Language](language.md) | you need the rules: values, params, components, joints |
| [Shapes and surfaces](shapes.md) | you want to know what you can draw, and every setting |
| [Tuning](tuning.md) | a part has too many triangles, or is too smooth or too blocky |
| [Recipes](recipes.md) | you want patterns that worked, and the mistakes behind them |
| [Library](library.md) | you want bolts, buttons, housings and bulkheads already made |
| [Into the game](into-the-game.md) | the part is ready to mount on a ship |
| [Troubleshooting](troubleshooting.md) | you have an error message, or the result looks wrong |
| [How it works](internals.md) | you are changing the forge itself |
| [Parts wanted](parts-wanted.md) | you are looking for the next part to make |

## Quick start

```sh
cmake --build build --target sj_partforge
./build/sj_partforge preview tools/partforge/parts/examples/floodlight.forge
```

Drag to turn it, move a slider, and save the file in your editor to see it rebuild. Nothing is written until you press **Enter** (the part) or **P** (a picture).

A whole definition can be this small:

```forge
part "examples/knob" {
  name "Knob"; category cockpit
  param r=12mm
  slider "r" min=6mm max=20mm
  turn Dark sides=16 { point 0 0; point (r) 0; point (r * 0.9) 14mm; point 0 16mm }
  block Cyan size=(1.5mm, 8mm, 1mm) at=(0, 5mm, 15mm)
}
```

## The ideas behind it

- **The definition is the source.** The `.obj` is output. Change the `.forge` file and rebuild; don't edit the mesh.
- **Low-poly on purpose.** A part has a triangle budget, and one number scales all of it.
- **Two ways to make a surface.** A *body* is sculpted: shapes flow into each other. *Turns, lofts and blocks* are drawn directly: cheaper, with exact edges. Most good parts use both.
- **Static output.** Joints and inverse kinematics are there to pose a part while you design it. The pose is baked in, and nothing about them is exported.
- **Parts are made of components.** They nest, take parameters and can be imported, so a bolt or a bulkhead is written once.

## When to use something else

| Tool | Best for |
|---|---|
| `sj_partforge` | one part, designed by hand, with blended or repeated forms and settings to tune |
| `sj_partgen` | the built-in ships' code-written parts and ship files |
| Blender | freehand sculpting, or painted textures (see [ship-parts.md](../ship-parts.md)) |

The forge doesn't make textures, animation, or ship files.

## Files

- `tools/partforge/`: the tool.
- `tools/partforge/parts/`: the definitions. `lib/` holds components to import; the other folders hold parts, named as in `assets/parts/`.
- `parts/examples/`: `floodlight` (the tutorial), `showcase` (one of everything; the pictures on these pages), `landing-leg` (joints and inverse kinematics), `resupply-boom` and `docking-passage` (mechanisms with a slider for every joint).
- `tests/test_forge.cpp`: builds every definition one folder below `parts/`, so the examples can't go stale.
