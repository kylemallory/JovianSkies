# Shapes and surfaces

There are two families. **Bodies** are sculpted from shapes that join, blend and cut. **Direct surfaces** (`turn`, `loft`, `block`, `screen`) are drawn exactly as given.

| Use a body when | Use a direct surface when |
|---|---|
| forms flow into each other | it is round, boxy or tube-like on its own |
| you need to cut or paint | edges are long and dead straight |
| | you want the fewest triangles |

Direct surfaces don't cut or join: they simply overlap. Sinking a bolt a millimetre into a body is fine and normal.

## Direct surfaces

![Turn, flat turn, loft, cornered loft, block, open turns](images/surfaces.png)

*Left to right: `turn`; `turn sides=6 flat=1`; `loft`; `loft corner=`; `block chamfer=`; two open turns, one of them `inside=1`.*

### `turn Material { point radius height ... }`

An outline turned about Z.

| Setting | Default | |
|---|---|---|
| `sides=` | 12 | 3 to 96 |
| `open=1` | 0 | don't join the last point to the first |
| `flat=1` | 0 | flat sides, as on a hex nut |
| `half=1` | 0 | starts half a side round, so that flats face +X and +Y when `sides` is a multiple of four |
| `inside=1` | 0 | faces inward: a bore, a well, a nozzle |
| `smooth=1`, `steps=` | 0, 3 | a curve through the points, `steps` pieces to a span |
| `arc=` | 45 | degrees per piece at a point with `round=` |
| `crease=` | 50 | edges sharper than this shade as edges |

**Which side is out:** a closed outline can go either way round. An open one has its outside on the right as you go, so draw it from the bottom up. `point` takes `round=` for a rounded corner.

Leave open any end that is never seen, such as a bolt's underside: it saves triangles.

### `loft Material { key at= size= ... }`

A section carried through its keys along a smooth curve.

| Setting | Default | |
|---|---|---|
| `sides=` | 12 | 3 to 96. With `corner=`: 8, 12, 16... |
| `steps=` | 2 | rings per span. Use 1 for straight work |
| `power=` | 2 | the section: 2 is an ellipse, 4 a soft box, 20 a hard one |
| `corner=` | | a rectangle with corners of this radius, instead of `power` |
| `up=` | `(0, 0, 1)` | the way the section's front faces |
| `cap=`, `cap0=`, `cap1=` | 0 | rounds both ends, the first, or the last |
| `open=` | `none` | `start`, `end` or `both` leaves an end uncapped |
| `flat=1` | 0 | every side shaded flat, with hard edges between them, as on a beam. Its ends take two triangles fewer |
| `inside=1`, `crease=` | 0, 70 | as for a turn |

A **key** has `at=` and `size=`. Sizes are *half* widths:

- `size=r`: the same all round.
- `size=(side, up)`: the second is measured along `up=`.
- `size=(side, front, back)`: different toward `up=` and away from it, as in a grip that swells into the palm.

A key can also have its own `power=`, `corner=` (if the loft has one) and `twist=` in degrees.

A square beam is `sides=4 power=20 flat=1`. Without `flat`, its shading is rounded like a tube's.

`up=` must stand clear of the path. Round sections find another direction by themselves; for others, a path that runs along `up=` is an error.

### `block Material size=(x, y, z) chamfer=`

A box: 12 triangles, or 44 with a chamfer.

### `screen n size=(w, h) corner= curve=`

The glass of a cockpit display. It shows whatever the ship file puts on `Display<n>` (0 to 15), and faces −Z, toward the pilot. `curve=` is a radius: positive wraps it round the viewer.

### Settings they share

`name=` (for `check`), `at= rot= dir= scale= mirror=`, `visible=`; and on turns and lofts, `fixed=1` (ignore `density`) and `facet=`.

## Bodies

`body Material { shapes }` is one closed skin.

| Setting | Default | |
|---|---|---|
| `detail=` | about 1/110 of its size | the grid: anything much smaller than two of these is lost |
| `tolerance=` | about 1/900 of its size, or `detail` / 5 if less | how far triangles may stray from the true surface |
| `crease=` | 40 | edges sharper than this shade as edges |
| `triangles=` | none | a ceiling for this body alone |
| `facet=`, `fixed=1` | the part's | see [Tuning](tuning.md) |

Give both `detail` and `tolerance` when you know them: for a hand-sized part 1 to 3 mm and 0.3 to 0.6 mm; for a metre or more, 5 to 10 mm and 1 to 2 mm.

### Shapes

![The ten shapes that have a size of their own](images/shapes.png)

*Left to right: `box`, `sphere`, `ellipsoid`, `cylinder`, `capsule`, `torus`, `extrude`, `revolve`, `sweep`.*

| Shape | Settings |
|---|---|
| `box` | `size=(x, y, z)`, `round=` or `chamfer=` |
| `sphere` | `r=` |
| `ellipsoid` | `r=(x, y, z)` |
| `cylinder` | `r=`, `r2=` at the +Z end (0 for a cone), `length=`, `round=` or `chamfer=` |
| `capsule` | `r=`, `r2=`, `length=` between the centres of its ends |
| `torus` | `R=` the ring, `r=` the tube |
| `plane` | everything behind it: `dir=` points out of the solid. For cutting |
| `extrude` | `depth=`, `round=` or `chamfer=`, `taper=` (the +Z end's size against the other), `smooth=1`, and `point x y round=` |
| `revolve` | `smooth=1`, and `point radius height round=` |
| `sweep` | as a loft: `power= corner= up= cap= cap0= cap1=` and `key`s |

All are centred on `at=`, and those with an axis run along Z. A `cylinder` or `capsule` can be given by its ends: `from=(...) to=(...)`.

### Joining, cutting, finishing

![Plain, blend, bevel, cut, common, groove, painted and raised](images/joins.png)

*Left to right: joined plain, with `blend=`, with `bevel=`; `cut bevel=`; `common`; `groove`; `paint` with `raise=`.*

Statements act in order, each on everything before it.

| Statement | What it does |
|---|---|
| any shape | joins on. `blend=8mm` makes a fillet, `bevel=8mm` a chamfer |
| `add { }` | joins its shapes together first, then to the body |
| `cut { }` | takes its shapes away. `blend=` or `bevel=` finishes the edge |
| `common { }` | keeps only what is inside its shapes too |
| `groove width= depth= { }` | a V-shaped line where its shapes' surfaces meet the body: panel lines |
| `paint Material { }` | the surface inside its shapes gets another material. `raise=` lifts it (or sinks it, if negative), over `soft=` |
| `offset 2mm` | grows the whole form so far, rounding outer edges. Negative shrinks it |
| `shell 3mm` | hollows it, leaving walls this thick. Cut it afterwards to see inside |

- The blend belongs to the shape being *added*, so put it on the second one.
- `paint` colours the finished surface, so its order among cuts doesn't matter. Where two paints overlap, the later one wins.
- A paint line is cut into the mesh, so it is a crisp edge, and it costs triangles along its length.
