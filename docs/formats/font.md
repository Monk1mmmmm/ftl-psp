# `.font` (FTL bitmap font) and FTLPSP FNT

Inferred from the files themselves (`fonts/*.font`). Parser: `tools/font.py`. Runtime: `src/gfx/font.cpp`.

## Source `.font` (big-endian)
- 0: `FONT`, 4: u8 version (1), 5: u8 line height, 6: u8 baseline, 7: pad
- 8: u32 header size (24), 12: u16 glyph count, 14: u16 record size (16), 16..23: unknown
- Records (16 B): u32 codepoint, u16 x, u16 y (atlas px), u8 w, u8 h, i8 bearingY (top above baseline),
  u8 ?, i8 left pad, u8 ?, i8 right pad, u8 ? (garbage in HL1). Advance = leftPad + w + rightPad.
- After the table: `TEX\n` block: +8 u16 width, +10 u16 height, 32-byte header, then w*h 8-bit alpha. One page.

## FNT entry (little-endian)
- Header 16 B: `FN`, u8 lineHeight, u8 baseline, u16 glyphCount, u16 pageCount, 8 B pad.
- Glyphs 16 B sorted by codepoint: u32 cp, u16 x, u16 y, u8 w, u8 h, i8 bearingY, i8 bearingX(=leftPad), i8 advance, u8 page, 2 B pad.
- Atlas page i stored as TEX entry `<name>#i` (premultiplied white, T8). Fonts are drawn 1:1, never scaled.

## CJK fallback fonts (language switching)
The game's Japanese fonts (`fonts/ja/*.font`, ~7000 glyphs on 1024-2048 px atlases) and Chinese font
(`fonts/zh-Hans/black.ttf`) don't fit the PSP's 512x512 texture limit or its RAM. The converter
(`tools/convert.py` `_cjk_fonts`) keeps only the characters the language's `data/text-<lang>.xml` and
`data/names.xml` use (~1800 Japanese, ~2250 Chinese) and repacks them onto 512x512 pages (T8), as FNT entries:
- `fonts/ja/misaki_gothic.font` (8 px), `fonts/ja/mplus10.font`, `fonts/ja/mplus12.font`: cut from the game's own files.
- `fonts/zh-Hans/black10.font`, `black11.font`, `black12.font`: the TTF rasterised by Pillow / FreeType at
  10, 11 and 12 px, 1-bit (anti-aliased strokes blur at this size; 1-bit matches the pixel fonts).
- `fonts/lang_names.font`: only the characters of "日本語" and "简体中文" for the language menu.
At runtime they are fallbacks (`gfx::Font::setFallback`): a glyph missing from the game's pixel font comes
from the fallback, on the same baseline. Three sizes, so the characters fit the line pitch the UI uses with
each font: ~8 px fonts (JustinFont8, HL2, c&cnew; 9-10 px pitch) -> misaki 8 / black 10, JustinFont10 ->
mplus10 / black 11, JustinFont12Bold -> mplus12 / black 12. A character a size lacks comes from the next one up.
