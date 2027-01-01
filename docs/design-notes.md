# Jovian Skies: Design Notes

Living record of design decisions and parked ideas. Newest decisions at the top of each section.

## Decisions

### 2026-12-31: The ship map (Kyle, with part forge)

Kyle asked for a component map of each ship (all its parts, especially those that can take damage) and a new SHIP view drawn from it; part forge makes each ship's map from its 2D mockups, the game draws it.

- **The hull holds still, seen from above, nose up;** the pod, its guns and the gimbal turn inside it, and the aim line shows the pod's heading (a dot when it looks straight up or down). The old view turned the hull round the pod. Kyle approved part forge's draft, which holds still: labels, tank levels and small parts stay in place and readable.
- **Outlines are flat `[x, z]` loops per ship** (format in `docs/ship-parts.md`, "Components"), not 3D and not per part: from above some parts hide others, so each ship's map moves or narrows them. So outlines are for reading only, and hits come from the nodes.
- **Live now:** the water in the tanks, coilgun rounds, the drives' flames, RCS jets firing, the radiators (glowing with their load when out), the aim. Colouring parts by their state (cyan, amber, red, lost) waits for the damage milestone; the draft's limits (amber 60%, red 30%) are placeholders.
- **Not in the format yet:** hit points, armour, effects, repair. Those belong to the damage milestone's own note.

### 2026-12-31: The resupply boom stows inside the hull, on a carriage (Kyle)

- **Why the boom moves off the tank.** The boom's base is the junction for every ship system it supplies: propellant, water, oxygen, ammunition. All of those live in the hull, not in one tank, so the base belongs in the hull too.
- **The shoulder sits forward and near the centre** (on the Metis, the right yoke post). That gives the most reach from the front of the ship and the widest range of movement in the hemisphere round the shoulder.
- **Stowed, the boom is inside the hull and out of sight.** Stowing never swings it through the cockpit or other solid parts, and nothing sticks out to be clipped off or shot away.
- **The mechanism: a carriage.** The existing boom part is unchanged and mounts on a carriage, a separate part with one straight sliding motion that carries its contents from inside the hull to outside and back. The preferred form is a square tubular cage that houses the retracted boom.
  - Deploying, the carriage runs out first; only then does the boom move. The boom is never solved, and can't mate, unless the carriage is fully out.
  - Stowing, the boom returns to its stowed pose first; only then does the carriage retract.
  - The carriage's position goes over the network with the boom's joints (a protocol bump).
- **Optional per hull.** Hulls without a carriage keep the boom as it is today.
- **The carriage is a general part:** several sizes, one action. The boom is its first use; other contents are parked ideas.
- Rejected on the way: a recessed slot with the hinge aft (the straight boom can't reach ahead of the pod without crossing the gimbal rings), and a hinge on top of the yoke post (still outside the hull, coupling not at the port).

### 2026-12-31: Resupply items are named, and the mechanism doesn't know what they are (Kyle)

- **Why:** "rounds" implied coilgun rounds, but more weapons with other ammunition are coming. Kyle: be specific now, and keep the resupply mechanism agnostic.
- **The item table** (`src/core/Supply.h`): water, oxygen and coilgun rounds. Each has an id, a label, a unit, whether it moves whole or by mass, its rate over a line, and how the dialog steps it.
- **Only `Supply.cpp` knows where an item lives in a ship** (`supplyRoom`, `supplyHeld`, `supplyAdd`, `supplyTake`). The link, deals, the network (`SJ15`), the bus (protocol 2), the HUD and the dialog carry amounts by item and loop over the table.
- **Adding a weapon's ammunition** is a row in the table, a case in each of the four functions, and its stock on tankers and the depot.
- **Names:** commands take `coilgun_rounds` (or `coilgun`); a bare `rounds` or `ammo` is refused, so it can't be mistaken for another weapon's. The bus field is `coilgun_rounds`, matching `ship.state`'s per-gun field.
- **A link ends "empty"** when the supplier ran out of something it had while the receiver had room for more; something the supplier never carried doesn't count.
- **Out of scope:** other weapons, more ammunition types, and per-item supplier limits beyond what tankers carry today.

### 2026-12-31: Headless pilots, a dedicated server, and the client SDK (Kyle)

Kyle asked for a server that runs on Sol (a Linux home server) in a terminal with no display, and a headless client that
bots and agents can fly, as a client SDK to build tests on. A server GUI would be nice later; headless comes first.

- **One program.** The game itself, with `--headless` (a pilot) or `--server` (a host that flies no ship). Both use Qt's
  offscreen platform: no window, GPU or sound. The simulation is the same code that runs under a window (`GameWindow::simulate`,
  split out of `paintGL`), stepped by a timer. Not a separate server binary or a session library extracted from the app:
  that was the first plan, but the one-program route reuses all of it at once and keeps one code path.
- **The server is a spectator.** `World::spectator`: it never spawns, and waves wait until a pilot is in. Snapshots carry
  only the pilots; their origin is the pilots' mean position. The console reads stdin.
- **The SDK is the ship bus.** Everything a player can do is a console command, so a bot flies with the same commands and
  flight computer a player has; state comes from bus topics. `tools/sjclient.py` (Python 3, standard library) wraps it:
  `Fleet` starts a server and pilots with temporary settings on private ports, kept off the LAN list (`--port`,
  `--no-announce`); `Pilot.cmd()` and `Pilot.state(topic)`. A C++ SDK isn't needed while the bus covers it.
- **Out of scope for now:** the server GUI, internet play (NAT, relays), and bots that fight.

### 2026-12-31: Locked booms travel to their meeting point together

Two pilots' couplings rarely join on the line between the boom mounts. Once locked, both booms used to head straight for
the meeting point on that line, each along its own path at its own pace, and the joined faces were pulled up to 0.8 m
apart: past the 0.4 m break limit, so the link broke a second after it formed. Now each boom aims at the partner's face
as it is, a step (`kMeetStep`, 0.15 m) on toward the meeting point, so the two faces move there together (about 0.1 m/s).

Each side also locks on its own, when its own magnets have drawn the faces in, which can be a second or more apart. A
partner whose boom is still capturing ours gets 5 s to agree to the lock (before, 0.5 s), and a partner who lets go ends
the link as released, not lost.

### 2026-12-30: Ship-to-ship exchange: scope and first decisions (Kyle)

The first of v0.2.0's three milestones (then docking, then damage).

- **In:** two piloted ships (LAN) couple boom to boom with the same alignment zone, magnets and lock as a tanker. `resupply give [item [amount]]` offers, `resupply request [item [amount]]` asks; the other pilot sees it on the RESUPPLY display and answers `ack` or `nak`; then water, rounds and oxygen flow from the giver's own tanks and magazines. Display, log, ship-bus fields and the wire (a protocol bump).
- **Out:** coupling to wrecks (salvage, the workshop), AI drones trading, any economy, docking (next).
- **Exchange is resupply.** The boom does one thing, whoever it is coupled to: there is no exchange mode. A tanker, the depot and another pilot all go through the same coupling, lock, link and flow; the only new layer is the agreement (request, give, ack, nak) that says what moves and which way. A tanker or the depot is a partner that always says yes. Code that assumes the partner is a tanker is made general, not copied.
- **Both booms meet.** Each extended boom turns to face the other in the 5 m alignment zone; whoever flies closes the gap.
- **The giver sets the amount.** No reserve is enforced: a pilot can give everything, down to empty.
- **Enter accepts, Backspace refuses** (rebindable). Backspace already ejects when held, so it tells the two apart: a tap while an offer is waiting refuses it; held, it still ejects.

### 2026-12-30: Couplings meet on a shared axis; MISALIGNED only when stuck (Kyle)

- **Closing in through the alignment zone (5 m to 1 m), each coupling turns more and more toward a shared axis halfway between the two facings** (`boomFacingGoal`), rather than at the other's position or face. Each turns only half the difference. Kyle's case (1.1 m apart, 1 m across, 119° off) went MISALIGNED; now the faces come to 1° apart (`testBoomSideBySide`). The pilot closes the remaining offset across.
- **MISALIGNED counts only the time a coupling is off and not coming round** (closing on its goal by less than 2°/s). One still turning is not stuck.
- **The BOOM [L] / REMOTE BOOM row is the top row in every state.** Both read EXTENDING n% and STOWING n% while moving.

### 2026-12-30: Up close the couplings turn face to face; TOO CLOSE only when it is (Kyle)

- **Inside the magnets' range (1 m) each coupling turns more and more to face the other's face**, not toward the other's position (`boomFacingGoal`). Side by side, "toward the other" pointed both at each other's edge, so they never turned to mate. Now a coupling 100° off mates, which it used to refuse. One facing nearly the same way as ours (150°) still can't: MISALIGNED, "BOTH AT LIMITS: COME ROUND".
- **TOO CLOSE only when their coupling is more than 1.5 m behind ours, or nearer the seat than 60% of our coupling's distance** (in at the cockpit). Just behind ours, the two still turn and mate.

### 2026-12-30: Resupply prompts are status lines; the HUD carries less (Kyle)

- **Prompts state status, not instructions.** We aren't training rookies. States are indicator chips, like the systems display's GIMBAL [Z]: BOOM [L] says only what the boom is doing (STOWED, EXTENDING, EXTENDED, CAPTURING, LOCKING, MATED, BROKEN AWAY, STOWING; the tank's FULL is on the FLOW chip). It is paired with REMOTE BOOM (the supplier's: STOWED, EXTENDING n%, EXTENDED, CAPTURING, MATED), one row drawn by one piece of code in the same place in every state of the display. It is always shown; alerts take the key's place, not its, "TARGET [T]: NO SUPPLIER", "LINE [L]: REQUEST". Alerts are a word or two: "TOO CLOSE / BACK OFF", "MISALIGNED / OURS 30° OFF: TURN". This applies to all display copy from here on.
- **No resupply banner on the HUD for a boom hull.** It floated over the couplings and repeated the resupply display. Once mated, the display's boxes show flow, taken, propellant, rounds and oxygen, tension and strain. Probe hulls keep the HUD box: they have no coupling scope.
- **GIMBAL LOCKED moved off the HUD banners** into the SHIP console (and the chase view's ship display).
- **Larger coupling squares** on the resupply display.

### 2026-12-30: The resupply display draws the couplings; TOO CLOSE is critical (Kyle)

- **The couplings in wire frame** replace the ring and the cross. Each is a square with its three petals and an arrow out of its face, seen from a little above and behind ours (35°).
  - **Theirs** sits where it is across our axis (the log rings), turned as it is turned, its petals turned by the roll still to take up. Nearer is larger; behind ours, larger still and red.
  - **Mated:** one square, one arrow up and one down.
- **TOO CLOSE** (their coupling behind ours, between our coupling and our ship, not held by the magnets) is a critical alert:
  - The alert rule is `World::couplingTooClose`, shared by the screen and the alarm.
  - The panel edge and range box flash red, and a flashing banner replaces the hint.
  - The critical alarm sounds every second, and MASTER CAUTION lights.
  - It no longer sits over the scope. MISALIGNED uses the same banner place, steady.
- **Chase view:** while the boom is out, the resupply display goes on the HUD at middle right (`hud.mr`, empty by default). Like the cockpit screen's swap, it is never saved.

### 2026-12-30: Coupled booms take the straight line between the ships (Kyle)

Kyle's sketch: once connected, the two booms should make the shortest, most direct path between the ships, limited by their joints; if one boom hits a limit, the other bends and telescopes to make up. (The joint used to settle halfway between where the tanker's coupling had been and where ours rests, a dog-leg.)

- **Locked, the joint moves onto the straight line between the two booms' mounts** (each boom's first moving joint, `boomMount`; the first version used the body origin by mistake, which left a dog-leg). It sits at our boom's straight length for its telescope, so ours lies straight. It sits as far from the receiver's mount as its coupling rests, and faces along the line, so both booms straighten along it.
- **Only as far as the receiver's boom can reach:** the target is where our boom's solver can actually get to. Our boom follows the tanker's face wherever it goes, so a limit on either side is made up by the other's joints.
- **Slowly,** at 0.5 m/s and 10°/s, so neither boom drags the other: peak strain 0.10 m (it breaks at 0.4).
- **While captured but not yet locked, the tanker holds still** and lets the magnets pull in. Moving it onto the line during capture stopped the lock.
- **Swivels near a straight bend are damped** (within 6°). A straight tip's swivel turns without moving the coupling, so the solver had spun it 60° and back as the bend passed through zero. Now the bend goes through zero instead.

### 2026-12-30: Boom joints move together, at the coupling's pace

Kyle: "still some janky movements… this should be standard inverse-kinematics stuff". Measured (a scratch program flying the Metis onto the Carme): no joint hunted back and forth, but (1) joint rates were in degrees, so the Carme's 15 m pole swung its coupling at up to 8 m/s and 46 m/s², and (2) each joint ran to its own target at its own pace, so one finished first and the coupling swung round a curve.

- **Each joint's rate is capped by how fast it moves the coupling**: 1.5 m/s free, 3 m/s reaching. A long pole's base turns slowly, the short tip joints quickly.
- **Coordinated motion:** all joints but the roll are paced to arrive together, so the coupling moves on a straight path.
- Peak coupling acceleration is now about 10 m/s² for both booms. Deploying takes 7.5 s (was about 4).
- Tried and dropped: making our locked boom follow theirs exactly each step. Its solver jumped between postures (2,000°/s² spikes).

### 2026-12-30: The alignment zone (Kyle)

- **Within 5 m of each other, both couplings turn to face each other**, continuously, so the pilot sees at once whether they can line up. Each stays where it rests and turns what its joints allow; neither swings its whole pole to do it. Inside 1 m the magnets take over as before. (The tanker's coupling used to point from 25 m; now both use the same 5 m zone.)
- **Misaligned:** a coupling in the zone that is still more than 8° off the line to the other after 1.5 s (time enough to swing) can't turn that far. The resupply display says MISALIGNED and which coupling can't turn, with what to do: turn the ship (ours), or move round to where theirs points (theirs).

### 2026-12-30: The coupling ahead of the cockpit; the tanker points at you; booms move smoothly (boom, third cut)

Kyle flew the second cut: face-to-face locking and the tanker's attitude hold worked as hoped. Four refinements:

- **Our coupling sits ahead of the cockpit** (Kyle: the boom is articulated, so it can be placed in front of the ship rather than straight out). On the Metis it rests on the centreline 3.5 m ahead and 0.8 m above the eye (about 13° above the reticle), facing ahead. Mating becomes: put their coupling in the reticle and close. The mount stays on the right tank: the coupling can't come down below the line of sight from there.
- **The tanker's coupling points at yours** within 25 m (turning up to 60° from its out pose). Once the magnets hold, its boom moves halfway from where it was toward yours and turns to split the angle; ours closes onto its face. (The fixed meeting worked out from both out poses is gone.)
- **Supplier booms come out to 75%** of their telescope, leaving room to reach further into the magnets' range.
- **Every joint ramps:** each joint gains or loses rate over 0.5 s and slows in time to stop on its mark, so nothing jumps entering or leaving the magnets' hold (a sudden jerk would shear a real pole). Reaching for a coupling, joints may move twice the free rate (was six times, instantly).
- **The resupply display has a key** for its marks, and warns TOO CLOSE when their coupling is behind ours (between our coupling and our ship).

### 2026-12-30: Couplings meet face to face; suppliers come out on request (boom, second cut)

Kyle flew the first cut: the couplings locked crossed at 90 degrees, the depot's boom never moved to help, and judging the coupling in 3D on a flat screen was hard.

- **Face to face is required.** The magnets take hold only within 25 degrees of face to face; the couplings lock only within 2 degrees (with the 0.1 m gap and the roll true).
- **Both booms reach.** Within 3 m, both booms turn toward one meeting worked out from both out poses (halfway between, on the line both share), each taking half the turn. Ours aims at where their face actually is, so it covers whatever theirs can't reach.
- **When a supplier's boom comes out (Kyle):**
  - A piloted ship's boom moves only when its pilot says so. Giving from a piloted ship is still parked (`resupply give`).
  - An unmanned supplier (tanker, depot) puts its boom out only for a pilot within 75 m who has it targeted and whose own boom is out. A probe hull asking for a line counts as out. All pilots are friends or neutrals to a supplier, and drones never target one.
  - Extending ours asks for theirs; stowing ours (or letting go) tells it we're done, and it stows.
  - Coupled, it stays out until the link ends.
- **A resupply display** (`resupply`) shows a scope down our coupling's axis: where their coupling is across it, how far its face is turned, its petals against ours, and range, closing speed and the magnets' state. It replaces the right-hand screen while our boom is out (`ui.resupply_screen`), and that screen gets its own display back after.
- **Later, maybe:** move the Metis's boom nearer the pilot, in line with the forward view (Kyle's first thought); the display comes first.

