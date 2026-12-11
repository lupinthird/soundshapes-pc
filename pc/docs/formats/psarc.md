# PSARC archives

Sound Shapes ships its assets in two PlayStation archives under
`gamedata/NPUA80543/USRDIR/`:

| File | Entries | Contents |
| --- | --- | --- |
| `game_data.psarc` | 7,708 files + manifest | Base game |
| `patch_data001.psarc` | 1,552 files + manifest | Patch; overrides base paths |

Both are PSARC version 1.4 with zlib compression and 64 KiB blocks. All
integers are **big-endian**.

## Layout

```
header (32 bytes)
TOC entries (entryCount × entrySize)
block-size table (u16 per block)
file data (manifest first, then files in TOC order)
```

### Header

| Offset | Type | Value | Meaning |
| --- | --- | --- | --- |
| 0x00 | char[4] | `PSAR` | Magic |
| 0x04 | u16 | 1 | Major version |
| 0x06 | u16 | 4 | Minor version |
| 0x08 | char[4] | `zlib` | Compression |
| 0x0C | u32 | | TOC length: header + entries + block table. File data starts here. |
| 0x10 | u32 | 30 | TOC entry size |
| 0x14 | u32 | | Entry count, including the manifest |
| 0x18 | u32 | 65536 | Block size |
| 0x1C | u32 | 0 | Archive flags (0: relative, case-sensitive paths) |

### TOC entry (30 bytes)

| Offset | Type | Meaning |
| --- | --- | --- |
| 0x00 | u8[16] | MD5 of the path exactly as written in the manifest (all zero for the manifest) |
| 0x10 | u32 | Index of the entry's first block in the block-size table |
| 0x14 | u40 | Uncompressed size |
| 0x19 | u40 | Offset of the entry's data in the archive |

### Block-size table

The table fills the rest of the TOC: `(tocLength − 32 − count × 30) / 2`
entries. Each u16 is the **stored** size of one block. Because the block size
is 65,536, which does not fit in a u16, the value 0 means a full 65,536-byte
block.

To read an entry, start at its offset and walk blocks from its first block
index until the uncompressed size is reached. For each block, let `expected`
be `min(blockSize, size − bytesSoFar)`:

- stored size < `expected`: the block is a zlib stream that inflates to
  `expected` bytes;
- otherwise: the block is stored raw.

### Manifest

Entry 0 is the manifest: the paths of entries 1 … n−1, in TOC order,
separated by `\n` with no trailing newline. Paths are relative
(`Platformer/levels/campaignTutorial.json.z`), use `/`, and keep their
original case. They are neither sorted nor case-folded. Each entry's MD5 is
over these exact bytes.

## What the retail packer did

A census of both retail archives shows a packer that differs from the common
PSARC tools, which matters when writing archives or comparing output:

- **Only the manifest is compressed.** Every other file is stored raw. Files
  whose own content is zlib (`.z` files, for example) are stored as that zlib
  stream; they are not decompressed by the archive layer.
- **Padding blocks.** About a fifth of the entries (1,638 base, 420 patch) are
  followed by extra zero-filled blocks listed in the block table. Readers must
  stop at the uncompressed size and never treat these as data.
- Entries are written in TOC order, and their offsets are not aligned to any
  boundary.

A new archive does not need to copy any of this. Standard PSARC 1.4 output
with compressed blocks is valid as long as every block obeys the
stored-size rule above.

## Host behaviour

- `Vfs::mountPsarc` and `Vfs::readEntry` (`pc/src/vfs.cpp`) read archives.
  Lookups are case-insensitive and normalize `\` to `/`.
- `readEntry` also inflates a single block whose bytes form a complete zlib
  stream, even when the stored-size rule says it is raw. This transparently
  unpacks single-block `.z` files. `Vfs::readText` inflates the file-level
  stream of larger `.z` text files. Binary `read` returns the bytes otherwise
  unchanged.
- `Vfs::mountAssets` mounts the base archive, then the patches (automatically
  found next to the base as every `patch_data<N>.psarc`, e.g. `patch_data001`
  … `patch_data006`, in ascending numeric order with no fixed limit; or given
  with repeatable `--patch`, which disables discovery), then every
  `--assets DIR`. Later mounts win, so higher-numbered patches override lower
  ones and an `--assets` directory overrides archived files without repacking.
- `pc/src/psarc_extract.cpp` (`make -C pc psarc_extract`) extracts a whole
  archive: `psarc_extract <archive.psarc> <output_dir>`. It rejects absolute
  paths and `..` components.
