# Recipes

Patterns that worked in the parts made so far. Each names a file to copy from, in `tools/partforge/parts/`.

## Starting a part

1. **Find its size and mount first.** Which way does it face, where is its origin, what must it clear? Put the origin where it attaches.
2. **Block it out** with `block`s and simple `turn`s. Get the silhouette right while it costs nothing.
3. **Replace what should flow** with a `body`.
4. **Add fittings** from the [library](library.md).
5. **Look at it in the game**, from the seat, before polishing. Things that look good in the preview can be hidden or lost in the dark.

## Forms

**A hand grip.** A `sweep` with `size=(side, front, back)`, so the back swells into the palm. Four to six keys are plenty. *`cockpit/side-stick`*

**A machined slab.** An `extrude` with clipped corners and `chamfer=`, an opening made with `cut bevel=`, and a `paint` a little wider than the opening for a bright edge. *`lib/side-display`*

**One outline, used three ways.** Put the points in a component, with a `grow` param. Then cut with it, paint a lip with a slightly larger one, and paint the floor. *`face-outline` in `cockpit/side-stick`*

```forge
component window-outline {
  param grow=0
  extrude depth=20mm {
    point (-30mm - grow) (-20mm - grow); point (30mm + grow) (-20mm - grow); point (30mm + grow) (20mm + grow); point (-30mm - grow) (20mm + grow)
  }
}
part "examples/bezel" {
  name "Bezel"; category cockpit
  body Hull detail=1.5mm tolerance=0.3mm {
    box size=(90mm, 70mm, 12mm) round=3mm
    paint Gold { use window-outline grow=3mm at=(0, 0, -8mm) }
    cut { use window-outline at=(0, 0, -12mm) }
  }
}
```

**A boot, hose or cable that follows a moving end.** A `loft` whose last key is at an `@anchor`; mix the two ends for the keys between. *the boot in `cockpit/side-stick`*

**A hollow cylinder or a bore.** A closed `turn` for a thick ring. For a deep hole, an outer `turn` plus an `inside=1` one of smaller radius. Never put two surfaces in the same place: they flicker.

**Rings along a length.** `repeat` with a formula for the spacing. An uneven one says more: the coilgun's coils spread out toward the muzzle. *`weapons/coil-lance`*

**Things round an axis.** `repeat n as=i { group rot=(0, 0, i * 360 / n) { ... at=(radius, 0, 0) } }`.

**Left and right parts.** Give the component a `side` param of 1 or −1 and multiply x by it. Use this when the two must differ, as mirrored text or controls would. If they needn't, mirror one part in the ship file. *`lib/side-display`*

**A cheap version.** A `fine` param that leaves out small fittings and lowers `sides`. *`cockpit/side-stick`*

**One definition, many ships.** Put the form in a component with sizes as params, and write a short `part` for each hull. *`cockpit/bulkheads`*

## Making it look right

- **A few materials, with clear jobs:** a main colour, a dark one for recesses, a bright metal for worn edges, and one accent.
- **Bright edges sell the shape.** A thin strip of light metal where hands or tools would wear it.
- **Let colour mean something.** Blue is plasma and copper is the coilgun, so you can tell the guns apart at a glance.
- **Glow sparingly.** `emissive` with `glow` under 1 for trim, above 1 only for what should look hot. It doesn't light anything around it.
- **Sunlight is harsh.** Surfaces that face the sun go almost white, even dark ones. Inside a cockpit, use `metal=0.05 rough=0.95`, and keep frames shallow.
- **Break up large plain areas** with a groove, a panel or a change of material. Not all three.

## Fitting it in

- **Measure what it must match.** Read the coordinates in the other part's `.obj`. The Himalia's cab turned out to have its corners at top and bottom, not at the sides.
- **Sink joints a few millimetres** into the surface they meet, so nothing floats and no gap shows.
- **Check it in every pose.** `--check-assets` prints `CLIPS` for parts that pass through each other. A narrow waist near the coilgun's muzzle is there to clear one ship's shield ring.
- **Draw only what can be seen.** Leave hidden ends `open=1`. Mark things inside the cockpit `visible=interior`: the game skips them when the ship is far away.
- **A figure is a skeleton with a skin.** Put anchors on jointed bones, let `ik` bring the wrists to the hands, then draw one body between the anchors: `examples/flight-seat` seats a pilot this way, and its sliders re-pose them. Use a `capsule` with `r2=` for each bone, blended at the joint. One `sweep` bent sharply round a knee folds over itself, which looks ragged and is slow to build.
- **Reuse whole parts.** `import` a part's file and `use "cockpit/throttle" travel=0.6` places it, settings and all.
- **Mind the backs of cockpit parts.** Canopy glass is see-through from outside, and `interior` pieces are drawn when a ship is within 120 m. Close any end that can be seen through the glass.
