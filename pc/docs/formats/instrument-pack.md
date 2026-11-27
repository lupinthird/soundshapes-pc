# Instrument packs: adding new note blocks

A Sound Shapes instrument is an entity type: a GameMonkey script that wraps
one of the retail base plants and points it at a folder of samples. The PC
host can load new ones from an `--assets` overlay directory without changing
any retail file in the archives. This page describes everything such a pack
must provide. [audio.md](audio.md) covers the sample formats and pitch rules.

## Overlay layout

For an instrument type `Platformer_EntityPacks_Mods_MyBass`:

```
overlay/
  Platformer/EntityPacks/Mods/MyBass.gm                  entity script
  Platformer/sounds/multisampled/mods_mybass/C2V1.wav    samples
  Platformer/sounds/multisampled/mods_mybass/C3V1.wav
  Platformer/images/EntityMenu/Icons/Platformer_EntityPacks_Mods_MyBass.png
  PS3_Platformer/images/EntityMenu/Icons/Platformer_EntityPacks_Mods_MyBass.png
  Platformer/EntityMenuContents_AddedAll.gm              menu wrapper (optional)
  Platformer/Mods/MenuAdditions.gm                       generated menu data
```

Run with `gm_run --assets overlay`. Overlay files override archive files with
the same path, and the instrument's sample folder is listed from the overlay
as well as the archives.

## Type name and script path

The type name is the global function name, and it decides where the script
lives. When a level or menu names a type whose global is not yet defined, the
engine loads `MakeGMScriptFilename(type)`: every `_` becomes `/` and `.gm` is
appended. So:

- Use only letters and digits within each name part; underscores are path
  separators.
- `Platformer_EntityPacks_Mods_MyBass` → `Platformer/EntityPacks/Mods/MyBass.gm`.
- Keep the `Platformer_EntityPacks_` prefix. A `Mods_` part keeps new types
  away from retail names.

## The entity script

This follows the retail `HillsBass.gm` pattern:

```
GameMonkeyScript.loadScript("Platformer/EntityPacks/BaseBassPlant.gm");

global Platformer_EntityPacks_Mods_MyBass_GetSoundPreview = function() {
    return Platformer_EntityPacks_BaseNotePlant_GetSoundPreview({
        constructor=function() {
            this.setEntityType("Platformer_EntityPacks_Mods_MyBass");
            this.setSoundFile(GetSoundPath() + "multisampled/mods_mybass");
        },
    });
};

global Platformer_EntityPacks_Mods_MyBass = function(_e) {
    local retval = Platformer_EntityPacks_BaseBassPlant(_e);
    retval.specificConstructor = function() {
        this.soundFileDirName = "bass";
        this.instrumentPath = GetSoundPath() + "multisampled/mods_mybass";
    };
    return retval;
};
```

- `GetSoundPath()` returns `"Platformer/sounds/"`.
- `<Type>_GetSoundPreview` is the editor's preview sound when the item is
  highlighted (`TouchEditProcessBase.gm` looks it up by name).
- `specificConstructor` runs at the end of the base plant's constructor. It
  must set `instrumentPath`, which the base turns into
  `INSTRUMENT(instrumentPath)`.
- `createNoteGraphic` is optional; the base supplies a default explosion.

### Base plants

Each base sets `instrumentType`, which selects the note-block and explosion
art, and `baseMixerID`:

| Script | `instrumentType` | `baseMixerID` |
| --- | --- | --- |
| `BaseBassPlant.gm` | `Bass` | `MIXER_BASS_ID_START` (1000) |
| `BaseKickPlant.gm` | `Kick` | `MIXER_KICK_ID_START` (2000) |
| `BaseSnarePlant.gm` | `Snare` | `MIXER_SNARE_ID_START` (3000) |
| `BasePercussionPlant.gm` | `Percussion` | `MIXER_PERCUSSION_ID_START` (4000) |
| `BaseShortMelodyPlant.gm` | `ShortMelody` | `MIXER_SHORT_MELODY_ID_START` (5000) |
| `BaseLongMelodyPlant.gm` | `LongMelody` | `MIXER_LONG_MELODY_ID_START` (6000) |
| `BaseTexturalPlant.gm` | `Textural` | `MIXER_TEXTURAL_ID_START` (7000) |
| `BaseChordPlant.gm` | `Chord` | 0 (base default) |
| `BaseCymbalPlant.gm` | (base default) | 0 (base default) |

The ID constants are native globals. Bass plants also stop other visible
voices of the same type that are playing on a different step, so a bass line
is monophonic. Pitch is used by default; retail drum types such as `HillsKick`
override it with `retval.isIgnoringPitch = function() { return true; };`,
which switches to a fixed drum mapping.

## Samples

