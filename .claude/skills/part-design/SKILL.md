---
name: part-design
description: Design Jovian Skies ship parts from scratch with partforge, as building blocks for new ships, working up from quick concept diagrams to finished parts with the user choosing at each step. Use this whenever the user wants a new part or kit of parts, a redesign, variants, or a "teched up" version of something (engines, reactors, tanks, turrets, radiators, booms, docking gear, cockpit fittings), wants to work out how a new ship's insides fit together, says a part feels wrong, antiquated or too complex, or shares a sketch or reference picture for one, even if they only say "make me a..." and don't mention concepts or a process. Not for reviewing a whole cockpit view (cockpit-review) or for small fixes to a finished part.
---

# Part design

Work from cheap to expensive: the overview, then how it works, then a concept mockup, then a refined one, then the final build. The
user picks a direction while changing it still costs minutes.

**Parts are building blocks for new ships.** Blocks are assembled first, and then a hull is designed to enclose them. So a part is
not shaped by any existing ship: not its size, its mounts, or its looks. What it must get right is its **function** and its
**connections** to the other blocks. The existing ships are a source of numbers and lessons, and a possible later home; they are
never the brief, unless the user asks for a part for one of them.

Why this exists. The resupply boom was modelled in full four times, because the arrangement of its joints was only questioned
once there was a finished model to look at. Nine finished engines had to be rethought because they inherited a nose cone from the
part they replaced: nobody had asked what it was for in a vacuum, or whether a reactor and its nozzle had to be one object. Both
were questions a five-minute diagram would have raised. Good modelling can't fix a wrong arrangement, and a polished picture
hides one, because people start talking about the finish.

## The stages

| | Stage | Make | The user decides |
|---|---|---|---|
| 1 | Overview | the brief, half a page; 4 to 6 flat diagrams of ways to arrange the pieces | is this the right problem, and which arrangement? |
| 2A | In the world | one diagram: everything that passes between the part and the rest of the ship | are the connections right? |
| 2B | Breakdown | a cutaway of each part, with its sub-components numbered and explained | does it make sense how it works? |
| 3 | Conceptual mockup | outlines to scale, then quick 3D models of the options, showing what 2B found | which one, and its shape |
| 4 | Refined mockup | the chosen one as real parts with ports and joints, in two assemblies; then the look of one | does it fit together, and is this the look? |
| 5 | Final build | finished within the triangle budget; then sizes, variants, checks, docs | which are worth having |

2A and 2B are shown together, as one stop.

**Stop at the end of each stage** and show the result with one clear question. Don't start the next stage's work early: a sheet of
diagrams with one of them already modelled isn't a real choice.

**Enter at the right stage.** If the user brings a sketch or says exactly what they want, write the brief around it, draw it back
to them as a diagram, and go on. For a simple part (a bracket, a lamp, a plain tank) do stages 1 and 2 as one short message with one
sheet. The brief and the breakdown are never skipped: the brief catches inherited mistakes, and without the breakdown a mockup
is only decoration.

**Going back is normal.** When feedback comes, first work out which stage it belongs to, and go back to that one:

| What the user says | What it is about | Go to |
|---|---|---|
| "what is that for?", "why does it have a...", "it could go anywhere" | function | 1 |
| "too complex", "it lost the hinge", "a magical ball joint" | arrangement | 1 |
| "how does it work?", "what feeds it?", "where does the heat go?" | the workings | 2 |
| "antiquated", "bulky", "looks like a...", "too rough" | shape | 3 |
| "too small", "they'd misalign", "the hose won't fit" | size and connections | 4 |
| "tech it up", "the glow", "too many polys" | finish: but first look in 2B for a real piece to show | 4 or 5 |

Polishing at the wrong stage is what wastes the user's time. If the same complaint comes back twice, go one stage further back.

## Where the work lives

Keep each design in `docs/partforge/designs/<name>/`, in git, so any session can pick it up:

- `brief.md`: the brief, then a **decision log** at the end: date, stage, what was chosen, what was rejected and why, in the user's
  words where possible. Update it at each stop. Read it first when resuming.
- `1-arrangements/`, `2a-world/`, `2b-breakdown/`, `3-outlines/`: the drawings (small text files) and their sheets.
- `3-concept-models/`: the concept `.forge` file and its pictures.

