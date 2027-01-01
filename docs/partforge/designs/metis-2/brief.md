# The new Metis: brief

**Asked for** (Kyle, passed on by the flight session): a "new and improved" Metis, replacing the old one, for v0.2.0, from the parts we now have. Kyle is inclined to update some other parts first (the tanks, etc.), and wants the new thruster parts reviewed by both sessions. For the boom's carriage: inside the right arm, its port at the arm's forward tip, running about 2 m aft and outboard, about 35 degrees off fore-and-aft. "How much must the hull change?"

**What it does:** carries one pilot, who aims a pod that turns freely, on a body that swings its drives to push wherever they ask.

## What it is made of

| Piece | Mass | Keep or change |
|---|---|---|
| Pod, gimbal rings, yoke posts, sight ring | about 4.2 t | keep: just reworked |
| Plasma claws, coil lances | 0.2 t, 1.5 t | keep; the lances move with the engines |
| Droplet radiators | 0.9 t | keep; new mounts |
| Drives and nozzles | 5.1 t | replace with the fusion kit: the same mass and power |
| Water tanks, four | 0.5 t, holding 7.4 t | replace first |
| Arms, two | 1.9 t | replace: everything mounts on them |
| Boom | 60 kg | on the carriage, 97 kg with it |

## Numbers to go by

Worked out by `balance.py`, which gives today's Metis the game's own mass and balance exactly, and its recorded pitch inertia; its yaw is 6% under the recorded 291. Good for comparing, not for tuning. All with the new boom, except today's.

| | Balance ahead of the pod, full / dry | Pitch inertia, t m2 | Yaw | Width, without radiators | Open ahead, each side |
|---|---|---|---|---|---|
| Today | -0.35 / -0.44 m | 56 | 274 | 10.1 m | 48 deg |
| **A** spindles, cage at 10 | +0.06 / -0.11 | 48 | 246 | 10.1 m | 47 |
| B spindles, cage at 35 | +0.11 / -0.04 | 49 | 298 | 11.6 m | 52 |
| C drums, cage straight | +0.11 / -0.04 | 40 | 278 | 11.9 m | 55 |
| C with the cage at 35 | +0.11 / -0.04 | 40 | 336 | 13.4 m | 56 |
| D over and under | as A or C | A's yaw | A's pitch | radiators only | nothing beside the pod |
| E one engine astern | -0.85 / -1.31 | 81 | 176 | 7 m | 39 |

- Mass and power are today's in A to D: 21.9 t full, 39 GW, so 7.2 g full. The power comes from the core parts' figures, which are proposals.
- "Open ahead" is the angle from straight ahead to the nearest block at eye level. It isn't the 79 degrees measured from the seat; that has to be measured again on a model.
- Clearances are between simple boxes and rounds, with only 4 to 6 cm in places. Real parts will need more; stage 3 has to show it.

## What the numbers say

- **Today's nacelle is 2.1 m across,** so a drum (2.6 m) is only a little fatter, and a spindle (1.7 m) is slimmer.
- **On today's hull the carriage doesn't fit at 35 degrees.** It runs about 0.8 m into the engine, besides the tanks. Beside a slimmer engine it fits at 10 degrees with no extra width; at 15 the ship is about 0.4 m wider, at 35 1.5 m.
- **Today's tanks don't fit round the carriage or the new nozzle.** They need a 0.6 m gap between them (now 0.2) and to be shorter: 1.0 m thick and 2.7 m long holds the same water.

## The five ships

Each has a hull designed for it (`draw.py`), from above and from the front. The hull is the ship's structure: it holds the sight ring behind, the pod's mounts inside, the engine, tanks and boom within, and the radiators and guns on its outer edge.

- **A, mandibles:** each side one shell, wrapped round the rings, drawn to a point past the engine's nose. The front thrusters ride the points; the boom's door is in the inner tip.
- **B, manta:** a broad wing root; the boom's bay runs through it at 35 degrees.
- **C, pauldrons:** round shoulders over the drums.
- **D, clam:** a crown and a keel. The radiators stand on them past the engines, on the engines' axis as today.
- **E, comet:** one body, a fork ahead and a tail round the engine.

