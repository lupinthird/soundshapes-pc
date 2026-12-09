# PNG images

Most Sound Shapes images are ordinary PNG files. They are decoded with libpng
and need no special container. What matters for modders is the kind of PNG,
where it is looked up, and at what scale it is drawn.

## Kinds of PNG in the retail archives

This table is a census of both archives:

| Kind | Count | Used for | How colours are chosen |
| --- | --- | --- | --- |
| Indexed, **role template** palette | 407 | Recolourable entity art (`BulletLaunchTower`, vine petals, …) | Scheme fill/outline ([palettes.md](palettes.md)) |
| Indexed, other palette | 72 | Editor icons, controller art | Stored colours |
| RGBA | 2,015 | UI, menus, toolbox icons, outlines, startup screens | Stored colours, tinted by the draw colour |
| RGB | 192 | Banners, splashes, extFont icons | Stored colours |
| Greyscale (L) | 148 | Font pages (`*_00.png`), explosion masks | Draw colour × luminance |

A recolourable PNG must be 8-bit indexed. Its first 16 palette entries must be
exactly the role template (green, red ramp, blue ramp, red→blue blends), and
its pixels must only use indices 0–15. Entry 0, green, is transparent. Drawing
it without a scheme shows the raw template colours, including bright green.
That is how missing recolouring usually shows up.

## Lookup and resolution

- **Language folders.** If `dir/name.png` is missing, the engine tries
  `dir/en/name.png`.
- **PS3 copies.** For textures, `PS3_<path>` is tried *before* `<path>`. When
  the PS3 copy is used, the texture's resize factor is 0.5, so a 2× image
  draws at the original size. Scripts read the factor with
  `texture.getResizeFactor()`. The same `PS3_` preference applies to
  `.fsa` files ([animation.md](animation.md)) and to `FILE_IsExists`, which is
  how the editor finds DLC toolbox icons that exist only under
  `PS3_Platformer/images/EntityMenu/Icons/`.
- Most `PS3_` PNGs are exactly twice the `Platformer/` size. Providing only
  one copy is enough.

## Conventions modders need

| Purpose | Path | Notes |
| --- | --- | --- |
| Editor toolbox icon | `Platformer/images/EntityMenu/Icons/<entityType>.png` (and/or `PS3_…`) | RGBA, 174×174 at PS3 size. Without it, the cell shows the item's label. |
| Editor outline / ghost | `Platformer/images/outlines/<entityType>.png` | RGBA. |
| Controller glyphs used in text (`{CROSS}`, `{L1}`, …) | `PS3_Platformer/extFont/<NAME>.png` | See `iconTokenAt` in `gm_run.cpp` for the name list. PC (Xbox) glyphs placed at the same path in `pc/overlay` are the default; a Sony controller switches back to the archive's PlayStation glyphs. |
| Level screenshot | `Platformer/levels/<level>.png` | 640×360, written by the editor’s save screenshot and shown in level lists. |

Textures are loaded with
`Video.loadTexture(path, FILEHELPER_AREA_GAMEDATA, info)`, followed by
`Video.getTexture(path, area)`. `info.width` and `info.height` give the stored
pixel size.
