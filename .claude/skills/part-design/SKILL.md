---
name: part-design
description: Design Jovian Skies ship parts from scratch with partforge, as building blocks for new ships, working up from quick concept diagrams to finished parts with the user choosing at each step. Use this whenever the user wants a new part or kit of parts, a redesign, variants, or a "teched up" version of something (engines, reactors, tanks, turrets, radiators, booms, docking gear, cockpit fittings), wants to work out how a new ship's insides fit together, says a part feels wrong, antiquated or too complex, or shares a sketch or reference picture for one, even if they only say "make me a..." and don't mention concepts or a process. Not for reviewing a whole cockpit view (cockpit-review) or for small fixes to a finished part.
---

# Part design

Work from cheap to expensive: words, then diagrams, then outlines, then quick concept models, then grey blocks, then the finished part, then the kit. The user
picks a direction while changing it still costs minutes.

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
| 0 | Brief | half a page of words | is this the right problem? |
| 1 | Arrangements | 4 to 6 flat diagrams on one sheet | what the pieces are and where they go |
| 2 | Outlines | 2 or 3 outlines of the chosen arrangement, to scale | the shape and proportions |
| 2b | Concept models | quick 3D models of every option still open, loose and assembled | which one to build |
| 3 | Grey blocks | rough `.forge` blocks joined to their neighbours, no hull, joints moving | does the assembly work, and could a hull go round it? |
| 4 | One finished part | detail, materials, triangle budget | is this the look? |
| 5 | The kit | sizes, variants, sample assemblies, docs | which blocks and sizes are worth having |

**Stop at the end of each stage** and show the result with one clear question. Don't start the next stage's work early: a sheet of
diagrams with one of them already modelled isn't a real choice.

**Enter at the right stage.** If the user brings a sketch or says exactly what they want, write the brief around it, draw it back
to them as a diagram, and go on. For a simple part (a bracket, a lamp, a tank with no moving pieces) do the brief and stages 1 and
2 as one short message with one sheet. The brief is never skipped: it is the only step that catches inherited mistakes.

**Going back is normal.** When feedback comes, first work out which stage it belongs to, and go back to that one:

| What the user says | What it is about | Go to |
|---|---|---|
| "what is that for?", "why does it have a...", "it could go anywhere" | function | 0 or 1 |
| "too complex", "it lost the hinge", "a magical ball joint" | arrangement | 1 |
| "antiquated", "bulky", "looks like a..." | shape | 2 |
| "too small", "they'd misalign", "the hose won't fit" | size and connections | 3 |
| "tech it up", "the glow", "too many polys" | finish | 4 |

Polishing at the wrong stage is what wastes the user's time. If the same complaint comes back twice, go one stage further back.

## Where the work lives

Keep each design in `docs/partforge/designs/<name>/`, in git, so any session can pick it up:

- `brief.md`: the brief, then a **decision log** at the end: date, stage, what was chosen, what was rejected and why, in the user's
  words where possible. Update it at each stop. Read it first when resuming.
- `2b-concept-models/`: the concept `.forge` file and its pictures.
- `1-arrangements/`, `2-outlines/`: the sketches (small text files) and their sheets.

Later stages live in `tools/partforge/parts/` as usual. For anything the user should look at, copy the pictures to
`~/Pictures/<name>/` and open that folder in Nautilus, because printed paths aren't clickable.

## Stage 0: the brief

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
7. **Budget.** Triangles for the whole assembly as it would be used, and where to spend them. Roughly 1,000 to 1,500 has suited
   a large part. Ask early: it decides how round things are.

## Stage 1: arrangements

Draw 4 to 6 arrangements that differ in **what the pieces are, how many, and where they sit**. Test: described in words with no
adjectives, would each still be different? Three engines with the same layout and different coils are one arrangement.

To find them, take the pieces from the brief and: split one; merge two; multiply one; move it (deep inside, amidships, on an
arm); turn it inside out; share one between several. Include the user's own idea, the plain one, and one that seems odd but works.

Read `references/concept-diagrams.md`, write one small sketch file for each, and make the sheet:

