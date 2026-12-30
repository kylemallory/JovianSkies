# Handoff: the resupply boom (parts for the part forge)

The design is in `docs/design-notes.md`, "2026-12-30: Refuelling 2b". This brief says what the parts must be so the game can
move them. Questions go to the flight-physics session (it owns the game side: the boom's kinematics, capture, the link, the
HUD), or to Kyle.

## What it is

Every ship carries a **resupply boom**: a rigid telescoping arm with **two pivots**, one at its base on the hull and one at the
coupling on its tip. Two ships couple by bringing their two couplings within 1 m: magnets pull them together (each boom flexes
at its pivots and telescope), and at 0.1 m they snap and lock. Locked, the two booms make one jointed line between the ships
that lengthens, shortens and swings as they move.

- **Fighter boom** (all seven flyable hulls: Metis, Thebe, Adrastea, Amalthea, Carme, Himalia, Elara): about **5 m** fully
  extended, stows short and out of the way. Extended and free, it points **straight ahead along the hull**, so the pilot sees
  the coupling in the forward view: the coupling is what they fly.
- **Supplier boom** (the Carme tanker's, the depot's): up to **20 m** fully extended. It presents its coupling for a fighter to
  fly to. The Carme carries only the supplier boom (it's the tanker, so it doesn't need a fighter's too). The depot gets a
  supplier boom in place of its hose reel.
- **One coupling for every boom (androgynous).** Any two couplings mate: fighter to tanker now, and later any two ships (the
  next milestone lets any two ships exchange water, oxygen and ammunition, and leads to salvage). So there's no male/female:
  one design, face to face, like a docking collar in miniature.

Today's parts it replaces: `fuel/probe` (the fixed probe on every hull), `carme/boom-base` and `carme/boom-extension` (the Carme's
lowering boom), and `fuel/hose-reel` (the depot's). Keep those files; the game side swaps the ship files over when the new parts
are approved.

## Parts and the node chain

A ship file moves nodes, not pieces of one part, so each moving piece is its own part. Suggested set, per boom type
(`boom/fighter-…` and `boom/supplier-…`; names are yours to choose):

| node | part | joint (on the node) | channel |
|---|---|---|---|
| mount | base plate on the hull, at the old probe's socket (`fuel.probe` attach) | fixed | — |
| stow | the fold that stows a fighter's boom (a supplier's lowers, as the Carme's does today) | revolute | `boom.stow` 0..1 (0 stowed, 1 deployed) |
| yaw yoke | base pivot, first axis | revolute about the yoke's Y | `boom.base_yaw`, degrees |
| pitch head | base pivot, second axis | revolute about X | `boom.base_pitch`, degrees |
| tube 1 | outer tube, fixed to the head | fixed | — |
| tube 2 … n | nested tubes, each sliding out of the one before | prismatic along +Z | `boom.extension` 0..1, each with its own `scale` (its travel) |
| tip yaw | tip pivot, first axis | revolute about Y | `boom.tip_yaw`, degrees |
| tip pitch | tip pivot, second axis | revolute about X | `boom.tip_pitch`, degrees |
| coupling | the magnetic coupling, its face socket on +Z | fixed | — |

- **Frames:** +Z is along the boom (out from the hull when deployed), +Y up, as every part. Joints and channels are in
  `docs/ship-parts.md` ("Joints"); the forge's route into the game is `docs/partforge/into-the-game.md`.
- **Channel ranges** (the game sets them; the hangar sweeps them): `boom.base_yaw` and `boom.base_pitch` −45..45°;
  `boom.tip_yaw` and `boom.tip_pitch` −60..60° (the coupling must swing to meet another face to face); `boom.extension` 0..1;
  `boom.stow` 0..1. Please check the pivots can reach those angles without clipping their own yokes, and say if a range has to
  shrink.
- **Telescope:** fighter, about 1.4 m retracted to 5.0 m extended (say four tubes); supplier, about 4.5 m to 20 m (say five).
  Tubes should overlap at full extension (no floating sections) and nest without passing through each other.
- **Coupling:** the same on both boom types, about 0.35 m across. A flat ring face with a visible magnetic collar (an
  `Accent` or emissive ring the game can light when it captures and locks), alignment guides, and a valve at the centre. The
  face socket `face` sits on the coupling's face, +Z out; it carries the port: `fuel` on the fighter boom, `fuel-supply` on
  the supplier's (with `reach_m` 20 and the old parts' `transfer_kg_s`: Carme 25, depot 40).
- **Mass:** fighter boom about 60 kg in all, supplier about 400 kg (spread over the nodes' parts).
- **Stowed fighter boom:** short and folded so it doesn't block the forward view or clip the hull (the mount positions differ per
  hull; the game side will place the mounts, but a compact base helps every hull).

## Numbers the game needs

The game moves the boom itself (to point the coupling at the other one, to bend as a line), so it needs the geometry. Please put
these in the coupling part's `specs` (or tell us where they belong), all in the boom's deployed frame from the base pivot:

- `boom_min_m`, `boom_max_m`: base pivot to coupling face, retracted and extended.
- `base_pivot`: the base pivot's position on the mount (metres), and `tip_pivot_to_face_m`: tip pivot to coupling face.
- `base_limit_deg`, `tip_limit_deg`: the pivots' reach, if they differ from the ranges above.

## Done means

- `sj_partforge preview` shows each boom sweeping its channels cleanly.
- `--check-assets` passes with no `CLIPS:` on the boom through its travel, mounted on at least the Metis and the Carme (a
  branch-local ship file is fine for checking).
- A node-chain snippet for a ship file (the table above, with your part ids, scales and ranges) so the game side can mount it on
  every hull.
- Hangar close-ups of both booms stowed and extended, the coupling filling the frame.
- Kyle reviews and approves before anything is merged into `develop`.
