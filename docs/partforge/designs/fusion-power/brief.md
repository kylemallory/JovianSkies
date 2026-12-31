# Fusion power: brief

**Asked for:** "As a space craft, nose cones serve no purpose. As an engine/power source, this could go inside, behind, or anywhere else on a ship hull. It will likely be connected to the nozzle, but I'm not sure that it has to be. I could see a ship having a single large exhaust cone, surrounded by multiple fusion cores." And: "Build these not around existing ships, but around potentially new ships which have their own design language. These are building blocks that are assembled, and then a hull is designed to enclose them."

**What it does:** turns fusion fuel and water into thrust, and into power for the rest of the ship.

## Pieces, and what passes between them

| Piece | Does | Takes in | Gives out | Must be near / far from |
|---|---|---|---|---|
| Core | burns the fuel | fuel (its own flask), start-up power | plasma, power, waste heat, neutrons | far from the crew, or shielded |
| Nozzle | mixes in water, shapes the exhaust with magnets | plasma, water | thrust | clear space behind it; thrust through the centre of mass |
| Duct | carries plasma, held off its walls by magnets | plasma | plasma | short is lighter |
| Junction | joins or splits ducts | plasma | plasma | |
| Shadow shield | stops neutrons one way | | a safe cone | between core and crew, close to the core |
| Start bank | fires the core | power | a pulse | near the core |

## Connections

| Port | Carries | Width | Can it bend, move or be long? | Same port as |
|---|---|---|---|---|
| Plasma | core to duct, junction or nozzle | to settle at the outlines | the duct may be long; a swivel only at the nozzle | new: every core, duct, junction and nozzle shares it |
| Water | tank to nozzle, up to 16 kg/s for each core | 50 mm for each core | flexible, any length; never through the plasma port | |
| Services | coolant out and back, power, data | four small sockets | in the collar of the plasma port: joining blocks connects them | new: on every plasma port |

**Carries the load:** the nozzle pushes on the frame, not on the core. That is what lets the core sit anywhere.

**A hull must leave clear:** the exhaust, behind the nozzle. Radiators need a view of space; cores don't.

## Numbers to go by

- One of today's drives: 19.5 GW, 1.9 t, plus a 0.65 t nozzle. The Elara's: 100 GW, 14 t, plus a 3 t bell.
- **Already in the flight model:** power is one total for the ship, from any parts that declare it, and is shared equally between the nozzles, wherever they are. A core and a nozzle can be separate parts, in any number (the Amalthea does this).
- **Would need game code:** nozzles that push any way but forward (F), nozzles given unequal shares, and losing a core's share of power when it is hit (that belongs to the damage milestone).

## Inheritance check

| Feature | What is it for? | Keep, drop, or keep as style |
|---|---|---|
| Nose cone | nothing: there is no air | drop |
| Long round pod | the old nacelle's shape | drop: the shape follows the core |
| Core and nozzle as one object | the old part was split there, but always fitted end to end | drop: a duct can join them |
| Manoeuvring pod on the front | the nacelle was a handy place for it | drop: it is its own block |
| Shield plate on one side | the crew sat beside the old drive | becomes its own block, turned to face the crew |
| Rings of magnets | hold the plasma | keep |
| Glow | plasma showing through | keep, where a wall could be open or thin |
| 0.65, 1 and 1.6 scale sizes | the old engine, scaled | drop: choose sizes by what ships need |

## Fixed and free

- **Fixed:** fusion drives, magnetic nozzles and water, as in the design notes. Power is a stated liberty; the rest stays honest. "Function drives form."
- **Free:** everything about shape, size, number and place.

## Budget

Kyle: about 1,200 triangles for any ship part, more for key ones like the core. Spend them on the core.

## Decision log

