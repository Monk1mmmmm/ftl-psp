# Ship layout files

## `data/<layout>.txt`

Whitespace-separated tokens:
- `X_OFFSET n`, `Y_OFFSET n`: grid origin in tiles (35 px) from the ship's origin.
- `VERTICAL n`: unknown purpose (UNVERIFIED), stored only.
- `ELLIPSE w h x y`: shield ellipse.
- `ROOM id x y w h`: tiles relative to grid origin.
- `DOOR x y roomA roomB vertical`: tile; `-1` = outside (airlock). vertical=1 means the door is on the
  left edge of tile (x,y); 0 means the top edge.

## `data/<layout>.xml`

- `<img x y w h/>`: hull image `img/ship/<img>_base.png` placed at grid origin + (x,y).
- `<offsets><floor x y/><cloak x y/></offsets>`: relative to hull image position.
- `<weaponMounts><mount x y rotate mirror gib slide/>`: relative to hull image (UNVERIFIED until weapons render).
- `<explosion>`: gib pieces.

Verified visually: rooms line up with hull art for all 29 player ships using these rules (desktop render).
