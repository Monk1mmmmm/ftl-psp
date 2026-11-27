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
