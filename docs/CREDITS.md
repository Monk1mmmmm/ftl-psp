# Credits and research sources

This is a fan reimplementation of FTL: Faster Than Light by Subset Games. FTL and its assets belong to Subset Games;
none of them are in this repository.

## Browser converter

- **Pyodide** (MPL 2.0), https://pyodide.org: CPython, numpy and Pillow in WebAssembly. Loaded by the converter page
  (`web/`) from its CDN (jsDelivr) at run time; not bundled in this repository or its releases.
- **Emscripten** (MIT / University of Illinois NCSA), https://emscripten.org: builds the audio helper for the page.

## Research

- **FTL Wiki** (ftl.fandom.com, read through web.archive.org copies): rules and numbers for fire, boarding, crew,
  weapons, drones, augments, environments. Cited per rule in `docs/mechanics/`.
- **xftl / "Project Wormhole"** by Campbell Suter (ZNix), https://gitlab.com/znixian/xftl, GPL v2 or later.
  Its published research notes (`doc/fires`, `doc/damage-notes`, `doc/crew-ai`, ...) are the source of several
  numbers in `docs/mechanics/fire.md` and `docs/mechanics/crew.md` (spread timers, fire starvation, sabotage rate,
  fire-fighting formula). We read the notes and re-derived the behaviour in our own code; **no xftl source code is
  copied into this project**. Copying code would pull in GPL obligations that do not fit the binary-only release
  plan (CLAUDE.md "Decisions"), so it needs an explicit decision first.
- **Mike's FTL stuff** by Mike Hopley, https://mikehopley.github.io/Mikes-FTL-stuff/: measured numbers and
- **psp-game-preview-crop** (MIT), https://github.com/robvagin/psp-game-preview-crop: notes on what the PSP XMB
  plays as SND0.AT3 (ATRAC3 LP2, fact delay, smpl loop, size limit), used by `tools/pbp_art.py`.
  tools — store statistics (https://mikehopley.github.io/ftl-stores/: store slot counts, category and system
  frequencies), scrap reward values (https://mikehopley.github.io/ftl-scrap/), crew speed, weapon timing / travel
  times, enemy ship layouts (https://ftl-layouts.mikehopley.org/), event safety guide. Cited per rule in
  `docs/mechanics/`. Data only; no code is used.
- The game's own data files (read from the user's install at conversion time).
