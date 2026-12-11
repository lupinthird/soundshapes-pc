# Levels: `.json.z`, `.xml.z`, `.png` and `.jef`

A level is a JSON document listing screens and entities. The retail scripts
(`Platformer/Main.gm`, `Platformer/EntityBase.gm`) read and write it; the
engine adds no hidden data. Figures below come from a census of all 161 level
documents in the base and patch archives (164 `.json.z` files; the patch
replaces three base levels) (148,528 entities, 294 types).

## Files

Retail levels live in `Platformer/levels/` (the patch archive adds more and
replaces some). User levels live in save data (`myLevels/`, `offline/`). For a level
named `N`:

| File | Contents | Used by |
| --- | --- | --- |
| `N.json.z` | The level (current format) | Loading and saving |
| `N.json` | The same, uncompressed | Load fallback |
| `N.xml.z`, `N.xml` | The level in the old XML format | Load fallback for old saves |
| `N.png` | Thumbnail screenshot | Level browser |
| `N.jef` | Recorded audio-API calls | Level browser audio preview |
| `N.wav` | Rendered audio | Unreferenced (authoring by-product) |

### Compression

`.z` means a zlib stream (RFC 1950, usually `78 DA`). Inside retail PSARCs,
most `.json.z` entries are stored as plain JSON and rely on PSARC block
compression alone (142 of 164). The other 22, and every level the game saves,
contain an inner zlib stream. Readers must accept both: if the first byte is
`0x78`, inflate; otherwise treat the bytes as text.
`GameMonkeyScript.saveTableToCompressedJsonSaveRequest` always writes zlib.

### Load order

`setupLevelFromJsonFile` tries `loadTableFromCompressedJsonFile("N.json.z")`
and then `loadTableFromJsonFile("N.json")`. If both fail, `Main.gm` falls back
to `setupLevelFromXMLFile` with `N.xml.z` and then `N.xml`. A missing level
must return null so these fallbacks and the error popup run.

The XML loaders honour the file area like the JSON ones: area 1 reads the
archives, and area 0 reads save data (old `myLevels/N.xml.z` saves), inflating
zlib data in either case. The retail archives hold 65 `.xml.z` development
levels, 44 of them without a JSON counterpart; `--level NAME` loads these through
the same fallback. Community directories may contain `.ZML` files, the PS3 save
name for `.xml.z`; see [community-levels.md](../community-levels.md).

Retail `EntityBase.gm` defines `ENTITYBASE_getSocket` inside
`ENTITYBASE_calculateAndRecordScreenExtents`, so the global exists only after
an entity registers. Some old levels attach a ground-walking entity before any
entity registers, so the host runs that function once with a stub entity after
loading `EntityBase.gm`.

### Saving

`Main.gm` saves the JSON (compressed) with
`saveTableToCompressedJsonSaveRequest`, then the thumbnail with
`SAVEDATA_reqSaveScreenShot("N.png", divisor)` and the audio recording with
`Audio.saveScriptToFile("N.jef", area)`. User levels are also listed in a TOC
(`myLevels/toc.json`, or `offlineTOC` in `patchfile.json` for patched saves).

## Top-level keys

```json
{
    "formatVersion": 2,
    "version": 61,
    "bpm": 100,
    "scaleIndex": 0,
    "transposeValue": 0,
    "playerX": -500.37, "playerY": -84.999,
    "firstScreenX": -6, "firstScreenY": -4,
    "screenData": [ { "screenX": 0, "screenY": -6, "colourSchemeID": 23 } ],
    "entities": [ ... ],
    "entityTypesUsed": [ "Platformer_EntityPacks_GoombaCritterGuitar", ... ]
}
```

| Key | Type | Meaning |
| --- | --- | --- |
| `formatVersion` | int | 2. Missing in 2 retail levels. |
| `version` | int | Save counter, incremented by each save. |
| `bpm` | int | Tempo. |
| `scaleIndex` | int | Musical scale used to map note rows to pitches. |
| `transposeValue` | int | Semitone transpose. |
| `playerX`, `playerY` | float | Player start, world units. |
| `firstScreenX`, `firstScreenY` | int | Starting screen. |
| `screenData` | array | One record per non-empty screen. |
| `entities` | array | Entity records, see below. |
| `entityTypesUsed` | array of strings | Written on save. Neither the scripts nor the ELF read it. |
| `entitiesB` | array | Present in 48 levels. Nothing reads it. |

Key order is not significant. Retail files are pretty-printed with four-space
indentation, but any valid JSON loads.

### Legacy play-mode behavior

Levels without `formatVersion`, or with a value below 2, take the retail
scripts' old-level load path. In play mode that path clears each ground's
`configureData` to reduce garbage-collection use; the next ground reset then
rebuilds it without its saved geometry. The PC host preserves registered
entities' `configureData` during that legacy play-mode clear so their grounds
remain intact. Unrelated tables, editor loads and format-2 levels retain the
original clear behavior. This is a PC runtime compatibility divergence; it
does not modify retail scripts or level files.

## Coordinates and screens

- The scale unit `SW` is 0.61. A grid cell is `4 × SW` = 2.44 world units.
- A screen is 16 × 9 cells: 39.04 × 21.96 world units.
- A point's screen is `floor(x / 39.04)`, `floor(y / 21.96)`.
- `screenData` lists only screens that exist; screens absent from it are
  empty. `colourSchemeID` selects the `colours.dat` scheme for that screen
  (see [palettes.md](palettes.md)).