`draw.py` checks in two views that each hull covers its engine cores, tanks and boom cage, and stays clear of the rings. It doesn't check a hull in three dimensions, its strength or its weight: the numbers above give every hull today's 950 kg a side. The radiators sit up to 0.8 m further forward than in those numbers, to land on the hull.

**To solve in the arm:** the foot of the pod's right mount (x 2.35 to 2.70, 1.0 m tall, 1.2 m long) is where the boom's cage and the tanks go. It needs a smaller foot, or a frame round the cage. `balance.py` leaves it out.

## Which parts to update first

1. **Water tank:** shorter and fatter, as above, with a water port that meets the nozzle's. Two above and two below, a little ahead of the pod to balance the nozzles.
2. **Arm:** a new frame with the carriage's port in its tip, feet for the nozzle and core, and tank cradles. It can't be designed until an arrangement is chosen.
3. **Radiator mount:** takes the hot coolant from the core's port.
4. **Later, not needed for this ship to fly:** lighter versions of the parts with the most triangles (sight ring 4,368, coil lance 3,350 each). The new engines cut about 3,200 between them.

## Inheritance check

| Feature | What is it for? | Keep, drop, or keep as style |
|---|---|---|
| Pod at the balance point | the pilot isn't thrown about as the body swings | keep: it decides against E |
| Crescent arms | hold two engines clear of the rings | keep the job, not the shape |
| Two engines side by side | leaves room for the pod | open: D |
| Nose cones | nothing | drop |
| Four tanks across the balance point | balance doesn't move as they drain | keep |

## Fixed and free

- **Fixed:** the flight session's list: mass and thrust line near today's, nothing inside the ring sweep, pod, guns, radiators and RCS cover kept, the boom on its carriage with its base joints limited to 60 degrees.
- **Free:** where engines, tanks and boom sit; the hull's shape. The curves in the sketches are first ideas.

## Budget

About 30,000 triangles for the whole ship, 10,000 to 15,000 of them inside the pod (Kyle, 2026-12-31). The mockup was 83,980; it is now 31,690, with 12,260 for the pod, its cabin and the pilot.

## Not checked

The view from the seat, RCS cover, the radiators' sweep, and flight.

## Decision log

| Date | Stage | Decided | Why, and what was rejected |
|---|---|---|---|
| 2026-12-31 | 1, overview | shown: five arrangements beside today's | waiting. Recommended: A, tanks first |
| 2026-12-31 | 1, checked by the flight session | A turns its cage 10 degrees, port facing slightly inboard | With the real boom solver, a straight cage misses today's out point (0, 0.8, 3.5) by 0.11 m; at 10 degrees it reaches. The 60 degree limit is the base bend's; the base swivel must go all the way round. Little retuning expected. The spindle keeps the drum's figures |
| 2026-12-31 | 1, redrawn | every finished part in its true outline, today's crescent included, and each new hull as a first curve | Kyle: "I see \"approximations\" of the crescent hull, but nothing that actually looks like the crescent hull. You're sketches should be able to draw irregular polygons (preferably with splines/curves, etc)." For one version the hull was left out, by a misreading |
| 2026-12-31 | 1, redrawn as whole ships | a hull designed for each arrangement, everything attached to it; D's radiators moved onto the engines' axis | Kyle: "Refine it - make it better ... don't take short-cuts that "drop things out"", "The SHIP is the proposal. The hull is a major component of the ship (the literal part that binds everythign together)", and D's radiators "have nothing to attach to" |
| 2026-12-31 | 1, second round | A and C taken on as A2 and C2 (`draw2.py`, `2-refined/`); E kept as a variant, D and B dropped for now | Kyle likes A and C for their thin cross structure, and the 10 degree carriage; wants a thinner hull, the same above and below, with engines and tanks showing, the radiator on its middle line, and the pod further forward. E's engine blocks the view aft |

## Second round: A2 and C2

The pod goes forward 0.5 to 0.65 m against the hull, and A2's engines go back a further 0.5 m. At the usual zoom (80 degrees, 16:9) the screen's edge is 56 degrees off centre.

| | First thing in view | Engine in view at | Open aft, each side | Balance full / dry | Pitch, yaw t m2 | Width without radiators |
|---|---|---|---|---|---|---|
| Today | 48 deg | 48 | 35 | -0.35 / -0.44 m | 56, 274 | 10.1 m |
| A2 | hull, 57 | 60 | 34 | -0.43 / -0.59 | 46, 242 | 10.5 m |
| C2 | hull, 57 | 76 | 54 | -0.29 / -0.37 | 37, 277 | 12.5 m |

