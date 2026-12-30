# Into the game

The formats are described in [ship-parts.md](../ship-parts.md). This page is the short way from a definition to a ship.

## 1. Try it without touching `assets/`

Parts in a local folder are laid over the built-in ones, with no rebuild. Export there:

```sh
./build/sj_partforge build tools/partforge/parts/weapons/plasma-claw.forge --out local-assets --force
./build/jovian-skies --local-assets local-assets --hangar --ship metis
```

`local-assets/` is ignored by git. A part whose id is already in the game is replaced by yours. For a new part, also copy the ship's file to `local-assets/ships/`, copy `assets/ships/skins/` beside it, and add the part there.

A changed ship is a different ship to other players: see "Local folders" in `ship-parts.md`.

## 2. Mount it

In the ship file, a node places a part:

```json
{"id": "repeater_L", "parent": "pod", "part": "weapons/plasma-claw", "socket": "repeater_L"},
{"id": "frames", "parent": "cab", "part": "cockpit/frames-himalia", "visible": "interior"}
```

- **On a socket:** the part's origin goes to the socket. Its `attach` should match the socket's type.
- **In the parent's own frame:** if the part was drawn around the hull's origin, as the wall frames are, it needs no position.
- **The other side:** add `"mirror": "x"`.

To replace a part, keep its `attach`, sockets, `spec` figures and general size. Then only the `part` value changes.

**Figures matter.** `spec` feeds the flight model, so a part that is only looks needs `mass_kg=0`. A gun fires from its `muzzle` socket.

**Screens.** `screen 0` shows whatever the ship file's `screens` puts on display 0. Match the glass to the shape of the image there.

## 3. Check it

```sh
./build/sj_partforge build <file> --out assets
cmake --build build                                   # the game embeds assets/
./build/jovian-skies --check-assets                   # errors, budgets, CLIPS
./build/jovian-skies --offline --cmd "ship.hull metis" --screenshot seat.png --frames 100
```

- **From the seat first.** This is a first-person game. Is it hidden? Does it hide the gunsight, or anything to fly by?
- **Read the new `CLIPS` lines.** Compare with the list before your change: some overlaps are old, or meant.
- **From outside**, in the hangar. For a cockpit part, look in through the glass too.

A new part folder is picked up by the next CMake run; the build normally does this for you.

## 4. Commit

Commit the `.forge` file and the exported part together. Someone who finds the mesh reads "Made by sj_partforge from ..." at the top, and knows what to edit.
