# Sound Shapes tools

This directory contains asset-editing tools and PS3/PC compatibility-analysis
utilities. Run the commands below from the repository root. Retail inputs must
come from your own copy of the game; do not commit extracted assets or retail
GameMonkey scripts.

| Tool | Purpose |
| --- | --- |
| `aseprite/soundshapes/` | Import, edit and export BCI/FSA animation art in Aseprite. |
| `ss_assets/` | Source for the command-line asset inspector, converter and instrument generator. |
| `make_overlay_patches.sh` | Regenerate distributable PC-only script patches from a local overlay. |
| `ps3_native_inventory.py` | Find candidate native registrations in the PS3 executable. |
| `elf_audit/` | Compare the PS3 native API with the PC host and retail script usage. |

## Build and asset locations

Build the asset CLI with:

```sh
make -C pc ss_assets
pc/build/ss_assets --help
```

For CMake and platform-specific dependencies, see
[building.md](../docs/building.md). Examples here use the Make output directory
`pc/build`; substitute your CMake build directory when appropriate.
`pc/tools/ss_assets` contains sources, not the executable.

Commands that read game assets accept a filesystem path or a path relative to
the archive root, such as `Platformer/levels/campaignTutorial.json.z`. An
existing disk file is read directly. Archive discovery normally finds
`gamedata/NPUA80543/USRDIR/game_data.psarc` and its sibling
`patch_data<N>.psarc` archives (001, 002, …); use `--psarc PATH`, `--patch PATH`, or repeatable
`--assets DIR` overrides for other locations. `SS_PSARC` can also select the
base archive.