- Moving the pod further forward opens the view more but costs balance: every 0.5 m puts the balance point about 0.33 m further behind the pilot.
- The hull is 2.0 m tall at its crest, against about 3.0 m before. The boom's port is now at (-2.3, 0, 1.2), its cage at 10 degrees.
- "Open" is at eye level, from the pod's middle. Aft, it's to the nozzles; the sight ring is behind the pilot as today. At wider zooms the hull's inner tips do come into view.
- **Checked by the flight session, both ships:** the boom reaches today's out point from the new port at a bend of 42 degrees of 60, 0.52 m clear of the ring sweep. A2's balance adds 0.75 g at the pilot's eye in the fastest turn, against 0.55 g today: acceptable.
- **Radiators on the middle line** are exactly at eye level, so from the pod the glowing sheet shows only as a thin line each side. Today it's seen a little from below. Kyle to know.
- **Guns and radiators:** the lances' middles are at (5.06, -0.42, -0.15) in A2 and (6.04, -0.42, -0.15) in C2. Their muzzles, at z 2.87, are 1.1 m (A2) and 1.4 m (C2) ahead of the sheet's front edge; the barrels' tops are 0.15 m below it.
- **The pod's mount** may have any foot, as long as the pivot and the outer ring's bearing stay where they are.
- **Room round the tanks:** the boom's cage runs between the upper and lower right tanks and takes no water. With the tanks' middles at y 0.8 it had 4 cm each side, and C2's core stood 2 cm from the tanks. So the tanks move to y 0.9, and C2's engine out to x 4.3. Measured on the meshes, the least gaps are now: cage to tank 0.14 m; core to tank 0.22 (A2), 0.16 (C2); nozzle to tank 0.87, 0.27; tank to rings 0.15. The arm's frame and the tanks' straps have to fit in those.
| 2026-12-31 | 1, third round | A3 and C3 (`draw3.py`, `3-third-round/`): life support added, hull curved, inside front edges swept in, C3's drums mostly enclosed | Kyle, by way of the flight session: "we need an allowance for life support systems", "add some slight curves to the hull", "slope-in the inside front edge of the hull ... slight inward sweep", "the drums are TOO exposed in C2" |

## Third round: A3 and C3

- **Life support plant** in the left arm's bay between the tanks, where the right arm has the boom: 0.5 x 0.5 x 1.8 m (0.45 m3), 300 kg. Guesses, not worked out: carbon dioxide, moisture and heat removal, and a cell to split water. It's beside the water it would use and the pod's mount, where air and data cross the gimbal's bearings. It partly balances the boom: the balance point is 0.02 m to the left full, 0.03 m dry (limit 0.05).
- **On the pod:** the 3-day oxygen reserve the game already has, 2.5 kg, in a bottle about 0.26 m across, so the pilot can breathe if the link is cut.
- **For Kyle to decide:** whether oxygen comes from the water. A pilot's 0.84 kg a day takes about 0.95 kg of water, next to 7,400 kg aboard. Oxygen would then last as long as the water, and resupplying it would only refill the reserve.
- **Inside front edges** curl in round the rings and face 10 degrees inboard, square to the boom's cage, so its port is flush. The port hasn't moved: (-2.3, 0, 1.2).
- **C3's hull** is 2.4 m tall over the drums (C2 2.0). Their fronts and sides are covered; a window above and below shows the top of each, and its feet stand through.
- Balance full / dry: A3 -0.42 / -0.57 m, C3 -0.28 / -0.36. First thing in view: the hull, at 58 degrees.

## The view, measured (`view.py`)

A full turn at eye level from the pod's middle, with the parts cut from their meshes. **This replaces the "first thing in view" and "open aft" figures above:** those measured aft only to the nozzles and missed the arms, which are nearer.

