# `FTLPSP.PAK`

Produced by `tools/convert.py` from the user's `ftl.dat`. Never distributed.
Writer: `tools/pak.py`. Reader: `src/core/pak.cpp`. All integers **little-endian**.

## Header (32 bytes)

| Off | Type | Field |
|---|---|---|
| 0 | char[4] | `FPAK` |
| 4 | u32 | version (1) |
| 8 | u32 | entry count |
| 12 | u32 | TOC offset |
| 16 | u32 | names offset |
| 20 | u32 | names size |
| 24 | u32 | flags (0) |
| 28 | u32 | reserved |

## TOC entry (24 bytes), sorted by (hash, name)

| Off | Type | Field |
|---|---|---|
| 0 | u32 | FNV-1a 32 of name |
| 4 | u32 | name offset in names blob |
| 8 | u32 | data offset (64-byte aligned) |
| 12 | u32 | stored size |
| 16 | u32 | raw (uncompressed) size |
| 20 | u16 | type: 0 raw, 1 texture, 2 data (xml/txt), 3 font, 4 sound, 5 music |
| 22 | u16 | flags: bit0 = zlib |

## Owner metadata (`meta/owner.txt`, type 2 data)

Ties the PAK to the user's own game executable (`tools/owner.py`, `src/core/owner.cpp`). Written by the
converter (`--game-exe`, default the first of `FTLGame.exe`, `FTL`, `FTL.exe` next to `ftl.dat`). Any
platform's executable works (Windows `FTLGame.exe`, the Linux / macOS `FTL` binary): nothing checks the
extension or file format, only the name and hash. Plain UTF-8 text, LF lines (example from a Windows install):

```
ftlpsp-owner 1
name=FTLGame.exe
sha256=<64 lowercase hex: SHA-256 of the whole file>
```

`name` is a bare file name (no path separators). At start the EBOOT looks for that file in the same
directory as the PAK, hashes it (64 KB chunks) and refuses to run if it is missing, differs, or if the
PAK has no such entry (old PAK). The file must keep the name the converter saw. Deterministic: same exe -> same entry.

## Sound / music payload (types 4 and 5)

Written by `tools/native/ftlaudio.c`. Sound entries (type 4) are zlib-packed; music entries (type 5)
are stored **uncompressed** so the engine streams their blocks from `offset` (docs/mechanics/audio.md).

| Off | Type | Field |
|---|---|---|
| 0 | char[4] | `FSND` |
| 4 | u8 | version (1) |
| 5 | u8 | 0 |
| 6 | u8 | codec: 0 = PCM16 (sounds), 1 = IMA ADPCM (music) |
| 7 | u8 | channels (sounds 1, music 2) |
| 8 | u32 | sample rate (converter `--audio-rate`, default 22050) |
| 12 | u32 | frames |
| 16 | u32 | ADPCM frames per block (2049), 0 for PCM |
| 20 | u32 | ADPCM bytes per block = channels × (4 + frames/2) |
| 24 | u32 | data offset (32) |
| 28 | u32 | 0 |

PCM16: interleaved little-endian samples. IMA ADPCM block, per channel in turn: int16 predictor
(= first sample), u8 step index, u8 0, then (frames − 1) 4-bit codes, low nibble first
(`src/audio/ima_adpcm.h`). The last block is padded; `frames` gives the real length.

Names keep original archive paths (`img/ship/kestral_base.png`, `data/blueprints.xml`) so XML references resolve unchanged.

## TEX entry payload

32-byte header, then CLUT (`clutCount` × 4 bytes, RGBA8888), then pixels. Whole payload is loaded into one 64-byte aligned block; CLUT and pixels stay 16-byte aligned.

| Off | Type | Field |
|---|---|---|
| 0 | char[2] | `TX` |
| 2 | u8 | psm (GU_PSM_*: 0=5650 1=5551 2=4444 3=8888 5=T8) |
| 3 | u8 | flags: bit0 = swizzled |
| 4 | u16 | w, content width (stored pixels) |
| 6 | u16 | h |
| 8 | u16 | tw, pow2 width declared to GE |
| 10 | u16 | th, pow2 height declared to GE |
| 12 | u16 | origW (original art size) |
| 14 | u16 | origH |
| 16 | u16 | clutCount (256 for T8, else 0) |
| 18 | u16 | bufW: buffer stride in pixels (16-byte multiple) |
| 20 | u16 | bufH: stored rows (multiple of 8) |
| 22 | 10 B | zero |

Notes:
- Colors are **premultiplied alpha**.
- Buffer is only `bufW × bufH`, not `tw × th` — GE never samples beyond the drawn UV range. A ≥1 px transparent
  border exists right/bottom whenever content is smaller than pow2 size (bilinear safety).
- T8 palettes always contain a fully transparent entry used for padding.
- Swizzle: 16-byte × 8-row blocks, row-major blocks.
- Format choice: exact ≤256 colors → T8; opaque → 5650 (ordered dither); alpha with T8 PSNR ≥ 34 dB → T8; else 5551 (binary alpha) or 4444.
- Animation sheets (from `animSheet fw/fh`) are scaled per frame to integer frame sizes.
