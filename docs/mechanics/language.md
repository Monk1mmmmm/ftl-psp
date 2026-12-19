# Language switching

Source: the game's own data (observed in `ftl.dat`, FTL 1.6.x). Confidence: high for what the data holds;
how the original picks fonts per language is UNVERIFIED (we choose by size, see below).

## What the game ships
- `data/text-<lang>.xml` for de, es, fr, it, pl, pt, ru, ja, zh-Hans: the same 5176 `<text name=...>` ids as
  the English `data/text_*.xml` files, with `language="<lang>"`. Events, blueprints and achievements refer to
  text by id, so a translation is an overlay over the English table.
- `img/loc-<lang>/...`: translated art with text in it (main menu buttons, pause banners, MISS / RESIST
  numbers, the loading screen, map fuel warnings, the AE warning). Same path as the English image after the
  `loc-<lang>/` part.
- `data/names.xml`: crew name lists per language (`<nameList ... language="ja">`), English = no attribute.
- The pixel fonts already hold Latin-1 / Latin Extended and Cyrillic. Japanese and Chinese need the game's
  CJK fonts (docs/formats/font.md "CJK fallback fonts").
- Each translation has `language_name` (its own name) and `change_language` ("Change Language").

## What we do
- Until a language is picked in Options, each start follows the system language (PSP: System Settings >
  Language via `sceUtilityGetSystemParamInt`; desktop: `LANGUAGE` / `LC_ALL` / `LC_MESSAGES` / `LANG`). The PSP
  has no Polish; Dutch, Korean and Traditional Chinese have no game translation and give English.
  Settings files from before this (0.2.1 and older) always wrote `language=` and are treated as "not chosen".
- Options > Language (`settings.ini` `language=` + `language_chosen=1`, env `FTLPSP_LANG` for tests): LEFT /
  RIGHT shows a language, X switches and from then on the choice wins over the system language. The switch reloads the text table (English, then the translation over it), crew name lists,
  achievement names, evicts translated art from the texture caches (`gfx::TextureCache::setLanguage`, which
  then prefers `img/loc-<lang>/x` over `img/x`) and sets the CJK fallback fonts.
- Text already shown in a running event stays in the old language; the next one uses the new one.
- Line wrap breaks before Chinese / Japanese characters (no spaces there), not before closing punctuation,
  small kana or the long-vowel mark (`gfx::cjkBreakBefore`).
- Our own UI labels (pause menu, options, unlock toasts) use the game's text ids where it has the same label
  (`escape_continue`, `options_tab`, `sound_volume`, `ach_unlocked`, ...).
- Labels the game has no text for (controls help, hint bar, developer page, run messages, item card stats,
  store / ship screen / hangar / map hints, ~570 strings) are our own English, translated in
  `tools/ui_text.py` (written for this project, not the game's words; the game's own terms where it has
  them: ships, systems, scrap...). The converter writes `data/ui_text-<lang>.txt` (`English<TAB>translation`,
  newline as `\n`) and adds the characters to the CJK font subsets. `data::TextDb::ui()` looks a string up by
  its exact English; `gfx::Font` translates every exact-match string it draws or measures, so plain labels
  need no code. Format strings and pieces joined before drawing go through `tl("...")` explicitly.
  `tests/test_ui_text.py` checks that every `tl("...")` literal has all 9 translations with the same printf
  specifiers and `{ICON}` tokens, and that Latin / Cyrillic translations use no character the game fonts lack.
- The LOAD title button has no art in the game's `loc-<lang>` folders. The converter builds it
  (`tools/menu_art.py`, `img/loc-<lang>/main_menus/load_*.png`) from the letters of that language's own title
  buttons (de LADEN, ru ЗАГРУЗИТЬ: the pixel letters are cut out of CONTINUE / NEW GAME / OPTIONS ...; the word is
  our LOAD translation, upper case), falling back to the English and other Latin buttons' letters. Japanese /
  Chinese buttons are drawn from the game's own CJK fonts in the measured style of that language's CONTINUE
  button (ring, inner fill, glow). Only when the PAK has no such art (e.g. a modded menu) is LOAD drawn as text.
  The title buttons move left as far as the widest one needs (fr NOUVELLE PARTIE, it RICONOSCIMENTI).
- The map's "BEACON MAP" / "SECTOR" labels are English baked into `img/map/map_overlay.png`; other languages
  draw the game's `map_title` / `map_sector` text instead.
- The FTL button shows the game's `button_jump` (SALTO, SKOK, ССД, ワープ, 跃迁), "FTL" when that is wider
  than the button.
- Fixed-size boxes take long translations in this order: the small font, then a cut ending in "." (number
  kept: pl "PASKÓW EN.: 8"), and where the game has a shorter text for the same place it is used
  (`menu_status_difficulty`: pl "Poz. trud."). Hint lines split over two lines and leave out the
  `{L}{R} Tab` part (the tab bar shows it) when still too long. Stats crew records drop the words all five
  labels share ("Most", "Meiste", "Plus de"). Glyphs a font lacks fall back to a plain one (en dash -> "-",
  curly quotes -> straight) before "?".
- `FTLPSP_TEXTCHECK=1` (test hook) logs `textcheck:` lines once per string: text drawn past the screen edge,
  characters no font has, and (other languages) Latin text that went through untranslated. Checked over 19
  screens in all 10 languages (2026-12-19): none off screen or missing after the fixes (the remaining
  "untranslated" lines are names: Kestrel, Artemis).
- Still English: save slot descriptions (written in the language of the moment they were saved, so stored in
  English), debug overlays, weapon short names in the HUD (built from the game's names), the system keyboard's
  title.

## Memory
A translation adds one block of its text (0.8-1.2 MB of UTF-8, freed on the next switch; English stays
interned for fallback). Japanese / Chinese also load three fallback fonts (0.7 / 1.2 MB, T8 pages).