| | Ahead, in all | Stopped by | Aft, in all | Stopped by | Clear altogether |
|---|---|---|---|---|---|
| Today | 104 deg | guns | 42 deg | sight ring | 146 of 360 |
| A3 | 116 | hull's inner tips | 38 | roots of the arms | 154 |
| C3 | 116 | hull's inner tips | 38 | roots of the arms | 154 |
| 2026-12-31 | 3, accepted | Kyle: "I'm good with this" | The mockup as it stands in `3-concept-models/`. |
| 2026-12-31 | 4, started | a budget of about 30,000 triangles; the pod's nodes are stars that tie the spars together | Kyle's figures, and Kyle's idea for the nodes. Each was a ball, a hub and a cap, 184 triangles; now 12 |
| 2026-12-31 | 4, the arms | Kyle: "Yeah. It all looks great." | Their plating and fittings. The tanks, glass, mounts and life support then became parts the same way (`4-refined/ship.py`) |
| 2026-12-31 | 4, all real parts | Kyle: "I can't see anything else.. nice work." | Cockpit handles built into the frame; engines 60 mm lower for the balance; the boom's joints and poses. Next: skins, then a test flight |

At eye level A3 and C3 are equal. C3's engines are further out of the way, but behind the hull. Left out: the pod's own frame and rings, and anything above or below eye level.

## The chosen ship: A4 (`draw4.py`, `4-chosen/`)

Kyle, 2026-12-31: "take A3 forward with slimmer arm roots", the radiators pulled back "JUST a smidge" from the front thrusters, and the front closed up "utilizing the space that the player can't see into anyway".

- **Arm roots** start further out on the sight ring. The view aft is back to today's 42 degrees, now stopped by the ring itself. Ahead stays 116.
- **Nose:** one line from the boom's port out to the front thruster, covering the core's front. Nothing new comes into view.
- **Radiators** 0.15 m further aft, thrusters 0.4 m further forward: 0.35 m between them, where they overlapped.
- C3 is set aside, E kept as a variant.

## Stage 2: how it works (`draw_works.py`, `2a-world/`, `2b-breakdown/`)

- **Loads, worked out:** thrust 770 kN a side; each pod mount 120 kN full, 180 dry; the arm's root 590 kN m of bending, because the arms are joined only behind the pod. One coilgun shot is 16 kN s, so the gun needs a recoil slide.
- **Pod mount:** a square frame round the bay replaces the foot. Both arms are then the same part, mirrored.
- **New: a shield plate** on the spar between core and pod. The tanks shield the pilot only while they are full, and there is a gap between them. Not in the balance yet: a guess of 300 to 800 kg in all.
- Guesses: root width of 0.45 m as the least, the shield's weight, and how the services cross the pivots.
- **From the flight session:** firing a gun pushes the ship back in the game but never turns it, so the recoil slide is for looks; build it so it can move later. The game doesn't model radiation from the cores, so the shield adds weight and something to see, but changes no dose. The square pod mount is fine.

## Stage 3: the mockup (`3-concept-models/`)

`make.py` writes `metis-2.forge` and builds the ship, `check.py` measures it, and `shoot.sh` photographs it. Kyle reviews it in the hangar.

- **Rounds:** blunt ("a brick"), a wedge ("still not aggressive enough"), a blade ("too aggressive, let's go midway"), then midway with Kyle's front edge. By then the hull was a patchwork, so it was redrawn: each arm is one thin blade with one straight leading edge, and the tanks and engine stand through it. Kyle: "a big improvement", but not the dome over the engine's front.
- **Now:** no dome; the engine and hull may run into each other. The side profile is Kyle's green line, 19.5 degrees above and below, with a 39 degree bevel at the edge. The boom's mouth is 0.2 m further forward, clear of the edge. Only the starboard arm has a mouth; life support is shut inside the port arm.
- **Measured:** 117 degrees clear ahead and 42 aft at eye level; head on, 78% of an arm meets a shot at 45 degrees or more; balance 0.63 m behind the pod full and 0.68 m dry with a guessed 400 kg of shield a side, past what the flight session has accepted (about 0.59). The engines moved 0.2 m out, as the spar ran through them.
- **Front thruster:** on the corner at (4.8, 0, 2.14), its back in the hull, so it has no aft jet.
- **Colour comes later.** The forge nicks long painted seams across flat plates (see below), so the mockup is plain.

**Forge bug, fixed in stage 4:** a `paint` region's edge across a large flat face left needle triangles of the wrong colour beside the seam.
