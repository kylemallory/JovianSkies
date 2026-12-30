# Troubleshooting

Errors give the file and line: `floodlight.forge:37: ...`.

## Messages

| Message | What to do |
|---|---|
| `"tilt" is a variable here: quote it to mean the word` | A param or `let` has the same name. Write `"tilt"`, or rename one |
| `"foo" is not a number or a known name` | A misspelt variable, or one from another scope: a `let` inside an `if`, or in the same component as the `param` that uses it |
| `"side" is not a number...` when you wrote `side-a` | `-` is minus inside parentheses. Don't use hyphens in params |
| `expected a value, found '='` | A statement was split over two lines. Lines can break only inside `( )` |
| `block has no "fixed="` | That statement doesn't take that setting: see [Shapes](shapes.md) |
| `"box" must be inside a body { }` | Shapes only work in bodies. For a plain box, use `block` |
| `"block" can't be used inside a body` | The other way round: use `box`, or move it out |
| `no component "bolt"` | Import its file |
| `anchor "tip" is defined twice` | Two copies of one component: give each `as=name` |
| `material "X" is defined twice` | The name is used in an imported file |
| `material "X" is already in the game's palette` | Rename yours |
| `material "X" is not in the palette or defined` | A misspelling, or a missing `import` |
| `up= points along the path here` | Give the sweep or loft an `up=` across its path. `(0, 1, 0)` or `(1, 0, 0)` usually does it |
| `with corner=, sides= must be 8, 12, 16...` | |
| `the grid is too fine for this size` | Raise `detail`, or split the body in two |
| `the body has no surface` | Everything in it is smaller than `detail`, or was cut away |
| `the body has no limits` | A `plane` was added, not cut |
| `there is nothing here yet to cut` | Put a shape before the `cut` |
| `... exists and differs (--force replaces it)` | Someone may have edited it. Look, then use `--force` |
| `over the triangle budget` (warning) | See [Tuning](tuning.md) |
| `ik: the tip stops N mm short` (warning) | The target is out of reach, or a joint's limits are in the way |
| `NOT CLOSED` | Surfaces that only just touch. Overlap them, or change `detail` slightly |

## It builds, but looks wrong

**Something is missing.** It is thinner than the grid. There is no warning for this. Lower `detail` to under half of its thickness.

**Edges are ragged or wavy.** Usually `detail` again. For a long straight edge, use a `loft` or `block` instead.

**The far side of a plate bulges.** A `blend` works wherever two surfaces are within reach, the underside too. Cut it flat with a `plane`, make the blend smaller, or have the second shape stop further from that face.

**A surface is invisible in the game, or looks inside out.** An open `turn` was drawn top to bottom. Reverse the points, or use `inside=1` if you are meant to see its inner side.

**Two surfaces flicker.** They are in the same place. Move one by half a millimetre.

**A sweep twists.** Its `up=` is close to the path's direction somewhere. Choose one that stays across it.

**It is upside down.** `dir=(0, 0, -1)` turns it over the short way. Use `rot=(0, 180, 0)`.

**The wrong side of a plane was cut.** `cut { plane dir= }` removes what is *behind* `dir`, and leaves what it points at.

**A loft is twice as big as expected.** Key sizes are half widths. `box` and `block` sizes are full widths.

**It looks blobby.** Try `facet`. Then use fewer keys, `bevel=` for `blend=`, and a higher `power`.

**A faceted part has too many small planes.** Each sweep key makes an edge: remove some.

**The preview doesn't change.** Look for a red message at the bottom. If you added an `import`, the new file is watched only once the definition builds.

**A slider seems to do nothing.** Density and Budget can't change blocks or screens, and turns and lofts marked `fixed=1` ignore density. Facets changes the form of bodies only.

**The game shows the old part.** It embeds `assets/`: rebuild it, or run it with `--assets assets`.
