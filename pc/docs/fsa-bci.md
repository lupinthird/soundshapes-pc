# FSA and BCI

Sound Shapes stores sprite animation in `.fsa` files inside `game_data.psarc`. Each file is a directory of `.bci` images (`BCIImageFormat` in the PS3 executable). `Platformer/` and `PS3_Platformer/` carry parallel copies; the PS3 copies are the larger ones the console build actually draws.

## FSA container

Little-endian.

| Offset | Size | Meaning |
| --- | --- | --- |
| 0x00 | 4 | Magic `A7 F5 BF 00` |
| 0x04 | 4 | `01 00 80 00` |
| 0x08 | 4 | Frame count |
| 0x0C | 52 | Reserved, zero in the files checked |
| 0x40 | 128 × N | Frame directory |

Each directory entry:

| Offset | Size | Meaning |
| --- | --- | --- |
| 0 | 4 | Byte offset of this frame's BCI blob, relative to the payload that starts immediately after the directory |
| 4 | 4 | Byte length of that blob |
| 8 | 4 | Zero in the files checked |
| 12 | 116 | Null-terminated frame name, usually `something.bci` |

The payload length is the sum of the frame lengths. `Asteroid01.fsa` has two frames, sizes 764 and 588, and the payload is 1352 bytes.

## BCI image

| Offset | Size | Meaning |
| --- | --- | --- |
| 0 | 4 | ASCII `BCI ` |
| 4 | 1 | Height |
| 5 | 1 | Zero |
| 6 | 2 | Width |
| 8 | 4 | Width × height |
| 12 | 4 | Flags, `1` on the samples checked |
| 16 | … | Pixel stream |

Checked against `Asteroid01.fsa` (36×70, 2520 pixels), the PS3 idle-blink frame (66×132, 8712 pixels), and a pulse frame (99×198, 19602 pixels). The byte at offset 4 is the height, including when that byte is also a printable character (`$`, `B`, `c`).

The pixel stream is not zlib. A frame whose payload is raw 8-bit, raw RGBA, or 4-bit indexed is unpacked directly. Anything shorter is the game's own compressor. Those frames still allocate a texture of the declared size and fill it with an elliptical silhouette so animation playback has a handle to draw. Palette recoloring (`setTexturePaletteColour`, IDX4 in the executable) multiplies that texture at draw time.
