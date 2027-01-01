# The language

Every statement has the same shape:

```
name  values...  key=value...  { children }
```

A statement ends at the end of its line, or at `;`. The `{` goes on the same line as its statement. `#` starts a comment. A line can break inside parentheses, and nowhere else.

For what the drawing statements do, see [Shapes and surfaces](shapes.md).

## Values

| Kind | Written | Notes |
|---|---|---|
| Length | `12mm` `3cm` `0.4m` `0.4` | metres when there is no unit |
| Angle | `30` `30deg` | degrees, everywhere |
| Vector | `(x, y, z)` | `v.x` takes one entry; `(a + b).x` works too |
| Text | `Hull` or `"Side stick"` | quote it if it has spaces, starts with a digit, or matches a variable |
| Anchor | `@name` | a position, in the frame where it is used |

**Arithmetic goes in parentheses:** `size=(r * 2)`, `at=(0, h / 2 + 3mm, 0)`. Outside them only a leading minus is allowed: `-12mm`.

- Operators: `+ - * / %` and `< > <= >= == !=`. Comparisons give 1 or 0; `==` and `!=` also compare text. There is no *and* or *or*: multiply, or nest two `if`s.
- Vectors add, subtract, and multiply or divide by a number.
- Functions: `sin cos tan atan2 sqrt abs floor min max`, `lerp(a, b, t)` and `if(condition, yes, no)`. No space before the `(`. `pi` is defined.

**Names.** A word that isn't a variable is just text, which is why `Hull` needs no quotes. The other side of that: a word that *is* a variable means its value. With `param light=1`, write `name="light"`.

A `-` joins words outside parentheses (`side-stick`) and is minus inside them. So don't put hyphens in the names of params.

## At the top of a file

| Statement | What it does |
|---|---|
| `import "path"` | Reads another file's materials and components. The path is relative to this file, then to each `--lib` |
| `material Name color="#25282c" metal=0.2 rough=0.6 emissive="#ffffff" glow=1` | A material of your own. `glow` scales `emissive` |
| `let a=1` | A constant for this file. It isn't passed on to files that import it |
| `component name { }` | Something to `use` |
| `part "folder/name" { }` | An output. The id is its folder under `assets/parts/` |

- Only the parts of the file you name are built. Parts in imported files can still be used as components.
- Names must be unique across a file and all it imports. A material can't share a name with one in the game's palette.
- Palette materials need no definition: `Hull HullLight Armor Dark Gold Foil Copper Tungsten Pipe Glass TintedGlass Ring Radiator Accent Cyan Lens Wall Frame Screen`.

## About the part

Inside a `part`, in any order:

| Statement | Goes to |
|---|---|
| `name "Side-stick"` | the hangar and workshop |
| `category cockpit` | one of the game's groups: `weapon`, `cockpit`, `structure`, `drive`, ... |
| `attach "cockpit.control"` | the socket type it fits |
| `description "..."` | |
| `spec mass_kg=90 rate_hz=8` | the figures the flight model reads (`ship-parts.md` lists them). Use `mass_kg=0` for parts that are only looks. A figure can also be a vector, `true` or `false` (`nozzle=true`), or text in quotes: `port="fuel"` |
| `triangles 1700`, `density 1`, `facet 0`, `solid 1` | see [Tuning](tuning.md) |
| `slider "r" min=6mm max=20mm step=1mm` | a param to offer in the preview window. The name goes in quotes |

