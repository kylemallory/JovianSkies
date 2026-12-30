# Displays: writing a display task

How the game's instruments are drawn, and how to add a new one. The decision behind the design is in
`docs/design-notes.md` ("Displays are tasks drawn on surfaces").

## The model

- A **display task** draws one instrument (systems, navigation, radar, status console…) from the game state into the
  area it is given. It doesn't know or care where that area is.
- A **surface** is a place a task is drawn. It shows one task at a time:
  - **HUD surfaces** are rectangles over the 3D view. Each view (cockpit, chase) has its own stack of them, drawn in push
    order. The defaults, bottom to top: full-screen `hud.world` and `hud.gates` (part of the view, so under the panels),
    a 3×3 grid (`hud.tl` … `hud.br`), then full-screen `hud.alerts` and `hud.overlay`.
  - **Cockpit screens** are physical displays declared in the ship file (`"screens"`, see `docs/ship-parts.md`). They
    are textures on the cockpit mesh and move with the ship.
- Every surface has an **opacity** and a **brightness**. They apply to the task's finished image, so tasks don't handle
  them.
- Every surface has a **power** state:
  - `on` (the default): its task runs and draws;
  - `off`: the surface shows a fixed "OFFLINE" card, and its task doesn't run;
  - `hidden`: nothing at all. A HUD surface draws nothing; a cockpit screen goes dark, like unpowered glass.
  Off and hidden surfaces cost nothing per frame, and changing power never changes the layout.

| File | What |
|---|---|
| `src/app/Hud.h` | `HudContext` (the state snapshot tasks draw from) and `DisplayTask` |
| `src/app/Hud.cpp` | the tasks, and the registry `displayTasks()` at the bottom |
| `src/app/Surfaces.h/.cpp` | surfaces, default layouts, the `surface.*` / `display.*` commands, `drawTaskIn` |
| `src/app/GameWindow.cpp` | builds the `HudContext` each frame (`hudContext()`), refreshes cockpit screens at 10 Hz |

## Two kinds of task

**Sized tasks** (almost everything) have a **design size**, e.g. 512 × 320. You draw in those units, origin at the top
left. `drawTaskIn` scales the drawing to fit whatever surface it is on, keeping the aspect ratio, and aligns it inside
the surface. The same code then draws on a 512 × 320 cockpit screen, a small HUD tile, or a 4K HUD.

- Pick the design size for the surface you expect it to live on most. Screens' pixel sizes are in the ship file
  (`cockpit.left` is 512 × 320; `cockpit.top` is 1024 × 192).
- Set `panel = true` if it should get a dark rounded backdrop when drawn on the HUD. Cockpit screens have their own
  background, so the backdrop is HUD-only.
- Write text sizes and layout in design units. Never read the window or device size.

**Full-screen layers** have an empty design size. They are drawn in viewport coordinates (`c.size`, logical pixels),
clipped to their surface, because they project things in the world onto the view: markers, the gate, threat arrows.

- They only make sense on HUD surfaces. `display.assign` refuses to put one on a cockpit screen.
- Prefer a sized task. Use a layer only when the drawing must line up with the 3D view.

## Adding a task

1. **Write the draw function** in `src/app/Hud.cpp`, inside the anonymous namespace above `displayTasks()`:

   ```cpp
   void taskFuel(QPainter& p, const QSizeF& area, const HudContext& c) {
       const Ship& s = c.world->ship;
       screenTitle(p, area, "PROPELLANT");
       bar(p, QRectF(14, 60, area.width() - 28, 16), s.prop / metis::kPropMax, kAmber);
       label(p, QPointF(14, 100), QString("%1 kg").arg(s.prop, 0, 'f', 0), kText, 17);
   }
   ```

   Use the existing helpers (`label`, `rows`, `bar`, `panel`, `screenTitle`, `mono`, `fmtDist`, `fmtTime`) and colours
   (`kText`, `kDim`, `kCyan`, `kAmber`, `kWarn`…) so instruments look like one family.

