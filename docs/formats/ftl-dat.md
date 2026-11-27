# `ftl.dat` (FTL 1.6.x PKG archive)

Derived by inspecting the file itself (v1.6.14). Reader: `tools/ftldat.py`.

All integers **big-endian**.

## Header (16 bytes)

| Off | Type | Field |
|---|---|---|
| 0 | char[4] | magic `PKG\n` (`50 4B 47 0A`) |
| 4 | u16 | header size (16) |
| 6 | u16 | entry size (20) |
| 8 | u32 | entry count (3219 in 1.6.14) |
| 12 | u32 | names blob size |

## Entry (entry size bytes, first 20 used)

| Off | Type | Field |
|---|---|---|
| 0 | u32 | name hash (algorithm unknown; not needed for reading) |
| 4 | u32 | bits 31..24 flags, bits 23..0 offset into names blob |
| 8 | u32 | data offset (absolute file offset) |
| 12 | u32 | stored size |
| 16 | u32 | unpacked size |

Flags: bit 0 = zlib-deflated (assumed; all entries in 1.6.14 have flags 0, stored == unpacked).

## Names blob

Follows the entry table. NUL-terminated UTF-8 paths, `/` separated (e.g. `data/blueprints.xml`).

## Content summary (1.6.14)

png 2837 · ogg 167 · xml 119 · txt 70 · font 17 · wav 7 · ttf 1 · zip 1.
