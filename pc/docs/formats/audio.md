# Audio: WAV, VAG, instruments and mixer data

This page covers the sample files Sound Shapes ships, how instruments choose
and pitch them, and the per-entity mixer data. The retail engine uses FMOD 4,
which has WAV and software-VAG codecs. The PC host decodes samples in
`pc/src/audio.cpp` and mixes them at 48 kHz.

## WAV

All shipped sample audio is RIFF/WAVE PCM. Census of the base and patch
archives:

| Layout | Count |
| --- | --- |
| stereo 48 kHz 16-bit | 841 |
| stereo 44.1 kHz 16-bit | 620 |
| mono 44.1 kHz 16-bit | 294 |
| mono 48 kHz 16-bit | 68 |
| stereo 48 kHz 24-bit | 1 |

Chunk orders:

| Chunks after `RIFF....WAVE` | Count |
| --- | --- |
| `fmt `, `FLLR`, `data` | 1,799 |
| `fmt `, `data` | 22 |
| `LIST`, `DISP`, ... | 2 |
| `bext`, `junk`, ... | 1 |

- **`FLLR`** is a zero-filled padding chunk written by the authoring tool. In
  the files sampled it is 4,044 bytes at offset 36. That places the `data`
  payload at byte 4096. It carries no information; readers must skip unknown
  chunks by length, rounding odd lengths up to an even boundary.
- No file has a `smpl` chunk. Loop points are not stored in the samples;
  looping is requested at play time (see *Voices* below).
- Almost all samples live under `Platformer/sounds/`. There are 34 under
  `Platformer/levels/` and a few loose files at the archive root (for example
  `CRASH5.WAV`).

**Host support.** `decodeWav` accepts PCM 8-bit, PCM 16-bit and IEEE float
32-bit, any channel count and any rate. It downmixes to mono and the mixer
resamples to the output rate. 24-bit PCM is not decoded (the one retail 24-bit
file plays as silence). For new content, write **16-bit PCM, 44.1 or 48 kHz,
mono or stereo**. Stereo is currently heard as mono on the PC host.
`ss_assets audio normalize` converts any other WAV to this layout.

## VAG (HE-VAG)

Eighteen `.vag` files ship, all in `Platformer/levels/`. No retail script or
level references them. They are rendered level previews kept alongside the
level's `.wav` (see *Level audio* below).

Header (48 bytes, **big-endian**):

| Offset | Size | Field |
| --- | --- | --- |
| 0x00 | 4 | magic `VAGp` |
| 0x04 | 4 | version, always `0x00020001` (HE-VAG) |
| 0x08 | 4 | reserved (0) |
| 0x0C | 4 | data size in bytes (file size − 48) |
| 0x10 | 4 | sample rate (44,100 in every retail file) |
| 0x14 | 10 | reserved (0) |
| 0x1E | 1 | channel count: 0 for mono, 2 for stereo |
| 0x1F | 1 | reserved (0) |
| 0x20 | 16 | name, NUL-padded, truncated to 16 bytes |

Version `0x00020001` (like `0x00030000`) denotes **HE-VAG**. This is the PS
Vita's extension of PS-ADPCM, with 128 four-tap predictors instead of five
two-tap ones. The body is 16-byte frames, each decoding to 28 samples:

- Byte 0: low nibble is the shift (0–12). High nibble is predictor bits 0–3.
- Byte 1: high nibble is predictor bits 4–7. Low nibble is the flags.
  - Predictor index = `(b0 >> 4) | (b1 & 0xF0)`.
  - Shift = `b0 & 0xF`.
  - Flag = `b1 & 0xF`.
- Bytes 2–15: 28 signed 4-bit residuals, low nibble first.
- Sample = `((residual << 12) >> shift) + (int)(h1·k0 + h2·k1 + h3·k2 + h4·k3)`.
  - `h1` is the previous sample.
  - The history keeps the unclamped value; only the output is clamped to 16
    bits.
- Predictor rows 0–4 are the classic PS-ADPCM coefficients `{0,0},
  {60/64,0}, {115/64,−52/64}, {98/64,−55/64}, {122/64,−60/64}`, with `k2` and
  `k3` set to 0. A stream that uses only those rows is therefore also a valid
  standard VAG.
- The full 128-row table is in `pc/tools/ss_assets/hevag_table.inc`. It was
  derived from vgmstream's `psv_decoder.c`, and the licence notice is in that
  file.

**Framing.** Each channel's stream is laid out as follows:

1. An all-zero frame, so decoded output begins with 28 silent samples.
2. The data frames. The **last data frame** has flag 1.
3. A terminator frame, `00 07 77 77 … 77`.

