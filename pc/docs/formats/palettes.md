# Palettes, colour schemes and recolourable art

Sound Shapes art does not store final colours. Animation frames (BCI and
embedded PNG) and most entity PNGs store one of 16 **roles** per pixel. When an
entity is drawn, the engine builds a 16-entry palette from two colours of the
current colour scheme, *fill* and *outline*. This is how one sprite takes on
the colours of every level.

## The 16 roles

| Role | Meaning | Authoring colour in retail PNGs |
| --- | --- | --- |
| 0 | Transparent | `#00FF00` (green) |
| 1 | Fill, full coverage | `#FF0000` |
| 2–5 | Fill, edge coverage 5/6 … 2/6 | `#CC3300`, `#996600`, `#669900`, `#33CC00` |
| 6 | Outline, full coverage | `#0000FF` |
| 7–10 | Outline, edge coverage 5/6 … 2/6 | `#0033CC`, `#006699`, `#009966`, `#00CC33` |
| 11–15 | Opaque fill→outline mix at 1/6 … 5/6 | `#D5002B`, `#AA0055`, `#800080`, `#5500AA`, `#2B00D5` |

The authoring colours are the first 16 entries of every retail indexed PNG
that uses roles. This covers 407 standalone PNGs and all 201 PNG frames
embedded in FSAs. They encode a role as a mix:

- Red is the amount of fill.
- Blue is the amount of outline.
- Green is the amount of transparency.

Artists anti-aliased against green, so an edge pixel that is 4/6 fill is
`#996600`. BCI frames store the role numbers directly, as nibbles (see
[fsa-bci.md](fsa-bci.md)).

## Building the runtime palette

Given *fill* and *outline* RGB colours, the scheme palette builder (ELF
`0x49dc8`, reproduced by `indexedColourPalette` in `pc/src/fsa.cpp`) produces:

| Entries | RGB | Alpha byte |
| --- | --- | --- |
| 0 | 0 | 0 |
| 1..5 | fill | 255, 212, 169, 127, 84 |
| 6..10 | outline | 255, 212, 169, 127, 84 |
| 11..15 | `trunc(fill + (outline − fill)·k/6 + 0.5)`, k = 1..5 | 255 |

The colour inputs are scheme floats, clamped to 0–1 and truncated to bytes.
The alphas come from repeatedly subtracting `1/6f` in single precision and
truncating, so some are one less than the exact fraction. Do not make the
coverage roles opaque: doing so causes dark fringes and contour bands.

Before any scheme is applied, a freshly loaded BCI gets a placeholder palette
(ELF `0xcf3d8`). It uses fill `#FFFFFF`, outline `#CCCCCC` and alphas
`FF CC 99 66 33`. Entry 9's constant is `0x66600000`, which also sets bits in
the red channel. Scripts replace this palette before drawing, so tools only
need it for a neutral preview.

### Drawing

A BCI byte packs two horizontally adjacent pixels. The fragment program reads
the low nibble for even pixels and the high nibble for odd pixels, then looks
up the 16-entry palette. It discards role 0.

For each animation, scripts select the two scheme colour names with
`COLOURSCHEME_SetAnimationPaletteColour(anim, outlineName, fillName)` (note the
argument order). There is also an interpolated variant that blends two
outline names and two fill names. Sauce-layer entity tables specify
`colour1` (outline) and `colour2` (fill).

`anim.setPaletteBank(n)` picks one of several runtime palette slots shared by
every instance of the same animation file. Banks are not stored in FSA files.

### Recolouring PNG textures

Two runtime paths recolour indexed PNG textures that use the role template:

1. `COLOURSCHEME_SetGeneratedPaletteColour(texture, fillName, outlineName)`.
   Each pixel is recoloured as `(fill·R + outline·B) / (R + B)`, and its alpha
   is scaled by `R + B`. Green therefore becomes transparent. Users include
   `BulletLaunchTower` and `FlareBuddy`.
