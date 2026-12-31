# Building and checking

Read with `docs/partforge/README.md` (the language and tool) and `docs/partforge/recipes.md`. Run from the repository's root, after
`cmake --build build`.

## Commands

| To | Run |
|---|---|
| count triangles | `./build/sj_partforge check <file.forge>` |
| draw a four-view sheet | `./build/sj_partforge sheet <file.forge> --part <id> --png out.png --angle 215,20` |
| write the game files | `./build/sj_partforge build <file.forge> --out assets --force` (only over your own parts) |
| try a swap on existing ships, if it is meant for them | `python3 .claude/skills/part-design/scripts/fit_check.py --out <dir> --swap <old>=<new> [--swap ...]` |
| photograph a ship in the hangar | `.claude/skills/part-design/scripts/hangar_shot.sh out.png <ship> "<yaw> <pitch> <dist> <node>" [<dir>]` |
| test | `ctest --test-dir build` (not the flight tier, unless the user asks) |

`fit_check.py` makes copies of the ships in `<dir>`, as `<ship>-orig` and `<ship>-new`, and leaves `assets/ships` alone. Use the same
`<dir>` with `hangar_shot.sh` to see them. To change more than part ids (joints, positions, new nodes), edit the `-new` files there
and run it again with `--keep`.

Run slow checks side by side, but give a command nothing to read from the terminal (`</dev/null`).

## A bench ship

Copy a small ship file into `<dir>/ships/<id>.ship.json` with only your blocks, and use `--local-assets <dir>`:

```json
{"format": "sj-ship/1", "id": "bench", "name": "Bench", "class": "", "description": "", "flight": {"control": "station"}, "specs": {},
 "nodes": [{"id": "root"},
           {"id": "nozzle", "parent": "root", "part": "thruster/big-nozzle"},
           {"id": "core_1", "parent": "nozzle", "part": "power/core", "socket": "core_1"}],
 "channels": [], "skins": []}
```

`./build/jovian-skies --assets assets --local-assets <dir> --check-assets` checks it; `hangar_shot.sh` photographs it.

## Traps

- **The clip check compares only parts that move against each other,** and skips a part and the one it is mounted on. To test a hinge,
  put an empty node between its halves. For fixed parts, look.
- **On a ship with many channels it tries only the ends of each range.** Make a copy with the other joints fixed to test a mechanism.
- **Flying a copy:** `ship.hull <id>` can silently keep the standard ship. Copy the ship file under its built-in id into the local
  folder instead, and check in the picture that the new part is there.
- **Liveries repaint only the game's own colours.** Use `Hull`, `HullLight` or `Armor` for large painted surfaces.
- **A light that should mean something** (throttle, charge, locked) needs a material of its own name, used nowhere else.
- **Low-poly:** eight-, twelve- or sixteen-sided shapes, one flat band for each change of radius, blocks for detail. Sculpted bodies
  cost several times more. Surfaces are one-sided: draw the inside of anything that can be looked into.
- **Beams that look like soap** need `flat=1` on the loft. One bent loft beats a box for each straight stretch, at about the same count.
- **Hide corners under the pieces that cross them:** a wall with as many sides as it has ribs shows only flat panels, and costs half.
- **Two ports that join face each other, so one is a mirror image.** Anything off centre (sockets, keys) must be swapped left to right on one
  of them. Check the finished meshes joint by joint with numbers: a colour on the wrong side is easy to miss in a picture.
- **A ring's or turn's radius is to its corners.** With four sides, multiply a half-width by 1.41421, or the square comes out too small.
- **Names:** a param can't share a name with a word you use as text (`tip`, `light`, `mark`), and `if()` picks numbers, not materials.
- **Test launches** use temporary settings folders, or they change the user's own settings. `hangar_shot.sh` does this.

## Before calling it done

1. Triangles against the budget, for the whole assembly as mounted.
2. Joints swept to their limits, and just past them, so that the limit is known.
3. In at least two assemblies: every port meets its partner, and there is a picture of each.
4. From where a cockpit would be, if the pilot would see it.
5. In flight, if it is lit, moves, or something comes out of it.
6. `ctest`, then docs and the journal.