### 2026-12-30: The boom as built (refuelling 2b, first cut)

- **The core copies the boom's joint chain from the assembly,** so its coupling is exactly where the mesh draws it; a damped least-squares solver aims it from where it is (so a swivel near straight never spins).
- **Out is not fully extended:** a fighter's boom goes out at 0.8 of its telescope (about 4.3 m on the Metis), leaving travel both ways for the magnets to reach.
- **Only the receiving boom moves to meet:** the supplier presents its coupling and holds it; ours swivels, bends, telescopes and rolls. A supplier that also gives way can come later.
- **Capture:** inside 1 m and under 0.5 m/s; the magnets close the gap at 0.25 m/s while the coupling rolls to the nearest petal match, and lock at 0.1 m when the roll is within 1°.
- **Locked:** the link holds after the request is filled (and flows again when there's room); the booms take up the motion, and a stiff spring takes what they can't, breaking away past 0.4 m of strain held 0.5 s (0.8 m at once).
- **After a break or a pull-out:** the boom holds its pose until the ships are more than 1 m apart for 3 s, then straightens back out. `retract` lets go and stows at once.
- **Only the Metis, Carme and depot have booms so far;** the other hulls keep the probe and line until their mounts are fitted. A player's Carme keeps its probe to receive (its boom supplies).
- **Words:** everything the player reads or hears says resupply (Kyle: "resupply, not refuel, or fuel").

### 2026-12-30: One resupply command, for every inventory (user)

- **`resupply extend|retract|request [...]|give [...]|ack|nak`** is the whole interface, for the boom and for agreeing what moves (Kyle's suggestion). `toggle` was added so one key (L) can reach out and let go. `refuel` stays as the old name for `resupply toggle`.
- **Everything that can be resupplied moves:** water (propellant), coilgun rounds and the pilot's oxygen now; more inventories join the same list as they appear. `request water 2000 rounds` asks for only the named items, each with an optional amount; `request` alone asks for everything. A new request on a line counts from what has already moved.
- **Suppliers' oxygen isn't tracked:** a tanker carries far more than a pod's 2.5 kg, so it isn't on the wire. The receiver computes what flows (as it already did), so the request list needs no wire change.
- **Until the booms land,** the line stands in for them: `extend` asks the nearest supplier for one, `retract` lets go.
- **`give`, `ack` and `nak` answer another pilot.** They belong to ship-to-ship exchange (the milestone after 2b) and say so for now. Tankers and the depot give without asking.

### 2026-12-30: Parts are building blocks; hulls come after (user)

- New parts are designed as blocks for new ships with their own design language, not around the existing ships. Blocks are assembled first, then a hull is designed to enclose them.
- Parts go through stages, with a choice by the user at each: overview, how it works (its place in the ship, then its sub-components), conceptual mockup, refined mockup, final build. The process is the `part-design` skill; each design is kept in `docs/partforge/designs/`.
- Triangle budget: about 1,200 for a ship part; key components, such as a fusion core, may have more.
- Features with no use in space (nose cones, streamlining) are dropped. A power source need not be joined to its nozzle.

### 2026-12-30: Refuelling 2b: telescoping booms that couple magnetically, and close-quarters flight aids (user)

- **Why:** the first hand-flown refuels worked (Carme and depot, both full) but felt unlike what Kyle imagined: he wanted hardware, a boom and a coupling you fly into, not a drawn line that links after a 3 s hold. Corrections near the tanker were too coarse even on the RCS jets, and `match` (B) had to be held all the way in.
- **Every ship carries a resupply boom.** A rigid telescoping arm with two pivots: one at its base on the hull, one at the coupling on its tip. Fighters carry a short one (about 5 m) that stows; suppliers (the Carme, the depot) carry a long one (up to 20 m). Both ends are booms: no hoses (Kyle chose rigid booms on both).
  - **Extend and retract** are a bind (`refuel.boom`, L). Extended and free, a fighter's boom points straight ahead along the hull, so the pilot sees the coupling in the forward view.
  - **The supplier presents its coupling** at a fixed pose (along its port, part extended) once a pilot with an extended boom is within 1 km, as the Carme's boom deploys today.
- **Magnetic capture:** with both couplings within 1 m, the magnets pull them together: each boom flexes (pivots and telescope) to bring its tip to the other. At 0.1 m they snap and lock, until released or broken. No countdown.
- **Once locked, the two booms are one jointed line**: base pivot, telescope, the joined couplings, telescope, base pivot. It lengthens, shortens and swings with the ships within the booms' travel. Past its travel (too far apart, too close, or bent past a pivot's limit) it pushes and pulls the two ships like a stiff spring; strained past its limit, the magnetic lock lets go (a safe breakaway). Transfer is unchanged: water and coilgun rounds, the receiver asks, the host keeps the books.
- **After a disconnect** the fighter's boom stays where it was; once the couplings have been more than 1 m apart for 3 s it slowly straightens back to straight ahead.
- **Drawn as parts:** the booms are real parts (base mount and pivot yoke, nested tubes, tip pivot and coupling), moved by channels the game sets. The drawn line is retired. Brief for the parts: `docs/handoff-resupply-boom.md` (for the part forge).
- **Docking** works on the same ideas (how you fly in, magnetic alignment and capture) but with dock ports, not booms. It's its own milestone.
- **Any two ships can couple (next, its own milestone):** since every ship has a boom, any two can couple and exchange water, oxygen, ammunition and more. That needs a UI where the two pilots agree what moves (offer, ask, accept), and it is the clear path to salvage (coupling to a wreck and taking what's left). Not now: this milestone keeps suppliers giving and fighters taking.

**Flight aids for close quarters** (everyone has them, in a fight too):
- **Relative dampeners** (`ship.dampeners`, X): with a target locked, the ship holds zero velocity relative to it when you aren't thrusting, and your thrust moves you relative to it (sideways drift is still damped). No target, no dampening: holding still against Io would be a hover burn. Like Space Engineers' relative dampeners.
- **Proximity thrust shaping** (`ship.proximity_assist`, on by default): within 500 m of the locked target, a tap (under 0.3 s) gives a fine nudge; holding ramps up within about half a second to a cap that grows with range (about 2 m/s² close in, the ship's full thrust at 500 m). An emergency hold still answers hard, but never with the full drive at arm's length.
- **Thrust limit** (`ship.thrust_limit`, 5–100%): one lever for the main drive and the RCS translation, on the second wheel (and `[` `]`), shown on the HUD and the SHIP screen. Not the exhaust velocity (PgUp/PgDn), which trades thrust for economy.
- **Fine moves on the RCS alone:** when the acceleration asked for is within what the RCS jets can give, they translate the ship and the hull doesn't swing onto the thrust. Today any thrust swings the hull and fires the main drive at full; this is what makes small corrections small.

### 2026-12-30: Press to bind, and key combinations (user)

- **Combinations:** a bind's key can carry modifiers, written `CTRL+ALT+SHIFT+META+<key>` in that order (`CTRL+T`, `SHIFT+MOUSE4`, `ALT+MWHEELUP`; `CTRL++` is Ctrl and the + key). A modifier alone is still a key (`ALT` is look-around), but not the last part of a combination.
  - A combination's bind wins over the plain key's. Unbound, the plain key's bind runs, so holding Shift doesn't stop W thrusting.
  - The release goes to whichever bind the press ran, even if the modifiers were let go first.
  - A bound modifier still runs as you hold it (Alt+T also looks around); the capture prompt says so.
  - Shifted symbols are named by their key (Shift+1 is `SHIFT+1`, not `!`), for a US layout.
- **Press to bind:** `bind <command>` with no key, or Enter/click on a Keys-tab row, opens a prompt. It waits for the next key, mouse button, wheel notch or combination (a modifier pressed and released alone is caught on its own), then shows it with what it does now, and offers Confirm (Enter), Retry (Backspace) or Cancel (Esc). The pointer is let go for the buttons and taken back afterwards.
  - `bind <key> [command]` is unchanged. `bind <words>` asks for a key only when its first word is a command, variable, alias or action, so a mistyped key is still an error.
  - The Keys tab keeps its rule (a keyboard key replaces the action's other keyboard keys; mouse buttons are added alongside), and the prompt names what will be replaced.
- **Testing:** `input.send <key|combination> [x y]` hands the window a synthetic press and release, so binds and the prompt can be driven over the ship bus.

### 2026-12-30: Target commands by kind; every mouse button and both wheels bind (user)

- **Commands (Kyle's names):** `target.next`, `target.prev`, `target.nearest` and `target.reticule`, each with an optional kind: `hostile`, `friendly` or `neutral` (none: any ship). `target.clear` releases; `target.cycle` stays as `target.next` for old binds.
  - `next`/`prev` step by range, nearest first, and wrap. From nothing (or from a ship of another kind) `next` takes the nearest and `prev` the farthest.
  - `nearest` is the nearest by distance from our pod. `reticule` is the least angle off the reticule's line of sight (the pod's forward), at any range.
  - With no kind, the order is by range alone: the earlier "hostiles first" rule is gone, because `target.next hostile` now does that job.
- **Friendly ships can be locked:** a wingman gets the same rendezvous readouts as a tanker, in green.
- **Defaults:** T `target.next`; Mouse 4 (back) `target.reticule`. The Keys tab lists the common variants (nearest hostile, next neutral, and so on).
- **Mouse:** buttons are named by number in Qt's order: `MOUSE1` left, 2 right, 3 middle, 4 back, 5 forward, then a many-button mouse's extras. Each wheel notch is a key (`MWHEELUP`, `MWHEELDOWN`, and a second wheel's `MWHEELLEFT`, `MWHEELRIGHT`), with fine-grained wheels added up to whole notches. An unbound vertical wheel still zooms.
- **Joysticks and gamepads** come after the binding work has been tried and refuelling checked off (user, 2026-12-30).

### 2026-12-30: Tankers and the depot can be targeted: a rendezvous, not a fight (user)

- **Why:** in the first hand-flown refuelling test the pilot couldn't lock the tanker, so had no closure or relative speed, and ran the tank dry trying to reach it (175 s from spawn, no line ever asked).
- **`T` locks neutrals too:** hostiles nearest first, then tankers and the depot nearest first, so in a fight the next press is still a hostile. Only hostiles are picked without asking; a locked neutral stays locked.
- **A locked neutral is a rendezvous:** no lead pips, no acquisition callout. The HUD box is lavender with range, closing or opening, relative speed and the straight-line closest approach ("closest 220 m in 147 s"). The velocity markers and the speed readout are already against the target (reference TARGET), so burning on the retrograde marker matches velocity and `match` (held) does it for you.
- **The drogue is marked** inside 5 km: range and speed from our probe, or the boom's deployment while it unfolds. TARGETING shows a RENDEZVOUS page: the supplier, range, closure, relative speed and the miss, then the drogue against the line's reach and speed limit (green inside), the stock, and the `[L]` hint.
- **Closest approach is straight-line,** good for the minutes of a rendezvous; over longer spans the orbits pull the two apart.

### 2026-12-29: Refuelling 2a: a tether that pulls, a drone tanker and a depot (user)

Roadmap item 2a. Docking with contact and a latch is 2b; salvage canisters moved to the damage milestone (3), which brings debris.

- **Suppliers:**
  - The SJ-6 Carme's boom, flown by a player or by a **drone tanker**. The host flies the tanker 10–15 km outside the drone zone, on the pilots' side, and follows the zone as it moves.
  - The drone tanker flies for no faction. In 2a drones leave it alone and it can't be targeted.
  - When a pilot comes within 1 km, it holds still and lowers its boom. Its 18 t of cargo water (`cargo_water_kg`) is what it gives; its own propellant is separate. Once empty, a fresh tanker comes with the next wave.
  - **A simple depot** also free-falls near where pilots respawn, with a 50 m hose. It stands in for faction stations (milestone 5), which later replace it.
- **Reach:** the boom about 15 m from its tip, the hose 50 m. The boom asks for close formation flying; the hose is the easy one.
- **Receiving:** every hull gets a fuel point: a small receptacle part with `"port": "fuel"`, placed where a boom can reach it. The receiver presses a refuel key, which opens the receptacle and asks for a link.
- **Connecting:**
  - A link forms automatically once the receiver's fuel point is within reach and their relative speed is under 0.5 m/s, held for 3 s. The HUD counts it down. Drifting out of tolerance resets the count.
- **The tether pulls** (user):
  - Once connected, the line is slack until stretched past its length; beyond that it pulls both ships towards each other, like a damped spring.
  - It breaks away safely, with a warning first, if pulled well past its length or too hard. The receptacle valve closes; nothing is damaged.
  - Each client applies the pull to its own ship, from its partner's state carried forward to the present, so the forces are equal and opposite up to network delay.
- **Network, only while linked:**
  - Both partners send their state at 60 Hz instead of 30, and the host relays them at once.
  - A breakaway needs the over-stretch to last about 0.5 s, so a late packet doesn't snap the line.
  - The wire format changes, so the protocol version is bumped (SJ11).
  - **As built (step 6), the receiver runs the link and the host keeps the books.** This replaces "the host decides connect and breakaway".
    - The receiving pilot counts down, links, pulls and breaks against its own copy of the supplier, carried forward on its velocity to the present. It reports the link, the pull on itself, and the water and rounds taken.
    - The host takes what was reported from the supplier's stock (never more than it holds) and applies the opposite pull to the supplier, capped at what the line carries. It sends every supplier's stock, so an emptied tanker ends links everywhere.
    - **Why:** the tanker is massive and moves smoothly, so the receiver's copy of it is accurate to centimetres. A round trip through the host for every link decision would add exactly the latency Kyle asked to avoid.
    - The conformance checker allows a reported line's pull and credits refuelled water's delta-v, so refuelling never reads as cheating.
    - A copy with no news for a second ends the link as "lost", not "broke": a network stall isn't the pilot's fault.
- **What flows:** water, at the supplier's `transfer_kg_s` (Carme 25 kg/s), plus coilgun rounds at a slower rate. Flow stops when the receiver is full, the supplier is empty, the receiver asks again (the refuel key toggles), or the link breaks.
- **Shown and heard:** the countdown, then flow rate, the amount taken and line tension. Warnings for a strained line and a break. Voice lines for linked, tanks full and link broken.
- **Out of scope:** contact between hulls and the latch (2b), piloting aids for docking by hand (deferred), salvage canisters (damage milestone), faction stations (milestone 5), and drones attacking tankers.
- **Build order:**
  1. The link in the core (tolerance countdown, tether force, breakaway, transfer), with tests.
  2. Fuel points on every hull, and the ports at the Carme's boom tip and on the depot.
  3. Refuelling from a Carme in single player.
  4. The drone tanker and the depot.
  5. HUD and voice.
  6. Multiplayer.

### 2026-12-29: Damage: every part can be destroyed (component damage pulled forward)

Kyle settled the damage discussion. This brings the workshop's component-damage milestone forward, with debris and collisions; salvage, customisation and community content stay deferred, each its own milestone.

- **Toughness comes from stated mass.** A hull's structure points scale with its dry mass to the 2/3 power (armour goes with surface area): 100 × (dry mass ÷ the Metis's)^(2/3). The mass is what the ship file's parts state, so two hulls of the same size but different build differ, as they should. Every hit wears structure down.
- **Every part has its own points** (from its own mass, the same 2/3 rule) and can be destroyed.
  - A destroyed part breaks away **with everything mounted on it** (a strut takes its radiator).
  - The ship's figures are rebuilt from what remains: mass, balance, inertia, drives, RCS, radiators, guns and tanks. The flight computer already flies whatever thrusters exist, so a lost drive or RCS block flies honestly with no special code.
  - A holed tank leaks its water; water is not flammable, so it doesn't burn or explode.
- **The ship dies** when its structure reaches zero, or when its cockpit (crew pod) is destroyed.
- **High-energy parts take others with them.** Destroying a fusion core, a capacitor bank or a charged coilgun releases its stored energy as a blast that damages every part nearby and the structure. It can chain, and can destroy a ship outright. The amounts are a weapons-style liberty, tunable.
  - **Gap:** there are no separate parts yet for the fusion core (it is inside the drive nacelles), life support or oxygen. Which of these become parts is decided in this milestone's plan.
- **Where a shot lands matters.** The struck part takes the hit. Slugs count only their energy into the surface and glance off below about 20 degrees; plasma ignores the angle.
- **Armour is a simple factor per part,** not a penetration model: the crew pod and nacelles are tough, radiators fragile (so stowing them for a fight matters more).
- **Debris collides.** A part that breaks away drifts under gravity with its own mass and spin, can strike ships (damage from the closing energy), and fades after a few minutes. The contact physics is shared with docking (item 2b).
- **Who sees what.** The victim's ship diagram shows each part's state and flashes struck parts; losses raise the caution and a voice call. The shooter gets a hit marker, a glance marker, and the part's name only when it is destroyed.
- **Repairs:** only on respawn. A new life starts whole.
- **Multiplayer:** hits carry the struck part and the angle; part losses and debris are announced, so every machine rebuilds the same ship. The host's conformance checks use the damaged ship's figures. The wire format changes (protocol bump).

### 2026-12-29: The stick and throttle show what is commanded; the pilot only where asked for

- **The cockpit controls move with the flight computer's commands,** not with key presses, so they move on autopilot too. Kyle asked for this with part forge's seat and controls.
  - The stick is the commanded turn of the pilot's frame (the pod's motors, or the hull for a fixed cockpit) over its top rate, smoothed over 0.12 s (a hand's lag). It leans while the cockpit swings onto the aim and centres when it gets there.
  - The throttle lever follows the main drive's throttle: fully back at idle.
  - Travel stays within part forge's limits (8, 8 and 10 degrees; 56 mm either way), where the cuffs hide the joins in the arms.
- **The arms are drawn only from the seat; the whole pilot only in the hangar and for our own ship in the chase view.** Other ships show an empty seat: arms without a body would float, and a pilot in every ship costs triangles nobody sees.
- **One stick and a throttle on every hull for now.** Twin sticks are built but unassigned until Kyle picks hulls.
- **The view from the seat is measured:** the target is about 160 degrees of sky across the forward view (Kyle: no "soda can with a hole poked in the bottom"). `--check-assets` reports it; `--view-sheet` maps it.

### 2026-12-29: Hangar shots, with fixed studio lights

- **Each ship file lists its close-up shots** (`docs/ship-parts.md`, "Shots"). Players step through them in the hangar; they are also how we inspect ships. Kyle's idea: browse a ship up close, with short camera moves.
- **A camera is yaw, pitch, distance and a point looked at,** not a matrix: shots are written and tuned by hand. The point can be a node, so a shot follows its part when the ship is rebuilt.
- **Moves ease in and out,** with zoom by ratio. Changing shot fades out (0.25 s), cuts and fades in (0.4 s). Dragging or zooming ends a shot where it stands.
- **The hangar has its own lights, fixed to the ship:** a warm key from above, left and ahead (it casts the shadows), a cool fill from the right, a floor bounce and a rim light from behind. Exposure is fixed in the hangar too. Every ship is shown the same way, wherever the Sun is.
- **Close-ups belong in the hangar,** framed so the detail fills the view. The chase view is for seeing a ship fly.

### 2026-12-29: Canopy glass is see-through from outside

- **Glass is drawn last, blended:** it blocks 35% of the light behind it seen straight on, and turns to mirror at grazing angles (Fresnel). It no longer glows: the palette's faint amber stood in for a lit cabin behind opaque glass.
- **The cockpit's inside is drawn from outside** when the ship is within 120 m of the camera, so the glass shows a seat and screens, not an empty pod. Further out it can't be made out, so it isn't drawn. The live screens show as their dark housing material from outside.
- **From the seat nothing changes:** your own glass isn't drawn there, as before.

### 2026-12-29: Part forge: sculpted parts from a declarative language

- **A general part builder,** beside `sj_partgen`, not a replacement for it yet. Parts are written as `.forge` definitions that import and nest components (`partforge/`).
- **Blended distance fields and spline sweeps for sculpted forms; directly drawn lofts, turns and blocks for the rest.** Meshing a field wobbles long straight edges on a small budget; a loft keeps them exact.
- **Density is a dial, not a rewrite** (owner): one figure scales the whole part, with sliders in the preview. Counts within 10–15% of a target are fine.
- **Joints and IK are inputs only** (owner). The mesh is static and the part format gains no fields.
- **Nothing is exported unseen:** the preview shows the four-panel sheet, and exporting the PNG or the part is a separate approval. The command line can also export directly.

### 2026-12-29: The head turns about the eye; a hull with no guns says so

- **The head turns about the eye,** not the cockpit part's origin. A gimballed pod's eye is its origin, so the Metis didn't
  show it. In a fixed nose cockpit the eye sits metres forward of it, and turning the head swung the camera outside the hull.
- **A hull with no weapons shows NO GUNS** (dim cyan on the HUD: a lasting state, not a caution) and GUNS NONE on its screens, and its trigger does
  nothing. Before, the coilgun trigger reported "coilgun empty" on a ship with no coilgun. Lasers aren't simulated yet, so
  the Carme is unarmed until they are or it is refitted.
- **Screenshot runs never take the keyboard or mouse,** so a capture can't be steered by someone typing in another window.

### 2026-12-29: The gunsight's lower field, a master caution strip, one look for HUD and screens

From the cockpit recheck (owner picked items 1, 3 and 5 of the five priorities):
- **The target's numbers are one block beside its box,** with a leader to the box when they sit apart.
  - The label must not cover the readouts, the warning banners or the reticle. It may cover a screen's edge.
- **The HUD radar yields:** it draws first (under everything), sits on the floor of the gap between the side screens, and fades to about 30% wherever the target's box or label is over it.
- **The status strip is the master caution panel and the event log.** A master caution lamp (dark, amber MASTER CAUTION, red MASTER WARNING) and six tiles: heat, hull, propellant, dose, O2 and coilgun, each with its value and bar.
  - In the cockpit, notices go to the strip's log instead of floating over the canopy. The chase view keeps them on screen.
- **No plates over the gunsight** (owner, after trying framed ones: "klunky and forced"). The numbers beside the reticle and the target's label are bare text with a thin dark outline. Only warnings (the banners, the astern cue) keep a filled plate; they are chamfered.
- **HUD text is cyan** (owner): our own numbers in the screens' cyan, second lines a dimmer cyan; amber and red keep caution, danger and hostiles. Cyan stands off white stars, dust and the sun better than white did.
- **Lean by default** (`hud.readouts`, `hud.target_label`: off, lean or full):
  - The readouts always show speed (and what it's against) and the coilgun state. Hull, propellant, heat and the drive appear only when they need attention: hull under 50%, propellant under 25%, heat over 50%, burning or aligning. All of them are always on the strip's tiles and SYSTEMS, in view.
  - The target's label shows name, range and closing. The lead times and the target's hull are in "full"; the pips are the aim cue, and the coilgun's fills as it charges.
- Held, from the same list: the centre screen (raising it would take the radar's place) and the side screens at 60°.

### 2026-12-29: Navigation and targeting are separate displays

- **Navigation** is always about celestial bodies: your orbit, the trip, burns. **Targeting** is always about the selected contact (enemy, friend, later stations) and the others near us. Neither display switches to the other's job.
- Docking uses both, one after the other. Far out, the station is a destination on NAVIGATION (transfer, rendezvous). In the last few km it is a contact on TARGETING (relative motion, attitude; docking cues with the stations milestone).
- With nothing locked, TARGETING lists the contacts nearby (hostiles red, friends green). The game locks a hostile by itself whenever one is near, so this shows when none are.
- **The number pad picks a screen's display** (owner): one column per screen.
  - Left column: 7 NAVIGATION, 4 TARGETING, 1 SYSTEMS.
  - Middle column: 8 SHIP, 5 RADAR, 2 ARMAMENT.
  - Right column: 9 NAVIGATION, 6 TARGETING, 3 ARMAMENT.
  - These are KP_n binds and need NumLock on; an unbound pad digit acts as the plain digit.
  - With the radar on a screen, the HUD's radar stands down.
- ARMAMENT is generic: one row per mount (repeaters show heat against the 90% cut; coilguns show rounds, charge and state).
- Screens page between tasks with `display.cycle <screen> <task>...`. By default F3 pages the left screen (SYSTEMS ⇄ NAVIGATION) and F4 the right (TARGETING ⇄ NAVIGATION). The Metis and Thebe start with TARGETING on the right. The layout is still being tried out.

### 2026-12-29: Critical gauges blink and the alarm repeats

- A critical cockpit is never static or silent (owner). Every critical gauge, its label, the panel's edge and its MASTER CAUTION tag blink, about 0.4 s on, 0.2 s off, in step on all screens.
- While heat, hull, dose, oxygen or propellant is at its gauge's critical line, the critical alarm sounds every 2 s, starting 1 s after it goes critical so it doesn't sound over the voice line's chime.
- The voice line is still said once; it isn't repeated while the value holds.
- `alarm.silence` (not bound by default) quiets the alarms sounding now. Each sounds again if its value gets 2% worse (dose 0.1 Sv), and a new critical sounds as usual. The blinking continues.

### 2026-12-29: Stylized cockpit screens; radiation and oxygen tracked

The owner reviewed the second Metis review's result: the trimmed "brief" screens dropped information players relied on, and the minimalist look was flat. Screens were mocked up first (claude.ai artifact "Metis cockpit screen gauges"), then built.

- **Full information, gauge-led.** The SYSTEMS, NAVIGATION and status screens show everything they used to, as dials, segmented bars and chips with big numbers, not shortened lists. The text lists stay as `systems.list`, `navigation.list` and `status.list`.
- **One look:** dark ground, faint grid, chamfered edge with lit corners, glow (the same line again in wider, fainter pens; the screens have no blur).
- **Levels, not gradients:** each gauge is normal (cyan), caution (amber) or critical (red), and the whole gauge takes its level's colour; the panel's edge and title take the worst level on it, with a CAUTION or MASTER CAUTION tag. Thresholds: heat 70/90%, hull 50/30%, dose 0.25/1 Sv, oxygen 25/10%, propellant 25% / 800 kg.
- **Numbers large, units small** beside them (a unit at full size ran into the dial).
- **G-load per axis, centred:** eyeballs in/out (Gx), head-to-seat (Gz), lateral (Gy), each zero placed where that axis's limits put it (people take far more +G than −G). Amber while the governor holds the drives back on that axis.
- **Propellant and delta-v on one bar:** the fill is propellant; its scale is marked in delta-v, so the marks spread toward the full end (dv = ve ln(m / (m − p))).
- **Coilguns leave SYSTEMS** (a chip for now): weapons get their own armament display, generic over weapon types.
- **The status strip returns overhead** (25–35° up, inside the default view); the ship diagram rises so its top edge shows at the bottom of the default view.
- **Radiation and oxygen** (`core/LifeSupport`): the dose rate from Jupiter's belts, log-interpolated from published estimates (36 Sv/day unshielded at Io's orbit, 5.4 at Europa's), behind 99% pod shielding: about 15 mSv/h in low Io orbit, so radiation is a long-sortie and travel concern, not a fight one. Oxygen: 0.84 kg/day, three days carried. Both reset at spawn. **Neither harms the pilot yet** (crew effects are parked).

### 2026-12-29: HUD rules from the second Metis review

- **Colour roles:** amber is the aim cue (pips, lead slot) and caution (heat 70–89%, low propellant, aligning). Red is a hostile or danger (heat from 90%, empty, the astern plate). Routine states are dim near-white (the coilgun charging after every shot); four amber readouts per routine shot wore the colour out. Green is only for allies. Every readout of one quantity uses the same rule.
- **One countdown per quantity, at the aim.** Cockpit screens refresh at 10 Hz, so they show state words (RDY, CHG, ALIGN, EMPTY), never a second number. The HUD's state words have a fixed width, so plates don't change size when the gun fires.
- **Fixed homes for alerts, not placement by free space:** the astern plate sits just above the readout blocks at every field of view; the warning banner in a slot above it, sized to its words; toasts above the banner. A cue that moved with the field of view had to be searched for.
- **Toasts never repeat what a banner, a plate or the target box shows** (no lock toast; heat warnings are voice only).
- **Heat at the aim:** from 70%, a thermometer arc on its own ring right of the reticle, with a track and a 90% tick, and a measured trend on the HEAT row; DRIVE CUT when the drive stops burning. An arc that shared the threat ring could be mistaken for a bearing.
- **Velocity markers** only above 5 m/s (hidden below 3), never within 30 px of the aim. When aligned, the reticle is the marker.
- **The radar fits the fight:** 2, 5 or 10 km, the smallest holding every hostile within 10 km, while one is within 6 km.
- Review history: journal 2026-12-29.

### 2026-12-28: Cockpit information must be readable in a fight; review method revised

- **Anything a pilot needs in a fight** must be readable in the default forward view without turning the head, at the narrowest and widest field of view. Screens seen only when looking down or at a wide view are secondary, whatever they show. This replaces "secondary data goes on the console", which hid combat data where it couldn't be seen.
- **Design reviews use fresh reviewers each round**, absolute score anchors and long structured findings (the `cockpit-review` skill). The first run's scores drifted up with carried-over context; the user judged its result 6.5, not 8.5.

### 2026-12-28: Cockpit colour and screen rules (from the Metis review)

- **Colour discipline in the cockpit:** cyan marks the gunsight pane only; amber means caution or an aim cue (not score or notices); red means a hostile, or danger in the radar's astern arc. The ship's identity colour is ochre paint (the coaming edge), never an emissive.
- **Side screens face straight back**, parallel to the view plane: any yaw toward the eye makes rows converge and the type lean. Their hoods stay shallow (the screens sit below the eye).
- **Nothing new in the forward view** unless it earns its place in a fight; secondary data goes on the console (looked down at).
- **The console strip and SYSTEMS complement each other** rather than repeat; one word per state everywhere (DEPLOYED).
- Review method and scores: journal 2026-12-28.

**2026-12-28: First person first: every ship gets a cockpit you can fly from; the cockpit is the default view** (user: "this game is literally a first-person space shooter")

- Seven of eight ships had no usable cockpit: the eye sat inside solid hull. Two causes. `flight.eye` was read in the body frame, though the docs say the cockpit frame (only the Metis, whose pod is at the origin, worked); it is now mapped through the cockpit node. And no ship but the Metis had been fitted for a pilot.
- **Glass cockpits** for the Amalthea and Carme (glazed, framed nose on the crew pod), Thebe (larger canopy over a cockpit tub), Adrastea (a 90° window in the turret pod; the yaw ring became a yoke under the pod so it no longer crosses the view) and Himalia (glazed nose on the cab). The method, as the Metis: the shell is drawn from outside only, an inner wall from inside only, glass from outside only. Each uses the Metis's screens and interior (scaled for small cabs).
- **Camera cockpits** for big ships without glass (the Rocinante, the Elara) are the next milestone: a camera part, each camera rendered to its own buffer, a display task that shows a camera on a fixed screen, and commands, aliases and binds to put cameras on screens. Glass stays for the small ships.
- **The cockpit is the default view**, and `view.cockpit` is saved. `--chase` starts in the chase view; a view given on the command line beats the saved one.
- **Interference check** (`--check-assets` prints `CLIPS:` lines): every pair of placed parts, except a part and the one it is mounted on, tested at rest and, for parts that move, over a grid of joint positions. It found the clipping the user reported (the Adrastea's guns, the Himalia's wings, the Carme's radiators), and about 70 more overlaps, some of them deliberate joints, still to sort through.

**2026-12-28: Phase 6 validation ships: the SJ-7 Elara corvette, and a local Rocinante** (user: go ahead with phase 6; the Rocinante is the custom ship for co-op)

- **SJ-7 Elara** (committed): an original 41 m, 142 t corvette. Hexagonal three-deck hull over a flared drive bay, one 100 GW drive (2.9 g full, 4.4 g dry), a 25 m keel coilgun (8 kg at 11 km/s, 0.48 GJ), chin repeaters, four point-defence turrets (shape only), four folding radiator wings, a dorsal docking collar and a port airlock (shape only until item 2). 48 t of water. Heavy RCS clusters (250 kN nozzles) fore and aft turn it: 90° in about 5 s.
- Built only from part files with shapes (lathes, boxes, toruses): no meshes, no generator. A shared `docking/collar` part carries `port: "dock"`.
- **Rocinante** (`local-assets/`, git-ignored, never committed; user: model it reasonably closely on the show ship, as fair non-commercial use): rebuilt from reference photos (kept in `local-assets/reference/`) as faceted OBJ meshes generated by `local-assets/tools/make_rocinante.py`: arrowhead bow, stepped dorsal block, point-defence shoulders, octagonal engineering drum, ribbed castellated drive; charcoal, grey plates and MCRN red. 49 m, 158 t, 200 GW (5.2 g full), a keel railgun under the bow (5 kg at 20 km/s, 1.0 GJ), eight point-defence mounts. It reuses the Elara's bridge, RCS and tanks, so its package carries those built-in parts too.
- **Point-defence turrets are shape and mass only** (350 kg each). Working point defence (turrets that track and fire on their own) is a new weapon type, so it is its own milestone. Within every community-ship budget.
- Both pass the qualification course 12/12, and fly it under the conformance checker with no flags.
- **Course pilot fixes** (found flying the Rocinante; they change the course for every hull, and all eight re-passed):
  - The coilgun trigger is a press count, and the course put it back to 0 after the weapons leg, which read as a second press: every coilgun hull swung back onto the aim at the start of the station leg (up to its coilgun timeout or recharge, 4–7 s). The count now stays.
  - The station arrival plans for the hull's turn: braking needs the hull turned round, and it coasts meanwhile (half a turn at its rate limit, ×1.5 for spin-up). Without it the 49 m Rocinante reached the RCS zone at 25 m/s and hunted (44.9 s, 12 t of propellant); with it, 31.6 s and 5 t. Small hulls are unchanged; the corvettes take about 32 s.
  - The station arrival's last 30 m are on RCS with the hull held still, within what the nozzles surely give (60% of the weakest axis). Chasing small corrections with the drive meant flipping a 46 m hull for each (about 4 s), a limit cycle. The speed profile is continuous: the drive phase plans to reach 30 m at a speed the RCS can brake from. Station arrivals now take 11.6–15.3 s for every hull.
- **Tools for ship authors:** `--profile-sheet <file.png> [--px-per-m 100]` draws every ship to scale on one contact sheet (side and top, 1 m grid, a 1.8 m figure), in software from the asset library (user asked for a 1 px per cm comparison). `--check-assets` now prints each ship's mass, acceleration, turn rate and how far its thrust line misses the centre of mass.

**2026-12-28: Remote ships are drawn at the present; the host can teleport pilots** (user asked for the teleport)

- Remote ships are still interpolated behind the shared clock (smooth over packet jitter), then carried forward on their own velocity to the present. The delay is measured per pilot (user): running mean lateness + 4 running deviations + the mean update gap, 30–400 ms, eased at ≤5% of real time; ~50 ms on a LAN, was a fixed 120. Drawn in the past, a ship in orbit sat ~200 m behind where it was, so a wingman looked 200 m back and shooters aimed at an old position. What a ship does within those 0.12 s still shows late (a 7 g burn: 0.5 m).
- `net.teleport` (host only): the host works out the place and velocity and the guest takes them; the guest starts a new life number so the host's checks don't read the jump as flight. Tanks, heat and ammunition are kept: it's a move, not a respawn. `near` is abeam on a parallel track, 75 m by default (user).

**2026-12-28: Community ships pass through the host** (phase 5c; user: in-band, approval asks the host by default)

- A guest whose hull the host lacks joins in the default hull and sends its package; the host's player approves it (`net.approve`), or `net.ship_approval auto` takes anything within budgets. Over-budget hulls are always refused. The guest flies its hull from its next respawn.
- The host is the trust root: guests take packages only from their host, and only pilots in the game can send or fetch. Packages travel over TCP on the game's port number, one request per connection, at most 40 MB.
- A package is the ship file, every part folder it uses and the textures it names. Unpacking accepts only plain relative paths under `parts/` or `ships/` with json/obj/mtl/png/jpg types, at most 1,000 files and 32 MB, checked before writing. It must build to the fingerprint its sender flies.
- Budgets keep a community hull within the game's range: files 16 MB, 200,000 triangles, 2,000 t, 40 g, 360°/s, repeaters 30 shots/s and 30 km/s bolts, 2 GJ slugs, 100 coilgun rounds, 2 TW drive. Every built-in hull fits.
- Community hulls are known by id and fingerprint, so a changed copy of a built-in hull flies beside the original. Packages are cached by both under `<app data>/ship-cache`.
- Guests keep to the host's clock by simulating more or fewer steps, never by moving the clock alone: a clock nudged without the ship moving reads as a ship off its own velocity to the conformance checks.
- Protocol SJ09 → SJ10.

**2026-12-28: Callouts have their own audio channel** (user)

- Voice lines and chimes bypass the effects' limiter. Effects fade down 18 dB over 0.5 s before a line starts and back up over 0.8 s after the queue empties (user: a sudden dip was too dramatic), so a callout starts ~0.5 s after its trigger.
- Every callout starts with a chime for its tier, played at once on the voice channel so the wait for the fade isn't silent (user): info, a soft two-note ding; warning, two rising beeps; critical, three sharp high beeps. Each line has playback cues (`kCues` in `Audio.cpp`, user): a 2-bit chime (none, info, warn, critical) and an urgent flag (jump the queue). Chimes are synthesised by the mixer, not part of the clips. Measured: in combat the shared mix buried callouts 20+ dB at their endings, which sounded like lines being cut off.

**2026-12-28: Ship agreement, phase 5: conformance, removal and bans, in-band community ships** (user: in-band through the game server; approval defaults to asking the host)

- **5d. Local ship folders:** extra asset folders laid over the built-in library (parts and ships added or replacing by id). Needed to test 5c, and for the local Rocinante (phase 6).
- **5a. Conformance:** the host checks each guest's state stream (about 30 a second) against their hull, with margins for jitter:
  - acceleration (after gravity) against what the drives and RCS allow;
  - hull turn rate, and pod or turret slew rate and limits;
  - total Δv per life against a full tank's (rocket equation);
  - fire rate and ammunition.
  - Heat isn't observable by the host, so it isn't checked.
- **5b. Responses:** each violation is logged and shown to everyone (pilot and check). Strikes within a window lead to the host's setting: notify, remove (disconnect) or ban. Host commands `net.remove`, `net.ban`, `net.unban`, `net.bans`. A ban covers the name and address for the host's session.
- **5c. Community ships, in-band:**
  - A guest whose hull the host lacks uploads a package (ship file plus the parts, meshes and textures it uses) over a TCP side channel; UDP can't carry megabytes reliably.
  - The host builds the spec and checks budgets: size, triangles, mass, drive power, acceleration, weapon damage.
  - Approval is a setting: ask the host (default) or automatic within budgets.
  - Approved packages go to every client, cached by fingerprint. Hulls are told apart by fingerprint, not just id, so a modified Thebe can fly beside the original.
  - **Trust root: the host.** Clients accept packages only from the host they're connected to, so no public-key signing is needed.
  - Protocol SJ08 → SJ09.
- **Out of scope:** a web front-end and a dedicated server (parked together, user), public-key signing, an editor, bans that outlast the session, heat checks. Texture and planet packs can reuse the package format later.

**2026-12-28: Weapons come from the shooter's hull; slug damage scales with energy**

- **Projectile lifetime** comes from the shooter's own weapon figures (`World::shotLife(kind, spec)`). Every player knows every hull's spec, so shots on the wire need no extra fields.
- **Slug damage** = 34 × slug energy ÷ the Metis's (2 kg at 8 km/s, 64 MJ). It's a weapons liberty, open to tuning.
  - Amalthea's keel gun (4 kg at 10 km/s) does 106 per hit. Himalia's spinal gun (10 kg at 14 km/s) does 520.
  - Either is a one-hit kill on a 100-point hull. That's intended for heavy guns, but watch it in playtests.
- **Plasma bolts** are the same part on every hull, at 4 per hit.

**2026-12-28: A qualification course for any ship** (user)

- **Why:** to qualify a ship design with one short flight that tests everything it can do, including designs nobody here wrote. It replaces reusing the long autopilot trips for this.
- **Rules:**
  - Each flight is at most 2 minutes, ideally about 1.
  - One generic course runs on any ShipSpec. Every distance, speed and target is derived from the spec (its acceleration, turn rates, weapons, limits), so it needs no per-ship tuning.
  - Per-ship courses are allowed on top of it.
- **The course** is a scenario: on screen with a display, headless on a server. It flies these legs in order, each with metrics and a verdict:
  1. **Main drive:** full-thrust burn. Acceleration against thrust ÷ mass, and propellant used against the rocket equation.
  2. **Turns:** 90° yaw, 90° pitch, 180° roll. Time to settle, overshoot, final error.
  3. **RCS translation:** a few m/s on each axis, without the main drive. Cross-axis error.
  4. **Aim tracking:** follow a moving target the way the control style allows (pod, hull or turret). Tracking error.
  5. **Weapons:** fire each weapon at a target drone. Hits, rate of fire, coilgun alignment time.
  6. **Thermal:** heat during the burn, then radiators deployed. Heat stays under the limit.
  7. **Gates:** fly through a few gates placed for this ship's acceleration. Time and miss distance.
  8. **Stop:** null velocity and rotation. Time to a full stop, and residual rate.
- **Output:** a report card per ship, printed and written to the log: each leg's numbers, pass or fail, and the total time and propellant.
- **Name:** "qualification course": `--scenario qualify:<hull>` (or `qualify` for the hull already flying). Part of roadmap item 1, phase 4.
- **As built** (`src/core/Qualify.cpp`):
  - The legs: settle, main drive (5 s), stop, yaw 90°, pitch 90°, roll 180°, RCS lateral and vertical (3 s each, hull held still), stop, aim tracking (a target crossing at 8°/s at 2 km), weapons, and a station arrival.
  - The station point lies off the nose and to the side, as far as half the ship's thrust (up to 2 g) covers in about 10 s.
  - Motion is measured against a free-falling reference point, so orbital gravity isn't counted.
  - Scenarios gained `pilot()`, so a scenario can fly the ship itself instead of the autopilot.
- **Not yet in the course:** hits on a target (it checks rate of fire and coilgun alignment only), and radiator dissipation.

**2026-12-28: Every player and the host agree on ship specs** (user)

- **Why:** the ShipSpec is what the engine flies, so every client and the host must share one understanding of each hull. Today the build-id check guarantees it only because ships are embedded in the build. Ships loaded from disk (`--assets`) or a community hull break that.
- **Baseline (roadmap item 1, phase 3):**
  - Each player's hull goes on the wire as its id plus a **fingerprint**: a hash of the canonical ShipSpec.
  - The host accepts only hulls whose fingerprint matches its own copy. An unknown or modified hull is refused, and the player is told why.
- **Conformance (roadmap item 1, phase 5):**
  - The host checks each pilot's reported flight against their hull's envelope: acceleration against thrust ÷ mass, propellant use against Δv, fire rate, ammunition, heat.
  - A violation raises a notification to everyone. Repeated violations can eject the player (disconnect them from the server), then ban them.
  - Terms (user): **ejecting a player** means the server disconnecting them. **A pilot ejecting** means jettisoning from their own ship to respawn (the existing `eject` action). In code the server action is "remove", so it can't be confused with the pilot's `eject`.
  - This extends the existing hit-confirmation integrity tracking. Clients fly their own ships, so the host judges what it observes.
- **Community ships (roadmap item 1, phase 5): in-band through the game server (decided 2026-12-28; see the phase 5 note above). The web front-end is parked with a future dedicated server (user).**
  - **In-band:** a client uploads a ship package (ship file, parts, meshes, textures). The host validates it, signs it and sends it to every client, who caches it by fingerprint.
  - **Out-of-band:** a small web front-end on the server takes submissions and approvals. Approved ships are distributed before players join. The same site could show leaderboards and faction status.
  - **Needed either way:**
    - the canonical fingerprint;
    - a package format, the same one planned for texture and planetary packs;
    - validation rules: format, budgets for mass, thrust, power and triangles, and per-class limits;
    - a trust root: the host or server signs approved packages.
- **Open questions:**
  - **Signing** needs public-key signatures, and Qt has hashing but no signing. Options: a small, vetted Ed25519 implementation (an exception to minimal dependencies, to discuss), or the host as the trust root with packages fetched only from it.
  - **A dedicated server:** today every game is a peer host on the LAN. Validation and a web front-end suit a headless server (`src/core` was kept Qt-free for that).
  - **Shared limits:** whether a server enforces class limits on community ships (a "fighter" can't carry 200 GW).

**2026-12-28: Every ship flies from its definition: ShipSpec** (roadmap item 1; user: "ship definitions, not purely constrained by code")

- **The problem:** the physics, flight computer, weapons, heat, hit volume and HUD all read compiled-in Metis constants (`core/ShipDesign.h`, `namespace metis`). Ship files describe only looks. The other five hulls declare a few specs that nothing reads.
- **`sj::ShipSpec`** (in `src/core`, Qt-free): everything a ship needs to fly and fight. `Ship` holds a pointer to its spec, and nothing in the simulation names a hull.
  - **Mass model:** a list of mass elements (mass, position, self-inertia). Some are decoupled (on the Metis, the pod rides a gimbal). Some scale with propellant, ammunition or radiator extension. Mass, centre of mass and inertia are computed from that list, so a bigger ship is just a bigger list.
  - **Tanks:** capacity and position; propellant drains them evenly.
  - **Drives:** position, direction, power (W, liberty), exhaust range, TVC levers.
  - **RCS:** nozzles (position, direction, thrust, exhaust velocity).
  - **Pilot limits:** g-limits per axis.
  - **Thermal:** heat capacity, idle and drive waste, radiators and body rejection.
  - **Weapons:** mounts by type (repeater, coilgun), on the pod or the body, with rate, speed, ammunition and heat.
  - **Control style:** `gimbal` (Metis: aim the pod, the body swings the drives onto the thrust), `fixed` (the cockpit is part of the hull: aim the hull) or `turret` (aim a turret within its limits, and the hull follows when the aim leaves them). Pod or turret rates and the eye point.
  - **Hit volume:** primitives (boxes, cylinders, spheres) in the body frame, used for hits, the own-hull fire inhibit and, later, contact.
  - **Ports:** docking collars and refuelling points (position, direction, type), so item 2 needs no format change.
- **Where the numbers come from:**
  - Standard fields in each part's `specs`: `mass_kg` plus typed blocks for drives, RCS, tanks, weapons and ports. Positions come from the assembled node transforms.
  - A ship-level `flight` block for what belongs to the whole ship: control style, g-limits, thermal figures and overrides.
  - The assets layer turns an assembled ship into a ShipSpec; the core never reads JSON.
- **Phases:**
  1. Introduce ShipSpec and run the Metis through it, with the spec built in code from today's constants. No behaviour change: a test compares mass and inertia, and the flight tier's propellant figures guard the rest.
  2. Derive ShipSpec from ship files (standard part specs, the `flight` block). The Metis moves to data; a test checks it matches the code-built spec, then the code spec goes.
  3. The `fixed` and `turret` control styles; clean up each hull (masses, drives, RCS, eye point, hit volume); choose a ship (a console variable and the bus); each player's hull on the wire (protocol bump); the HUD reads maxima from the spec.
  4. Tests per hull (mass model, basic flight, the autopilot on each), and flight scenarios.
  5. **Ship agreement in multiplayer** (user: part of this task, not a later milestone). See "Every player and the host agree on ship specs": fingerprints and refusal of unknown hulls, conformance checks (notify, eject, ban), and community ship submission, validation, signing and distribution.
  6. **Final validation ships:** an original Expanse-style corvette (committed), and a Rocinante definition kept local and never committed (user).
- **Out of scope:** new hulls, component damage, debris, customisation (workshop), drones in other hulls, and flying Carme's boom (item 2).

**2026-12-28: Refuelling: hose first, then physical docking; manual docking later** (user)

- **Phase a:** rendezvous within ~50 m, holding still, then a boom or hose connects and water flows at a set rate.
- **Phase b:** physical docking (collisions between ships, contact, a latch), a common docking-collar part retrofitted to every hull, and an auto-dock to test it. It lands soon because docking will be wanted for other purposes.
- **Deferred:** the piloting interface for docking by hand.
- The ship definitions from roadmap item 1 must describe docking ports and refuelling points from the start.

**2026-12-28: Factions are data, with diplomacy** (user; built in roadmap milestone 5 (4 before damage was added, 2026-12-29), `docs/roadmap.md`)

- **Any number of factions,** defined as data, not tied to moons in code. The game ships with four, one per Galilean moon (Io, Europa, Ganymede, Callisto). Players can define their own.
- **Diplomacy:** every faction has a rating towards every other faction, which sets how hostile interactions are between their players, drones and structures. It replaces today's fixed "same faction is friendly, everyone else is hostile".
- **Structures** (stations, bases) belong to any faction, or are **independent**.
- Today's code has a fixed `kFactionCount = 4` plus a drone faction (`src/core/World.h`). Milestone 4 replaces it. Until then, nothing new should assume four.

**2026-12-28: The order of work** (user)

- Recorded in `docs/roadmap.md`: ships, then refuelling, player settings/UI, factions, pilot effects, the chart plotter, autopilot tuning and the ship workshop. Unprioritised items are listed after them.

**2026-12-28: Windows, macOS and Linux builds from GitHub Actions** (user)

- One workflow builds, tests and packages all three on GitHub-hosted runners (free for a public repo). A `v*` tag publishes a Release. All three come from one commit, so they share a build id and can play together on a LAN.
- **One download, one action:** Windows gets an Inno Setup installer that installs per user, so there's no admin prompt (plus a zip). macOS gets a drag-to-Applications .dmg with a universal (Apple Silicon + Intel) app. Linux keeps the AppImage, now built on Ubuntu 22.04 so it runs on older distros.
- **Not signed or notarised** (Apple Developer ID $99/yr; a Windows certificate ~$100–300/yr). The release notes say how to open them. Revisit if players outside the circle of friends arrive.
- **Seen to run, not just built:** each job launches the packaged game and uploads a screenshot. The runners have no GPU: Linux uses Mesa under Xvfb; Windows uses current Mesa llvmpipe in a test copy. Qt's bundled `opengl32sw.dll` is Mesa 11 (OpenGL 3.0), can't run our 3.3 shaders, and isn't shipped.
- **Platform details:**
  - Windows and macOS launch without a terminal, so the log also goes to `<app data>/logs/session-*.log` (newest 10).
  - The ship bus is a named pipe on Windows.
  - The hybrid-GPU picker is Linux only; Windows exports the NVIDIA and AMD discrete-GPU hints.
  - The macOS bundle carries the Local Network usage text that macOS 15 needs for LAN games.
  - HUD fonts fall back to Menlo (macOS) and Consolas (Windows).

**2026-12-28: Time warp eases; the gate's outer ring fades at the end** (user)

- **Warp eases instead of jumping** (`core/TimeWarp.h`): one factor of 10 per 2.5 s of real time, up or down, to any rate (1× → 1000× takes 7.5 s). Dropping from 1000× to 1× in one frame made the ship appear to jump.
- **Ahead of a burn** the warp is capped by how fast it could still ease down: easing from W at that pace covers (W − 1)/k game-seconds (k = ln 10 / 2.5 s), so the cap is 1 + k × (game-seconds left before the lead-in). The lead-in is 90 s before ignition under the autopilot (its turn), 60 s by hand. From 1000× the ease-down starts ~1,100 game-seconds out and reaches 1× on the mark. Your own thrust and a burn under way still drop to 1× at once.
- **The warp has its own display** (`warp`, bottom-left), shown only above 1×. It isn't a ship system, so it left the navigation readout and the navigation screen's title (user).
- **Gate:** the outer ring fades over the last 5 s and is gone for the last 2 (it was wide open at 0:00 and restarted small for the burn's own countdown, so it bounced). The countdown sits centred above the inner ring, clear of the marker labels. The gate layer is drawn under the HUD panels.

**2026-12-28: Autopilot turns: bank, then pitch; lined up before the alarm** (user's observation and call)

- Turning onto a burn, the steering rolls the body so the turn is about its pitch axis, then pitches. The user saw the roll and asked whether a pitch-and-yaw turn would be better. Tried: pitch and yaw only.
- Measured headless over the Europa departure and the coast after it: roll-then-pitch 662 kg, pitch-and-yaw 726 kg. The Metis pitches 5× more easily than it yaws (inertia 56,500 vs 291,000 kg·m²), so banking onto the pitch axis, like an aircraft, is cheaper. The user chose roll-then-pitch, noting it takes longer and needs the time.
- The autopilot starts turning 90 s before ignition (where warp drops to 1×), and its OFF COURSE alarm arms at 30 s (60 s when you fly by hand). The arrival scenarios fail if the drive axis is more than 5° off in a burn's last 25 s.
- The departure burn is re-solved in full gravity from its ignition point in the last 2 minutes, so the gate points where the burn goes. It used to jump 5° at ignition.

**2026-12-27: Autopilot trip modes and a propellant reserve** (user; was parked)

- **`autopilot.mode`**: timely, balanced (default) or efficient. The planner scores each candidate trip as Δv plus the time it takes (wait for the window and flight), valued at 60, 10 or 0 m/s per hour. The near-window departure search uses the same trade. Efficient is the old behaviour.
- From the start orbit to Europa: efficient waits 84 h to save 8 m/s (115.5 h door to door, 2,532 m/s); balanced leaves now (30.7 h, 2,540 m/s); timely leaves now on a faster transfer (28.5 h, 2,610 m/s). Jupiter has no window, so all three agree.
- **`autopilot.reserve`** (default 15% of a full tank, 0–50%): only trips that leave it on arrival are planned, and the autopilot refuses a trip it can't finish, saying what the trip needs against what's usable. The check uses the planner's two-body Δv, which can be optimistic (see the polar start orbit, below).
- Both are saved settings (Settings → Pilot) and on the ship bus (`nav_target.trip_mode`, `reserve_pct`).

**2026-12-27: Burn preview; departures solve the escape hyperbola** (user: show why the autopilot does what it does)

- **The burn preview** (`burn.preview` task): the path we're on and the path after the next burn, around the body that matters at the burn (the moon whose sphere of influence holds it, else Jupiter), seen from above the orbit plane. Beside it: time to the burn and its Δv, the orbit now and after (whole km under 1 Mm), and how close the target is passed, before and after (within 3 days). Paths are drawn until they leave the sphere of influence; beyond it a moon-centred path swings with the moon's orbit and confuses.
- The burn is an impulse at its midpoint. Measured against a flown departure: given the burn actually flown, the preview's closest pass of Europa is within 2% (1,587 vs 1,564 km).
- **Departures from a moon now solve the escape hyperbola.** The departure search assumed the velocity after the burn points along v∞. An escape hyperbola bends (about 24° beyond the burn point for v∞ 2 km/s from 300 km over Io), so the gate pointed 45° away from the burn the autopilot then flew. That misled pilots flying by hand, made the autopilot swing round at ignition, and priced departure points wrongly. Now `escapeVelocity` finds the velocity at the point whose outgoing asymptote is v∞. The Europa departure scenario's burn fell from 1,415 to 1,272 m/s (661 → 583 kg), with no correction due straight after it.
- A window more than 3 h away now searches one parking orbit around the planner's time for the cheapest point, as the near search does. It used to price the planner's time as is.
- **Found, not fixed:** from the game's start orbit (polar about Io), the Europa window the planner picks needs about 2.1 km/s, because v∞ lies 68° out of the orbit plane. The planner picks windows by moon phase alone. Part of the autopilot tuning.

**2026-12-27: HUD font sizes: a short ladder with a floor** (user: fine print too small even at 1080p)

- Text drawn over the view uses three sizes, in logical px at 1080 lines (scaled with the window): **Fine 13** (the floor: labels, sub-lines, footer, radar), **Body 15** (main readouts, status line, gate banner, notices, warnings, score) and **Big 24** (ejecting). They were 8–22 px in about a dozen sizes, with fine print at 8–12.
- Instruments with a design size (the cockpit screens' panels) keep their own units. In the chase view the HUD shows them full size, since they fit a grid cell at 1080p (they were shrunk to 0.6–0.7, which made their rows ~10 px). The exception is ship-vs-aim at 0.7, which would otherwise cover the ship.
- The banner stack (gate banner, then notices, then warnings) starts below the status line, and in the cockpit below the status console screen, so it never covers it.

**2026-12-27: Pick the GPU by vendor, not boot order**

- On hybrid machines the game renders on the discrete GPU. It is now chosen by vendor: NVIDIA with its own driver first, then a non-Intel GPU beside an Intel chip, then the GPU that isn't driving the display. Guessing "the non-boot GPU is discrete" picked the Intel chip on a laptop driving its display from NVIDIA, and Mesa then ran the game on zink (OpenGL over Vulkan), which crashed and deadlocked under window resizes.
- NVIDIA: its own GLX library (`__GLX_VENDOR_LIBRARY_NAME=nvidia`), plus PRIME render offload only when it isn't the display GPU. Mesa GPUs: `DRI_PRIME=1` only when not the display GPU. One GPU: nothing set. `video.gpu integrated` and the environment still override.

**2026-12-27: The autopilot locks the gimbal to the drive axis** (user)

- While the autopilot flies, the pod faces along the drive axis, so the pilot looks where the thrust goes. The pod no longer holds the pilot's last aim while the body swings under it, which cost attitude-jet propellant.
- Off-course indicators measure the drive axis while the autopilot flies, and the pilot's aim when flying by hand (which is the drive axis once the body has swung round).
- When the autopilot lets go, the pilot's aim takes over from wherever the pod is: no snap. As a flight director (advisory), the autopilot leaves the pod alone.

**2026-12-27: Test tiers** (user's call)

- **fast** runs after every build and must stay at seconds, so it never holds up a fix. **commit** adds slower checks before committing. **flight** (the autopilot trips, minutes each) runs only when asked: `ctest -C flight -L flight`.
- The core test binary prints each test's time and takes test names, so a stuck test shows by name.
- **Flight tests are visible** (user, emphatically). The autopilot trips are scenarios in `src/core/Scenarios.cpp` (setup, end condition, verdict). On a machine with a display they fly in the game, on screen, with the status console narrating (`jovian-skies --scenario <ids|all>`, or `scenario.run` in the console). Without a display they run headless at 240 Hz. Both use the same scenario code.

**2026-12-27: Displays are tasks drawn on surfaces** (user's architecture)

- **A display task** draws one instrument (systems, navigation, ship vs aim, radar, status console, the world markers, gates, alerts…) from the game state into whatever area it is given. It draws only from the context, so tasks can move to their own threads later. `display.tasks` lists them.
- **A surface** is where a task is drawn. Each surface shows one task (`display.assign <task|none> <surface>…`).
  - **HUD surfaces** are rectangles on the viewport, stacked in push order: `surface.push <id> <x,y> <w,h> [task= align= scale= opacity= margin= layout=]`, `surface.pop <id>`. Coordinates are viewport fractions: `0,0` is the centre (y up), `1,1` the whole view.
  - **Each view has its own layout** (cockpit, chase). The defaults are a 3×3 grid (`hud.tl` … `hud.br`) plus full-screen layers: `hud.world` (markers and flight readouts), `hud.gates`, `hud.alerts` (hits, status line, warnings, notices) and `hud.overlay` (scoreboard, network, help).
  - **Screens** are physical displays declared by the ship file (`"screens"`: id, `Display<n>` material, pixel size, default task, `transparent` for glass). They move with the ship and can't be pushed or popped. The Metis has four: left (systems), centre (ship vs aim), right (navigation), top (status console, 1024×192).
- **Tasks have a design size** and are scaled to fit their surface, so the same instrument renders identically on a cockpit screen or a HUD tile. Full-screen layers draw in viewport coordinates (they project world directions), clipped to their surface.
- **Opacity and brightness** belong to every surface and apply to the task's *finished* image, so a task's solid background dims and turns see-through with the rest. On an opaque cockpit screen you then see the screen's own material (the dark panel) through it; a `transparent` screen is glass, whose image adds light to what's behind. Set in the ship file, by `surface.push`, or with `surface.set <id> opacity=.. brightness=..`.
- **Power: on, off, hidden** (user). Every surface has one. On runs its task; off shows a fixed "OFFLINE" card and runs no task; hidden shows nothing (cockpit screens go dark). It changes what's drawn without tearing down layouts, so modes (e.g. navigation vs combat) are just aliases of `surface.power`. No built-in modes or binds.
- **The status console** keeps what the ship is doing pinned at the top (wrapping to two lines), with recent notices below: newest at the bottom, solid, older ones fading to half.
- **The player's changes** (push, pop, assign, set) are appended to `config.cfg` and replay over the ship's defaults; `surface.reset` drops them. `surface.list` shows every surface; `surface.identify` toggles a test pattern and name on each one, cockpit screens included.

**2026-12-27: HUD scaled with the window; autopilot arrivals aim beside the moon**

- **The HUD, menus and console are laid out for 1080 lines and scaled to the window** (2× at 4K), times `ui.hud_scale` (0.5–2, saved). Everything is scaled together (text, rings, panels, marker projection), so labels can't outgrow their boxes. The cockpit screens are textures and unaffected.
  - Open: some of the smaller font sizes are too small even at 1080p (user, 2026-12-27). Review the size ladder next.
- **Arriving at a moon, the transfer aims beside it, not at its centre.** The offset is the impact parameter whose hyperbola has periapsis at the orbit's radius, on the side that makes the orbit prograde. Accurate course corrections had converged onto the centre (a collision course); now the approach needs no trim, just the capture burn.
- **Periapsis trims are sized by angular momentum** (the along-track Δv to the needed h), not a gradient. The gradient goes to zero on a head-on approach and froze a 10 km/s "trim" that emptied the tank.
- **A frozen departure burn hands over to the coast at cut-off.** Staying in the departure phase re-priced a whole new departure from the escape orbit (+500 m/s).
- **The departure phase skips the generic two-body solve.** It steers by its own picked point and full-model solution, and a failed two-body solve (near-180° geometry) returned early so the burn never lit.

**2026-12-25: Europa, Ganymede and Callisto; Jupiter's atmosphere**

- **All four Galilean moons and Jupiter are bodies** (`core/Bodies.h`). The moons run on circular orbits in Jupiter's equatorial plane, with mean longitudes from Meeus.
  - **Gravity** in Io's frame is now the exact sum over all five bodies, minus Io's own acceleration.
  - **Precision:** moon positions are computed from days since a nearby epoch, not from the Julian date. A Julian date in a double only resolves ~47 µs, enough to make a moon jitter by up to a metre.
- **Collisions with every body** are never kills; each has its own shooter id.
- **The dominant body** (the moon whose sphere of influence you're in, else Jupiter) drives the HUD's altitude and orbit readouts, the altitude warning, and the "orbit" and "body" reference frames. The ship-bus `nav` topic follows it and lists every body.
- **Rendering:**
  - every body is drawn farthest first, each with its own depth range;
  - each can be shadowed by the other four, so moon shadows cross Jupiter and Jupiter eclipses the moons;
  - USGS greyscale maps for the three new moons, normalised and given their real albedo and a tint;
  - the ship is lit by the nearest moon.
- **Jupiter's atmosphere isn't an instant death** (the user's call).
  - **The model:** an exponential atmosphere (0.16 kg/m³ at 1 bar, 27 km scale height) that rotates with Jupiter. Drag slows you, so the drives must work harder; entry heating fills the heat sink.
  - **Burning up:** past a full sink, the hull burns through, and after 2 GJ more you burn up ("burned up in Jupiter's atmosphere").
  - **The window:** a straight dive at 55 km/s gives ~4.6 s of serious heating and ends ~175 km above the cloud tops. Grazing entries give much longer.
  - The HUD shows heating, drag and burn-through. The 1-bar level stays an instant end.
- **`ship.teleport <body> [km] [sun elevation]`:** solo-only, for testing travel.
- **Procedural terrain on all four moons** (4.2), from one height function in `core/Terrain` used by both physics and rendering. It is deterministic from a seed; the host sends the seed (and the epoch) when you join (protocol SJ07).
  - **Character per moon:** Io has plains, tall blocky mountains and paterae, with no impact craters. Europa is flat ice with double ridges and few craters. Ganymede mixes dark cratered terrain with bright grooved terrain. Callisto is craters on craters.
  - **Collisions** are against the terrain, which turns with the moon. The HUD and the bus show height above the ground.
  - **Rendering:** a cube-sphere quadtree of 32×32 patches, built on worker threads and cached (the oldest are evicted past 3,000). The patches are skirted to hide cracks and drawn with logarithmic depth. The colour comes from the global map.
  - **Ship occlusion:** the terrain is drawn a second time, depth only, into the ship pass, so ships behind a ridge are hidden.
  - **`video.terrain_detail`:** off, low, medium or high (patch levels 12, 14 or 16; about 2 m triangles at high).
  - **Close-up colour:** procedural per moon, following the same features as the relief: Europa's lineae, Ganymede's bright and dark terrain, Callisto's bright crater rims. It takes over from the coarse global map within ~2,500 km. Without it, Europa and Callisto looked alike up close, because eye adaptation evens out their very different albedos.
  - **Not done yet:** patches don't shadow the ship or each other.
- **Navigation (4.3) and the solo autopilot,** all in `core/Navigation`. The autopilot only issues ordinary flight controls; it never moves the ship.
  - **Planner:** Lambert about Jupiter, searching departure times over one synodic period and flight times from 0.6 to 1.3 × Hohmann. Patched-conic Δv from the parking orbit and into the arrival orbit.
  - **Departure:** a differential corrector in the full gravity model (Newton iterations on the miss at arrival). Io keeps pulling for hours after you leave its sphere of influence, worth ~300 m/s, so two-body aiming misses Europa by 100,000+ km. The corrector re-solves every 5 s during the burn.
  - **Coast:** no corrections near the departure moon (its pull is already in the solution). After that, aim-point iteration in the full model, correcting when more than 5 m/s is needed.
  - **Arrival:** fall toward the moon at a speed it can still brake from, kill sideways motion, then build circular speed at the orbit's radius. This is crude and costly (~4.5 t from 8,000 km out); a proper capture burn is next.
  - **Time warp** (1/10/25/100×) runs more 240 Hz steps per frame, so physics is unchanged. It's solo only, turns off with hostiles within 200 km, and runs slower rather than skipping steps when the machine can't keep up.
  - **Navigation panel** (`nav.target`, `J`): target, range, closing speed, window, flight time, Δv, arrival, autopilot state. There are markers for every body.
- **Autopilot burns:** burns use the main drive only, with no RCS assist (RCS exhaust is 5 km/s against 50 km/s). The ship turns onto a burn at 0.3 rad/s and holds the burn direction.
- **The arrival sequence:**
  1. a capture or descent burn (Hohmann: this point becomes apoapsis and periapsis lands at the target height);
  2. no re-trims while beyond half the sphere of influence (the tide swings periapsis there);
  3. one trim on entering;
  4. circularise at periapsis, then a Hohmann adjustment if that height is off.

  "In orbit" means periapsis and apoapsis are both within 2%.
- **Time warp coasting:** while coasting, a settled ship (no thrust; small spin and gimbal error allowed) steps ballistically, with attitude held. That's what lets 100× actually run at 100×.
- **The flight director** runs the same guidance as advice for flying by hand: BURN marker, countdown, target at arrival.
- **Jupiter as a destination:** a near-Hohmann descent to a point 175 degrees on the target orbit; arrival hands over once clear of the departure moon. The default orbit is 100,000 km.
- **Gates: one gate, the next action** (designed with the user, 2026-12-25 night).
  - **Computed from the ship's current state:** the predicted free-fall path, and the cheapest point on it to burn, counting the arrival burn after it. When the cost is nearly flat, take the earliest point within ~0.3% of the cheapest. Once chosen, the point holds while the path is unchanged.
  - **WHERE** is the gate's place on the HUD: the direction to aim. An edge arrow shows it when off screen.
  - **WHEN** is its size: a tight 2° ring at 2:00 or more, opening to a ~45° cone at 0:00. The countdown is next to it and in the banner.
  - **WHAT:** COAST counts down to ignition; BURN counts down to cut-off (time and delta-v).
  - **Inner ring:** the aim tolerance (10° narrowing to 3°). It turns green (READY) with aim and drives lined up. The flight computer pre-swings the body onto the gate in its last minute.
  - **OFF COURSE:** armed in the last minute and throughout a burn. The ring and banner flash red, with a voice alert.
  - **Frozen burns:** at ignition the burn is fixed (direction and delta-v, solved in the full gravity model), and nothing is re-planned during it. Cut-off comes when the delta-v delivered along the direction (from the ship's thrust acceleration) is met.
  - **After cut-off:** a fresh computation. Any leftover becomes the next gate, with at least a minute's notice.
  - **Phases follow the actual state**, so a pilot can fly any leg by hand.
  - **Trip budget:** the next burn plus later estimates, against the tank; red when unaffordable.
  - **"In orbit":** periapsis and apoapsis both within 2%, with no speed test.
- **Warp only while coasting:** turns and burns run at 1× whatever warp is chosen, then it ramps back. Options are 1, 10, 25, 100 and 1,000×; above 100× the coast takes longer steps (up to 0.04 s) rather than more of them.
- **Per-planet depth ranges:** the near plane is set on view depth (a quarter of distance minus 1.2 R), so planets off-centre aren't clipped.
- **Key binds:** `config.cfg` now restores the defaults and then saves only your differences, so new default binds reach existing players. Old-format configs get new defaults whose key and command are both free.

**2026-12-25: The ship bus (phase 2 of the command layer)**

- **A local socket for companion apps and automation (`src/bus`).** It carries the same commands as the console, plus subscriptions to streams about the player and their ship, like a car's CAN bus.
- **Transport:**
  - Default: a Unix socket at `$XDG_RUNTIME_DIR/jovian-skies/bus.sock`, owner-only. A second running game gets `bus-<pid>.sock`.
  - Optional localhost TCP (`bus.tcp_port`, off by default, since any local user could connect).
- **Protocol:** one message per line.
  - A line starting with `{` is a JSON request; replies carry its `id`. Anything else runs as console commands and gets plain-text output, so `socat` and `nc` work by hand.
  - Requests: `cmd`, `describe`, `list`, `complete`, `subscribe` (with `hz`), `unsubscribe`, `topics`.
  - Topic messages are `{"topic", "t", "data"}`.
- **Topics (version 1):**
  - Sampled at the rate each client asks for: `ship.state`, `ship.systems`, `radar.contacts`, `nav`.
  - Pushed as they happen: `events` (hits, kills, waves, toasts, voice), `settings` (any variable change), `console` (command output).
  - Reference: `docs/ship-bus.md`.
- **Cheating (raised 2026-12-25).** The bus could carry a bot, so it must never be the easiest way to cheat.
  - **Not a defence against cheaters:** the client-side `bus.flight_input` only keeps honest players honest. Anyone can change it, and the source is open.
  - **Data parity:** topics expose only what the HUD shows (contacts within detection range, nothing hidden). A bot reading the bus then gains nothing over a screen-reader.
  - **Host rules (next):** the host decides whether apps may send flight input and which topics apps get (all, HUD-equivalent, none). Rules go to guests on join, and guests enforce and display them. Guests also report when a flight-input app is connected, so the scoreboard can mark "assisted" pilots and honest tools stay visible and legitimate.
  - **Host-side checks (the real defence, since each client simulates its own ship):**
    - validate each guest's reported motion against its ship's limits (acceleration, turn rate, propellant use, heat);
    - check fire rate and ammunition;
    - log impossible states in the integrity log, building on hit-report reconciliation; kick later.
  - **Later, with dedicated servers:** server authority over movement, statistical aim analysis, recorded replays for community review, and per-client interest management (send only ships a client could detect).
- **Fairness:** flight inputs (held actions, flight commands, ship variables) from apps follow `bus.flight_input`. The default `solo` allows them only when no other human is in the game; `always` and `never` are the other choices. Read-only use is always allowed. A host-level policy comes with dedicated servers.

**2026-12-25: Console and commands (phase 1 of the command layer)**

- **Everything goes through one command system (`src/cmd`, Qt Core only).**
  - **Variables:** typed (bool, int, float, choice, string), with description, limits, step, unit, options and default. Flags mark them saved, restart-required or read-only.
  - **Commands** take arguments.
  - **Actions** are held inputs (`+thrust.forward` on press, `-thrust.forward` on release).
  - **Aliases.**
  - Game and player configuration is all variables (`video.*`, `audio.*`, `controls.*`, `player.*`), so all of it can be set from the console.
- **Keys are binds.** `bind W +thrust.forward`; `bind hangar:S hangar.skin.next` (the hangar has its own bind context). Escape (menu) and backquote (console) are fixed, so a bad bind can never lock you out.
- **The menu is built from the variables.** It asks each variable for its type, options and limits (`describe <name>` returns the same information as JSON). Every menu change issues a `set` command.
- **Files:** `~/.config/JovianSkies/config.cfg` is written by the game: saved variables plus binds, as commands. An optional `autoexec.cfg` runs after it. `exec <file>` runs any script, and `--cmd "a; b"` runs commands at startup. The old `.ini` is migrated once.
- **Console:** backquote drops it down. It has history, tab completion of names and values, and scrollback. It doesn't pause the game.
- **Next (phase 2):** the local socket carrying the same commands plus subscriptions (the ship bus).

**2026-12-25: Real sky, real ephemeris, HDR lighting**

- **Ephemeris (`core/Ephemeris`):**
  - Jupiter's heliocentric orbit uses JPL's Keplerian elements; Io's mean longitude comes from Meeus.
  - They drive the sun direction, Jupiter's position and Io's tidally locked rotation.
  - The game epoch is 2026-12-25 15:00 UT, chosen so Jupiter is near half phase seen from Io and Io is in sunlight.
  - Io is eclipsed by Jupiter once an orbit (every 42.5 h).
  - The world frame is Io's orbit plane taken as the ecliptic, +Y north. The Milky Way is placed through the ecliptic-to-celestial rotation.
- **Imagery (public domain, `assets/textures/CREDITS.md`, rebuilt by `tools/make_sky_textures.sh`):**
  - NASA SVS Deep Star Maps 2020, 8k HDR, stored as the cube root of radiance in a JPEG.
  - The USGS Galileo/Voyager Io mosaic, kept as linear reflectance.
  - The Cassini Jupiter map (PIA07782).
  - About 16 MB in total, embedded in the binary.
- **HDR pipeline:** the scene renders in linear RGBA16F, then eye adaptation, glare, and ACES tone mapping. The HUD is untouched.
  - **Eye adaptation** follows the average luminance plus a share of the brightest region, so a sunlit planet in view sets the exposure and the stars drop out. Staring into empty space brings the Milky Way up.
    - The iris works in log luminance with two followers. Half of any change happens within about a second, then it tapers: full adaptation takes ~6.5 s to brightness and ~9 s to dark. It never goes past the exposure limits, so it can't lag after staring at the Sun.
    - Exposure is limited to 0.04–48×. The real Sun-to-sky ratio is far larger; ours is compressed so the sky can be seen.
  - **Glare** comes from a downsample/upsample blur chain: a 13-tap downsample whose first pass damps single bright pixels, then a tent upsample. (Sampling box-filtered mips made the Sun's glare square and flicker as it moved.) The Sun's sub-pixel disc is spread over a pixel, conserving its light.
  - **Lens flare** (glow, starburst, halo, ghosts) is hidden by ships through an occlusion query, and by Io and Jupiter analytically. It's kept tight: from Jupiter the Sun is a 6-arcminute point, 1/27 as bright as from Earth.
  - **NaN-safe:** one bad pixel would spread through the glare mip chain as black squares. Shader inputs to `pow()` are clamped, normalisations can't divide by zero, and the HDR outputs, glare and adaptation are all guarded.
- **Dust field** is sparser (650 motes) and half as bright: enough to show relative motion.
- **Lighting is physical in proportion:**
  - **Sunlight** is shadowed by a sun shadow map, so cockpit struts and hull parts cast shadows, and eclipsed by Io and Jupiter with a soft penumbra.
  - **Io's day side** lights the ship from below. It's modelled as a Lambert sphere filling ~60° of sky, set by Io's phase, and goes dark when Io is in Jupiter's shadow.
  - **Jupiter-shine** is ~1.5% of sunlight at full phase. It lights the ship and Io's night side.
  - **Planets:** a Minnaert law for each surface; Io's shadow can cross Jupiter, and Jupiter has a faint limb haze.
- **Overlays stay readable at any exposure:** beams, 3D HUD lines and the cockpit screens divide the exposure back out.
- **Video settings for slower hardware:** shadows (Off/Low/Medium/High), glare, lens flare and eye adaptation. Presets Low, Medium, High and Ultra also set render resolution and MSAA.

**2026-12-25: Game menu and settings (first part of the game UI)**

- **Esc opens the menu:** Resume, Hangar, Settings, Quit. It is drawn with QPainter like the HUD (no Qt Widgets or QML), and works with mouse or keyboard.
  - The hangar is reachable from the menu, so viewing ships needs no relaunch.
  - Solo, the menu and the hangar pause the game. In a shared game the battle goes on, and alerts keep playing.
- **Settings are saved** to `~/.config/JovianSkies/JovianSkies.ini` (QSettings).
  - **Video:** window or fullscreen; window size (presets, or drag the window); render resolution; anti-aliasing (off, 2×, 4×, 8×); vertical sync (applies at the next start); chase and cockpit field of view.
  - **Audio:** mute, and master, effects and voice volume.
  - **Controls:** mouse sensitivity, invert Y.
- **Resolution without switching engines.** Qt can't switch the monitor's video mode (exclusive fullscreen), so we do what most modern games do:
  - Fullscreen is borderless at the desktop resolution.
  - The 3D scene renders offscreen at the chosen render resolution, with its own MSAA, then scales onto the window. The HUD is drawn at native resolution on top, so it stays sharp at any render resolution.
  - Point sprites and minimum beam widths are scaled so they look the same at any render resolution.
- **Next for the game UI:** player settings (ship selection, name, faction, display colours, HUD layout) and key remapping.

**2026-12-25: Renamed to Jovian Skies.** Repository: github.com/kylemallory/JovianSkies. The executable is `jovian-skies`. The internal `sj` code prefix and the "SJ-n" hull designations stay.

**2026-12-25: Ships assembled from components (milestone 1 of the workshop)**

Ships are built from **parts** (components) declared in data files. At startup each ship is assembled from its parts. Everything rigidly attached is merged into one mesh per material, and each moving assembly (gimbal rings, pod, radiator sliders, nozzles) gets its own merged mesh.

- **Parts** (`assets/parts/<family>/<name>.part.json`): name, category, description, declared specs, the socket type the part attaches by, its sockets (named mount points with a compatibility type), and geometry.
  - Geometry is any mix of OBJ meshes (from Blender) and shape-library primitives (box, cylinder, sphere, torus, lathe, quad, annulus) declared inline.
- **Ships** (`assets/ships/<id>.ship.json`): a flat list of nodes forming one tree. Each node places a part (or is an empty frame) relative to its parent or to one of the parent part's sockets, and may carry a joint.
- **Joints and constraints:**
  - `revolute`: pivot, axis, limits, max rate, max torque, optional torsion stiffness and damping.
  - `prismatic`: axis, travel, max rate, max force.
  - `stretch`: scales along an axis, for telescoping struts.
  - `fixed`: the default.
  - Joints are driven by named **channels** that the game supplies per ship, e.g. `gimbal.pitch` or `radiator.extension`. Limits are applied when drawing. Rates, torques, forces and stiffness are declared only: physics does not read them yet.
- **Materials and skins (added mid-milestone, at the user's request, so contributors can make worn or painted ships).**
  - Palette names (`assets/palette.json`) always mean the shared material.
  - Any other `usemtl` name comes from the part's own `.mtl`: colour, PBR roughness and metalness, emission, and an albedo texture that multiplies the colour.
  - Ships declare **skins**: named material swaps that may define textured materials. Every hull ships with "Battle-worn" and a faction livery, sharing one procedural wear texture.
  - The generator gives its parts box-projected UVs (2 m per tile) so textures have even density.
  - `Display0`–`Display2` are the cockpit screens.
- Full format reference and Blender workflow: `docs/ship-parts.md`.
- **Blender convention:** 1 unit = 1 m. Nose toward −Y (it faces you in Front view, numpad 1), up +Z, part origin at its attach point. Export OBJ with the default axes (Forward −Z, Up Y), normals on, and materials named after palette entries.
- **Bootstrap:** `sj_partgen` (tools/partgen) wrote the procedural Metis and Amalthea designs, and the four new hulls, out as part OBJs and assembly files. From then on the files are the source of truth. The generator never overwrites existing files without `--force`, so Blender edits are safe.
- **Loading:** the parts are embedded in the binary; `--assets <dir>` loads from disk instead (for Blender iteration). `--check-assets` validates everything and exits; the asset test does the same in ctest.
- **Hangar viewer:** `--hangar` shows each ship on a turntable with its joints animated, plus its part list and specs.
- **Six hulls, one technology base** (fusion drives with magnetic nozzles, water propellant, droplet or panel radiators, coilguns, plasma repeaters, deflector coils):
  - SJ-1 Amalthea: hard-science baseline, nose cockpit.
  - SJ-2 Metis: gimballed pod.
  - SJ-3 Thebe: needle interceptor, single oversized drive.
  - SJ-4 Adrastea: ring-hull gunship, four drives around a turret pod.
  - SJ-5 Himalia: lancer built around a 20 m spinal coilgun.
  - SJ-6 Carme: armed tanker and escort, a cluster of spherical tanks and a refuelling boom.
  - Only Metis is flyable. The other five are visual only for now.

**Scope guard (read before extending this).** The workshop idea easily sprawls, so each item below is its own later milestone with its own design note, and no format fields are added for it until then. The free-form `specs` object is the only placeholder.

- In milestone 1 (this one): the formats, OBJ/MTL loading, the shape library, assembly with joints, merged meshes, albedo textures and skins, the six hulls, the hangar viewer and validation. Nothing more.
- Deferred, one milestone each, in rough order:
  1. Per-ship flight models (mass, thrusters and hit volume from parts, so the other five become flyable).
  2. Component criticality (hits damage individual parts, with dynamic effects).
  3. Debris (destroyed ships break into their parts, plus particles and shrapnel).
  4. Salvage (intact parts can be picked up).
  5. The workshop UI and a mount-compatibility matrix. For now a socket type must simply equal the part's attach type, and a mismatch is only a warning.
  6. Community content packaging (part packs, versioning, trust, multiplayer consistency).
- Also deferred: normal, roughness and metal maps; decals; choosing a skin in multiplayer (part of the settings UI); LOD; glTF.
- Rule: physics never reads part data until milestone 1 of that list says how.

**2026-12-24: Multiplayer (first cut), coilgun, cockpit voice**

- **Topology:** host-referee. Every client simulates its own ship (responsive controls). The host owns health, kills, respawns and the practice drone, and relays everyone in 30 Hz snapshots; remote ships are drawn 100 ms in the past, Hermite-interpolated.
- **Discovery and roles:** every game starts as a host and broadcasts an announcement on UDP 47800 every 5 s. At startup a game auto-joins a host that started earlier (first to host stays host); otherwise games stay hosts until a player joins one from the network panel (N). `--connect host[:port]` joins directly (VPN). Game traffic uses UDP 47801+ (next free port, so several games can run on one machine).
- **Damage is reported by both sides.** Shooter claims and victim reports are reconciled on the host within 1.5 s; damage applies on the shooter's claim, and unconfirmed claims / unclaimed damage are counted per pilot and logged. Clients may only report hits they inflicted or damage to themselves (anything else is rejected and logged). Next step if abuse appears: require both reports.
- **Scale target:** 16 players minimum (start with 4), designed for 64 (4 factions x 4 squadrons x 4 fighters). Snapshots are compact (relative float positions, names once a second) and split into ~1 KB chunks of 8 pilots. Open issue: at 64 players a host would send ~10 MB/s; that needs interest management (lower rates for distant ships) and/or a dedicated server, and a TCP or relayed transport for play across routers.
- **Coilgun:** C or right mouse (when the mouse is captured). The body swings onto the aim and fires within 0.7 deg; 2 kg slug at 8 km/s, real recoil, 64 MJ heat, 1.2 s recharge, 24 rounds per gun (ammo mass counts). 34 damage per slug vs 4 per plasma bolt.
- **Projectiles render as streaks** covering their motion each frame, at least 3 px wide, never drawn behind the muzzle they left.
- **Shots are replicated exactly:** every projectile is a network event (owner, shot number, muzzle position, velocity, fire time), sent twice; all clients simulate identical bolts, and shooter/victim damage reports match by shot number.
- **Hitting:** pod plus gimbal rings count as solid (radius ~2 m); plasmoids bloom as they fly (proximity radius 0.3 m at the muzzle growing to 2.5 m by ~4.4 km). Lead markers (P plasma, C coilgun) show where to aim on the focused target. T cycles and locks targets.
- **Weapon ranges:** plasma 20 km/s for 1 s (20 km; 0.15 s to 3 km); coilgun 8 km/s for 3 s (24 km; 0.38 s to 3 km).
- **Cockpit voice:** 19 callouts (targets, damage, heat, propellant, altitude, radiators, incoming fire, coilgun, network) generated by espeak-ng at build time, played through a light intercom filter with a queue so lines never overlap. Audio runs on its own thread so rendering load cannot starve it.

**2026-12-24: Metis refinements**

- **Sight ring:** the crescent's two arms stop 30° short of the rear centre and join a ring (opening ~2.5 m across). Looking or firing straight back past the drives is clear; ~25° off that axis the ring blocks.
- **Soccer-ball cockpit:** the pod is a truncated-icosahedron cage of struts with glass panels, oriented so a hexagon faces straight ahead (the aim point is never on a strut). Rear and floor panels are opaque.
- **HUD-first cockpit:** essentials on the HUD (aim, drives/commanded thrust, velocity markers, target, warnings). Secondary readouts on three physical screens: systems, ship-vs-aim diagram, navigation. Chase view keeps on-screen panels instead.
- **Free-look (Alt + mouse):** the head turns within neck limits (±110° yaw, 80° down, 65° up). Beyond them the gimbal keeps turning. Releasing Alt makes the view the new aim, and the pod and body swing to it.
- **Plasma hits** throw a shockwave disk (to ~40 m across, hard outer edge fading toward the centre, 0.9 s) facing back along the bolt path. No hit sound.
- **Targets are unpiloted Metis fighters,** hit-tested against the real hull shape (plus the pod). Because the hull is open around the pod, the repeaters **converge**: fire control toes them in to meet at the target's range when it is within 5° of the aim, otherwise at 1.5 km.
- **The pilot's head is on a spring:** linear thrust acceleration pushes the view opposite it (~1 cm per g, max 7 cm), and the pod's angular acceleration and side loads tilt it (max 4°). Gravity is not felt (free fall).
- **Space is silent outside the ship:** no sound for distant explosions. Audible events come from the cockpit instead: a synthesised voice callout ("Target destroyed.") through an intercom filter. RCS sound is a valve-fast hiss whose level follows total RCS thrust.
- **Voice clips** are generated at development time (`tools/make_voice.sh`, espeak-ng) and embedded in the binary; players need nothing installed. They are original synthesised voices, not recordings of any real aircraft warning system.
- **Drive jets** are narrow; colour follows exhaust velocity (warm at 50 km/s, blue-violet at 300 km/s), brightness follows throttle.
- **Targets** take 25 repeater hits, explode into debris, and respawn 4 s later 2.5–5 km away with a random drift.
- **Sound** is synthesised in real time (no asset files) through Qt Multimedia, which is optional at build time.

**2026-12-24: Engine and client architecture**

- **Minimal dependencies:** CMake, C++20, and Qt 6 (Core, Gui, OpenGL) only. No other libraries, so it builds anywhere Qt does.
- **Rendering:** a custom OpenGL 3.3 core renderer on `QOpenGLWindow`, not Qt Quick 3D (not installed here, and an extra dependency). Floating origin: all positions are doubles; everything is drawn camera-relative. Background pass in km (stars, Jupiter, Io), ship pass in metres. HUD drawn with QPainter.
- **Simulation core (`src/core`) has no Qt,** so a future headless multiplayer server can reuse it. Fixed 240 Hz step. Io-centred non-rotating frame; gravity = Io + Jupiter's tide (other moons later). Velocity Verlet for translation, Euler's equations for rotation.
- **The flight computer flies real actuators:** 20 RCS nozzles plus drive TVC, allocated by bounded least squares each step. Pod gimbal motor torque reacts on the body and the RCS compensates. Main drives fire only within 5° of the commanded direction; the g-limiter governs throttle by load axis.
- **Velocity reference frames** (target, circular orbit, Io-centred) drive the HUD velocity markers, the dust field and the B "match velocity" assist (our first velocity-command feature).
- Jupiter's tide makes a 300 km Io orbit wobble by tens of km per orbit. That is real, not a bug.

**2026-12-24: Second ship concept, controls, tone**

- **Tone:** about 3 on a scale where 1 is hard science (SJ-1) and 10 is slick, magical sci-fi. A little sleeker, a few more liberties, but physics still rules.
- **Controls: keyboard and mouse only** for now (no stick or HOTAS). Mouse aims, keys thrust.
- **SJ-2 "Metis" (working name), gimballed-pod fighter:**
  - The crew pod sits in a gimbal at the center of mass, inside a rigid crescent ("boomerang") thrust body made of two symmetric arms joined by a rear bridge.
  - **The pilot aims the pod with the mouse.** W/S/A/D/R/F command thrust *relative to the view* (toward, away, left, right, up, down). The flight computer slews the body so the drives point along the commanded direction. The main drives fire only once the body is aligned within ~5°.
  - **Gimbal:** outer ring pitches about the arms' axis (it doubles as the deflector coil), a rear yoke handles yaw, and a rear bearing gives roll. The flight computer uses the body's free roll about its thrust axis to keep the pitch axis perpendicular to the view, so the yaw ring stays near 0 and the gimbal never locks.
  - Because the pilot sits at the center of mass, body rotation puts almost no g-load on them. Thrust g-load depends on thrust direction relative to the view, so a **g-governor** limits throttle per axis. Thrusting toward what you look at is eyeballs-in and gets full thrust; away or sideways is governed down.
  - The body swings through the pilot's field of view while maneuvering. Primary weapons have an **own-hull fire inhibit** (raycast along the line of fire).
- **Weapons:**
  - **Primary:** plasmoid repeaters mounted on the pod. Rapid-fire, low damage, no ammo (reactor-powered), heat-limited. This is a liberty.
  - **Secondary:** twin coilguns fixed to the body. Finite ammo (2 × 24 rounds of 2 kg slugs at 8 km/s); ammo mass counts; recoil is ~0.7 m/s per shot. Firing means the flight computer swings the body onto the target first, a deliberate commitment.
- **Radiators:** an advanced radiator that can generally keep up with full burn plus guns (liberty). On Metis this is a magnetically guided droplet radiator at ~1,800 K, ~30 MW. The "battle timer" stays: stow the radiators for combat (fragile, huge IR signature) and run on a 4 GJ heat sink, roughly 3 minutes at full load.
- **Water tanks straddle the center of mass**, so the CoM doesn't move as propellant drains.
- SJ-1 "Amalthea" stays as the alternative, harder-science concept.

**2026-12-24: Flight model and first arena**

- **Physics is the primary rule.** Real Newtonian 6-DOF flight, real gravity (Jupiter plus the four Galilean moons), and real Jovian electromagnetic and radiation environment. The ship must operate like a real spacecraft: finite propellant, waste heat, g-limits on the pilot, center-of-mass shifts.
- **Liberties we take:** thruster power (a fusion drive with ~39 GW of jet power), shield technology, weapons technology. Everything else stays honest.
- **Flight computer:** it is allowed to fly the real thrusters for the pilot, but it never bends physics. Modes are Direct, Rate (attitude hold), Velocity command, and Orbit assist.
  - **Default mode is Velocity command.** Switching modes must be instant (one key or button).
- **First arena:** low Io orbit (about 300 km), inside the Io plasma torus: the most radiation, the Io–Jupiter flux tube, and the most visible gravity.
- **Art direction:** hard sci-fi. Exposed radiators, tanks, magnetic nozzle, shadow shield. Function drives form.
- **Engine architecture (proposed, not final):** Jupiter-centered inertial frame in double precision; moons on fixed ephemerides; ships and projectiles as test particles; symplectic integrator; floating-origin rendering; server-authoritative multiplayer; no time warp.

### Hero fighter baseline: SJ-1 "Amalthea" (working name)

| Parameter | Value |
|---|---|
| Size | ~16 m long, ~9 m span with radiators deployed |
| Mass | 12 t dry, 20 t wet (8 t water propellant) |
| Drive | Variable exhaust velocity fusion drive at constant 39 GW jet power. 50 km/s gives 1.56 MN (~8 g wet), ~4 min of full burn. 300 km/s gives 0.26 MN (~1.4 g wet). |
| Propellant | Water. 6.5 t in two main tanks; 1.5 t in a jacket around the crew pod that doubles as radiation shielding. The mains drain first, so the shielding goes last. |
| RCS | 4 stations, 100 kN per nozzle: ~2 g vertical, ~1 g lateral translation |
| Thermal | Drive puts >99.9% of its power into the exhaust (liberty); ~17 MW residual waste. Two retractable radiators (~18 MW at 1,500 K); 3 GJ heat sink gives ~3 min of full burn with radiators stowed. |
| Crew | 1 pilot, upright couch reclined ~30°, cockpit in the nose. Main thrust is eyeballs-in, and because the cockpit is forward of the center of mass, pitch and yaw rotation also load the pilot eyeballs-in. |
| Weapons | Ventral coilgun (~11 m), dorsal laser turret |
| Shields | Superconducting magnetic deflector coil around the crew pod |

**2026-12-24: AI drones and factions**

- **Drones are piloted Metis fighters.** They fly the same physics, flight computer and weapons as players, and the AI only produces the same Controls a player would. The host simulates them and sends them to everyone in snapshots like players; their shots replicate like players' shots. Guests send no damage reports for drone hits: the host applies drone damage from its own simulation.
- **Drone AI:**
  - Offence: target the nearest enemy pilot, hold a preferred range, aim with lead plus a wandering aim error measured as a miss distance at the target, fire in bursts, and use the coilgun from level 2.
  - Defence: jink across the line of sight when hit; break off and open the range below 35% hull.
- **Waves (revised after the first co-op test, where three drones at level 3–4 killed us every ~5 s).**
  - Waves go 1, 2, 3 level-1 drones, then 1, 2, 3 level-2 drones, and so on.
  - The next wave starts 6 s after the current one is wiped out.
  - Each drone carries its own level, so mixed waves (for example 2 × L1 + 1 × L2) can be added later.
  - Crashes and scuttles don't count as kills.
- **Level scaling.** Aim error starts at up to 55 m and shrinks 20% per level, never below 4 m. Thrust is 3 g, plus 1 g per level, up to 7 g. Preferred range is 2.2 km, closing by 300 m per level to 0.9 km.
- **Drone zone (engagement zone).**
  - Each wave places a free-falling point 5 km from the pilots, at their altitude.
  - Drones spawn 12 km or more out (at least 10 km from every pilot) and fly in (Transit), then hold station there (Loiter), watching the nearest pilot.
  - They engage pilots who enter the zone (4 km radius), come within 3.5 km, or shoot them (chased for 10 s).
  - Pilots respawn at least 10 km from the zone and every hostile, near allies when that's possible, and drones ignore them for 3 s after spawning.
  - So the pilots choose when to start a fight.
  - The zone shows on the HUD (amber dashed circle) and on the radar.
  - We considered detecting zones dynamically (hostile factions near each other plus recent fire). That's for later, when factions fight each other.
- **Drones avoid Io:** if a drone's path would dip below 100 km within a minute, climbing overrides everything else, including chasing a target downward. (A level-6 drone crashed in testing with the gentler version.)
- **Zone placement saves propellant.** In a 47-minute co-op test, players ran their tanks dry every 5–9 minutes, mostly braking and turning around to reach zones placed behind them. Each new zone now keeps the previous zone's velocity frame. Of 24 directions around the pilots, it goes where their combined Δv is least: each pilot turns its drift into an approach and then stops. It is not tied to any single pilot. Respawns land about 1 km from allies, never within 500 m of any ship (before this, a lone ally's position was itself the best spawn point).
- **Drones answer snipers.** Coilgun slugs reach about 24 km, so a level-10 drone was destroyed in transit 17 s after it appeared. Shot drones now return fire out to 15 km, charge the sniper, fly in faster, and use the coilgun out to 5 km plus 3 km per level above 2 (max 15 km).
- **Situational awareness:**
  - Radar scope: you at the centre, your aim up, square-root range scale out to 20 km, and height shown as stems.
  - When you take a hit, the attacker is flagged: a red wedge around the centre of view points at it, plus "HIT BY" brackets (or an edge arrow when it's off screen) and a flashing radar blip.
- **Factions (first cut).** Each pilot has a faction (Io, Europa, Ganymede or Callisto; F2 cycles it); drones are their own faction.
  - Allies show as green diamonds; hostiles as red boxes.
  - Targeting (T, auto-focus) only picks hostiles.
  - Friendly fire does no damage: shots are absorbed by the ally's shield, and the voice warns "Check fire. Friendly."
  - Everyone starts as Io, so LAN co-op against the drones works with no setup.
  - Faction stations and spawn points are still the parked idea below.
- **Remote projectiles are drawn on the same delay as remote ships.** Ships are interpolated 120 ms in the past, so their bolts are drawn 120 ms in the past too and leave the ship you see. Hit testing still uses true positions.

## Parked ideas

- **Carriages for other contents, such as deployable turrets** (Kyle, 2026-12-31). The same carriage part, in other sizes, could keep a turret inside the hull and raise it to the hull face before it powers on. Each use is its own milestone; the boom comes first.

- **Gamepad and joystick: dialogs without a mouse or keyboard** (Kyle, 2026-12-31). The resupply dialog takes the mouse while the flight keys keep flying the ship. With a gamepad or joystick the same controls fly the ship and would have to work the dialog, so they can't do both at once. Settle it when gamepad support comes: maybe a modifier or a held button that hands the stick to the dialog.

**Cockpit displays to come** (owner, 2026-12-29)

- **The ship diagram as a damage and systems display.** The centre screen's wireframe should show every essential part (drives, tanks, radiators, gimbal, weapons, pod) and light each by its state, so it earns its place in a fight. With the damage milestone.
- **An armament display,** generic over weapon types (coilguns, repeaters, torpedoes, other ammunition): each mount, its rounds and its state. Needs a screen of its own.
- **Crew effects of radiation and oxygen:** what a dose or a low tank does to the pilot (blurring, blackout, death), and leaks with hull damage.

**Interplanetary travel with planetary packs** (user, 2026-12-28; its own milestone and design note. Touches factions and the chart plotter.)

- **A solar-system layer.** The root application computes the planets' positions for any date and time, and shows markers for all of them.
  - The JPL approximate elements already used for Jupiter (`core/Ephemeris`, Standish table 1, valid 1800–2050) cover all eight planets.
- **Planetary packs.** Each planetary system is a loadable pack: bodies (GM, radius, orbits or ephemeris), textures, terrain seeds, and stations with their factions. The Jovian system becomes the first pack.
  - Packs would share the mechanism of texture packs (manifest, checksums, user data directory).
- **Seamless hand-off.** Leaving a system's sphere of influence switches to Sun-centred flight (patched conics). The arriving pack is loaded during the cruise, so entering its sphere of influence has no visible break in sky, lighting or motion.
- **Prerequisite:** bodies as data. Today the Jovian bodies are fixed in code (`kBodyInfo`, `kIo`, ..., an Io-centred world frame). That's the same move as "Factions are data". Factions, refuelling and the chart plotter shouldn't add new assumptions of a single, fixed system.
- **What the application must handle (user, 2026-12-28):**
  - **Larger ships** with more thrust and propellant, defined in ship files rather than code, to shorten transfers. The ship format and flight code must take their specs (mass, thrust, propellant, drive class) without assuming Metis-sized numbers.
  - **Choosing a system first.** Initially the player picks which planetary system to play in. Travelling between systems is allowed for anyone who wants to take the time.
  - **Flexible mechanisms:** texture loading, orbital mechanics, bodies and ephemeris must work for any system, not just Jupiter's.
- **Coordinates, two levels:**
  - **System-wide, Sun-centred** coordinates out to the heliosphere.
  - **Local, planet-centred** coordinates in each planetary system, like today's frame for Jupiter.
  - Plain double in SI metres is enough for both. At 120 AU (1.8 × 10¹³ m) a double resolves ~4 mm, so no double-double is needed. Physics and rendering stay local, and the Sun-centred frame places systems relative to each other and carries cruise flight.
- **Open questions:**
  - Time scale. A Hohmann transfer from Earth to Jupiter takes ~2.7 years, so solo play needs warp of 10⁵–10⁷×. Shared multiplayer has the same clock problem as moon-to-moon travel, only larger.
  - Δv. A fast transfer needs more than the Metis's 22.6 km/s. That's answered by larger ships defined in data (above), not by code.
  - Precision. Coordinates of planet-to-planet size call for a floating origin, re-based to the current system's centre in double precision.

**Autopilot coast roll: put the body on a consistent side of the view** (user, 2026-12-28)

- Turns onto a burn bank onto the pitch axis (cheapest for the Metis). This roll is a separate one, between burns, for the view alone.
- Orbiting with the body's rotation (prograde): roll so the body sits on the left of the view. Against it (retrograde): on the right.
- Practical limits: a roll spends a little RCS propellant and briefly stops time warp's long steps. Do it once, slowly, just after a burn ends, not before each one.

**Things that can kill you on a long trip: radiation and life support** (user, 2026-12-27; its own milestone and design note)

- Jupiter's radiation belts are lethal near Io. Dose depends on where and how long you fly, so it should weigh into route planning alongside time and propellant.
- Consumables (air, water, power, thermal control) set how long a trip may take. Arriving with propellant is no use if the pilot has suffocated, frozen or cooked.
- Scope guard: needs its own design (dose model, shielding, consumables, what the HUD shows) before any code.

**Chart Plotter** (user, 2026-12-25; its own milestone, after navigation gates)

- **What it is:** an overhead, interactive chart of the solar system, defaulting to a frame of the Jovian system. Pan, zoom, and select bodies or points for navigation information.
- **Programming the nav computer:** targets, coordinates and orbits, including Lagrange points.
- **Multiplayer:** stage squadrons at chosen coordinates or orbits for planning before a battle.
- **Where it runs:** a swing-in cockpit monitor, a hangar-style full-screen app, or an external application. Bodies, nav coordinates and plans all travel on the ship bus, so any of the three can be the plotter; the player can switch OS windows.

**Navigation gates: a burn plan the pilot and the autopilot both follow** (user, 2026-12-25; the next navigation milestone)

- **The plan:** the navigation computer turns a trip into a list of planned burns ("gates"), not reactive guidance.
  - Each gate has an ignition time and position, a thrust direction, a delta-v, and a burn duration (from mass and thrust).
  - The plan is re-checked in the full gravity model; gates move if Jupiter's tide shifts things.
- **The HUD and cockpit:**
  - the next gate as a ring on the predicted path, with its thrust-direction marker;
  - "IGNITION in m:ss", then "CUT-OFF in m:ss";
  - the later gates smaller, with "gate n of N";
  - the cockpit NAVIGATION screen lists them all.
- **The autopilot** orients early, lights at ignition and cuts at cut-off. Flying by hand follows the same plan.
- **Coverage:** transfers fit too (departure, mid-course and arrival gates).
- **Why:** reactive guidance couldn't say when burns would come (the countdown missed trims) and made needless small corrections.

**Configurable displays: cockpit screens and HUD slots** (user, 2026-12-25)

- **A fixed set of displays,** hard-coded for now (perhaps part of ship definitions later): Radar, Thrust vectors, Ship systems, Navigation, and so on.
- **Cockpit screens:** any display can show on any physical screen. A bind command cycles a screen's content.
- **HUD:** any display can also be a HUD element in one of 9 positions (a 3×3 grid), so the pilot chooses what is visible and where, both on physical screens and on the HUD.
- **Everything through commands** (e.g. `screen.set <n> <display>`, `hud.slot <pos> <display>`), so menus, binds and ship-bus apps can drive it.
- **Bus apps:** an auxiliary app could switch layouts by context, e.g. inter-body navigation vs combat. Needs a bus topic and command for the layout.

### Command console, scripting and the ship bus (proposed 2026-12-25; phases 1-2 built, see "Console and commands" and "The ship bus" above)

The idea: every action in the game is a named **command**, as in Quake and Doom's console.

- **One command layer.** Keys are bound to commands, menus issue commands, and a text console (and config files) run them.
- **A local socket offers the same commands.** Agents can drive a running game (testing, recording navigation videos), and players can write companion apps.
- **A "ship bus", like a car's CAN bus.** Apps on the local socket subscribe to streams about the player and their ship:
  - ship state, systems, radar contacts, events (hits, kills, waves);
  - so a contributor could build a dedicated radar screen, a ship-status display, or a cockpit panel on a second monitor.

**Requirements (decided 2026-12-25):**

- Commands take arguments.
- **All** game and player configuration can be set from the console.
- The UI is built on commands: menu items issue commands rather than calling code directly.
- Commands can be asked for their options and limits (choices for drop-downs, bounds and steps for sliders), so the UI is built from those answers. The current `Menu` items already have this shape: get, set, options, min/max/step.

**Two UI styles follow from not being able to pause a shared game:**

1. **In-flight UI** is HUD-style and doesn't pause: quick settings while you're still at risk of attack or crashing. The current Esc menu should become this kind of panel in multiplayer.
2. **Out-of-flight screens** (hangar, ship customisation) are reached only when you're not flying: before spawning, after death or eject, or later when docked. They're simple, keyboard- and mouse-navigable pages; no walking around stations.

**Open questions:**
- **Fairness.** Should commands that fly the ship (thrust, aim, fire) be accepted from external apps in multiplayer? Read-only subscriptions are harmless; input injection is automation. Perhaps the host decides.
- **Transport and format.** Probably `QLocalServer` (Qt Network, no new dependency), carrying line-delimited JSON with versioned topic schemas.
- **Video capture.** Frames to disk, or piped to ffmpeg when it's installed.

**Possible phases:**
1. A command registry, binds and a console, with the existing keys and menus moved onto commands. **Done.**
2. The local socket: commands plus event subscriptions. **Done.**
3. Ship-bus topics and their schemas. **Done** (`docs/ship-bus.md`).
4. A sample external app (e.g. radar), and video capture. **Open.**

### Travel between Io, the other moons and Jupiter, with navigation aids (requested 2026-12-25)

Pilots should be able to fly between the moons and to Jupiter.

**The physics already works.** Gravity is Io plus Jupiter's exact pull in Io's frame. From low Io orbit:
- reaching Jupiter's cloud tops takes ~6.7 km/s (Metis carries ~22.6 km/s);
- the cheapest fall is a ~9.5 h half-transfer, arriving at ~55 km/s;
- burning harder brings it to ~6–7 h.

**Missing:**
- collision with Jupiter (today you would fall through its centre, where the gravity blows up), atmosphere entry and heating, and radiation;
- the other moons as bodies;
- HUD and navigation readouts that follow the dominant body (altitude, orbit, closest approach);
- navigation aids: transfer planning (burn direction, Δv, time of flight), target markers for bodies, and a trajectory preview.

**Open question:** time. There's no time warp, so transfers take hours. This is the same question as moon-to-moon travel under the factions idea, and it needs a design decision (e.g. single-player time compression, or shorter scenario distances).

### Texture packs: small built-in, high resolution on demand (requested 2026-12-25)

- **Built in:** 2k–4k versions of each texture keep the AppImage small.
- **Download:** high-resolution packs (8k+, later the other moons, decals, skins) come from an in-game download in Video settings: "High-resolution textures: download (120 MB)".
- **Storage:** packs live in the user's data directory (`~/.local/share/JovianSkies/packs/`). Each has a manifest: name, version, files with SHA-256 checksums, and the build range it suits.
- **Lookup:** each texture is looked up in installed packs first, then the built-in copy. That's the same idea as `--assets`, so community content can use the same mechanism later.
- **Source:** GitHub Releases assets make a simple, free host, using Qt Network's HTTPS (no new dependency).
- **Fallback:** a pack that fails its checksum is ignored, and the built-in textures stay.
- Not now: 16 MB is fine until more textures arrive.

### Next up, after ship assembly (requested 2026-12-25)

1. **Procedural textures and terrain for the moons and Jupiter.** Each body has a seed, either hard-coded or sent by the host on join. Terrain detail is regenerated in the background for the visible region, with LOD and caching tuned by play-testing (a trade-off between detail and cost). Main motive: altitude is very hard to judge over a smooth sphere, so crashing into Io is far too easy.
2. **Game UI for settings and player setup.** Game settings: audio, video, controls. Player settings: ship selection, name, faction, display colours, HUD layout. All in-game menus, replacing command-line flags and hotkeys.

### Refuelling: stations and salvage (planned)

Propellant cannot be scooped in the Jovian system: Io has no water (sulphur and SO2 frost, a nanobar SO2 atmosphere); Europa, Ganymede and Callisto have ice only on their surfaces under near-vacuum atmospheres; Jupiter's atmosphere is far beyond our delta-v and deep in the radiation belts. So propellant comes from logistics and combat:

- **Stations and tankers (primary).** Each faction keeps an orbiting station (see moon factions below) and may field tankers in nearby orbits. Refuelling (and rearming the coilguns) requires a real rendezvous: match position and velocity within docking tolerances (e.g. < 50 m and < 1 m/s), then hold while propellant transfers at a finite rate. Players respawn at their station. Tankers and stations are high-value targets in their own right.
- **Salvage (secondary).** A destroyed ship leaves drifting propellant canisters (part of its remaining water, plus coilgun rounds) on its debris trajectory. Matching velocity with a canister and touching it transfers the contents. Rewards kills and keeps fights going without breaking the physics; canisters age out after a few minutes.
- **Also considered:** melting surface ice on the icy moons (a slow, exposed risk/reward option; Io would offer only SO2 frost as low-grade reaction mass). Plume skimming was rejected: even real plumes are far too thin without a near-magical scoop.
- **Eject** (hold Backspace) is the current escape hatch when a tank runs dry: scuttle and respawn.

### Four moon factions (to explore later; superseded in part by "Factions are data, with diplomacy", 2026-12-28)

- Four factions, one tied to each Galilean moon: Io, Europa, Ganymede, Callisto.
- Each faction has an orbiting platform or station around its moon. Players spawn at or near their faction's station and must then navigate into the battle (instead of spawning directly at the battle's edge).
- Each faction gets technology advantages that favor the environment of its home moon.

Open questions:

- Transit time. Moon-to-moon transfers take hours to days, and multiplayer has no time warp. Do battles happen near the home moons, or do we need another way to reach them?
- Balance. Io's environment is far harsher than Callisto's, so environment-tuned tech may be uneven by default.
