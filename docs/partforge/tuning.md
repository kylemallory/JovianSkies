# Tuning

## Triangles

| Control | In the file | Command line | What it does |
|---|---|---|---|
| Density | `density 1` | `--density 0.5` | Scales everything: bodies' tolerances, and the sides of turns and lofts. 1 is as drawn. At 0.5 and below, blocks lose their chamfers |
| Budget | `triangles 1700` | `--triangles 1000` | A ceiling for the part |
| Solid | `solid 1` | `--solid 1` | Leaves out triangles that can't be seen from outside |
| One body | `tolerance=0.3mm` | | How far its mesh may stray |
| One turn or loft | `sides=12 steps=2` | | Exact |
| Keep out of it | `fixed=1` | | Density leaves this one alone |

**Budget.** When the part is over, all its bodies are loosened together until it fits, up to about six times their tolerance. If that isn't enough, turns and lofts lose sides and, in the end, blocks lose their chamfers. When nothing more can go it stops and warns; in the preview window the budget turns orange and shows the real count. To go lower, leave things out. Screens, and anything with `fixed=1`, keep what they were given. The file's figure is for density 1 and scales with it; `--triangles` is taken as it is.

**Solid.** Turns, lofts and blocks simply overlap, so where they run into each other some triangles are buried. `solid 1` finds every triangle that can't be seen, from either side, from any direction outside the part, and leaves it out. On a part built of many pieces that is about a quarter. The budget counts what is left.

- It drops whole triangles. One that is partly buried stays whole: cutting it along the join would usually make more triangles, not fewer.
- For real unions and cuts, use a `body`: those are true solids, with nothing inside.
- Glass counts as see-through. Don't use it for a part the pilot sits inside, because the inside can't be seen from outside.
- It takes a second or a few, so turn it on once the shape is settled.

**Matching halves.** Lower density keeps a multiple of four sides where a shape had one (or of two), so mirrored halves still meet corner to corner. For flats that line up between rings of different kinds, give each turn `half=1`: it starts half a side round, whatever its number of sides. Don't write that as `rot=(0, 0, 180 / sides)`, which goes wrong when the density changes.

**Density isn't quite proportional.** Blocks, screens and small round things have a floor. The side-stick without a budget:

| Density | 0.25 | 0.5 | 1 | 2 |
|---|---|---|---|---|
| Triangles | 1,200 | 1,456 | 2,262 | 4,210 |

To go much lower, leave things out. The side-stick's `fine=0` drops its small fittings and comes to 649.

**Where to look when a part is too heavy.** Run `check` and read down the list:

1. A body with few curves but many triangles: could it be a `loft` or `block`?
2. Repeated small things: 12 bolts at 30 triangles are 360. Fewer sides, or fewer bolts.
3. A tight `tolerance`. Doubling it is often invisible.
4. Paint lines along curved surfaces.

Being 10 to 15% over a target is fine. Shape matters more.

**What parts have cost so far:** side-stick 1,688; throttle 1,476; side display 1,160; plasma gun 1,600; coilgun 3,350; bulkheads 1,574 to 2,150.

## Smooth or blocky

![The same lever at facet 0, 0.5 and 1](images/facets.png)

*`facet` 0, 0.5 and 1: 482, 372 and 162 triangles.*

`facet` changes the form, not only the shading:

- sweeps become eight-sided, with flat planes from key to key;
- fillets and rounded edges become chamfers;
- spheres, ellipsoids and capsules become faceted;
- edges shade sharp.

Cylinders and tori stay round. Turns and lofts keep their shape, and only shade sharper.

Set it for a part (`facet 1`), for one body, turn or loft (`facet=0`), or try it with the slider or `--facet`. A faceted sweep has an edge at every key, so fewer keys give larger, calmer planes. Values between blend the two forms.

## Accuracy and time

- **`detail`** decides what exists; **`tolerance`** decides how many triangles describe it. If a feature is missing or ragged, lower `detail`. If a curve looks coarse, lower `tolerance`.
- Halving `detail` makes about eight times the grid. The side-stick builds in about two seconds, most of it in its one 1 mm body.
- Keep `tolerance` to a fifth of `detail`, or a little more.
- While designing, `--density 0.5` doesn't save much time; a coarser `detail` does.

## Sliders of your own

Offer the few numbers worth arguing about, with limits inside which the part still works:

```forge
part "examples/dial" {
  name "Dial"; category cockpit
  param r=20mm marks=8
  slider "r" min=10mm max=30mm
  slider "marks" min=4 max=16 step=1
  turn Dark sides=20 { point 0 0; point (r) 0; point (r) 6mm; point 0 6mm }
  repeat (marks) as=i { group rot=(0, 0, i * 360 / marks) { block Ring size=(4mm, 1mm, 1mm) at=(r - 3mm, 0, 6mm) } }
}
```

Values in the window and on the command line are in metres and degrees.
