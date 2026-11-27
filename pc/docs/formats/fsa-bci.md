# FSA animation containers and BCI images

Sound Shapes stores sprite animations as `.fsa` files. Each one is a small
archive of frames. A frame is usually a `BCI ` image (`BCIImageFormat` in
`EBOOT.elf`) and occasionally an embedded PNG. Retail copies sit under
`Platformer/` and `PS3_Platformer/`; see [Asset pairs](#asset-pairs-and-scale).

This document is based on these sources:
- A census of all 3,071 FSAs (33,709 frames) in `game_data.psarc` and the
  patch archive.
- `BCIImageFormat::load` in the ELF.
- The `Palette4bTrans_f` fragment program.

An encoder following this document reproduces every retail BCI byte for byte;
see [Exact round-trip](#exact-round-trip).

All multi-byte fields are **little-endian**, even though the PS3 is big-endian.
The loader byte-swaps them with `0x105a4`.

## FSA container

| Offset | Size | Meaning |
| --- | --- | --- |
| 0x00 | 4 | Magic `A7 F5 BF 00` |
| 0x04 | 4 | `01 00 80 00` in every retail file. Probably u16 version 1 and u16 directory-entry size 128. Write it unchanged. |
| 0x08 | 4 | u32 frame count *N* |
| 0x0C | 52 | Zero |
| 0x40 | 128 × *N* | Frame directory |
| 0x40 + 128·*N* | … | Payload: frame blobs, back to back |

Each directory entry:

| Offset | Size | Meaning |
| --- | --- | --- |
| 0 | 4 | u32 offset of the frame blob, relative to the start of the payload |
| 4 | 4 | u32 blob length |
| 8 | 4 | Zero in every retail file |
| 12 | 116 | NUL-terminated name, zero-padded. Ends in `.bci` or `.png`. |

In retail files the blobs are contiguous and in directory order. There is no
padding: the payload size equals the sum of the lengths. Frame order is
directory order, and names are labels only (for example
`02b_smokestack_idle0003.bci`). Playback timing is not stored in the file; see
[animation.md](animation.md).

## BCI image

| Offset | Size | Meaning |
| --- | --- | --- |
| 0 | 4 | ASCII `BCI ` |
| 4 | 2 | u16 **W**, the row stride in bytes. The image is 2·W pixels wide. |
| 6 | 2 | u16 **H**, the row count |
| 8 | 4 | u32 decoded byte count. Normally W·H; the loader allocates exactly this many bytes. |
| 12 | 4 | u32 flags. Bit 0 set means the data is RLE-compressed; clear means raw. |
| 16 | … | Pixel data |

The loader stores W and H as the texture size and tags the texture with
format 2, a 4-bit indexed type.

### Pixels: 4 bits per pixel, row-major

The decoded data is H rows of W bytes, top row first, with no padding. Each
byte holds **two horizontal pixels**:

- Low nibble: the left (even) pixel.
- High nibble: the right (odd) pixel.

Each nibble is a palette **role** from 0 to 15; see [palettes.md](palettes.md).
Role 0 is transparent.

`Palette4bTrans_f` confirms this layout. It samples the byte at the texel,
selects `byte >> 4` when `trunc(u · 2W)` is odd and `byte & 15` otherwise,
and discards role 0. A sprite stored as W×H bytes is therefore a 2W×H image.
For example, `02b_smokestack_idle0000.bci` has W = 82, H = 230 and draws as a
164×230 chimney.

> Older notes (and the comments in `fsa.cpp` before this document) described
> offset 4 as a u8 height and the data as column-major and rotated. The host's
> column→row, quarter-turn and mirror steps cancel out to the plain row-major
> layout above.
>
> The host's CPU preview path `applyIndexedPalette` averages the two nibbles
> into one W-wide pixel. That is only a preview approximation. The GPU path
> matches the PS3.

### Raw frames (flags = 0)

The decoded bytes follow the header directly. The loader copies *count* bytes.
Retail files use this for 227 frames, mostly lyric and patch art.

### RLE frames (flags bit 0 = 1)

The data is a sequence of runs:

```
run   := value:u8 count:u8                 ; count in 1..254: repeat value count times
       | value:u8 0xFF multiplier:u8       ; repeat value 255·multiplier times
```

The loader keeps reading runs while its input offset is below `blobLength − 16`.
It does not use *count* to stop. Retail files never contain a count of 0 or a
multiplier of 0.

The retail encoder splits each maximal run of length L like this:

```
while L >= 255:
    m = min(L / 255, 255)          ; integer division
    emit value, 0xFF, m ;  L -= 255·m
if L > 0:
    emit value, L
```

Runs never continue from one row to the next unless the bytes are equal. The
encoder simply works on the flattened byte stream. A run of 255·m can therefore
cross row boundaries.

### Outliers to preserve

Two frames in the base archive's unused `SchemeMockUp/BeckFsas/` mock-up
folder break the rules above. The `HappyAfricaLyrics` copies of the same
frames, which the game loads, are regular.

| File | Frame | Oddity |
| --- | --- | --- |
| `07e_verse_1_3_the.fsa` | W=29, H=36 (58×36 px), RLE | *count* is 1062, not 1044. The RLE stream decodes to 1062 bytes; the last 18 are past the image. |
| `07e_verse_1_4_night.fsa` | W=46, H=37 (92×37 px), raw | *count* is 1720, not 1702. The blob has 18 extra bytes. |

Tools must store *count* and any bytes past W·H instead of recomputing them.
The `ss_assets` sidecar records these values. The host's `parseFsa` rejects
the raw frame (its size checks expect *count* = W·H), which is harmless
because nothing loads it.

## PNG frames

There are 216 retail frames that are complete PNG files, named `*.png` in the
directory, instead of BCI.

- 201 of them are 8-bit indexed PNGs in
  `Platformer/EntityPacks/CraigSauce/computers` (the Craig2 computers). Their
  palette indices below 16 use the same roles as BCI, so schemes recolour
  them.
- 15 are RGB PNGs in `Platformer/extFont` (controller icons).

The PNG's own IHDR size is the frame size. Do not apply the 2W rule to PNG
frames.

## Asset pairs and scale

`PS3_Platformer/<path>.fsa` is the console art. `Platformer/<path>.fsa` is
the original, lower-resolution copy. Of 765 PS3 FSAs, 738 have a `Platformer/`
twin, and the frame sizes are about 2× (692 exactly 2×, the rest rounded
within ±0.1). The engine opens the `PS3_` path first and applies a resize
factor of 0.5, so both copies draw at the same world size. The host does the
same in `resolveTextureAssetPath`.

A mod only needs the `PS3_` copy, drawn at twice the target size. Supplying
only the `Platformer/` copy also works, at lower detail.

## Exact round-trip

To round-trip a retail FSA byte for byte:

- Keep the header word at 0x04, the directory's third u32, each name, and the
  frame order.
- Re-lay the payload contiguously.
- For BCI frames, keep W, H, *count*, the flags and any bytes past the
  decoded image, and re-encode RLE with the split rule above.
- Write PNG frames back unchanged.

With these rules, `ss_assets fsa roundtrip` reproduces every retail frame byte
for byte. The 18 overlong-*count* bytes are stored in the sidecar.