**Variants.** A level preview `X` ships as up to four files:

| File | Contents |
| --- | --- |
| `X-L.vag` | left channel, mono |
| `X-R.vag` | right channel, mono |
| `X-LR.vag` | stereo, byte 0x1E = 2 |
| `X.vag` | identical to `X-LR.vag` when the stereo set exists; otherwise mono |

Stereo VAG data interleaves **one 16-byte frame per channel**: frames
0, 2, 4, … are exactly the bytes of `X-L.vag`, and frames 1, 3, 5, … are
exactly `X-R.vag`, including each channel's zero and terminator frames. The
data size field counts both channels.

**Host support.** `decodeVag` reads the rate from 0x10 and decodes a single
mono stream. It also accepts a headerless stream (16 zero bytes, then frames).

- It knows only predictors 0–4 and treats any other index as 0, so **retail
  HE-VAG files decode wrongly** on the host. They come out loud and distorted.
- It does not de-interleave stereo, so a stereo file decodes as one channel at
  double length.

Nothing the game plays needs VAG, so this is documented rather than fixed.
`ss_assets audio decode` implements the full HE-VAG decoder. `ss_assets audio
encode` writes the retail framing and version, using only predictors 0–4,
which the host and any standard PS-ADPCM decoder read correctly.

## Tools

`ss_assets audio` (build with `make -C pc ss_assets`):

| Command | Purpose |
| --- | --- |
| `info FILE...` | WAV format and chunk list, or VAG header; plus what the PC host's decoder produces |
| `decode IN.vag OUT.wav` | HE-VAG/VAG, mono or stereo, to 16-bit WAV |
| `encode IN.wav OUT.vag [--name N]` | mono/stereo WAV to retail-framed VAG |
| `normalize IN.wav OUT.wav [--rate 44100\|48000] [--mono] [--peak DBFS]` | any PCM 8/16/24/32 or float WAV to 16-bit PCM at 44.1/48 kHz |

- `normalize` keeps a 44.1 or 48 kHz input rate; otherwise it resamples to
  48 kHz with a windowed-sinc filter.
- Inputs with more than two channels are downmixed to mono.
- `--peak -1` scales the loudest sample to −1 dBFS.
- Files may be disk paths or archive paths (`--psarc`, `--patch`, `--assets`).

Measured on the retail `vic2` set, encode → decode gives about 38 dB SNR
against the HE-VAG decode, aligned for the 28-sample lead-in. A synthetic tone
mix gives about 46 dB.

## Level audio

Each campaign level folder contains a short stereo `<level>.wav` (roughly
2–9 seconds; for example `vic2.wav` is 4.17 s at 48 kHz). A few levels also
have the VAG set above. Neither the scripts nor the ELF's string table
reference these files by name, and the host never loads them. They are
authoring by-products (rendered song previews), not runtime data. A modded
level does not need them.

Two other files sit beside each level:

- `<level>.png`: the 640×360 level screenshot (see `images.md`).
- `<level>.jef`: optional. The editor saves this "event script" next to a
  user level with `Audio.saveScriptToFile`, and the ELF handles `%s.png`,
  `%s.json.z` and `%s.jef` together when it transfers a shared level. It is a recording
  of `AUDIOMODULE` calls (play, volume, pan, gate, stop, ...), not PCM. The
  call names it may contain are listed in `pc/src/jef.hpp`.

## Instruments

Most melodic and drum note blocks use the script `INSTRUMENT(dir)` object
(`Platformer/Instrument.gm`; implemented natively on the host). An instrument
is a **folder of samples** named by root note and velocity layer:

```
<Note>[s]<Octave>V<Velocity>.wav
```

- `<Note>` is `C D E F G A B`; append `s` for sharp (`Cs`, `Ds`, `Fs`,
  `Gs`, `As`). There is no flat spelling and no `Es`/`Bs`.
- `<Octave>` is one digit, 0–7.
- `<Velocity>` is a positive integer, starting at 1.
- Examples: `C4V1.wav`, `Fs2V1.wav`, `G4V3.wav`.
- Files whose names start with `.` are ignored.

`multisampled/motownbass/` contains `C4V1.wav`, `E4V1.wav`, `G4V1.wav` and
`C5V1.wav`. There are 45 folders under `Platformer/sounds/multisampled/`, and
more under `Platformer/sounds/soundschemes/`.

### Note numbers

`NOTES_GetNoteNumber(name)` returns `octave × 12 + semitone`, so **C4 = 48**.
The globals `C0` … `B7` hold the same numbers. `BASE_NOTE` is 96 and is a
special "play at original pitch" value.

### Sample selection

For a requested note *n* and velocity *v*, `getSampleInfo(n, v)`:

1. Picks the sample with the **highest root ≤ n**. If every root is above *n*,
   it uses the lowest root and returns note C4 (unpitched).
2. Uses velocity layer *v* if `1 ≤ v ≤ highestVelocity`, otherwise layer 1.
   The file for each root is `<root>V<v>.wav`, so every root needs every
   velocity layer up to the highest one present.
3. Returns `sound` (the path) and `note = n − (root − C4)`.

If the folder has no usable samples, it returns the error sound.

### Pitch

The returned note is played relative to C4. The mixer converts with
`mixerNote = note + 12` (`BASE_NOTE` maps to 60), and the playback rate is

```
rate = 2^((mixerNote − 60) / 12) × sampleRate / outputRate
```

So a sample is heard at its own pitch when the requested note equals its root
(`n = root` → note C4 → mixer 60). Each semitone above the root speeds it up
by 2^(1/12). **Name each file after the pitch actually recorded in it.** A
sparse set (for example one root every third or fourth) works, because notes
between roots are transposed up from the root below.

The note a block requests comes from its position: the level's scale
(`scaleIndex`, `transposeValue`) maps the block's row to a note. Drum-type
blocks return true from `isIgnoringPitch` and use a fixed C-major mapping
instead, so their samples usually play near their root.

## Voices

`Audio.playSound(file, note, gateMs, pan, volume)` and the entity helpers
start a voice. Semantics that matter to content:

- **Gate.** `gateMs > 0` stops the voice after that many *output*
  milliseconds, independent of pitch, seeks or looping. 0 plays the sample to
  its end.
- **Loop.** `Audio.setVoiceLoop(voice, true)` loops the whole sample.
  `Audio.setVoiceLoopCount(voice, k)` allows *k* additional wraps.
- **Seek.** `setVoicePosition` takes source-sample milliseconds.
- Samples have no loop points of their own, so a sustained note either loops
  the entire file or relies on its length.

## Mixer data (`Platformer/mixer.dat`)

Per-entity-type volume, pan and gate. `Platformer/Mixer.gm` loads it with
`GameMonkeyScript.loadTableFromXMLFile` at startup. The file is a sequence of
GameMonkey XML table elements (there is no single root element):

```xml
<tableElement key="Platformer_EntityPacks_8bitBass">
    <tableElement key="0">
        <element key="gateSteps" value="3.133333"/>
        <element key="gateStepsRand" value="0.000000"/>
        <element key="minPan" value="0.000000"/>
        <element key="maxPan" value="0.000000"/>
        <element key="minVol" value="0.441668"/>
        <element key="maxVol" value="0.441668"/>
    </tableElement>
</tableElement>
```

- The outer key is an **entity type name**. The loader skips purely numeric
  outer keys, because numeric IDs differ between runs.
- The inner key is an integer **channel**. Note blocks use channel 0 when
  playing and channel 99 for the editor's sound preview.
- Each channel is registered with
  `ENTITYBASE_SetMixerData(MIXER_AUTO_ID_START + ENTITY_GetType(name), ...)`.
  `MIXER_AUTO_ID_START` is 1,000,000.
- At play time the gate is `int(gateSteps × msPerStep)`, the pan is uniform
  random in `[minPan, maxPan]` and the volume is uniform random in
  `[minVol, maxVol]`.
- **A type with no entry** gets volume 1, pan 0 and gate 0 (play to the end).
  A new instrument therefore works without a mixer entry, but is usually louder
  than retail ones, whose volumes are mostly 0.3–0.6.
- The base file has 258 entity-type entries; the patch archive's copy has 312.
- Root `Main.gm` calls `Platformer_Mixer_Init` during menu startup, so the
  data applies to the menu path. A direct host `--level` launch skips root
  `Main.gm`, so the host calls `Platformer_Mixer_Init` itself before starting
  `Platformer_Main`.

### XML value typing

`Mixer.gm` ignores any channel whose key is not an `int`, so typing matters.
The retail loader (TinyXML, ELF `FUN_00014cb4`/`FUN_00014bbc`) types text
with `sscanf`, and the host matches it:

- **Keys:** a key that parses as `%d` is an integer key; anything else is a
  string key. An element without a key takes the next automatic index, and an
  explicit integer key `k` moves that index to at least `k + 1`.
- **Values:** an integer if `%d` parses and equals the `%lf` value (so
  `"1.000000"` is the integer 1); otherwise a float if `%lf` parses; otherwise
  a string.
- A `<tableElement>` nests a table; `<element>` holds a scalar `value`.

`mixer.dat` is read as a whole. An overlay that adds an entry must ship a copy
of the retail file with the new entry appended (see `instrument-pack.md`).