```sh
python3 .claude/skills/part-design/scripts/concept_sheet.py docs/partforge/designs/<name>/1-arrangements
```

Keep them flat and plain. Under each, one thing it is good at and one thing it costs, and note what kind of new ship it invites. Say which you'd
choose and why, then ask. Mixing is welcome ("C, but with B's nozzle"): redraw the mix before going on.

Draw the blocks bare, without a hull. A thin dashed line may show where a hull could go.

Check here, not later, that the game can support it: how `ShipSpecBuild.cpp` reads the specs, and whether a joint or channel is
needed. An arrangement that needs game code is still allowed, but say so.

## Stage 2: outlines

For the chosen arrangement only, draw 2 or 3 outlines with real dimensions, side and end views, with the 1.8 m pilot beside them
(`#pilot`), and with its ports marked. This is where character is decided: chunky or slim, long or stubby, what sticks out.
Filled shapes and a few lines; no materials. A part should be recognisable from its outline alone.

For a kit, draw each option twice: the loose blocks, then two assemblies. Work out lengths and widths from the drawing instead of
guessing, and look for blocks that overlap: to scale, a sketch can catch that.

## Stage 2b: concept models

Flat outlines are often too rough to choose from. When the user can't decide, or asks, model **every option still open** to the same
level: real sizes, the function visible (what glows, moves, connects), the game's materials, no triangle budget, no sockets or joints.
Modelling only the favourite isn't a choice. One `.forge` file in `2b-concept-models/`, with shared pieces written once, holds a scene
for each view: the loose blocks, the smallest assembly and the biggest, each with a pilot. Photograph every option from the same
angles in the hangar (`SHOT_ARGS=--no-hud`), a few at a time. `docs/partforge/designs/fusion-power/2b-concept-models/` is an example,
with its `shoot.sh`. These are throwaway: stage 3 starts again with real parts.

## Stage 3: grey blocks

Build it in `.forge` from boxes, turns and lofts at about a tenth of the detail, in one or two grey materials, split into the parts
and joints it will really have, with a socket at each port. Then make a **bench ship**: a ship file with only the blocks, on a bare
frame, in at least two different assemblies (say, one core with one nozzle, and four round a big one). A block that works in only
one assembly is not a building block yet. Read `references/build-and-check.md` for the commands and the traps.

Look at how the assembly packs: what gaps it leaves, what sticks out, what outline a hull would have to take. Problems found here are
cheap: clips, ports that don't meet, radiation aimed at the crew, a nozzle with no clear exhaust. If the pilot would see it, look
from where the cockpit would be. Fix them before adding any detail. Show two or three pictures.

## Stage 4: one finished part

Finish **one** size of **one** variant. Spend triangles where the function shows: the thing that glows, moves, grips or connects.
Leave broad surfaces plain. Reuse the components and finishes in `tools/partforge/parts/lib/`, so ships look like one technology.

Compare the sheet with the outline from stage 2 and the brief's inheritance check: detail tends to bring back habits. Show the
sheet, a picture in an assembly, and the triangle count against the budget.

## Stage 5: the kit

Only after the user likes the finished one: sizes and variants. Sizes should differ in more than scale (more sides, more coils), since
a big part is seen in more detail. Each earns its place by letting someone build a ship they couldn't build before. Show two or three
sample assemblies that would each make a different ship, bare, as the starting point for a hull. The hull is its own design, started
with its own brief.

Then run every check in `references/build-and-check.md`, write the numbers, ports and node chain in `docs/partforge/into-the-game.md`,
update `library.md` and the journal, and commit.

Partforge work stays on its own branch. Changing the built-in ships is a separate step that the user approves; don't take a liked
design as permission to merge or push.

## Talking to the user

- One question at each stop, with your recommendation. They answer fast when the choice is visible.
- Keep their words. "Hinge" means a hinge you can see.
- If they send a picture, first say what you see in it that matters, before drawing.
- Say plainly what wasn't tested, such as assemblies not tried or power figures that are guesses.