2. `Video.createPalette()` returns a 256-entry palette object (CLUT).
   - `setGeneratedPalette(fill, outline)` writes the 16-entry ramp above.
   - `setPaletteColour(i, r, g, b, a)` writes single entries as byte channels.
   - Drawing a texture with that palette substitutes palette entries by index.
   Users include `SafeVine`/`DangerVine`, `MarshmallowTree`, `FactoryGear` and
   the editor's scheme thumbnails.

PNGs that are RGB/RGBA or use another palette, such as UI, menus, fonts and
icons, are drawn with their stored colours.

## `colours.dat`

`Platformer/colours.dat` is plain text, one colour per line, with CRLF line
endings:

```
<name> <r> <g> <b>
```

`r g b` are floats from 0 to 1. Split each line on whitespace; one retail
line has a trailing space. There is no alpha column. The file has two kinds
of names:

- **Scheme colours**: `s<N>_<role>`. The base game has schemes 0–221 and the
  patch archive adds scheme 222, which replaces the whole file. A scheme
  defines between 47 and 72 role names. The common set is `debug`,
  `ground_out`, `ground_fill`, `ground_noClimb_fill`, `ground_noClimb_out`,
  `clear`, `grid`, `gridAlpha`, `note_got_fill`, `note_got_out`, `note_fill`,
  `note_out`, `screenClear`, `edit_*`, `score_fill/out`, `danger_fill/out`,
  `interact_fill/out`, `bg_fill/out`, `boulder_fill/out`, `fg_fill/out`,
  `struct_fill/out`, `structVis_fill/out`, `vibe_fill/out`,
  `creature_fill/out`, `player_fill/out` and `game_fill/out`. Later schemes
  add more names such as `friendly_*`, `bgentity_*`, `note_decor` and
  `soundWave*`. Scheme 0 (`s0_`, 47 names) is all black. Three retail lines
  use a stray `s09_` prefix (`score_out`, `screenClear`, `soundWave`). They
  are not looked up as scheme 9, which has its own `s9_score_out` and
  `s9_screenClear`.
- **Named UI colours**: about 944 entries without a prefix, for example
  `black`, `checkpoint_frame_on`, `consoleTextColour` and `cory_blue`.

### Lookup

Apart from `clear`, no role name appears without a scheme prefix:
`ground_fill` exists only as `s1_ground_fill`, `s2_ground_fill` and so on. A role's colour in scheme *N* is
therefore `s<N>_<role>`.

On the PC host, `COLOURSCHEME_SetColourScheme(id)` makes scheme *id* current
and copies its `s<id>_` entries over the bare names, and a lookup of `n` tries
`s<id>_n` before the bare `n`. Activating scheme 0 changes nothing, so the bare
role names keep the last non-zero scheme's colours.

`COLOURSCHEME_GetCOLOURSCHEMEID(name)` maps a role to its index in a fixed
47-name list. That list is the common set above, in the order given by
`kRetailSchemeNames` in `pc/src/gm_run.cpp`.

### Per-screen schemes

Each level's `screenData` entry carries a `colourSchemeID` (see
[level.md](level.md)). When a screen becomes current, `Main.gm` calls
`COLOURSCHEME_SetColourScheme(screen.colourSchemeID, true)` and rebuilds that
screen's draw lists. The editor's `changeColourScheme` writes the new ID back
to `screenData`.

## Exported palettes

`ss_assets palette export OUTDIR` writes the palettes for every scheme:

- `schemes/<N>/<pair>.gpl` and `.ase`: the 16-entry runtime palette for one
  role pair of scheme *N*, built from `<pair>_fill` and `<pair>_out`, for
  example `schemes/5/creature.ase`. Alpha is only in the `.ase` file, because
  GIMP palettes have no alpha.
- `authoring.gpl/.ase`: the template above.
- `schemes.json`: every scheme's role → RGB map (0–255 bytes, converted as
  above), plus the colours outside the numbered schemes under `named`.

The `.ase` files are minimal Aseprite documents (a 16×16 indexed canvas
carrying the palette); open them, or load them with Palette > Load Palette.
`ss_assets palette show N [--pair ROLE]` prints the ramps without writing
files, and `ss_assets fsa export --scheme N --pair ROLE` writes frames that
already use a scheme's palette.

Retail colour data is not committed; generate the exports locally from your
own archive.
