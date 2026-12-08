# Credits and research sources

This is a fan reimplementation of FTL: Faster Than Light by Subset Games. FTL and its assets belong to Subset Games;
none of them are in this repository.

## Research

- **FTL Wiki** (ftl.fandom.com, read through web.archive.org copies): rules and numbers for fire, boarding, crew,
  weapons, drones, augments, environments. Cited per rule in `docs/mechanics/`.
- **xftl / "Project Wormhole"** by Campbell Suter (ZNix), https://gitlab.com/znixian/xftl, GPL v2 or later.
  Its published research notes (`doc/fires`, `doc/damage-notes`, `doc/crew-ai`, ...) are the source of several
  numbers in `docs/mechanics/fire.md` and `docs/mechanics/crew.md` (spread timers, fire starvation, sabotage rate,
  fire-fighting formula). We read the notes and re-derived the behaviour in our own code; **no xftl source code is
  copied into this project**. Copying code would pull in GPL obligations that do not fit the binary-only release
  plan (CLAUDE.md "Decisions"), so it needs an explicit decision first.
- The game's own data files (read from the user's install at conversion time).
