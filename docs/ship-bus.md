# The ship bus

A local socket that companion apps and scripts use to control Jovian Skies and to follow what is happening to your ship. Think of it as the ship's CAN bus.

Uses:
- a dedicated radar or ship-status display on a second monitor;
- a stream-deck panel;
- recording flights;
- automated testing.

Design notes: `design-notes.md`, "The ship bus".

## Connecting

| | |
|---|---|
| Unix socket (default) | `$XDG_RUNTIME_DIR/jovian-skies/bus.sock` (usually `/run/user/<uid>/…`). Only your user can connect. A second running game uses `bus-<pid>.sock`; `bus.status` in the console prints the path. |
| Localhost TCP (optional) | `bus.tcp_port 47900` in the console (saved; takes effect next start). Off by default, because any local user could connect. |
| Command line | `--bus <path>` picks the socket path; `--bus off` disables the bus. |

A reference client, `tools/jsbus.py` (Python 3, standard library only), covers everything below:

```sh
tools/jsbus.py "hangar.open carme; video.preset low"      # run commands
tools/jsbus.py --topics                                   # list topics
tools/jsbus.py --sub ship.state --hz 5                    # stream a topic
echo "ship.status" | nc -U -q1 /run/user/$UID/jovian-skies/bus.sock   # plain text works too
```

## Protocol (version 2)

One message per line (UTF-8, `\n`).

- **Plain text:** a line that doesn't start with `{` is run as console commands, exactly like typing in the console (`;` separates commands). Their output comes back as plain text; nothing is sent if there's no output.
- **JSON requests:** a line starting with `{`. Add `"id"` to match the reply.

| Request | Reply `result` / notes |
|---|---|
| `{"id":1,"cmd":"video.msaa 4"}` | `{"id":1,"ok":true,"output":"..."}`, or `"ok":false,"error":"error: ..."` |
| `{"id":2,"describe":"video.msaa"}` | the variable or command as JSON: type, value, display, default, min, max, step, unit, options `[{value,label}]`, flags |
| `{"id":3,"list":"video."}` | names starting with the prefix (variables, commands, `+actions`, aliases) |
| `{"id":4,"complete":"video.pr"}` | completions for the last word, as in the console's Tab |
| `{"id":5,"topics":true}` | `[{name, description, kind: sampled\|event, hz, maxHz}]` |
| `{"id":6,"subscribe":["ship.state","events"],"hz":20}` | `ok`; sampled topics arrive at `hz` (default per topic, capped at its max) |
| `{"id":7,"unsubscribe":"ship.state"}` | `ok` |
| `{"id":8,"hello":{"name":"my-radar"}}` | `ok` (names the client) |

**Topic messages:** `{"topic":"ship.state","t":<game time, s>,"data":{...}}`. On connecting, you first receive `{"topic":"hello","data":{"game","protocol","build","pilot","id","topics":[...]}}`.

**Commands** are everything the console offers. `list` or `help` in the console shows them all.
- Variables: `video.*`, `audio.*`, `controls.*`, `player.*`, `ui.*`, `view.*`, `ship.*`, `hangar.*`, `bus.*`.
- Commands: `menu`, `hangar.open`, `target.next`, `coilgun.fire`, `net.join`, `screenshot`, `ship.status`, …
- Held actions: `+thrust.forward` … `-thrust.forward`, `+fire`, `+match`, `+aim.left`, …

**Flight input** means held actions, flight commands (`coilgun.fire`, `target.next`, …) and ship variables (`ship.radiators`, `ship.gimbal_lock`, `ship.exhaust_kms`). It follows `bus.flight_input`:
- `solo` (default): allowed only when no other human is in the game;
- `always`;
- `never`.

Everything else (settings, views, the hangar, reading topics) is always allowed. Blocked commands return `error: flight input from apps is off …`.

## Topics

Units: metres, seconds, m/s.
- **World frame:** Io-centred and non-rotating. Io's orbit plane is XZ, and +Y is ecliptic north.
- **Pod frame:** +Z your aim, +Y up, +X left.

### `ship.state` (sampled, 10 Hz default, max 60)

| Field | |
|---|---|
| `alive`, `time` | |
| `id`, `name` | your pilot id in the game (the host is 0) and name |
| `pos_m`, `vel_ms` | world position (centre of mass) and velocity |
| `origin_m` | the hull's origin, world: what `radar.contacts` ranges are measured between |
| `altitude_m`, `speed_ms` | above Io's mean radius |
| `ref`, `rel_vel_ms`, `rel_speed_ms` | velocity relative to the reference frame (`target`, `orbit` or `io`) |
| `aim`, `aim_up` | unit vectors (world): where the pod points, and its up |
| `body_forward` | the thrust body's +Z (drive direction) |
| `q_pod`, `q_body` | attitude quaternions `[w,x,y,z]` |
| `burning`, `throttle`, `accel_g`, `thrust_cmd` | drives |
| `gimbal_locked`, `view` | `cockpit` or `chase` |

### `ship.systems` (sampled, 2 Hz, max 10)

`hull` (0–100), `propellant_kg`, `propellant_max_kg`, `dry`, `heat` (0–1 of the heat sink), `heat_j`, `waste_w`, `reject_w`, `radiators` (0–1 extended), `radiators_deployed`, `exhaust_kms`, `coilgun_rounds` (one per coilgun: `[left, right]` on the Metis), `ship` (the hull id), `repeaters_firing`, `faction`, `kills`, `deaths`.