These lines may also be in a component the part uses, so parts of a family can share them (sliders, `density` and `facet` can't). A figure given twice takes the later value. When a whole part is used inside another part, only its shape counts.

## Params, choices and copies

```forge
component post {
  param r=10mm height=(r * 6) capped=1
  let top=(height + r)
  turn Frame sides=10 open=1 { point (r) 0; point (r) (height) }
  if (capped) { turn Gold sides=10 open=1 { point (r) (height); point 0 (top) } }
}
part "examples/fence" {
  name "Fence"; category structure
  repeat 5 as=i { use post at=((i - 2) * 80mm, 0, 0) dir=(0, 1, 0) height=(80mm + i * 10mm) capped=(i % 2) }
}
```

- **`param name=default`** is an input. A default can use params before it and the file's `let`s, but not a `let` in the same component.
- **`let name=value`** is a variable for the `{ }` it is in, and everything inside that. A `let` inside an `if` ends with the `if`: to choose a value, write `let a=if(cond, 1, 2)`.
- **`if (cond) { }`** has no *else*: write a second `if`.
- **`repeat n as=i { }`** runs `n` times with `i` from 0. The limit is 1000.

These can go almost anywhere, including inside bodies, outlines and sweeps.

## Placing things

| Setting | What it does |
|---|---|
| `at=(x, y, z)` | moves it |
| `rot=(x, y, z)` | turns it about X, then Y, then Z, as in the game's files |
| `dir=(x, y, z)` | turns it so that its +Z points this way. Use this or `rot`, not both |
| `scale=2` | one number |
| `mirror=x` | mirrors it (`x`, `y` or `z`), before the other settings |

These work on `group`, `use`, `joint`, `socket`, `screen`, every surface and every shape. That is why no param can be called `at`, `rot`, `dir`, `scale`, `mirror`, `as` or `visible`.

- **`group at= rot= { }`** places its children together.
- **`mirror x { }`** makes its children twice: as they are, and mirrored.
- **`visible=exterior`** or `interior`, on a `group`, `use`, `body`, `turn`, `loft` or `block`, puts it in that mesh. `interior` pieces are drawn from the seat, and through the glass from close outside; `exterior` ones only from outside.

`dir=` takes the shortest turn. To face the pilot, `rot=(0, 180, 0)` keeps +Y up, where `dir=(0, 0, -1)` turns it upside down.

## Components

```forge
component on-panel {
  param tilt=30
  block Dark size=(80mm, 50mm, 4mm) rot=(-tilt, 0, 0)
  group rot=(-tilt, 0, 0) { children }
}
part "examples/panel" {
  name "Panel"; category cockpit
  use on-panel tilt=20 at=(0, 0.1m, 0) as=left {
    block Cyan size=(20mm, 4mm, 8mm)
  }
}
```

- **`use name param=value`** draws a component here. Any param it doesn't have is an error.
- **`children`** marks where the caller's `{ }` goes. The caller's own variables still apply there.
- **`as=left`** names this copy, so its anchors are `@left.tip` and its joints `left.knee`. Give one to each copy that has anchors or joints.
- A component of nothing but shapes can be used inside a `body`; one of nothing but points, inside an outline. One outline can then cut, paint and draw the same form.

## Anchors

`anchor tip at=(0, 0, 0.95m)` names a point. `@tip` gives its position wherever you use it, converted to that place's frame. An anchor can be used before the line that makes it, and it follows the joints.

That is how the side-stick's rubber boot stays attached: its top key is at `@collar`, which rides on the stick.

Names are looked up in the same copy first, then outward. The mirrored half of a `mirror` is a copy called `mirror`: `@mirror.tip`.

## Joints and inverse kinematics

These exist to pose a part while designing it. The result is baked into a static mesh. (Moving joints in the game are set up in the ship file.)

```forge
part "examples/arm" {
  name "Arm"; category structure
  param reach=0.9m
  joint shoulder axis=(1, 0, 0) min=-120 max=60 rest=-40 {
    block Hull size=(40mm, 40mm, 0.6m) at=(0, 0, 0.3m)
    joint elbow at=(0, 0, 0.6m) axis=(1, 0, 0) min=5 max=150 rest=60 {
      block Hull size=(30mm, 30mm, 0.6m) at=(0, 0, 0.3m)
      anchor hand at=(0, 0, 0.6m)
    }
  }
  ik tip=@hand target=(0, 0.2m, reach) joints=2
}
```

| Joint | Value |
|---|---|
| `type=hinge` (default) | degrees about `axis` |
| `type=slide` | metres along `axis` |
| `type=ball` | `rest=(x, y, z)`: a turn about that axis, in degrees. `max=` is the cone's half angle |

- `rest=` is the pose drawn, kept within `min=` and `max=`. `--pose elbow=90` overrides it.
- `ik` turns up to `joints=` joints above the tip so that it reaches the target, which can be a position or an anchor. It starts from `rest`, so rest a knee bent the way it should fold. If the tip can't reach, you get a warning.

## Sockets

`socket muzzle type="muzzle" at=(0, 0, 1.55m)` is where another part, or the game, attaches. It is exported with its position and rotation, and inside a named copy its id becomes `left_muzzle`. In a mirrored group only its position is mirrored.