Keep modifications in a separate asset overlay and run
`pc/build/gm_run --assets mods/MyArt` to use it. Files in that directory must
retain their archive-relative paths. There is no need to overwrite a retail
archive. The host prefers `PS3_Platformer` art over its `Platformer` twin;
see [asset pairs and scale](../docs/formats/fsa-bci.md#asset-pairs-and-scale).

## Aseprite extension: importing and exporting FSA animations

### Package and install

The extension needs Aseprite with Lua scripting and the
`plugin:newFileFormat` API. Packaging requires a POSIX shell and Python 3;
the extension itself does not need `ss_assets` or Python at runtime.

```sh
sh pc/tools/aseprite/soundshapes/package.sh
```

This creates
`pc/tools/aseprite/soundshapes/soundshapes-assets.aseprite-extension`.
An optional argument selects a different output path:

```sh
sh pc/tools/aseprite/soundshapes/package.sh /tmp/soundshapes-assets.aseprite-extension
```

In Aseprite, open **Edit > Preferences > Extensions**, install the generated
extension and enable it. Restart Aseprite if prompted. The package includes
`plugin.lua` (Aseprite integration) and `fsa.lua` (the BCI/FSA codec).

### Extract and open an animation

The extension opens local files, not paths inside a PSARC. Use the archive
tools below to locate and extract the animation you want:

```sh
pc/build/ss_assets psarc list gamedata/NPUA80543/USRDIR/game_data.psarc
pc/build/ss_assets psarc extract gamedata/NPUA80543/USRDIR/game_data.psarc \
  work/extracted --prefix PS3_Platformer/
```

`--prefix` can be narrowed to a directory or a full filename to avoid
extracting unrelated files. If the patch archive contains the same asset,
extract its version instead.

In Aseprite, use **File > Open** on the extracted `.fsa` or standalone `.bci`.
An FSA becomes an indexed sprite with one Aseprite frame per container frame.
The animation must contain only BCI frames; FSA files containing embedded PNG
frames are not supported by this handler.

### Edit without losing palette roles

The imported layer is named
`BCI palette roles (one pixel = one art pixel)`. Each BCI byte is unpacked
into two horizontal, square pixels: the low nibble on the left and high
nibble on the right. Thus a stored W-by-H-byte frame appears as 2W-by-H
pixels; do not stretch it again.

Pixel indices **0-15 are palette roles**, not fixed RGB colours. Index 0 is
transparent. Paint using those existing indices and keep the document indexed;
do not reorder/remap the palette or convert the art to RGB. The game applies
its own colour scheme to these roles.

To preview a retail scheme, first export its palette data:

```sh
pc/build/ss_assets palette export work/palettes
pc/build/ss_assets palette show 0 --pair creature
```

Choose **File > Import > Preview Sound Shapes Scheme...**. Enter the path
to `work/palettes/schemes.json`, a scheme ID and a role pair such as
`creature` (the pair must exist in that scheme). Choose
**File > Import > Use Neutral Editing Palette** to restore the white-fill,
black-outline preview. These commands change the preview palette, not the
stored pixel indices.

### Save and use the edited FSA

Use **File > Save As** on the imported document and choose a new `.fsa`
filename (or `.bci` for a standalone BCI). Saving repacks adjacent role pixels
and preserves the imported container metadata. Keep the original as a backup.
For an intermediate working copy, use Aseprite's native `.aseprite` format,
which retains the sprite metadata needed for subsequent FSA export.

Export restrictions:

- Keep the original frame count and order.
- Keep each cel at `(0, 0)` with its imported width and height, even when
  different frames have different sizes. Do not trim or move cels.
- Keep the imported BCI layer's name. Merge any extra art layers into it
  before exporting; hidden layers containing art also prevent export.
- Keep indices within 0-15 and preserve the imported document's metadata.
  An arbitrary new sprite or a PNG opened as a new document cannot be saved
  as an FSA by this extension.

The imported 30 fps duration is only an editing preview. FSA files do not
store playback timing, so changing Aseprite frame durations does not change
in-game timing. Older documents made with the packed-byte extension remain
exportable, but new imports use the square-pixel layout.

Put the result under the same archive-relative path in your overlay, for
example `mods/MyArt/PS3_Platformer/.../animation.fsa`, then launch:

```sh
pc/build/gm_run --assets mods/MyArt
```

See [FSA/BCI](../docs/formats/fsa-bci.md),
[palettes](../docs/formats/palettes.md) and
[animation playback](../docs/formats/animation.md) for format and runtime details.

## `ss_assets`: command-line asset workflows

Run `pc/build/ss_assets COMMAND` without an action to print that command's
syntax and options. The filenames below are examples; substitute your inputs.

### Animation frames and palettes

```sh
pc/build/ss_assets fsa info work/animation.fsa
pc/build/ss_assets fsa export work/animation.fsa work/frames
pc/build/ss_assets fsa import work/frames work/edited.fsa
pc/build/ss_assets fsa roundtrip work/animation.fsa
pc/build/ss_assets fsa roundtrip --all
```

`export` writes role-indexed PNG frames and `frames.json`. Keep the sidecar
and frame names together, preserve the role indices when editing BCI-derived
PNGs, then use `import` to rebuild. Unlike the Aseprite handler, this route
supports containers with embedded PNG frames by preserving those frames
unchanged. `roundtrip` re-encodes and compares bytes; `--all` checks every FSA
in the archives, rather than testing how your edits look in-game.

`fsa export` accepts `--scheme N --pair ROLE`, or
`--fill RRGGBB --outline RRGGBB`, to choose a preview without changing indices.
`palette export DIR` writes `schemes.json`, authoring `.gpl`/`.ase` palettes
and per-scheme fill/outline ramps. `palette show N --pair ROLE` prints a
scheme's colours. Both palette actions accept `--colours PATH` to select a
different `colours.dat`.

### Audio

```sh
pc/build/ss_assets audio info work/sample.wav work/sample.vag
pc/build/ss_assets audio decode work/sample.vag work/decoded.wav
pc/build/ss_assets audio normalize work/input.wav work/normalized.wav \
  --rate 48000 --mono --peak -1
pc/build/ss_assets audio encode work/normalized.wav work/output.vag --name MySample
```

`info` inspects WAV chunks or VAG headers. `decode` converts mono/stereo
VAG and HE-VAG to 16-bit PCM WAV. `normalize` converts PCM/float WAV to
16-bit PCM at 44.1 or 48 kHz; `--peak -1` scales the peak to -1 dBFS.
`encode` produces PS-ADPCM VAG, not an HE-VAG encoder; it is for external
tools, not the game's instrument playback. Use WAV for instrument samples.
See [audio.md](../docs/formats/audio.md).

### Custom instruments

```sh
pc/build/ss_assets instrument new mods/MySounds MyBass --kind bass \
  --samples samples/MyBass --label "My Bass" --section "My Sounds"
pc/build/ss_assets instrument list mods/MySounds
pc/build/ss_assets instrument menu mods/MySounds
pc/build/gm_run --assets mods/MySounds
```

Supply WAV files named like `C3V1.wav` or `Fs3V2.wav`, or one arbitrarily
named WAV with `--root C4`. Kinds are `bass`, `kick`, `snare`, `percussion`,
`shortmelody`, `longmelody`, `textural` and `chord`.

`new` normalizes samples, creates a PC-only entity, supplies icons and mixer
settings from retail data, and updates the editor menu. `--icon`, `--volume`,
`--gate`, `--fixed-pitch`/`--pitched` and `--force` customize generation.
`list` lists the overlay's instruments; `menu` regenerates its menu from
tagged mod scripts. Generated overlays can contain retail-derived files:
do not commit or redistribute those files. See
[instrument-pack.md](../docs/formats/instrument-pack.md) for the full contract.

### Levels

```sh
pc/build/ss_assets level unpack Platformer/levels/campaignTutorial.json.z work/level.json
pc/build/ss_assets level validate work/level.json --assets mods/MySounds
pc/build/ss_assets level pack work/level.json work/level.json.z
```

`unpack` inflates and pretty-prints JSON; add `--raw` for the stored text
unchanged. `validate` checks structure, UIDs, links, colour schemes and entity
scripts, including those in supplied overlays. `pack` validates and
zlib-compresses JSON; `--compact` minimizes whitespace and `--no-validate`
explicitly bypasses validation. See [level.md](../docs/formats/level.md).

### PSARC archives

```sh
pc/build/ss_assets psarc list gamedata/NPUA80543/USRDIR/game_data.psarc --long
pc/build/ss_assets psarc extract gamedata/NPUA80543/USRDIR/game_data.psarc \
  work/extracted --prefix Platformer/levels/
pc/build/ss_assets psarc pack work/my-assets work/custom.psarc
```

`list --long` includes entry details, `extract --prefix` filters paths, and
`pack` creates an archive from a directory. Add `--store` to disable block
compression. Packing verifies the result through the host VFS. Prefer
directory overlays for routine mod testing. The separate `psarc_extract`
executable used by the audit tools is built with `make -C pc psarc_extract`.
See [psarc.md](../docs/formats/psarc.md) and the
[format index](../docs/formats/README.md).

## PC-only script patch maintenance

`make_overlay_patches.sh` is a maintainer utility, not an animation tool.
Compatibility behavior normally belongs in C++ natives, VM support or the
host bridge; do not edit scripts inside the retail archives.

For an intentional PC-only script addition, run `gm_run` once to generate the
local, git-ignored `pc/overlay` from the existing patches. Make the PC-only
overlay edits there, then regenerate:

```sh
bash pc/tools/make_overlay_patches.sh
# Optional explicit archive directory and asset-tool executable:
bash pc/tools/make_overlay_patches.sh gamedata/NPUA80543/USRDIR pc/build/ss_assets
```

Requires built `ss_assets`, Bash, GNU `diff`, `sha256sum` and Python 3.
The tool compares overlay `.gm` files with patch-first retail originals,
verifies each `diff -e` patch reproduces the edited file, and replaces
`pc/patches` with patches plus a SHA-256 manifest. Review that diff and commit
only the patches/manifest, never retail scripts or modified copies.

## PS3 native API investigation

These are developer analysis utilities, not required for asset editing.
They read your decrypted, big-endian PowerPC64 `EBOOT.elf`; an encrypted
`EBOOT.BIN` is not a substitute.

### Quick native inventory

```sh
python3 pc/tools/ps3_native_inventory.py \
  gamedata/NPUA80543/USRDIR/EBOOT.elf > /tmp/ss-natives.csv
python3 pc/tools/ps3_native_inventory.py \
  gamedata/NPUA80543/USRDIR/EBOOT.elf --name '^(PHYSICS|DRAW)'
```

Uses Python 3's standard library. Outputs CSV containing registration-table,
record, descriptor and code addresses, flags, and lexical host candidates.
`--host FILE` selects a host source other than `pc/src/gm_run.cpp`;
`--minimum-run N` changes the default requirement of two adjacent records.
Singletons can be missed, and name-only host matches do **not** prove API
coverage or matching behavior.

### Full ELF/host audit

Build `gm_run` and `psarc_extract`, and have Python 3, `llvm-objdump` with
PPC64 support, the base/patch archives and `EBOOT.elf` available:

```sh
make -C pc gm_run psarc_extract
sh pc/tools/elf_audit/run_audit.sh /tmp/ss_elfaudit
```

The optional work directory defaults to `/tmp/ss_elfaudit`. The driver
extracts both archives, annotates the executable, recovers registrations and
constants, obtains fresh host data with `gm_run --dump-api`, and writes
reports under `WORKDIR/out/`:

| Output | Contents |
| --- | --- |
| `diff.md` / `diff.json` | Human-readable gaps / complete comparison inventory. |
| `elf_api.json` | Recovered ELF types, globals and values. |
| `host_bindings.json` | Host methods, receivers and suspected stubs. |
| `script_usage.json` | Retail script references. |

The driver coordinates these scripts; its source shows their positional
arguments if you need to run an individual stage:

| Script | Purpose |
| --- | --- |
| `disasm.py` | Disassemble PPC64 code and annotate string references. |
| `bindings.py` | Recover registration tables and their owners. |
| `constants.py` | Recover values assigned to globals and tables. |
| `floats.py` | Resolve floating-point literal loads for engine investigation. |
| `audit.py` | Join ELF, host and script evidence into reports. |

Extracted directories and annotated disassembly are reused when present.
Use a fresh work directory after changing the retail inputs. Host data is
regenerated on every run. Results are heuristic, not proof of gameplay parity;
see [ps3-parity.md](../docs/ps3-parity.md) for receiver matching and other caveats.