### `radar.contacts` (sampled, 5 Hz, max 30)

`range_m` (30000), and `contacts`: every live ship within range.
- **Identity:** `id`, `name`, `ship` (hull id), `faction` (`io`, `europa`, `ganymede`, `callisto` or `drones`), `drone`, `hostile`, `hull`, `focused` (your current target).
- **Geometry:** `range_m`, `closing_ms` (positive means approaching), `bearing_deg` (positive is right of your aim) and `elevation_deg` (positive is above it), and `rel_pos_m` and `rel_vel_ms` in the world frame.

### `resupply` (sampled, 5 Hz, max 30)

- **Boom:** `face_m` and `face_dir` (where the coupling's face is and which way it points, world; null without a boom), `partner_face_m` (the partner's coupling face as this game sees it; null with no partner), `has_boom`, `boom_extended`, `boom_carriage` (a boom on a carriage: 0 in the hull, 1 fully out, when the boom may move; null without one), `boom_phase` (`free`, `capture`, `locked` or `recover`), `boom_partner` (the ship id it is coupled with, -1 none), `boom_strain_m`, `too_close`, `misaligned` and `partner_misaligned`.
- **Link:** `link` (`idle`, `linking`, `linked` or `broken`), `supplier` (id), `stretch_m` and `tension_n` (how far the couplings are pulled apart, and the pull: past 0.4 m for half a second, or 0.8 m at once, the magnets let go), `last_end` (why the last link ended: `none`, `full`, `empty`, `released`, `broke` or `lost`), `done` (coupled, and nothing more to move), and what has moved over it, one field per resupply item. `want`: what you asked for (-1 means everything).
- **Resupply items:** wherever `resupply` lists amounts (what moved, `want`, `items`, `give`, `given`, `dialog`), there is one field per item: `water_kg`, `oxygen_kg` and `coilgun_rounds`. New items (another weapon's ammunition) will add fields; -1 means all of it.
- **Exchange with another pilot:** `deal_in` (an offer or ask waiting for your answer) and `deal_out` (yours, waiting for theirs), each null or `kind` (`offer` or `ask`), `from`, `to`, `items` and `expires_in_s`. `give_to` (the pilot you've agreed to give to, -1 none), `give` (what), and `given` (what they've taken so far).
- **The resupply dialog:** `dialog`, null when it's closed, else `mode` (`compose` or `incoming`), `offer`, the amounts (one field per item), `enter` (the command Enter would run, empty when there's nothing to ask for), and `buttons_hud_px` (each button's `[x, y, w, h]` in HUD pixels, for `input.send MOUSE1 x y`).

### `nav` (sampled, 1 Hz, max 10)

- **Orbit around the dominant body** (the moon whose sphere of influence you're in, else Jupiter): `orbit_body` (`io`, `europa`, `ganymede`, `callisto` or `jupiter`), `altitude_m` (above its mean radius), `ground_alt_m` (above its terrain; above the cloud tops for Jupiter), `eccentricity`, `periapsis_alt_m`, `apoapsis_alt_m` (null when escaping), `escaping`, `orbital_speed_ms`, `circular_speed_ms`.
- **Navigation:** `time_warp` (chosen), `time_warp_now` (running: 1 through turns and burns), `propellant_kg`, and while a nav target is set, `nav_target`: `target`, `range_m`, `speed_vs_target_ms`, `autopilot` (flying), `phase`, `status`, `burning`, `burn_to_go_ms`, `next_burn_in_s`, `arrival_in_s`, `plan_dv_ms`, `trip_mode` (timely, balanced or efficient), `reserve_pct` (propellant kept for arrival, % of a full tank), and `gates`: the planned burns, next first, each with `name`, `ignition_in_s`, `cutoff_in_s`, `dv_ms`, `pos_m` (where), `dir` (thrust direction) and `burning`. Without the autopilot these come from the flight director (the same guidance, as advice).
- **Every body:** `bodies`, one entry each with `name`, `dir` (unit vector from you), `range_m`, `altitude_m` (above its mean radius) and `rel_vel_ms` (your velocity relative to it).
- **Sun and Jupiter:** `sun_dir`, `jupiter_dir`, `jupiter_dist_m`, `julian_date`.
- **Drones:** `wave`, `drone_level`, and `zone` (`pos_m`, `range_m`) while a drone zone is active.

### `events` (pushed)

`data.type` is one of:

| type | fields |
|---|---|
| `hit` | `shooter`, `victim`, `shooter_name`, `victim_name`, `weapon` (`plasma`, `coilgun` or `impact`), `you_shot`, `you_were_hit` |
| `kill` | as `hit` |
| `wave` | `wave`, `drones`, `level` |
| `toast` | `text`: the on-screen notices |
| `voice` | `line` (index of the cockpit callout), `urgent` |

### `settings` (pushed)

`name`, `value`, `display`, whenever a variable changes through any command (console, binds, menus, other apps).

### `console` (pushed)

`text` printed by commands run from key binds and other sources.

## Compatibility

- **Adding** fields or topics keeps the protocol number, so clients should ignore what they don't know.
- **Removing or renaming** a field or topic bumps `protocol`.
- **Version 2:** resupply items are named by item. Coilgun ammunition is `coilgun_rounds` (it was `rounds`) everywhere in `resupply`.
