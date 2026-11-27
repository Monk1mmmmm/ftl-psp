# Animations (`data/animations.xml`, `data/dlcAnimations.xml`)

```xml
<animSheet name="human" w="315" h="455" fw="35" fh="35">people/human_base.png</animSheet>
<anim name="human_walk_down"><sheet>human</sheet><desc length="4" x="0" y="12"/><time>1.0</time></anim>
```

- `w,h` sheet size, `fw,fh` frame size (original pixels). Path relative to `img/`.
- `desc x` = start column, `length` = frame count along the row.
- **`desc y` counts rows from the BOTTOM** of the sheet. Verified by frame occupancy of
  `people/human_base.png` (13 rows): `human_clone` (y=2, length 6) matches row 10 from top, which has exactly 6
  filled frames; `human_walk_down` (y=12) matches row 0, which has 4+ filled frames, while row 12 from top has a gap at column 2.
- `time` = seconds per full loop (assumed; UNVERIFIED).
- Converter scales sheets per frame; frame size after conversion = stored texture size / (cols, rows).
