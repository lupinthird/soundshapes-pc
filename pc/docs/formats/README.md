# Sound Shapes asset formats and tools

These notes and tools document the formats used by the retail Sound Shapes
assets and support PC-side authoring. Build the command-line tools from the
repository root:

```sh
make -C pc ss_assets
```

`pc/build/ss_assets --help` lists the commands. Commands that read retail game
assets discover `game_data.psarc` and its patch automatically, or accept
`--psarc`, `--patch`, and `--assets` overrides.

## Format references

| Topic | Reference |
| --- | --- |
| BCI pixels and FSA animation archives | [fsa-bci.md](fsa-bci.md) |
| Animation timing, sizing and SauceBase layers | [animation.md](animation.md) |
| Runtime palette ramps and `colours.dat` | [palettes.md](palettes.md) |
| PNG conventions, indexed images and scale | [images.md](images.md) |
| WAV, HE-VAG and instrument sample selection | [audio.md](audio.md) |
| Level `.json.z`, `.xml.z` and audio-event files | [level.md](level.md) |
| PSARC archive layout | [psarc.md](psarc.md) |
| Custom note-block instruments | [instrument-pack.md](instrument-pack.md) |

## Image and animation workflow

`ss_assets fsa info FILE` inspects a BCI/FSA file. `fsa export FILE DIR`
extracts frames and a `frames.json` sidecar; BCI frames become indexed PNGs
whose pixel indices are palette roles 0–15. `fsa import DIR OUT.fsa` rebuilds
the container while preserving names, unknown fields and unchanged embedded
PNG frames. Use `fsa roundtrip --all` to check byte-exact retail encoding.

For Aseprite, package
`pc/tools/aseprite/soundshapes/package.sh` and install the generated
`.aseprite-extension` from **Edit > Preferences > Extensions**. Open a
BCI-only `.fsa` or `.bci` directly. Each indexed pixel is one 4-bit palette
role. The extension unpacks each BCI byte into its low-nibble left pixel and
high-nibble right pixel, producing a square-pixel 2W×H canvas with correct
coverage alpha. Saving repacks each adjacent pair into the original byte
layout. Preserve frame count and cel bounds when exporting. Existing working
copies created by the earlier packed-byte extension remain exportable.

To preview a retail colour scheme, run `ss_assets palette export DIR`, then
choose **File > Import > Preview Sound Shapes Scheme...** and select `DIR/schemes.json`,
the scheme ID and a fill/outline role pair such as `creature`. **Use Neutral
Editing Palette** restores a white-fill/black-outline role preview. FSA files
with embedded PNG frames are not editable by this Aseprite handler; use
`ss_assets fsa export/import`, which preserves those frames unchanged.

## Audio workflow

- `ss_assets audio info FILE` inspects WAV/VAG data.
- `ss_assets audio normalize IN.wav OUT.wav` converts to 16-bit PCM at 44.1 or
  48 kHz; add `--mono`, `--rate`, or `--peak` as needed.
- `ss_assets audio decode IN.vag OUT.wav` decodes mono or stereo HE-VAG.
- `ss_assets audio encode IN.wav OUT.vag` encodes standard PS-ADPCM-compatible
  VAG audio.
- `ss_assets instrument new OVERLAY NAME --kind bass --samples DIR` creates a
  PC-host instrument overlay from files named `<Note>V<Velocity>.wav`. Run the
  game with `pc/build/gm_run --assets OVERLAY`; see
  [instrument-pack.md](instrument-pack.md).

## Levels and archives

`ss_assets level unpack/pack` converts between `.json.z` and readable JSON.
`ss_assets psarc list/extract/pack` inspects and repacks PSARC archives.
Repacked archives are checked through the host VFS before the command succeeds.

Run the repeatable asset checks from `pc/`:

```sh
sh tools/ss_assets/tests/roundtrip.sh
sh tools/aseprite/soundshapes/tests/run.sh
```

The first requires the retail archive. To include a retail FSA in the
Aseprite round-trip smoke test, set `SS_FSA_TEST_FILE` to an extracted
BCI-only FSA. Lua codec tests need Lua 5.4; the full extension smoke test also
needs Aseprite in batch mode.
