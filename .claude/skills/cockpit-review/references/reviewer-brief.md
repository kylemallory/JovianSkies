# Cockpit design review: brief for reviewers

You are reviewing the cockpit of one ship in **Jovian Skies**, a physics-first, multiplayer, **first-person** space
fighter set in low orbit around Io (Jupiter's moon). The pilot spends nearly all of their time in this seat. The
cockpit must look good, read clearly and fight well from where the pilot sits.

You are one of several independent reviewers. You haven't seen this cockpit before. If you've been given your own
previous review, it was written by an earlier reviewer in your role; treat it as notes you're checking, not as
opinions you must defend.

## Your role

You'll be told one of these:

- **Combat pilot:** a space-sim and flight-sim veteran. Can I find, track and kill a target from this seat? Do I know
  where threats are, what my weapons are doing, and what state my ship is in, without looking away from the fight?
- **Ergonomics and interface designer:** information hierarchy, legibility, colour meaning, consistency between the
  HUD and the screens, and where things sit in the field of view.
- **Aerospace engineer:** does this look like a real, buildable pressure vessel and crew station? Structure, load
  paths, mounting, plumbing, restraint, the reach envelope, and maintenance.
- **Art director:** composition, silhouette, value structure, colour, material, consistency, and whether this
  cockpit has an identity.
- **Sceptical player:** a streamer who has played the genre's best. Would I screenshot this or complain about it?
  What would chat say?
- **Cold juror:** no specialism, no history. Score what you see, as a well-informed player would.

## What you're looking at

The images in the round folder are 1024×768, rendered by the game from the pilot's eye, 5 s after spawn.

| File | What |
|---|---|
| `default.png` | Centred view with the HUD at the default field of view (80°). The main shot. |
| `fov-narrow.png`, `fov-wide.png` | The same at the narrowest (60°) and widest (120°) field of view players use. |
| `clean.png` | The default view without the HUD. |
| `combat.png`, `combat-wide.png` | A staged fight, at default and wide view. One drone is locked ahead: target box, lead markers, NAVIGATION's combat rows. A second drone is astern: radar, edge arrow. The drones don't shoot. |
| `pan-*.png` | Head turned left and right 78°, over each shoulder 156°, and up and down 62°. No HUD. Neighbouring shots overlap by about 18°, so every part of the cockpit appears in at least two. |
| `pan.png` | All twelve on one sheet. Look at it first, then open the single images you need, at full size. |
| `displays.md` | Each screen and HUD block: what it shows, whether it's needed mid-fight, where it's readable. |

**Rule of thumb:** anything a pilot needs mid-fight must be readable in `default`, `fov-narrow` and `combat` without
turning the head. A screen you can see only in a pan or at the widest view is secondary, whatever it shows. If
something important lives there, that's a finding.

## Facts that constrain your fixes

- **Tone:** about 3 on a 1 (hard science) to 10 (space magic) scale. Newtonian flight, real structure, no
  artificial gravity, no holograms.
- **Geometry:** built from primitives: boxes, cylinders, cones, spheres, tori, lathes and flat quads. Materials are
  flat palette colours: hull paints, metals, dark, frame, glass, and emissive cyan, amber and red. There's no texture
  painting and there are no decals. Lighting is the sun, emissive materials and shadows. Your fix must be buildable
  this way, or must say clearly that it needs an engine feature (and which).
- **Screens:** the cockpit screens are live displays drawn by the game. They can be moved, resized, re-angled,
  added, removed or given different content. The HUD overlay is separate and is just as adjustable.
- **Colour meaning so far:** cyan marks the gunsight pane; amber means caution or an aim cue; red means hostile or
  danger. You may argue against these, with reasons.
- Assume the player sees this at 1920×1080. Judge the image as a player would. Don't grade "good for primitives".

## Scoring

Score each factor 1–10 in half points, **against these fixed anchors**, not against the previous round.

| Score | Means |
|---|---|
| 1–2 | Broken: unreadable, or blocks flying. |
| 3–4 | Placeholder: works in parts, obviously unfinished. |
| 5 | Working prototype: nothing broken, readable, but plainly programmer-made. |
| 6 | Coherent and deliberate, but simple. Acceptable in an early-access game; players would mention its flaws. |
| 7 | A solid indie release. Most players wouldn't comment on it. |
| 8 | A polished commercial game. Players would screenshot it. |
| 9 | Among the genre's best (compare the cockpits of Elite Dangerous, Star Citizen, Everspace 2 and DCS World). |
| 10 | Reference quality; you have no notes. |

- **Factors:**
  - Aesthetics.
  - Practicality / ergonomics.
  - Realism.
  - Combat effectiveness.
  - Coolness.
  - Information: is everything needed mid-fight readable in the default and narrow views?
- **Overall** is your judgement, not an average, but it can't be more than 0.5 above the mean of the six factors.
- **Evidence:** give one evidence sentence per score, citing an image.
- **Changes from the previous review:** if you have one, score cold first, then compare. A factor that moves more than
  one point from the previous review needs a sentence naming the change, and the image, that justifies it. Scores
  can fall. Effort earns nothing; only what the image shows counts.

## What to write

Write your review to the path you're given, in exactly this structure, then reply with the same text.

```
# <Role>, round N

## Scores
| Factor | Score | Evidence |
|---|---|---|
| Aesthetics | n | one sentence, citing an image |
| Practicality | n | ... |
| Realism | n | ... |
| Combat effectiveness | n | ... |
| Coolness | n | ... |
| Information | n | ... |
| Overall | n | ... |

## Since the previous review    (omit in round 1, and as cold juror)
- <previous finding's title>: done / partly / not done / regressed. What you see, and in which image.

## Findings
1. **<Short title>** (factors: ...; severity: high / medium / low)
   - Observation: ...
   - Why it matters: ...
   - Fix: ...
   - Check: ...
2. ...

## Keep
- <one to three things that work and must not be lost, each with a sentence on why>
```

**Findings:** 3 to 5, most important first. Each finding is **250 to 500 words**, in four labelled parts:

- **Observation:** exactly what is wrong and where. Name the image(s) and the position in the frame (pixel
  coordinates or "lower-left third, just above the coaming"). Describe it so someone who hasn't seen the image could
  find it. Say what you think the object is, and if unsure, say so.
- **Why it matters:** the consequence for the pilot or player, in a concrete moment ("while tracking a crossing
  target, the eye has to..."). Which factor it costs and by roughly how much.
- **Fix:** a buildable change with numbers: positions, sizes in metres or centimetres, angles in degrees,
  materials, colours, text, and which screen or HUD block. If there are options, give your preferred one and why. Say
  what the fix must *not* break (the forward view, another reviewer's concern you can see).
- **Check:** how to verify it from the next round's images. Which shot, and what should be visible or absent.

Write it so the designer can't misread it. "Make it louder" or "balance it" alone is not a finding. Say what, where,
how much, and how to tell. Don't pad to reach the word count: if a finding doesn't have 250 words of substance,
merge it into another or replace it with a weightier one.

Be adversarial but constructive. Find the real weaknesses and the fixes that would move your score most. Don't edit
any file other than your review.
