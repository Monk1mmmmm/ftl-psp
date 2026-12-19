# Memory (RAM) budget and profiling

CPU clock, FPU traps and frame-time logging: [performance.md](performance.md).

Goal: one EBOOT for every model, including the PSP-1000 (32 MB RAM, ~16 MB heap after the EBOOT image, the
3 MB system-utility reserve and kernel use). 64 MB models have ~48 MB of heap.

## Measuring

- Every build logs heap use (`core/memstat`): a checkpoint after each boot load stage, the heap at each scene
  change (title, hangar, beacon, map, event, combat, store, sectors, gameover, ...), new peaks in 256 KB steps
  with the cache sizes (`tex`, `loadtex`, `snd`), and per-scene peaks on exit (`mem: peak ...`).
- PSP heap = newlib `mallinfo().uordblks`; desktop = the allocator's count (ASan or glibc). Desktop numbers are
  64-bit (bigger pointers / strings) and include SDL (~2.2 MB): use the PSP build for real numbers.
- PSP / PPSSPP test runs: put `env.txt` (KEY=VALUE lines, the desktop `FTLPSP_*` variables) next to the EBOOT.
  `FTLPSP_FRAMES` quits after N frames, so the exit report gets logged. Log: `log.txt` next to the EBOOT, and
  PPSSPPHeadless stdout.
- PSP-1000 in PPSSPP: `PPSSPPHeadless --appendconfig=psp1000.ini ...` with `psp1000.ini` =
  `[SystemParam]` / `PSPModel = 0` (32 MB model; the EBOOT's MEMSIZE request is then ignored).
- On a 64 MB PSP: `-DFTLPSP_HEAP_LIMIT_KB=16384` builds an EBOOT that holds the rest of the heap in a ballast
  block, leaving a PSP-1000-sized heap (reports exclude the ballast).
- `FTLPSP_TEXBUDGET_KB=n` overrides the texture cache budget (stress test: 1024 under ASan finds texture
  pointers kept past a trim).

## Where the memory goes (PSP build, PPSSPP, 2026-12-09)

| Stage | Before | After |
|---|---|---|
| PAK index + owner check | 346 KB | 346 KB |
| Blueprints + animations | 398 KB | 398 KB |
| Text (5176 strings) | 1040 KB | 842 KB |
| Events (2187 events, lists, ships, sectors) | 3843 KB | 1137 KB |
| UI, fonts, audio set-up | 822 KB | 822 KB |
| Heap at the title screen | ~6.5 MB | ~3.6 MB |
| Static image (code + bss, incl. 512 KB GE list) | 2.3 MB | 2.3 MB |

Changes:
- Event / text strings are interned (`core::Str`, 4 bytes, one shared copy per distinct string) instead of
  ~30 `std::string` (24 bytes each + heap text) per event; the lookup maps key on the interned pointer.
- Vectors filled at load are shrunk to fit.
- The texture cache was only trimmed when the player ship changed, so it grew with every enemy, event
  backdrop and store over a run. Now textures a `ShipView` keeps are pinned (`TextureCache::acquire`), and
  the cache trims to its budget at the start of every fight.
- Budgets follow the heap left after loading: with >= 32 MB free, textures 8 MB and decoded sounds 3 MB; less
  (PSP-1000), textures = free/4 (2..8 MB) and sounds = free/12 (0.5..3 MB). Music streams from the PAK.

## Peaks (2026-12-09)

PPSSPP as a PSP-1000 (`PSPModel = 0`): heap 18.5 MB, 15 MB free after loading (texture budget 3.75 MB,
sounds 1.25 MB). 30 min autoplay, seeds 1 and 2 (three sectors, stores, game over): peak 8.2 MB, ~10 MB to
spare; hangar 4.5 MB. Untested on a real PSP-1000.
Desktop ASan, texture budget 1 MB, seeds 1-3: no memory errors.

Known gap: autoplay seed 3 stalls after the first fight (the last crew member can neither path anywhere nor
heal in the medbay), so long runs with that seed cover sector 1 only. To investigate.

Language switching (2026-12-19, desktop build): a translation adds its text block (0.8-1.2 MB, de / ru /
ja / zh-Hans measured +0.5 / +0.9 / +0.6 / +0.4 MB over English at the text stage), Japanese / Chinese also three
fallback fonts (T8 pages + glyph tables: 0.7 / 1.2 MB). Not yet measured on the PSP build.

Re-measure after big content or UI changes.