| Date | Stage | Decided | Why, and what was rejected |
|---|---|---|---|
| 2026-12-30 | before the brief | the nine one-piece drives are set aside | nose cone with no purpose; core and nozzle needn't be one unit. The three ways of holding the plasma (torus, mirror, pulse) may still suit the cores |
| 2026-12-30 | 1, arrangements | A to D: one kit of core, duct, junction and nozzle, sharing one plasma port | E (ring core) fixes core and nozzle together; kept as a later special. F needs game code for nozzles that push sideways |
| 2026-12-30 | 3, outlines | shown: drums, spindles, bricks. All 0.8 m plasma ports; small nozzle 2.4 m across, big one 4.8 m | "these look good, but are still very rough": asked for concept models before choosing |
| 2026-12-30 | 3, concept models | all three kits in 3D: drums hold a ring of plasma, spindles a column, bricks burn pellets with corner lasers. Unused plasma ports shut with an iris | "these look good", but Kyle stepped back to see how the parts work first |
| 2026-12-30 | 2A and 2B, how it works | drawn after the mockups, as the process now asks for them first. Water goes to the nozzle, not the core; a flask holds the fuel; services run through the port; drums get a service pack; a spindle's front is closed; a brick can have only one port | "Cool. Very nice. Let's move onto Step 3." Bricks dropped. Fuel assumed to be deuterium and helium-3 |
| 2026-12-30 | 3, concept models again | drums and spindles rebuilt from the 2B tables: every sub-component is on the model, and `apart` pulls a block open. Narrow glowing windows kept as style | waiting for a choice |
| 2026-12-30 | 4, refined mockup | drum core (1,772 triangles), small nozzle (1,188) and junction (976) as real parts, in `tools/partforge/parts/fusion/`; joined in two bench ships (`4-refined/bench`): two drums on a nozzle, 4,732, and three round a junction, 7,480. Only the port that receives has jaws; the one a block joins by is plain. Drums on a junction's sides turn a quarter so their packs miss the front drum. Only the nozzle's last ring is lit | "yeah, start Step 4". Then: "Looks great." |
| 2026-12-30 | 5, final: drum core | 1,771 triangles, in `assets/parts/fusion/drum-core`. Each magnet is one bent piece, as in the breakdown; the wall has twelve sides, so its corners hide under the twelve magnets; the shut iris has six leaves; helium lines run from the cold box. A colour for each service: orange coolant, teal helium, blue water, pink fuel, yellow power, violet data | the magnets as three boxes each: hard steps at the corners. A fuel line: hidden under the pack. Two stacked are now 4,742, three round a junction 7,570 |
| 2026-12-30 | 5, final: small nozzle and junction | nozzle 1,199 triangles, junction 1,163, in `assets/parts/fusion/`. Nozzle: four heavy struts run straight into the four thrust feet, and four light ones carry a coolant, helium and power line, each from its own unit at the throat. Junction: two heavy steering hoops round the crossing; each service has one coloured line from socket to socket; a cold box for the hoops | "Do it." Dropped: separate blocks for steering magnets, loose coolant pipes, mounts that poked into the throat |
| 2026-12-30 | the port, corrected | the plain port has power and data swapped, because it faces its partner; the junction's side ports are a quarter turn round, so a drum fits there with its services matching and its pack clear, with no `rot` in the ship file. The drum was rebuilt for it (same 1,771) | before this, power met data at every joint, and the side drums' sockets were a quarter turn out. All ten possible joints checked. Two stacked: 4,741; three round a junction: 7,675 |
| 2026-12-30 | 5, final: big nozzle | 1,488 triangles, in `assets/parts/fusion/nozzle-big`; 4.8 m across, 3.2 m long, as drawn in stage 3. Same pumps and lines as the small one, larger; a fourth ring, and eight water feeds on its front. Three drums, junction and big nozzle: 7,964. Its mass, 2,400 kg, is a proposal, not flown | "next. Do it." |
| 2026-12-30 | 5, final: duct | 682 triangles, in `assets/parts/fusion/duct`; 2.5 m long, 1.1 m across; ducts join end to end. Five guide coils (six in the breakdown), coolant in round pipes, power and data in flat trays, each right behind its socket. A small cold box for the coils, not in the breakdown. Two new bench ships: a drum two ducts from its nozzle, 4,334; three drums on ducts round a junction, 10,010. Mass, 350 kg, is a proposal | "Build it." |
| 2026-12-31 | 5, final: spindle core | 1,786 triangles, in `assets/parts/fusion/spindle-core`; 3.7 m long, 1.6 m across. All nine sub-components of the breakdown. Tie rails on the quarters, service lines on the diagonals behind their sockets, a fuel gun between each pair. Added: two feet under the front magnet, as the port can't hold up the far end. Three bench ships: one on the small nozzle, 2,985; three round a junction on the big nozzle, 8,009; one ahead of a drum, 4,756. Power and mass are the drum's, as a proposal | "Go ahead with the spindle core." The bundle of six side by side needs a collector (concept only, not in the kit) |
