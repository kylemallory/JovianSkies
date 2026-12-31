# Concept diagrams

One text file for each sketch, named `A-short-name.svg`, `B-...`: they are laid out on the sheet in name order. Each is a header and
a few SVG shapes, about 10 to 25 lines. If one takes longer than a few minutes it is too detailed for its stage.

```
<!-- title: Clustered cores -->
<!-- text: Four cores round one big nozzle. -->
<!-- plus: one core can fail or be shot out -->
<!-- minus: heavy, and all the mass is at the stern -->
<!-- ship: a heavy, slow-turning warship -->
<use href="#nozzle" transform="translate(95 130)"/>
<use href="#core" transform="translate(190 80) scale(0.7)"/>
<path class="plasma" d="M165 85 L125 120"/>
```

- The drawing area is 480 x 260. Keep the top 36 clear for the title. **Forward is right, exhaust goes left.** Side view unless the title says otherwise.
- Every header line is optional except `title`. Keep each under about 60 characters.
- The script adds the frame, the letter, the text and a key of the colours used.

## True shapes

Boxes and circles are fine for a part that doesn't exist yet. **Draw a part that exists in its own outline, and a hull as a curve:** the user judges
the shape as well as the layout, and a crescent drawn as a box tells them nothing. `scripts/outline.py` does both:

- `trace("fusion/spindle-core", "top")` gives a finished part's outline from its mesh ("top", "front" or "side"); `path()` turns it into SVG.
- `curve(points, place)` draws a closed spline through a few points; mark a point `"corner"` to keep it sharp.

For a whole ship, write a small `draw.py` that places the parts to scale: see `docs/partforge/designs/metis-2/draw.py`. Draw the hull's edge again,
dashed, over the parts that hide it.

## Ready-made pieces

Each is centred on its origin. Place it with `transform="translate(x y) scale(s)"`. Sizes are at scale 1.

| `#id` | What | Size |
|---|---|---|
| `#core` | fusion core: a round chamber | 60 x 60 |
| `#ring` | a ring-shaped core, seen from the side | 28 x 100 |
| `#nozzle` | magnetic nozzle, opening left; its throat is at the right | 60 x 80 |
| `#tank` | water tank | 90 x 40 |
| `#crew` | crew compartment | 60 x 44 |
| `#shield` | shadow shield, on edge | 10 x 60 |
| `#radiator` | radiator, on edge | 90 x 8 |
| `#battery` | capacitor bank | 40 x 26 |
| `#hinge` | a pivot | 20 x 20 |
| `#pilot` | a standing figure, 1.8 m at 40 units to the metre | 72 tall |

## Classes for your own shapes

`hull` (a filled piece of ship), `solid` (a grey piece), `power`, `water`, `plasma`, `heat`, `hot` (dangerous: radiation), `people`,
`hidden` (dashed: where a hull could go, or something inside), `note` (small text). Lines in `power`, `water`, `plasma` and `heat` get arrowheads, so draw them
in the direction of flow. The colours mean functions, never finish: if you want to shade something, you are at a later stage.

## Outlines (stage 3)

The same files and script, with `<!-- scale: 40 -->` in each header: that many units to the metre. The script draws a scale bar. Use
the same scale in every sketch on a sheet, class `solid` for the shape, and stand `#pilot` beside it
(`transform="translate(x y) scale(s)"`, where s is the scale divided by 40).