`docs/partforge/designs/fusion-power/` is a worked example.

Later stages live in `tools/partforge/parts/` as usual. For anything the user should look at, copy the pictures to
`~/Pictures/Jovian Skies/PartForge/<name>/` (one folder for each part, a subfolder for each stage) and open that folder in Nautilus, because printed paths aren't clickable.

## Stage 1: overview

### The brief

Copy `references/brief-template.md`. Before writing it, read what `docs/design-notes.md` has decided, what the
flight model reads (`docs/ship-parts.md`), and what comparable parts weigh and give, for the numbers only. Then answer, in this order:

1. **What does it do?** One sentence with no shape words. "Turns water and fusion power into thrust", not "a nacelle".
2. **What are its real pieces, and what passes between them?** Power, propellant, heat, plasma, people, force. This list is what the
   diagrams rearrange.
3. **What does being in space change?** No air: no streamlining, nose cones, fins or intakes. No up. Heat leaves only by radiating.
   Neutrons need distance or a shield between the core and the crew. Thrust should pass near the centre of mass. Mass costs.
4. **The inheritance check.** List every visible feature of the current part and of whatever came to mind first, and what each is
   for. Anything whose answer is "the old one had it" or "it looks like an engine" is dropped, or kept knowingly as style.
5. **Connections.** For each thing that passes in or out, name a port: what flows, roughly how wide, and whether it may bend, move or
   be long. Say what carries the load. Look in `docs/partforge/designs/` for ports other blocks already use, and match them: a kit
   only works if the blocks agree. Say too what a hull must leave clear: exhaust, heat, access, swing.
6. **Fixed or free?** Separate true limits (what the flight model reads, principles in AGENTS.md) from habits (an old part's size,
   its mounting place, being one object).
