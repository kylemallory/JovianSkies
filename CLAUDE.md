@AGENTS.md

## Claude Code notes

- **Update the journal every session** (see "Documentation duties" above). It is how the next session picks up context.
- **Playtests:**
  - When the user says "launch it", run the newest build in the background, logging to `logs/session-YYYYMMDD-HHMMSS.log` (`logs/` is git-ignored). Watch that log while they play.
  - Afterwards, summarise from the log: waves, kills and deaths per pilot, ejects with reasons, propellant, and the integrity summary.
  - The user often plays co-op with their brother over the LAN. Both machines must run the same build.
- **Shipping a build:** for a quick Linux test, build the AppImage and delete older ones in `dist/`. For all platforms, the GitHub Actions run on `develop` has the packages; a `v*` tag makes a Release. Tell the user the file name, because a mismatched build can't join.
- **Driving a running game:** use the ship bus (`tools/jsbus.py`) to run commands and read state (`ship.status`, `--sub ship.state`), for example during a playtest, without interrupting the player.
- **Checking visuals:** use `--screenshot` captures, saved to the scratchpad, rather than asking the user to look.
- **Communication:** when a request could grow (anything touching the workshop or ship customisation), say what is in and out of scope before building.
