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
- Options > Language (`settings.ini` `language=`, env `FTLPSP_LANG` for tests): LEFT / RIGHT shows a language,
  X switches. The switch reloads the text table (English, then the translation over it), crew name lists,
  achievement names, evicts translated art from the texture caches (`gfx::TextureCache::setLanguage`, which
  then prefers `img/loc-<lang>/x` over `img/x`) and sets the CJK fallback fonts.
- Text already shown in a running event stays in the old language; the next one uses the new one.
- Line wrap breaks before Chinese / Japanese characters (no spaces there), not before closing punctuation,
  small kana or the long-vowel mark (`gfx::cjkBreakBefore`).
- Our own UI labels (pause menu, options, unlock toasts) use the game's text ids where it has the same label
  (`escape_continue`, `options_tab`, `sound_volume`, `ach_unlocked`, ...). Labels the game has no text for
  (controls help, hint bar, developer page, the LOAD button art) stay English.

## Memory
A translation adds one block of its text (0.8-1.2 MB of UTF-8, freed on the next switch; English stays
interned for fallback). Japanese / Chinese also load three fallback fonts (0.7 / 1.2 MB, T8 pages).
