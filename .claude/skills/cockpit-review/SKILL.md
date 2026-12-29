---
name: cockpit-review
description: Run a multi-round adversarial design review of a Jovian Skies ship cockpit. Each round, fresh reviewer subagents score screenshots and give long, specific, buildable findings; the designer integrates them, checks their own work, and reshoots. Use this whenever the user asks to review, critique, rate, refine or polish a cockpit (or "the view from the seat", the canopy, the cockpit screens or the HUD layout of a hull), even if they don't say "review cycle". The same loop can be adapted for ship exteriors.
---

# Cockpit design review

A loop that improves one hull's cockpit using independent critics. It replaces "the designer looks at their own work"
with five reviewers who don't share the designer's assumptions. It is built to resist the two ways the first run of
this process failed:

- **Score inflation.** The first Metis run reported 4.5–5 → 8.5. The user, looking at the same images, judged it 5 → 6.5.
  Reviewers who kept their whole conversation drifted upward: they rewarded effort, read the designer's upbeat notes,
  and anchored on their own last score.
- **Vague feedback.** Findings like "balance the gold triangle" or "make it louder" left the designer guessing, so
  the designer's interpretation, not the reviewer's intent, decided what changed.

Hence the rules below: **a fresh reviewer every round**, fed only its own previous written assessment; **absolute
score anchors**; **neutral change notes**; **long, structured findings** (250–500 words each), checked by a script; and a
**cold juror** with no history at the start and the end.

## Inputs

- The hull id (e.g. `metis`). Ask if it isn't clear. Review one hull at a time.
- Rounds: default 8. Target: every reviewer at 8.5 overall, by honest scoring. Use what the user gives.
- Read `docs/displays.md` and the hull's part generator (`tools/partgen/<Hull>.cpp`) before round 1.

## Before round 1

1. **Snapshot.** Commit the current state, then work on a branch (`cockpit-review` or `cockpit-review-<hull>`).
   Commit after each round, locally. Never push unless the user asks.
2. **Shots.** `tools/cockpit_shots.sh <hull> reviews/<hull>/round-1`. It renders 12 shots at 1024×768, 5 s after
   spawn, including the default view at the narrowest and widest field of view (`fov-narrow`, `fov-wide`), and a
   staged fight at default and wide (`combat`, `combat-wide`). It also writes a 4×3 sheet (`pan.png`). Look at every
   image yourself before sending them.
3. **Display audit.** Write `reviews/<hull>/round-1/displays.md`: one row per screen and HUD block, with what it
   shows, whether a pilot needs it mid-fight, and in which shots it is readable. Anything needed mid-fight must be
   readable in `default`, `fov-narrow` and `combat` without turning the head. A screen that only shows in `fov-wide`
   or a pan is secondary, whatever it holds. Reviewers get this table.
4. **Cold read.** Spawn one juror (`references/reviewer-brief.md`, role "cold juror", no history). It scores
   `round-1` and writes `reviews/<hull>/cold-read-start.md`. Its overall score is the baseline the user will compare
   against.

## Each round

### 1. Review: five fresh reviewers, in parallel

Spawn five **new** subagents in one message (never resume an earlier reviewer). The roles are in the brief: combat
pilot, ergonomics and interface designer, aerospace engineer, art director, sceptical player. Each prompt contains
only:

- the path to `references/reviewer-brief.md` (absolute path; tell them to read it first);
- their role;
- the round folder, and the path to write their review: `reviews/<hull>/round-N/review-<role>.md`;
- from round 2: the path to **their own** previous review (`round-(N-1)/review-<role>.md`), and the designer's
  change notes for this round (`round-N/changes.md`).

They read the images themselves. Don't paste your opinions into the prompt.

**Change notes** (`changes.md`) are a factual list: what moved, by how much, which finding it answers, and what was
deliberately not done and why. Don't use adjectives about your own work ("finally reads", "much cleaner"), don't
mention the target or other reviewers' scores, and don't tell reviewers what they will see. The notes say what was
done; the images show whether it worked.

### 2. Check the reviews

Run `python3 .claude/skills/cockpit-review/scripts/check_review.py reviews/<hull>/round-N/review-*.md`. It checks the
structure, 3–5 findings, 250–500 words per finding, the four labelled parts, and an evidence line per score. Send a
failing review back to **the same** reviewer once (SendMessage, quoting the checker's complaint). If it fails again,
keep it and note that in the triage.

### 3. Triage

Write `round-N/triage.md`: every finding from every reviewer, with your decision.

| Reviewer | # | Finding | Decision | Reason / plan |
|---|---|---|---|---|

- **Decisions:** accept, partly, or reject.
- **Rejecting is fine with a reason:** not buildable, contradicts the design principles in AGENTS.md, conflicts with
  another reviewer, or is out of scope (say which milestone it belongs to).
- **Resolving conflicts:** when reviewers conflict, decide using the pilot's needs first (readable in a fight, a
  clear forward view), then realism, then looks. Record the decision.
- **Repeated findings:** a finding repeated by two or more reviewers, or carried over from last round, gets priority.

### 4. Integrate

Make the accepted changes: `tools/partgen/<Hull>.cpp` (regenerate as described in AGENTS.md; never `--force` over
hand-edited parts), the HUD and display tasks in `src/app/Hud.cpp`, and ship files directly. After each change:

1. Build.
2. `./build/jovian-skies --check-assets`.
3. `ctest --test-dir build -L fast`.
4. Look from the cockpit at the default field of view and both extremes. Sweep the pod's joints if the hull has them.
5. Test changes in `src/core` or `src/assets` as usual.

### 5. Reshoot and assess yourself

1. Shoot `round-(N+1)` (for the last round, `final`).
2. Write `round-N/self-assessment.md`:
   - for every accepted finding, whether it is fully done, partly done, or not done, citing the image that shows it;
   - an overall percentage (fully done = 1, partly done = 0.5, divided by the number accepted);
   - any regressions you see.
3. **Gate:**
   - If you're under 70%, keep integrating: don't start the next round.
   - A regression counts against you until it's fixed.
4. Commit the round.

## After the last round

1. **Cold read, final.** A fresh juror with no history scores `final/` → `reviews/<hull>/cold-read-final.md`.
2. **Contact sheet:**
   - Run `python3 .claude/skills/cockpit-review/scripts/contact_sheet.py reviews/<hull>`.
   - It writes `contact-sheet.png`: `default.png` from the start of each round, plus the final shot, labelled.
3. **Report to the user:**
   - the score table by round and reviewer;
   - both cold reads, side by side with the reviewers' final scores (a big gap means the reviewers drifted, so say so);
   - what changed most;
   - what was rejected and why;
   - what is left.
   - If the target wasn't reached by honest scoring, say so plainly. Never coach reviewers toward a number.
4. **Docs:**
   - the journal entry for the session;
   - rules that came out of the review go in `docs/design-notes.md`;
   - the review history stays in `reviews/` (git-ignored).

## Cost

Each round spawns five reviewers writing about 1,000–2,500 words each, plus a checker pass and occasional re-asks. Eight
rounds is roughly 40–45 reviewer runs. Mention this before starting if the user hasn't run the loop before.