## Entity records

Every record has these four keys:

| Key | Meaning |
| --- | --- |
| `entType` | Entity type name, e.g. `Platformer_EntityPacks_HillsLongMelody`. |
| `uid` | Integer, meant to be unique in the level. Links parents, children and attachments. Three retail levels (`Trophy_vic4_getNote2`, `Trophy_vic4_getNote_runAround`, `Trophy_colinUFO_getNote3`) contain duplicates, so loaders must tolerate them; new levels should not. |
| `posX`, `posY` | Position, world units. |

The record becomes the entity's `configureData`. The remaining keys depend on
the type; each entity script's `GetDataJson`/configure pair decides which it
writes and reads. The common ones:

| Keys | Count | Meaning |
| --- | --- | --- |
| `style` | 86,290 | Visual/physical style index. |
| `minScreenX/Y`, `maxScreenX/Y` | 59,822 | Screens the entity occupies; used for activation and culling. |
| `w`, `h`, `rx`, `ry` | 58,410 | Resizable ground: size and rounding/flip flags. |
| `editRotateValue`, `editRotateSign`, `editStretchValue` | ~50,000 | Editor rotation and stretch. |
| `ax`, `ay`, `bx`, `by`, `cx`, `cy`, `rotationx`, `rotationy` | 19,395 | `TriangleGround` corners, relative to `posX/Y`, with rotation already baked in. |
| `isNote`, `ver` | 2,856 | Collectable note blocks (`isNote: 1`). |
| `entityTypeName` | 1,289 | Type name stored by some generic entities. |
| `customSequence` | 866 | Per-entity step sequence, see below. |
| `attachPBIndex`, `attachShapeIndex`, `attachOfsX/Y`, `vertAIndex`, `vertBIndex`, `percFromAToB` | ~363 | Attachment to another body's shape edge. |
| `childEntityList`, `parentEntity` | 351 | Parent/child links: `[{ "id": uid, "name": type }]` on the parent, the parent's UID on the child. |
| `radius` | 352 | Circle size. |
| `colourName`, `noteText`, `z` | ~250 | Tutorial messages: palette colour name, text, depth. |

Rarer keys include `valueX`, `curve`, `numNotesToGet`, `timeLimit`,
`hingeX/Y`, `perc`, `anchorX/Y`, `welcomeTextIndex`, `hintTextIndex`,
`entityToUse` and `maxLives`.

### Entity order

`Main.gm` saves plain entities first, then each parent immediately followed by
its children, then attachments (again with their children). Loading relies on
parents existing before children and attachment targets existing before
attachments.

### Entity scripts

There is no registry of entity types. When a level names a type whose global
is not yet defined, the engine loads the script whose path is the type name
with `_` replaced by `/` plus `.gm` (`MakeGMScriptFilename`). For example
`Platformer_EntityPacks_Mods_MyBass` loads `Platformer/EntityPacks/Mods/MyBass.gm`.
This is how new entity types are added (see `instrument-pack.md`).

### `customSequence`

A step pattern of up to 256 steps, each 2 bits: `STEP_OFF` 0, `STEP_ON` 1,
`STEP_SUSTAIN` 2. JSON stores it as up to 16 integers, each packing 16 steps
with step 0 in the lowest two bits. Example: `178956969` (`0x0AAAAAA9`) is
ON, then thirteen SUSTAINs, then two OFFs. `SEQUENCE_FromTable` and
`SEQUENCE_ToTable` convert. The XML format stores the same sequence as a string
`"z"` followed by one digit (`0`–`2`) per step.

### Example records

```json
{ "entType": "Platformer_EntityPacks_HillsLongMelody", "uid": 2971,
  "posX": -213.5, "posY": -84.18, "isNote": 1, "ver": 1,
  "minScreenX": -6, "minScreenY": -4, "maxScreenX": -6, "maxScreenY": -4 }

{ "entType": "Platformer_EntityPacks_TriangleGround", "uid": 2893,
  "posX": -340.52, "posY": -80.07, "style": 1,
  "ax": -2.2772, "ay": 9.3533, "bx": -4.087, "by": -10.248,
  "cx": 6.3642, "cy": 0.89475, "rotationx": 1, "rotationy": 0 }
```

## The XML format

Older levels and several data files (`mixer.dat`, `levelList.xml`) use the
GameMonkey XML table format. It has no root element; the document is a
sequence of elements forming one table:

```xml
<element key="bpm" value="100"/>
<tableElement key="entities">
    <tableElement>
        <element key="entType" value="Platformer_EntityPacks_Stomper"/>
        <element key="posX" value="19.446"/>
    </tableElement>
</tableElement>
```

- `<element key value/>` is a scalar; `<tableElement key>` is a nested table.
- A missing `key` takes the next automatic integer index.
- Keys and values are typed with `sscanf`, as described in
  [audio.md](audio.md#xml-value-typing): `%d` keys are integers, and values
  are integers, floats or strings.
- `<indexSize/>` appears in some files. The retail loader stores a size for
  the current table; the host ignores it.

## `.jef` audio recordings

A `.jef` file records the audio-module calls (play sound, set volume, pan,
gate and so on) made while a level plays, with timestamps, so the level
browser can preview a level's music without running it. Each event names one
of 37 registered C++ method signatures. The host's reader and writer are in
`pc/src/jef.hpp`.
