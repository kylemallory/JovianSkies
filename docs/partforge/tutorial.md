# Tutorial: a floodlight

You will build a work light on a tilting yoke. The finished file is `tools/partforge/parts/examples/floodlight.forge`; type it in yourself or read along.

![The four steps](images/steps.png)

Axes: **+Z is forward, +Y is up, +X is left**. The pilot looks along +Z. Lengths are metres unless you write a unit, so write `mm`.

## 1. The base: a body

Make `tools/partforge/parts/examples/my-light.forge`:

```forge
import "../lib/controls.forge"

part "examples/my-light" {
  name "Floodlight"
  category structure
  facet 0.6
  triangles 1500

  body Armor name=base detail=3mm tolerance=0.6mm {
    box size=(150mm, 14mm, 110mm) at=(0, 7mm, 0) round=5mm
    cylinder r=24mm length=40mm at=(0, 25mm, 0) dir=(0, 1, 0) blend=14mm
    cut { plane dir=(0, 1, 0) }
  }
}
```

Open it, and leave the window open: it rebuilds each time you save.

```sh
./build/sj_partforge preview tools/partforge/parts/examples/my-light.forge
```

- `Armor` is a material from the game's palette.
- Shapes in a `body` join as they come. `blend=14mm` gives the post a fillet where it meets the plate.
- Shapes are centred on `at=`, and those with an axis lie along +Z. `dir=(0, 1, 0)` stands the post up.
- A blend adds material wherever two surfaces are close, so it also swells the plate's underside. The `cut` with a `plane` slices that flat.
- `detail` is the size of the smallest thing kept. `tolerance` is how far the triangles may stray.

## 2. The yoke: direct surfaces

Add this inside the part, after the body:

```forge
  mirror x { mirror z { use bolt at=(60mm, 13mm, 40mm) dir=(0, 1, 0) r=6mm height=5mm } }

  block Frame name=cross size=(196mm, 16mm, 36mm) at=(0, 52mm, 0) chamfer=4mm
  mirror x {
    loft Frame name=arm sides=8 corner=4mm steps=1 up=(0, 0, 1) {
      key at=(92mm, 46mm, 0) size=(7mm, 18mm)
      key at=(92mm, 182mm, 0) size=(7mm, 14mm)
    }
    use bolt at=(99mm, 172mm, 0) dir=(1, 0, 0) r=10mm height=7mm
  }
```

- `mirror x { }` makes its contents twice. Two of them, nested, make four bolts.
- `use bolt` places a component from the imported library, with its own values for `r` and `height`.
- Straight, hard-edged things don't need a body. A `block` is a box; a `loft` carries a section from key to key. A `size` in a key is *half* the width, measured from the middle.

## 3. The head: a component on a joint

A component goes outside the part, at the end of the file:

```forge
component lamp-head {
  param r=72mm fins=6
  body Armor name=housing detail=3mm tolerance=0.6mm {
    revolve { point 0 -58mm; point (r * 0.6) -58mm; point (r) -10mm; point (r + 6mm) 58mm; point 0 58mm }
    mirror x { cylinder r=17mm length=14mm at=(r + 5mm, 0, 0) dir=(1, 0, 0) blend=8mm }
    cut bevel=3mm { cylinder r=(r - 4mm) length=40mm at=(0, 0, 60mm) }
    paint Dark { cylinder r=(r - 3mm) length=30mm at=(0, 0, 50mm) }
  }
  turn LampGlass name=glass sides=16 open=1 { point (r - 5mm) 46mm; point (r * 0.5) 51mm; point 0 53mm }
  repeat (fins) as=i {
    block Tungsten name=fin size=(3mm, 84mm, 26mm) at=((i - (fins - 1) / 2) * 13mm, 0, -66mm)
  }
}
```

Its glass is a material of our own. Put this under the `import`:

```forge
material LampGlass color="#1a1712" metal=0 rough=0.3 emissive="#ffe2b0" glow=1.4
```

Then hang the head on a joint, inside the part:

```forge
  joint head at=(0, 172mm, 0) axis=(1, 0, 0) min=-80 max=30 rest=-20 {
    use lamp-head fins=6
    socket beam type="light" at=(0, 0, 62mm)
  }
```

- `revolve` turns an outline of `radius height` points about Z.
- `cut` takes its shapes away, and `bevel=3mm` chamfers the edge that leaves.
- `paint` changes the material of the surface inside its shapes. The lamp's bowl is dark, with no extra parts.
- Arithmetic goes in parentheses: `(r - 4mm)`.
- Everything in the `joint` turns with it, the socket too. A turn about +X is positive when the nose goes down, so -20 looks up.
- `repeat (fins) as=i` counts `i` from 0. `(i - (fins - 1) / 2)` centres the row.

## 4. Sliders

Give the part inputs and offer them for tuning. Add near the top of the part:

```forge
  param tilt=20 fins=6
  slider "tilt" min=-30 max=80
  slider "fins" min=3 max=9 step=1
```

and use them: `rest=(-tilt)`, and `use lamp-head fins=(fins)`.

The joint is called `head`, not `tilt`, for a reason: `tilt` is now a variable, and a bare word that matches a variable means its value. If you want the word, quote it, as the sliders do.

In the window, move the sliders. **C** copies your settings as lines to paste into the part.

## Finish

```sh
./build/sj_partforge check tools/partforge/parts/examples/my-light.forge
```

`check` lists every piece, its triangles and how close it is to the true shape. Press **Enter** in the window, or run `build`, to write `assets/parts/examples/my-light/`. To mount it, see [Into the game](into-the-game.md).

Then delete your copy, or move it to a folder of its own: the tests build everything under `parts/`.