2. **Register it** in `displayTasks()`: `{"fuel", "Propellant left.", {512, 200}, true, taskFuel},`.
   The id is what players type (`display.assign fuel hud.ml`). Use lowercase with dots for grouping.

3. **If it needs data the context doesn't have,** add a field to `HudContext` (`Hud.h`) and fill it in
   `GameWindow::hudContext()`. Do any work there, not in the draw function (see the rules below).

4. **Give it a home, if it should be on by default:**
   - on a cockpit screen: set the screen's `"task"` in the ship file (`tools/partgen` writes the built-in ships);
   - on the HUD: add a `set(...)` line in `defaultLayout()` in `Surfaces.cpp`, for the cockpit view, the chase view or
     both. Remember the cockpit HUD is kept lean, because the screens carry the detail.

5. **Check it** (below), then add it to the table of tasks at the end of this file.

## Rules for draw functions

- **Draw only from the `HudContext`.** Don't touch `GameWindow`, the renderer, the console or any other app state, and
  never change anything. This keeps tasks independent, so they could move to their own threads later.
- **Keep them cheap.** The HUD redraws every frame and screens refresh at 10 Hz. No predictions or orbit solves in a
  task: compute those once in `hudContext()` (or cache them, as `currentGates()` does).
- **Stay inside `area`.** You are clipped to it anyway.
- **No opacity, brightness or background fills for the whole area.** The surface handles opacity and brightness on the
  finished image, and screens draw their own background. (A task's own panels and boxes inside the area are fine.)
- **Everything must work in cockpit view** (user rule). If an instrument matters while flying, it must be readable on
  a cockpit screen or the cockpit HUD.
- **Text:** plain and short. Use the formatters for distances (whole metres under 1 km, km under 1 Mm, then Mm) and
  times. A screen-sized line holds about 50 characters at 17 px in a 512-wide design; the status console holds about 80.

## Checking a task

Use screenshots, which never touch the player's settings:

```sh
# On a HUD tile, then on a cockpit screen
./build/jovian-skies --offline --no-drones --cockpit --window 1920x1080 --frames 90 \
    --cmd "display.assign fuel hud.ml" --screenshot out.png
./build/jovian-skies --offline --no-drones --cockpit --window 1920x1080 --frames 90 \
    --cmd "display.assign fuel cockpit.left" --screenshot out.png

# Every surface's name and outline, and how a surface looks faded or brightened
--cmd "surface.identify"
--cmd "surface.set hud.ml opacity=0.5 brightness=1.5"
```

Check it at least on one HUD tile and one cockpit screen, in both views (add `--chase` for the chase view), and at
4K (`--window 3840x2160`) if it has fine print. For a running game, the same commands go through the console or the
ship bus (`tools/jsbus.py "display.assign fuel hud.ml"`).

## Commands

| Command | What |
|---|---|
| `display.tasks` | list the tasks |
| `display.assign <task\|none> <surface>... [layout=cockpit\|chase]` | show a task on surfaces |
| `surface.list` | every surface: both HUD layouts and the screens |
| `surface.push <id> <x,y> <w,h> [task= align= scale= opacity= brightness= margin= layout=]` | add or move a HUD surface. `x,y` is the centre in view fractions (0,0 the middle, y up); `w,h` the size (1,1 the whole view) |
| `surface.pop <id>` | remove a HUD surface (screens can't be removed) |
| `surface.set <id> [opacity=0-1] [brightness=0-4]` | how a surface's finished image is laid down |
| `surface.power <id>... on\|off\|hidden\|toggle` | power surfaces without changing the layout (`toggle`: on ↔ off) |
| `surface.identify` | toggle a test pattern and name on every surface (with its power state) |
| `surface.reset` | back to the ship's and the built-in defaults |

**Paging.** `display.cycle <screen> <task> <task>...` shows the next task in the list on a screen. Defaults: the number
pad's columns pick the left, centre and right screens' displays (`KP_7` … `KP_3`, NumLock on), and F3/F4 page the side
screens. On a screen, a task drawn edge to edge (`bleed`) fills the glass whatever its shape.

**Modes** are aliases of these commands. For example, put these in `autoexec.cfg` to switch between a navigation and a
combat set of displays, without tearing anything down:

```
alias mode.nav "surface.power cockpit.right hud.tr on; surface.power hud.tl hidden"
alias mode.combat "surface.power cockpit.right off; surface.power hud.tr hud.tl on"
```

Without `layout=`, commands act on the view you're in. The player's changes are saved to `config.cfg` and replayed over
the defaults at start-up.

## Tasks today

| id | design | where by default | what |
|---|---|---|---|
| `world` | full screen | `hud.world` | body, ship, aim and drive markers; cockpit flight readouts around the aim |
| `gates` | full screen | `hud.gates` | the navigation gate and its banner |
| `alerts` | full screen | `hud.alerts` | hits, drone zone, status line, warnings, notices, ejecting |
| `overlays` | full screen | `hud.overlay` | scoreboard, network panel, help |
| `radar` | 230 × 250 | `hud.br` (chase) | radar scope, 2–20 km |
| `resupply` | 512 × 320 | on `ui.resupply_screen` (`cockpit.right`), and the chase HUD's `hud.mr`, while the boom is out | both couplings in wire frame (square, petals, face arrow) on log rings; range, closing, magnets; TOO CLOSE (critical) and MISALIGNED banners |
| `score` | 300 × 26 | `hud.tl` (cockpit) | kills and deaths |
| `footer` | 760 × 40 | (none by default) | view, FOV, sound, fps |
| `warp` | 320 × 72 | `hud.bl` | time warp while above 1×, and what it's doing (easing up, or down for a burn) |
| `radar.dock` | full screen | `hud.radar` (cockpit) | the radar on the HUD, translucent, low between the side screens; fades under the target's label |
| `systems` | 512 × 320, panel | `cockpit.left`; `hud.tr` (chase) | heat, hull, dose and O2 dials; g-load with ± limits; propellant and Δv; drive, radiator, gimbal and RCS chips |
| `targeting` | 512 × 320, panel | `cockpit.right` | the locked contact drawn as seen, range, closing, hull; the other contacts (NO TARGET and the contacts when nothing is locked) |
| `navigation` | 512 × 320, panel | `hud.tl` (chase); a page on the side screens | your orbit drawn about its body, its numbers, and the trip |
| `armament` | 512 × 320, panel | a page (number pad 2, 3) | one row per weapon mount: repeater heat against the 90% cut; each coilgun's rounds, charge and state |
| `radar.screen` | 400 × 318, panel | a page (number pad 5) | the radar as a wide scope on a screen; the HUD radar stands down while it shows |
| `ship` | 400 × 318, panel | `cockpit.center` | your ship and its pod against your aim, in the screens' style |
| `ship.aim` | 512 × 320, panel | `hud.bc` (chase) | your ship vs. your aim, from above |
| `status` | 1024 × 192, panel | `cockpit.top` | what the ship is doing, the master caution lamp, six caution tiles and recent events |
| `systems.list`, `navigation.list`, `status.list` | as above | (none) | the older text versions |
| `systems.brief`, `navigation.brief`, `status.brief` | as above | (none) | the older big-type screens (to be removed once no ship uses them) |
| `burn.preview` | 512 × 320 (own backdrop) | `hud.ml` (0.8 in the cockpit) | the next burn: path now and after, orbits, closest pass of the target |

`burn.preview` draws nothing (not even a backdrop) until a burn is planned. It shows how expensive state can stay out of
tasks that aren't shown: the preview is two path predictions, so the context carries a getter (`HudContext::burnPreview`)
rather than the result. `GameWindow` computes it on the first call and caches it for half a second, so a hidden or
powered-off surface costs nothing.
