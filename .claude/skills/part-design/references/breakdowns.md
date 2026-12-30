# Diagrams of how a part works (stages 2A and 2B)

One SVG file for each page, `A-name.svg`, `B-...`: a header, then plain shapes. `breakdown_sheet.py <folder>` adds the numbered callouts,
the table and the colour key, and writes `pages/A-name.png`. 2A is one page. 2B is one page for each part (small ones can share).

```
<!-- title: 2B. Inside a spindle core -->
<!-- text: A straight column of plasma between two strong magnets. 3.6 m long. -->
<!-- area: 670 480 -->
<!-- part: 280 240 280 415 | Plasma column | Fuel burns along the middle. | The long, straight shape. -->
<!-- finding: It has one plasma port, at the back: the front is closed. -->
<rect class="coil" x="112" y="126" width="46" height="76" rx="3"/>
```

- `part`: the point it marks (x y), where its number goes (x y), then the three columns. Numbers follow the order of the lines: start with
  the piece that does the work. Put numbers outside the drawing, and keep their lines from crossing.
- `finding`: a line in the "What this changes in the design" box.
- `columns` renames the table's headings. For 2A: `Connection | What passes | So the parts need`.
- Draw 2B to a scale (say 130 units to the metre), cut through the side with forward to the right; add an end view if the part is round.
- For shapes with symmetry, print the SVG from a few lines of Python.

Classes, by function: `hotgas` plasma, `coil` magnet, `pipe-water`, `pipe-heat` hot coolant, `pipe-cold` helium, `electric`, `fuel`, `brain`
control, `solid` structure, `wall`, `people`. Lines with arrows: `plasma water heat power`; without: `cold data force fuelline`. The ready-made
pieces in `concept-diagrams.md` work too.

**Look at every page before showing it.** Usual faults: the strongest magnet drawn smaller than the others, a line through a label, a table that
claims something the drawing doesn't show, and two pages that contradict each other.