7. **Budget.** Triangles: **about 1,200 for a ship part** (the user's figure), and more for a key part that is a ship's centrepiece,
   agreed with the user. Say where they will be spent. It decides how round things are.

### Arrangements

Draw 4 to 6 arrangements that differ in **what the pieces are, how many, and where they sit**. Test: described in words with no
adjectives, would each still be different? Three engines with the same layout and different coils are one arrangement.

To find them, take the pieces from the brief and: split one; merge two; multiply one; move it (deep inside, amidships, on an
arm); turn it inside out; share one between several. Include the user's own idea, the plain one, and one that seems odd but works.

Read `references/concept-diagrams.md`, write one small sketch file for each, and make the sheet:

```sh
python3 .claude/skills/part-design/scripts/concept_sheet.py docs/partforge/designs/<name>/1-arrangements
```

Keep them flat and plain, but in true shapes: trace finished parts and draw hulls as curves (`scripts/outline.py`). Under each, one thing it is good at and one thing it costs, and note what kind of new ship it invites. Say which you'd
choose and why, then ask. Mixing is welcome ("C, but with B's nozzle"): redraw the mix before going on.

For a part, draw the blocks bare; a thin dashed line may show where a hull could go. **For a whole ship, the ship is the proposal and the hull binds it together:** design a hull for every option, and show every major part joined to it (radiators, guns, thrusters and boom too). Never leave one out to keep a sketch simple.

Check here, not later, that the game can support it: how `ShipSpecBuild.cpp` reads the specs, and whether a joint or channel is
needed. An arrangement that needs game code is still allowed, but say so.

## Stage 2: how it works

The point is to understand the part before giving it a shape, so that the shape comes from its workings. The sub-components aren't
separate parts in the game. They are the reasons the outside looks as it does. Read `references/breakdowns.md` for the drawing format.

**2A, in the world.** One diagram with the part in the middle and everything it touches round it: what feeds it, what it feeds, power,
heat, control, force, and what must be kept away. For each line say what passes, roughly how much, and what that asks of the
part. Work out rough amounts, because they decide sizes: a fusion core burns 0.2 kg of fuel an hour but its nozzle drinks 16 kg of
water a second, so one gets a clip-in flask and the other a main pipe. Say where a figure or a technology is your assumption.

**2B, breakdown.** A cutaway of each part, with 8 to 10 numbered sub-components. For each: **what it does**, and **what the part
has because of it**: a shape, a box, a pipe, or nothing outside. Ask of every part: what does the work? What holds it, feeds it, starts
it, cools it, controls it? What takes the load? How is it serviced, and from which side? What happens when it fails?

```sh
python3 .claude/skills/part-design/scripts/breakdown_sheet.py docs/partforge/designs/<name>/2b-breakdown
```

**End each page with what it changes in the design.** This is the test of whether the page was worth drawing. If nothing changes,
the breakdown was fitted to a shape you already had: look again. Expect some options to fall here (a core that needs five of its six
sides for machinery can't have six ports). Say so plainly, and correct the brief.

Keep to believable physics in plain words. Where something is there only for looks, call it style and let the user choose.

## Stage 3: conceptual mockup

**Outlines first.** Draw 2 or 3 outlines with real dimensions, side and end views, with the 1.8 m pilot beside them (`#pilot`) and
the ports marked. This is where character is decided: chunky or slim, long or stubby, what sticks out. Filled shapes and a few lines;
no materials. A part should be recognisable from its outline alone. For a kit, draw each option twice: the loose blocks, then two
assemblies. Work out lengths and widths from the drawing instead of guessing, and look for blocks that overlap.

**Then quick 3D models.** Flat outlines are often too rough to choose from. Model **every option still open** to the same level: real
sizes, the game's materials, no triangle budget, no sockets or joints. Modelling only the favourite isn't a choice. Go down the 2B
table: everything in its last column should be there, simply, and anything on the model that isn't in the table needs a reason. One
`.forge` file in `3-concept-models/`, with shared pieces written once, holds a scene for each view: the loose blocks, the smallest
assembly and the biggest, each with a pilot. Photograph every option from the same angles in the hangar (`SHOT_ARGS=--no-hud`), a few
at a time; see the example's `shoot.sh`.

**Let the models open.** Give each block an `apart` param (0 closed, 1 pulled open) that slides its sub-components away from each other, with
a slider so the user can work it in the preview window. Show that view with names on it (`scripts/label_shot.py`): it proves that the
pieces from 2B are really there. Look at the labelled picture at full size, because markers easily land on the wrong piece.

## Stage 4: refined mockup

**Real parts, plain.** Build the chosen one in `.forge`, split into the parts and joints it will really have, with a socket at each
port, at about a tenth of the detail. Then make a **bench ship**: a ship file with only the blocks, on a bare frame, in at least two
different assemblies (say, one core with one nozzle, and several round a big one). A block that works in only one assembly is not a
building block yet. Read `references/build-and-check.md` for the commands and the traps.

Look at how the assembly packs: what gaps it leaves, what sticks out, what outline a hull would have to take, whether the service side
can be reached. Problems found here are cheap: clips, ports that don't meet, radiation aimed at the crew, a nozzle with no clear
exhaust. If the pilot would see it, look from where the cockpit would be.

**Then the look.** On one block, work out materials, light and the main details, taken from 2B. Show it alone and in an assembly.

## Stage 5: final build

Finish **one** size of **one** variant within the triangle budget. Set `solid 1`, which leaves out triangles buried inside the part, and look
at it from several sides with it on and off. Spend triangles where the function shows: the thing that glows,
moves, grips or connects. Leave broad surfaces plain. Reuse the components and finishes in `tools/partforge/parts/lib/`, so ships look
like one technology. Compare it with the breakdown and the brief's inheritance check: detail tends to bring back habits. Show the
sheet, a picture in an assembly, and the triangle count against the budget.

Only after the user likes it: sizes and variants. Sizes should differ in more than scale (more sides, more coils), since a big part is
seen in more detail. Each earns its place by letting someone build a ship they couldn't build before. Show two or three sample
assemblies that would each make a different ship, bare, as the starting point for a hull. The hull is its own design, with its own brief.

Then run every check in `references/build-and-check.md`, write the numbers, ports and node chain in `docs/partforge/into-the-game.md`,
update `library.md` and the journal, and commit.

Partforge work stays on its own branch. Changing the built-in ships is a separate step that the user approves; don't take a liked
design as permission to merge or push.

## Talking to the user

- One question at each stop, with your recommendation. They answer fast when the choice is visible.
- Keep their words. "Hinge" means a hinge you can see.
- If they send a picture, first say what you see in it that matters, before drawing.
- Say plainly what wasn't tested, such as assemblies not tried or power figures that are guesses.
