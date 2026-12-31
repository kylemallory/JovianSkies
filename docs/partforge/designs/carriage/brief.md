# Carriage: brief

**Asked for** (Kyle, passed on by the flight session, roughly in his words): "a part that allows storing parts/components inside the hull, and exposes them outside the hull when deployed... a few variants of different sizes, but the action would be the same: a single linear motion that moves an internal part to outside, and returns it again." He'd "not be opposed to having the boom carry the carriage, so the whole part, when stowed, is physically a long, square tubular cage that houses the retracted boom". About 100 triangles for the whole thing.

**What it does:** carries a mechanism from inside the hull to just outside it, and back, along one straight line. The first one carries the small resupply boom.

## Pieces, and what passes between them

| Piece | Does | Takes in | Gives out | Must be near / far from |
|---|---|---|---|---|
| Moving piece | carries the contents | the boom's pull | the same, to the fixed piece | |
| Fixed piece | guides it, takes the load | the pull | force into the hull | the skin, at the port |
| Drive | moves it | power | motion | |
| Locks | hold it at both ends | | | |
| Service lines | feed the boom's base: water, oxygen, ammunition, power, data | from the hull | to the mount | |

## Connections

| Port | Carries | Width | Can it bend, move or be long? | Same port as |
|---|---|---|---|---|
| Hull | the load | the port's frame, about 0.5 m square | no | new |
| Mount | the boom | 0.236 m plate, normal along the way out | slides 1.86 m | `fuel.probe`: `boom/fighter-mount`, unchanged |
| Services | up to 25 kg/s of water, and the rest | about 56 mm of bore for the water, at 10 m/s | proposed: plugs that join only when fully out | |

**Carries the load:** the port frame, into the skin.

**A hull must leave clear:** 0.5 x 0.5 x 2.0 m behind the port; the half-space in front of it.

## Numbers to go by

- The boom stowed: 1.60 m from shoulder to the coupling's face, its petals 48 mm beyond; the shoulder 0.20 m above the mount's floor. The coupling, 0.30 x 0.33 m, is the widest piece. So 0.40 m clear inside, and 1.86 m of travel puts the petals just inside the skin and the sled flush with it when out.
- Load: the joined couplings pull at 40 kN/m and let go at 0.4 m: 16 kN, or 80 kN m at the shoulder of a 5 m boom. At twice that it lets go at once (`World.cpp`, where two booms lock; the 3 m in `TetherSpec` is for hoses).
- **Limit when out:** on a flat hull the boom bends 90 degrees each way. With the base swivel also at 90 each way it covers the whole half-space (the ships' files now have 60). Past that the coupling meets the skin.
- Assumed: a flexible 56 mm hose bends no tighter than about 0.25 m radius.

## Inheritance check

| Feature | What is it for? | Keep, drop, or keep as style |
|---|---|---|
| The boom folded sideways on its mount (`base_bend` -90) | it lay along the outside of the hull | drop: standing straight on the sled it reaches the same distance every way |
| A door | to close the port | drop for the boom: the coupling fills the port, and the sled fills it when out |
| A hose that follows the sled | feeds the boom | drop, if Kyle agrees: it only needs feeding when fully out |

## Fixed and free

- **Fixed:** one straight motion; fits the small boom, unchanged; a socket for its mount; the boom moves only when the carriage is fully out (the game enforces it).
- **Free:** what slides; sizes. Turrets and other contents come later: nothing here is only for the boom except the numbers.

## Budget

About 100 triangles for the whole assembly. A first count of A is near 100: rails 32, port frame 32, rear frame 24, sled 12.

## Decision log

| Date | Stage | Decided | Why, and what was rejected |
|---|---|---|---|
| 2026-12-31 | 1 and 2, overview and breakdown | shown: four arrangements, and a breakdown of A | waiting for Kyle. Recommended: A, with services that plug in at the port |
| 2026-12-31 | 1 and 2, checked by the flight session | the frames, a stowed `base_bend` of 0, 1.86 m of travel and plug-in services all suit the boom code | It doesn't fit the Metis as it is (yoke post 0.825 x 1.0 x 1.2 m). That session reports Kyle's view: the carriage is a building block, and hulls change to fit it |
| 2026-12-31 | who decides | Kyle: "Don't ask me.. ask the requesting agent. I'm just an observer." The flight session chose A, with services that plug in at the port | B costs half the reach; C leaves the boom unprotected; D puts the whole load on one ram |
| 2026-12-31 | 3 to 5, built | 108 triangles: `carriage/small-cage` 96, `carriage/small-sled` 12. The port frame is the stout piece, as deep as the sled. Four bench poses with the real boom | The first try drew the frames too small, and the coupling cut through the port: a four-sided ring's radius is to its corners. To go back to before the carriage: tag `partforge-before-carriage` |
| 2026-12-31 | tried in the game by the flight session | works on a bench copy of the Metis with no change to the parts: 5.1 s to slide out, then the boom moves (its branch `carriage`, ad9249f) | the Metis's arm must be cut to make room for the cage, and 90 degrees of bend reaches its arm and nacelle |
