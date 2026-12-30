# The tool

```sh
sj_partforge preview <file.forge>     # a window with sliders; writes only when told to
sj_partforge check   <file.forge>     # triangles, accuracy, joints and warnings; writes nothing
sj_partforge sheet   <file.forge>     # the four-panel picture, without a window
sj_partforge build   <file.forge>     # writes <out>/parts/<id>/
```

A file can hold several parts. Each command does all of them, unless `--part` picks one. Run it from the repository's root, so that it finds `assets/`.

## Options

| Option | Default | What it does |
|---|---|---|
| `--part <id>` | all | Only this part of the file |
| `--set name=value` | | Overrides a part's param, in metres and degrees (`--set r=0.012`). Repeatable |
| `--pose joint=value` | | Poses a joint: one number, or `x,y,z` for a ball. Repeatable |
| `--density <x>` | the part's | Triangle density, 0.05 to 20 |
| `--triangles <n>` | the part's | The triangle budget. `0` removes it |
| `--facet <x>` | the part's | 0 smooth to 1 faceted |
| `--out <dir>` | `assets` | Where parts are written |
| `--force` | | Replace files that differ |
| `--lib <dir>` | | Another folder to look for imports in. Repeatable |
| `--palette <file>` | `<out>/palette.json`, else `assets/palette.json` | The game's materials |
| `--png <file>` | the part's name | The sheet's file. With several parts, each part's name is added |
| `--views a,b,c,d` | `front,left,back,three-quarter` | Four of `front back left right top bottom three-quarter` |
| `--angle yaw,pitch` | `35,22` | The three-quarter view. Yaw 0 is the pilot's side, 180 the far side |
| `--zoom <x>` | 1 | Magnifies the three-quarter view |
| `--panel <px>` | 640 | Pixels per panel, 64 to 4096 |
| `--wire` | | Show the triangles |

`front` is the side facing the pilot (the part's −Z side), so a gun's muzzle shows in `back`.

`sheet` also takes any `.obj`, to compare with; add `--z-up` for one modelled with Z up.

The exit code is 0 when all is well, and 1 for an error or a mesh that isn't closed.

## The preview window

| Do | To |
|---|---|
| Drag | turn the three-quarter view |
| Wheel | zoom it |
| **W** | show the triangles |
| **Tab** | go to the file's next part (this resets the sliders) |
| **C** | copy the slider settings as lines for the definition |
| **P** | save the sheet as a PNG |
| **Enter** | export the part to `--out` |
| **Esc** | close |

- **It watches the files.** Save the definition, or anything it imports, and it rebuilds. If there is a mistake, the message shows in red and the last good model stays.
- **Sliders** are Density, Budget, Facets, then whatever the part offers. The part rebuilds when you let go.
- **Sliders don't change the file.** Exports use them, though. To keep a setting, press **C** and put the lines in the part, in place of the ones there.
- `--set`, `--pose` and the other options work here too. Start with `--force` if you mean to export over a part that has changed.

## Reading `check`

```
examples/floodlight: 1044 triangles, 130 ms
  base             180 triangles (from 10512), off the surface by 0.60 mm at most (asked 0.60), grid 3.00 mm
  cross             44 triangles, regular
  joint head (hinge) at -20
```

- **from**: triangles before simplifying.
- **off the surface**: the worst error found, against the `tolerance` asked for. A little over is normal.
- **grid**: the `detail` used.
- **regular**: drawn directly, so exact.
- **NOT CLOSED** or **warning:** needs a look: see [Troubleshooting](troubleshooting.md).

## What `build` writes

| File | What |
|---|---|
| `part.json` | name, category, attach type, specs, geometry and sockets |
| `mesh.obj` | what is always visible |
| `mesh.exterior.obj`, `mesh.interior.obj` | what was marked `visible=exterior` or `interior` |
| `materials.mtl` | every material used |

The same definition always gives the same files. `build` stops if a file exists and differs, in case someone edited it by hand; `--force` replaces it. It never deletes: if a part stops having an interior mesh, remove the old file yourself.
