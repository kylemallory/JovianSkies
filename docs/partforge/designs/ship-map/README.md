# The ship map: the SHIP screen shows every part

Kyle, 2026-12-31: a detailed 2D map of the ship with its parts, for the centre screen's status and damage, "as detailed as possible while still readable". Kyle on the draft: "this looks awesome".

- `trace.py` traces the shapes from the finished parts into `metis.map.json` (body frame, metres, from above). Parts that hide each other are moved apart; `moved` says so.
- `mock.py` draws the screen at its own size (400 x 318) in three states: `sheet.png`. The numbers in it are made up.
- **The map holds still, nose up; the pod, its guns and the aim line turn inside it.** Today's screen turns the hull round the pilot instead. Kyle was asked about this and approved the draft as drawn, without naming it.
- **Colour is the state:** cyan good, amber 60% or less, red 30% or less, a dashed ghost with a cross when lost. The limits are placeholders. A part just hit glows.
- **Live now, without damage:** water, coilgun rounds, drives, thrusters, radiators, boom, aim. Damage to single parts waits for the damage milestone.
- **Size from the seat in a 1920 x 1080 window:** about 330 px wide at 60 degrees, 230 at 80. At 80 the shapes and colours read; the small labels barely do.
- **In the ship file:** `../metis-2/4-refined/ship.py` writes these shapes as its `components` block: 27, in drawing order, 973 points. Fill a component's loops as one even-odd path: the cores' and nozzles' inner loops are openings.