Put the samples in the folder named by `instrumentPath`, named
`<Note>[s]<Octave>V<Velocity>.wav` after the pitch actually recorded
(`C4V1.wav` is middle-C-ish note number 48). Retail instruments use 16-bit PCM
WAV at 44.1 or 48 kHz, mono or stereo. The rules for choosing roots and
velocity layers are in [audio.md](audio.md#instruments).

## Mixer settings (optional)

On the PC host, a type without mixer data plays at volume 1, centred, with
gate 0 (each sample plays to its end). Retail `maxVol` values have a median near 0.6, so
set values explicitly. The entity's mixer ID is
`ENTITY_GetMixerIDFromType(ENTITY_GetType(type))`, which is
`MIXER_AUTO_ID_START` (1000000) plus the type index. Channel 0 is gameplay and
channel 99 is the editor preview. Two ways:

- **From the script.** At load time, call
  ```
  ENTITYBASE_SetMixerData(MIXER_AUTO_ID_START + ENTITY_GetType("Platformer_EntityPacks_Mods_MyBass"),
                          0, gateSteps, gateStepsRand, minPan, maxPan, minVol, maxVol);
  ```
  and repeat for channel 99. Startup's `Platformer_Mixer_Init` clears the
  mixer before any level script loads, so these values persist. The
  developer mixer screen re-runs that init, which clears them.
- **In `mixer.dat`.** The file is read as a whole, so an overlay must contain
  the full retail file with a new `<tableElement key="TypeName">` appended
  (see [audio.md](audio.md#mixer-data-platformermixerdat)). Generate it from
  your own archive; do not distribute the retail file.

## Editor menu (optional)

Placed blocks work without a menu entry, for example in a hand-edited level
(see [level.md](level.md)). To pick the instrument in the editor, it must
appear in `getEntityMenu()`.

On the PS3 identity the host reports, `Platformer/EntityMenuContents.gm`
loads `Platformer/EntityMenuContents_AddedAll.gm`, which defines
`getEntityMenu`. `HelpScreen.gm` reloads that same file directly, and
`loadScript` re-runs a file every time, so a mod must override
`EntityMenuContents_AddedAll.gm` itself. `ss_assets instrument new` writes an
overlay copy of the retail file that loads `Platformer/Mods/MenuAdditions.gm`.
The generated addition script wraps the existing `getEntityMenu` and appends
one section for each mod group:

```
// The generated MenuAdditions.gm contents are equivalent to:
global SSMOD_RetailGetEntityMenu = getEntityMenu;
global getEntityMenu = function() {
    local menu = SSMOD_RetailGetEntityMenu();
    local notes = menu.pages[0];                 // pages: Notes, Terrain, Objects, Decorations, Colours
    notes.sections[tableCount(notes.sections)] = {
        sectionName = "My Sounds",
        albumName = "My Sounds",
        items = {
            { label="MyBass", type="createEntity",
              entityType="Platformer_EntityPacks_Mods_MyBass", useMultiColourIcon=1 },
        },
    };
    return menu;
};
```

Leave the Colours page last: `getUnpurchasedColourSchemeList` assumes it is.
Do not set `dlcID` on mod sections; sections with a `dlcID` are hidden unless
that DLC is owned.

To generate the overlay menu from all tagged mod scripts again, run
`ss_assets instrument menu OVERLAY`. If no scripts remain, the generated menu
files are removed.

### Icon

The toolbox cell loads `Platformer/images/EntityMenu/Icons/<type>.png`.
`FILE_IsExists` tries the `PS3_` path first, so supply both:

- `PS3_Platformer/images/EntityMenu/Icons/<type>.png`, 174 × 174 RGBA;
- `Platformer/images/EntityMenu/Icons/<type>.png`, 87 × 87 RGBA.

Without an icon the cell falls back to the item's `image` (under
`Platformer/images/menu/`) and its `label`.

## `ss_assets` generator

Build the tool with `make -C pc ss_assets`. A minimal example is:

```sh
pc/build/ss_assets instrument new mods/MyBass --kind bass --samples samples/MyBass \
  --label "My Bass" --section "My Sounds"
pc/build/gm_run --assets mods/MyBass
```

`samples/MyBass` contains one or more `<Note>V<Velocity>.wav` files. The tool
normalizes them to 16-bit 44.1/48 kHz WAV, generates the entity script, copies
the matching retail icon into both resolutions, sets gameplay and editor mixer
channels from the related retail instrument, and updates the overlay menu.
Use `--root C4` when supplying one arbitrarily named WAV, `--icon PNG` for a
custom icon, `--volume` or `--gate` to override mixer values, and `--force` to
replace a generated pack. `ss_assets instrument list OVERLAY` lists mod items.
The tool only writes under the chosen overlay; retail scripts and archives are
not modified.

## Performance cost (optional)

`Platformer/EntityCosts.gm` sets `ENTITY_COSTS[type]` and
`GLOBAL_ENTITY_COSTS[type]` for each retail note type. Main's level-cost meter
skips types without an entry. To count the instrument like a retail note, set
them in the entity script. The retail cost names are locals of
`EntityCosts.gm`, so use their values:

```
ENTITY_COSTS["Platformer_EntityPacks_Mods_MyBass"] =
    { perfCostFirst=2.0, perfCostAddit=1.5 };
GLOBAL_ENTITY_COSTS["Platformer_EntityPacks_Mods_MyBass"] = 0.05;
```

## Levels that use the instrument

A level stores each block as `{ "entType": "Platformer_EntityPacks_Mods_MyBass",
"uid": …, "posX": …, "posY": …, … }`. Such a level opens only where the
overlay is mounted; the PS3 game and hosts without the overlay cannot load the
type.
