# PS3 EBOOT parity audit and roadmap

This is an inventory of everything the retail PS3 executable
(`gamedata/NPUA80543/USRDIR/EBOOT.elf`) exposes to GameMonkey. It compares
that API with the `gm_run` host and the retail scripts (base and patch PSARC),
then sets out a prioritized backlog. All fixes stay generic: no script edits
and no level- or entity-specific exceptions. Existing host optimizations stay
unless an item below says they conflict.

- Tooling: `pc/tools/elf_audit/`. From the repository root, run
  `pc/tools/elf_audit/run_audit.sh [WORKDIR]` (the default WORKDIR is
  `/tmp/ss_elfaudit`). The generated reports go to `WORKDIR/out/`; they are
  not committed to `pc/docs`.
  - `diff.json`: the **complete** inventory, every ELF row with its status,
    script use counts, example files and values.
  - `diff.md`: a readable summary of rows needing attention. `present` rows
    are omitted, and gaps that scripts never reference are listed by name only.
  - `elf_api.json`: ELF types, method names, native addresses and constant
    values.
  - `host_bindings.json`: host methods per receiver.
  - `script_usage.json`: script reference counts.

  The script stops if `gm_run --dump-api` fails, so it never reuses stale
  host data.

## Method

Ghidra could not be used: downloading JDK 25 and Ghidra 12.2 was not
permitted. The audit therefore uses `llvm-objdump` with small Python analyses,
which is enough for this binary's simple registration pattern.

Two other steps were not permitted during the initial audit:
- **Adding a temporary event-count probe** to diagnose the native selftest
  failures (since fixed; see "Resolved regressions").
- **Copying the generated reports into `pc/docs`.**

| tool | purpose |
|---|---|
| `disasm.py` | Disassembles the PPC64 big-endian ELF and annotates string references. The ELF uses 32-bit pointers; VA = file offset + 0x10000; TOC (r2) = 0x424798. |
| `bindings.py` | Finds `gmFunctionEntry {name, fn, userdata}` tables. It splits them at code-referenced addresses and names each table's owner from the registration call (`RegisterLibrary` or `RegisterTypeLibrary`, type names, `li` type ids). Result: 99 tables with 1616 entries. |
| `constants.py` | Recovers integer and float values passed to the global and table setters (`0xf2670`, `0xf25e0`). |
| `floats.py` | Resolves `lfs`/`lfd` literal loads through `lis`/`addi` bases and the TOC; 2395 loads resolved. Used for engine parameters. |
| `audit.py` | Joins the ELF tables and constants with `gm_run --dump-api` output, a scan of `gm_run.cpp` sources (`bindMethod`, `installMethod`, `bindVideoFn` and library registration, with no-op/stub detection), and script references. Writes the diff. |

### Caveats
- **Methods are matched per receiver.** Each host `bindMethod`,
  `installMethod` or `bindVideoFn` call is attributed to the `gm_run.cpp`
  function that binds it. `HOST_RECEIVERS` in `audit.py` maps those functions
  to ELF types; for example, `makeBody` is PHYSICSBODY and `bindPhysics` is
  PhysicsData (MULTIBODYPHYSICSDATA). Entity behaviors also receive the
  process methods.
  - `missing-other-receiver`: the host binds the name only on a different
    type.
  - `unresolved`: an unidentified ELF table whose name the host binds
    somewhere.
  - The diff header lists ELF types that have no host receiver at all.
- Script use counts are per name, not per receiver, so a
  `missing-other-receiver` row may never be called on that receiver.
- Use counts include editor, community, online and debug scripts. A large count
  does not mean that code runs during gameplay.
- **Constants compare by ELF type.**
  - Integers compare exactly as 32-bit patterns, so -1 equals 0xffffffff. A
    host float matches only if it is integral.
  - Floats allow only float32 rounding (relative 1e-6).
  - A host constant whose ELF value was not statically recovered is reported
    as `present-elf-value-unknown`. `INVALID_VOICEID` is such a value: its
    backing address 0x432dac lies in zero-initialized memory, is read on voice
    failure (0x238e4), and the voice counter starts at that value plus one
    (0x22540–0x22558). The host's invalid ID is likewise zero.
- Stub detection is heuristic. Some stubs intentionally return a constant
  (`SYSTEM_GetOSID`, `Video.getScreenWidth`).
- A missing constant reads as `null` in GameMonkey. Arithmetic on it throws, but
  `?CONST` guards and comparisons do not.

## Summary

| kind | missing | value mismatch | stub | present |
|---|---|---|---|---|
| constants (script-used) | 46 | 106 | — | 85 (+1 ELF value not statically recovered) |
| global functions (script-used) | 124 | — | 16 | 133 |
| methods (script-used) | 173 (+17 bound only on another receiver, 3 unresolved) | — | 29 | 442 |
| constructors (script-used) | 1 (`FILE`) | — | — | 10 |

Largest script-used gaps by owner:
- Watermelon (46) and Network (25): online/community.
- Video (31 missing, 6 stubs) and PHYSICSBODY (23).
- ENTITYBASE natives (21) and Audio (18).
- SAVEDATA, Input, VMDRAWLIST, STRINGHELPER, KEYBOARD, GameSystem and COLOUR.

## Verified engine parameters

| parameter | PS3 evidence | host | status |
|---|---|---|---|
| Simulation step | Main loop 0x18a33c: fixed 16.6667 ms steps, accumulator capped at 50 ms (≤3 catch-up steps), time scale at game+3688 | `HostFramePacer` | match |
| Sequencer step | 0x16c8b8: `msPerStep = 1000/(bpm/60) × 0.125` = 7500/bpm; bpm int at +76, steps per pattern at +84 | `gm_seqMsPerStep` | match |
| Mixer rate | 48000 Hz (0x27a40); 44100/22050 appear in sample decoding | `audio.hpp` `outRate_ = 48000` | match |
| Physics engine | Box2D (`Box2d BlockAllocator`, code about 0x150000–0x166000) | custom native physics | different engine; motion parity accepted |
| Physics tick | 0x36d00 → `b2World::Step(0.01 s, velIters 2, posIters 2)` once per 16.667 ms tick | — | record only |
| Gravity | `b2World` built at 0x35848 with gravity (0,0), doSleep = 1; scripts apply gravity | no blanket host gravity | match |
| Box2D tolerances | linearSlop 0.005, angularSlop 2° (0.0349), Baumgarte 0.2 | — | record only |
| Joint enum | REVOLUTE = 1, DISTANCE = 3 | same | match |
| GM debug mode | host calls `SetDebugMode(true)` | | performance candidate (see tier 2) |

Box2D runs 0.01 s per 16.667 ms tick, so physics time is 0.6 × wall time. Scripts
that tune velocities in Box2D units already include this scale. Any future
Box2D-backed host physics has to use the same step.

## Value mismatches

Most mismatches are opaque enums that only have to agree between our own
natives and the scripts:
- `JOYSTICK0_*`, `KEYBOARD_*` and `MOUSE_*` codes.
- `OSID_*` (ELF: PS3 2, NGP 3).
- `SHAPETYPE_*` (ELF: TRIANGLES 4, TRIANGLESTRIP 5, TRIANGLEFAN 6,
  LINESTRIP 258, LINELOOP 259).
- `TEXTALIGN_*` (ELF: CENTER 2, RIGHT 1).

Level JSON contains no category or enum fields, and scripts pass only literal `0`
to category setters, so these are low risk. Align them only when touching the
affected native; keep the `SYSTEM_GetOSID() == OSID_PS3` invariant.

The numeric mismatches that matter:

| constant | ELF | host | note |
|---|---|---|---|
| `PX2SW` (248 uses) | 0.0406667 (= SW 0.61 / 15) | 0.0406667 | Aligned with the ELF, together with `SW`. |
| `BASE_NOTE` (53) | 96 | 96 | Retail uses this as an unpitched sentinel, not as the C4 sample root. |
| `SIXTEENTH/EIGHTH/QUARTER_NOTE` | 1/2/3 | 1/2/3 | Sequencer quantization translates enum IDs to steps and skips the current boundary (ELF 0x16ceb0, 0x16cffc). |
| `PHYSICSJOINTTYPE_PIN` | 9 | 9 | The host pin setup and solver do not depend on the old value. |
| `ALL_COLLISION_CATEGORIES` | 65535 | 65535 | Aligned with fixture filters. |
| `SELECTED_ENTITY_DESCRIPTION` | 2 | 1 | editor |

The host registers the ELF's `C0 = 0` through `B7 = 95`, and
`NOTES_GetNoteNumber` uses the same exact-name map (`0xb43c0`). The audit does
not detect dynamically registered note globals. Voice pitch setter `0x1ad48`
uses the source root, except that note 96 selects the original rate; default
sample metadata initializes the root to 48 (`0x26770`). The active host
translates those values at the shared mixer's MIDI-numbered boundary and
normalizes instrument sample selection around C4. `Audio.getDefaultBaseNote`
returns the audio engine's default root of 48 (`0x84d28`/`0x22528`), while
`Audio.setVoiceNote` accepts retail note numbers and the 96 sentinel
(`0x862c8`/`0x1ad48`). The native instrument helper
(`0x19a618`) selects the nearest sample at or below the requested note, uses
the lowest sample for notes below its range, clamps velocities above the
instrument's maximum to one, and returns `Platformer/sounds/error.mp3` at C4
when no samples exist. Its filename cache is generated for every note and
velocity through the maximum (`0x199bb8`); missing files need not appear in
the listing. Other source metadata and instrument formats still need review.
The three-argument `Audio.playSound` overload takes `(path, pan, volume)` and
uses the original sample rate; the five-argument overload truncates its note
to an integer (`0x85174`–`0x853f4`). Priority and effect-chain overload
semantics remain incomplete.

## Roadmap

Each item cites the PS3 native or constant and the scripts that need it. See the generated
`diff.md` for the call-site files.

### Tier 1: gameplay behavior and wrong values
1. **Null constants used in gameplay arithmetic:**
   - `BASE_MS_PER_STEP` = 62.5 (20 uses), `LINE_THICKNESS` = 0.07,
     `TIMESTRETCH_PLAYBACK_STYLE_TRACKER` = 1, `AUDIO_TIMESTRETCH_STYLE`;
   - `INVALID_VOICEID`, `MIXER_*` ids, `GROUND_*` ids and effect ids
     (`GROUND_OUTLINES_EFFECTID`, `GAMEBOY_EFFECTID`);
   - `PHYSICSTYPE_MULTIBODY`, `ENTITYTYPE_UNDEFINED`, `TEXTCUTOFF_ELLIPSES` = 65536;
   - `PANEL_FRONT`/`PANEL_BACK`, `FILEHELPER_AREA_*` and `VIDEOPARAMS_*`.

   The recovered values above are registered except the time-stretch playback
   styles. Registering the playback styles selects the retail
   slicker path, which also requires `Audio.spawnSoundSlicker` and compatible
   `Audio.playSoundSlicker` behavior; implement those together rather than
   breaking current playback.
2. **`PX2SW`/`SW` precision.** Done: use the ELF's 0.61 and 0.61/15 (see above).
3. **PHYSICSBODY and MULTIBODYPHYSICSDATA:**
   - `setRestitution` (29, also on PHYSICSSHAPECOLLECTIONDEF),
     `disableRestitutionThisFrame`. The ELF body setter writes every fixture
     (0x3402c), while the one-frame method sets a flag on every fixture
     (0x34084). Definition reset uses restitution 0 (0x380a4);
     implementing these also requires contact-level response in the host
     solver and correct flag lifetime.
   - Body `setVelocityDecayRate`, `setRotationDecayRate` and
     `setMaxSpeed`/`getMaxSpeed` now use the ELF's pre-step decay and speed
     limit. The constructor defaults both decay factors to 1 and maximum
     speed to 9999999 (0x31a30–0x31a80); decay setters store
     `clamp(exp(-rate * 1000/60), 0, 1)` (0x32b3c/0x32b94/0xc6988),
     applied once before world integration (0x31f20). Negative maximum
     speeds retain the ELF's signed result. The recovered multibody API does
     not register these setters or the speed getter. Some legacy scripts
     reference `PhysicsData` methods, so their actual receiver needs separate
     investigation rather than assuming a multibody equivalent.
   - body `getMaxRotateSpeed` and multibody `get/setMaxRotateSpeed` use the
     first body, with zero returned for an empty multibody (ELF 0x8fd60,
     0x90dc4, 0x2fb20 and 0x2fb74). The body default is 9999999
     (0x31a78–0x31a80); angular limits, including negative values, are
     applied during the pre-step (0x31d50), not as an inertia lock or after
     contact impulses;
   - `setAllowSleeping`, `isSleeping` and `putToSleep`;
   - `setShapeDensity`: the ELF updates the selected fixture and resets
     body mass data (0x33cdc). The host currently uses simplified body mass
     and must not silently treat density as a direct body mass setter.
   - shape introspection: body `getShapeRadius` returns a circle's radius or
     a polygon's larger local-axis extent, including box rotation (ELF
     0x8f8ec, shape methods 0x153b28 and 0x154c48). Invalid indices return
     zero on the host; the ELF dereferences them. The multibody wrapper
     passes its first argument as both body and fixture index, ignoring a
     second argument (ELF 0x93230/0x2f444); invalid indices return zero on
     the host. `getShapeWorldVert`, `getNumShapeVerts` and `getShapeType`
     are also implemented;
   - fixture category values and collection reset defaults now match the ELF:
     category 1 and mask 65535 (0x38068). Body setters update existing
     fixtures (0x3336c/0x33454), body getters use the first fixture (0x902dc),
     and per-shape mask setters/getters use the indexed fixture
     (0x91bec/0x912d8). Contacts, raycasts and native support check both
     fixtures' live filters, including cached contact revalidation. Native
     terrain without a live body uses ground category 1 and mask 65535.
     The custom solver and authored-polygon fallback remain approximations,
     not evidence of full Box2D collision parity.
   - Body and multibody `setCollisionGroup` update all existing fixtures with
     a signed 32-bit group (0x333d0/0x2f284). Equal nonzero groups override
     category masks: positive collides and negative does not (0x15a978).
     Raycasts continue to use their own category/mask filters.
   - multibody `isColliding`;
   - vehicle and UFO thrust (`thrust`, `setThrustAcc`, `setBrakeAcc`/`getBrakeAcc`,
     `setRotateAcc`), which is relevant to Extraterrestria's UFO;
   - `isPointWithin` now queries live body shapes and the retail edge-chain
     winding rule, including the multibody receiver.
   - multibody `getShapeByID` searches its own live bodies (ELF 0x30600),
     returning the same mutable shape as `Physics.getShapeByID`.
     `isContainsShape` uses the same scoped membership check (ELF 0x30574).
   - multibody `getNumShapes` counts all shapes, or those of the specified
     body (ELF 0x92a38).
   - multibody `setIsSensor` updates every fixture; `isSensor` is true only
     when all fixtures are sensors, including the empty case (ELF 0x2ff00,
     0x2ff78 and 0x3351c).
4. **Receiver gaps.** These methods exist on one of our receivers but not on
   the type where the PS3 registers them. Check the ELF and script call sites:
   multibody operations can aggregate or update every body, not merely forward
   to a single body.
   - **PhysicsData (MULTIBODYPHYSICSDATA)** `appendShapes` selects a body by
     index and accepts an optional signed collision group; both body and
     multibody versions return the last fixture index (0x92b90/0x8dbb0/
     0x2f138/0x32340). Newly appended fixtures use the supplied group rather
     than a previously assigned body group. `getRadius` returns half the
     larger aggregate dimension:
     each body's position is expanded by half its fixture-based dimension,
     and each fixture's local center is expanded by half its local dimension
     (0x94890/0x2f4c8/0x2f5c8/0x33dc8/0x33ed8). Polygon centers are
     area centroids and edge centers are midpoints (0x1541b8/0x1543fc);
     body rotation does not rotate these aggregate dimensions. `setDir` sets
     every body's direction,
     while `getDir` returns the first body's direction (0x93c0c/0x93dc8/
     0x31db0/0x31e94). Empty `getDir` returns null rather than following
     the ELF's null dereference; inactive-body zero-vector direction semantics
     are not represented by the host's angle-only storage.
     The shape width/height getters use local fixture extents,
     including a box's saved rotation; like `getShapeRadius`, the ELF's
     multibody wrappers pass the first index as both body and fixture index
     (0x930b8/0x93174/0x2f364/0x2f3d4/0x154ba0/0x154bf8).
     `getMass` returns the largest body mass, zero if any body is static,
     and -1 for no bodies (0x30510); the host's underlying mass model remains
     simplified. `setRotateVel`/`getRotateVel` and `doesRotationResponse`
     operate on the first body, with zero returned when empty
     (0x2fc68/0x2fcd8/0x2fff4). Rotation-response queries report the
     rotation-lock flag, independently of mass or inertia (0x90504).
   - **PHYSICSBODY** now binds `getAABB`, `getMinPos` and `getMaxPos` using
     the same host geometry as PhysicsData. Box2D AABB-margin parity remains
     to be established. `getWorldPos`/`getWorldDir`, `isShapeSensor`,
     `getShapeType`, `getNumShapeVerts` and `getShapeWorldVert` use the live
     body transform and fixture data (ELF 0x8e354–0x8ed68, 0x91e0c).
   - **PHYSICSSHAPE objects** provide `getType` with the ELF's
     `"circle"`, `"edge"` and `"polygon"` classifications, and mutable
     `setCategoriesToCollideWith`/`setCollisionCategory` fixture filters
     (0x15511c/0x155184).
   - **Others:** ENVELOPE now uses the ELF's sorted time/value points,
     duration-based `appendPoint`, curve interpolation, looping, reset and
     copy semantics (0x15060–0x155c8). List-container `reset` returns the cursor to the first item, including
     filtered and empty lists (ELF 0x31e4c4/0x31ec60).
     `TEXTURE.getTextureExt` returns (1,1) for the host's unpadded textures;
     `COLLISIONINFO.getEntity` returns the queried entity.
   - `Audio.setVoicePan` forwards to the active voice, clamping to [-1,1]
     as in ELF 0x861b4/0x208c7c. The host's stereo mixing law remains
     unverified against PS3 output.
5. **Physics, collision and entity queries:**
   - `Physics.getShapesWithin`, `Physics.flush`;
   - `COLLISIONINFO.isBodyCollidingWithBody` checks both orientations of
     actual contact pairs, including sensors (ELF 0x2ddb8);
   - `SHAPECOLLISIONINFO.disableContact` (one-way and pass-through contacts);
   - `REALPOINT.vectorProjectOnto`/`dot`/`isZeroVector`: implemented, along
     with in-place `normalize`, following the ELF's exact zero checks;
   - `MATHUTIL_GetAngleRad360` and the positive/negative angle-distance helpers
     use the ELF's directional wrapping (0xc5e98, 0xc6a48, 0xc6bc0);
     `MATH_ACOS` and `MATH_LN` are also bound.
     `MATHUTIL_GetMinutes` returns fractional minutes from milliseconds;
     `MATHUTIL_GetSeconds` returns the signed fractional-minute remainder
     in seconds (0xc6158/0xc6180).
     `MATHUTIL_GetClosestDistanceFromLineToPoint` and its segment variant
     use a start point, displacement and query point, with the segment
     projection clamped and a zero displacement treated as a point
     (0xc61c0/0xc6250). Floating-point rounding can differ from the
     normalized-vector calculation on PS3.
   - `AIHELPER.faceTarget`;
   - `ALARM`: the constructor and timer methods, including `randomReset`, use
     the ELF's timer semantics. Random reset uses the host's shared `std::rand`
     source; the PS3 Mersenne Twister sequence is not reproduced.
   - the GameMonkey string type library (`.Mid`, `.Length`, `.IsEmpty`, …):
     the bundled `gmBindStringLib` is now registered by `gm_run`.
6. **Entity natives (ENTITYBASE and ENTITY):**
   - Entity `playSound`, `setVoiceVolume`, `getVoiceVolume`, `disownVoice`
     and global-volume accessors now track requested and effective voice
     volumes on the shared shell (ELF 0x1c052c–0x1c0b08). A global-volume
     change updates owned voices on the next entity update; disowned voices
     continue playing independently. The entity multiplier is distinct from
     script-computed audibility. The ELF destructor frees the ownership list
     without stopping its voices (0x1c2358–0x1c238c). Priority and effects-chain
     arguments and audibility parity remain to be verified or implemented.
   - `MIXERPARAMS` setters store independent min/max volume, pan, gate and
     random-gate values (ELF 0x1c8d74–0x1c8ff0); the random-gate getter
     reads its own value. The mixer registry is keyed by mixer and channel ID,
     defaults to volume 1 and zero pan/gates, and updates existing parameters
     in place (0x1c0340/0x1c0d38/0x1c4f6c). Entity mixer IDs default to
     1000000 plus the host entity type ID and can be overridden
     (0xbf9a0/0x1c1bac/0x1c69e0/0x1c6a60). Global lookup, clearing and sorted
     ID-list snapshots are available. Mixer playback uses the channel's pan,
     volume and truncated step gate, explicit or entity audibility, volume
     limit and owned-voice/global-volume path (0x1c0ee8/0x1c06cc). The retail
     helper applies global volume both before and within the owned-voice call;
     random-gate is stored but not read by that helper. Instrument velocity
     selects the sample rather than scaling its volume. The host uses
     `std::rand`, not the PS3 random sequence; priority, effects, and recording
     behavior remain incomplete. Host entity type IDs depend on its runtime
     registry.
     The audit may still report the setters as missing because they are
     installed in a loop;
   - `isBeingEdited`/`setIsBeingEdited` use the shared entity-shell flag,
     defaulting to false (ELF 0x1c5680/0x1c56cc);
   - `getMin/MaxCX/CY` are already bound on both receivers through
     `installExtentGetters`; verify their values against PS3 saved extents;
   - `constructorSetNoUpdate` removes the entity from the shared update
     dispatcher (ELF 0xbfa90/0x188918); the host skips its update and
     post-update callbacks without suppressing drawing or collision bodies.
     The flag survives calls made on the shell before behavior linkage.
     `constructorSetNoPhysicsUpdate` now skips the host pre-step list
     (0xbfb74/0x35d28/0x2e860), which applies per-body velocity and rotation
     behavior before the world step, without stopping world motion.
     `NoPhysics` removes the entity
     from the separate collision-dispatch list (0xbfbbc/0x36f48/0x35df8);
     it does not remove its bodies from the world. Map that list and `Manual`
     to host phases before implementing them;
   - `isType` accepts a type name or numeric type ID, `isSameType` compares
     entity types, and `isTaggedForDeletion` exposes the shared shell/behavior
     deletion flag (ELF 0x9b470, 0x9b59c and 0x9a52c). Host type IDs and
     names still depend on its existing entity registry.
   - `isInView` and `unloadAnimation`;
   - TELESCOPE `setExtensionPerc` and its segment setters;
7. **Animation:**
   - `ANIMATION.getPlayTime` returns the active host duration in milliseconds,
     including an explicitly set zero (ELF 0xa16b8/0xb64d0). Default-duration
     and indexed animation-sequence parity still need investigation;
   - `setPaletteBank` (25: colour-scheme variants, possibly the cause of
     several colour reports);
   - `setIsHidden`/`isHidden` and `playOnceHide` use the recovered visibility
     flag and playback mode (0xa1a7c/0xa1b0c/0xb6370/0xb70f8). `play` and
     `playOnce` preserve the current position unless their optional reset
     argument is true. Cached draw-list triangles resolve animation visibility
     and frame textures at submission, including through child lists.
   - `setAnimSequence` accepts frame-index/weight pairs, normalizes their
     weights and sets the sequence duration to their sum (0xa25b0/0xb6920).
     Weighted playback and retained drawing use the selected image, including
     repeated frames. The host rejects empty, negative, nonfinite or invalid
     entries; the ELF's behavior for those inputs is not fully replicated.
     For weighted sequences `setCurrentFrame` uses the ELF's sum of preceding
     normalized weights plus 1% of the requested weight as seconds
     (0xb6828), rather than scaling that value by the play duration.
     `playAnimToFrame`, `setDefaultAnim`, `playAnimDefault` and
     `resumeAnimDefault` select stored sequences, retain per-sequence play
     times and use the ELF's frame-stop and default-transition modes
     (0xb6790, 0xb668c, 0xb670c and 0xb6ff0). The host does not yet decode
     multiple authored sequences from FSA assets, and it accepts explicitly
     stored nonzero sequences without validating the ELF resource's sequence
     count. Default-sequence `setCurrentFrame` and `attachOverlayAnim` remain
     gaps.
     Reversed playback advances time forward and mirrors the selected image
     index (0xb6090, 0xb6ff0); a completed one-shot is not paused until
     explicitly stopped (0xb654c–0xb65e8).
   - `AnimationModule.unloadAnimation`/`unloadAll`.
8. **Sequencer:**
   - Each scheduled trigger now has its own identity, even when the same
     action is scheduled more than once at a step; firing a one-shot removes
     that trigger rather than all triggers sharing the action. The ELF
     allocates a new trigger for each insertion (0x16ca1c/0x16cb08).
   - Trigger return objects expose their action, step and loop flag, and
     `getAllTriggers` traverses the live list. Tagged actions are removed
     from all triggers on the next sequencer update (0x16bb4c/0x16bccc);
     triggers already queued at the same step still execute, while subsequent
     steps skip tagged actions (0x16d658). `getWrappedStep` uses the ELF's
     nonnegative pattern modulo (0x16c934).
     Queued callbacks are rooted for the duration of dispatch, even if an
     earlier callback clears triggers or runs garbage collection; actions
     are released after their last trigger and callback reference is gone.
   - Explicit pattern/step trigger overloads, sorted live iteration, pattern
     progression, next-note pattern selection and `setLoopLen` now follow
     0x679f4/0x16c97c/0x16cffc/0x16d840. The sequencer starts with one
     pattern (0x16be84–0x16beac). Changing pattern length preserves existing
     triggers but resets the step timer (0x16c8b8).
   - `gotoStep` defaults to wrapping but accepts an unwrapped step when its
     second argument is false; `setCurrentStep` stores the raw step. Neither
     resets the step timer (0x16ccbc/0x67380). On advancement, negative raw
     steps count up without firing; a step at or beyond the pattern length
     rolls to zero (0x16d840).
   - Note-duration and sixteenth-step queries follow `0x16ceb0`,
     `0x16d448`, `0x16d4d0` and `0x16d530` for both sequencer forms.
     The ELF's `getMSTillNextNoteStep` computes a next position but returns
     zero (`0x16d3f8`); the host preserves that result.
   - Separately constructed sequencers now have independent GC-owned timing
     state, defaulting to 98 BPM, 32 steps and stopped at step -1
     (`0x16be84`); start, stop, immediate restart, BPM and pattern-length
     controls do not modify MainSequencer. Their countdown follows the ELF's
     at-most-one-step service (`0x16d8c0`) using the host's simulation delta.
     Pattern, step duration and nonnegative time-to-next-step queries read the
     instance state (`0x68428`, `0x16d4c8`–`0x16d520`), and `setLoopLen`
     sets its pattern count (`0x6728c`/`0x16c92c`).
     Instance `gotoStep`, `setCurrentStep`, `getWrappedStep`, and next-note
     queries use the same wrapping and quantization as the retail sequencer
     (`0x16ccbc`, `0x16c934`, `0x16ceb0`–`0x16cffc`).
     `restart(step)` queues a one-shot restart at the wrapped step in pattern
     zero (`0x675c0`, `0x16cbc8`, `0x33279c`); `getNumTriggers` and
     `clearTriggers` count and cancel these queued restarts
     (`0x680a4`, `0x68054`).
     Both sequencer forms support `setTrigger16`, which doubles the authored
     step before inserting it (`0x67c1c`, `0x16cf14`, `0x16cf80`).
     Independent instances support pattern/step and next-note triggers,
     live iteration, ordering, tagging and callback snapshots independently
     of MainSequencer. Their native user object traces the trigger roots;
     iterators retain that object, and an unreachable instance is collectible.
     The weak registry checks owner liveness before accessing GM references;
     when an owner has not yet been marked, it forces a collection to resolve
     liveness. This can add a collection-time cost and needs a more efficient
     weak-reference mechanism.
     Wall-clock service timing remains unimplemented.
   - scale/mode natives (`setTranspose`, `get/setScaleIndex`,
     `get/setModeIndex`, `nextScale`, `getRootNote`, `getCurrentScaleDescription`);
   - the `SEQUENCE_ToString`/`FromString` stubs.

### Tier 2: rendering and audio fidelity
1. **Draw-list render state.** This is the main candidate for the remaining
   depth/blit-order and compositing complaints.
   - `VMDRAWLIST.setAttrDepthTest` (250 uses), `setAttrDepthWrite` (220) and
     `setAttrStencil` (154) are bound to `gm_dlNop`.
   - On PS3 they record per-list attribute commands. Both depth setters record
     draw op 28; `setAttrDepthTest(on)` stores compare code 2 when enabled and 7
     (always-pass) when disabled (0x7e514 and 0x7e5b0).
   - Related natives:

     | native | address |
     |---|---|
     | `setAttrStencil` | 0x804d0 |
     | `setAttrDefaultStencil` | 0x80718 |
     | `setAttrAlphaBlend` | 0x7e644 |
     | `setAttrCulling` | 0x7e64c |
     | `push/popAttributes` | 0x7e434 / 0x7e4a4 |
     | `setOrderTransparent` | 0x82b0c |
     | `setOrderAlphaTest` | 0x82b64 |
     | `setOrderLast` | 0x82bbc |

   - Implement them as real state recorded into `draw.cpp` commands, with
     push/pop and order buckets. Keep cached-list reuse: the state belongs to
     the recorded commands, so it does not affect caching.
   - `Video.clearDepthBuffer`/`clearStencilBuffer` are also stubs.
2. **Text and colour:**
   - `VMDRAWLIST.printTranslated` now shares `print`'s translated text
     path, as in ELF 0x81b80/0x81cdc. The host's text layout remains
     approximate, and `printUntranslated` still shares token expansion;
     `printArray`, `splitString`, and
     `setFontRenderAttributes`/`resetFontRenderAttributes` (stubs);
   - draw-list and Video `setInterpolatedColour` and
     `COLOURSCHEME_SetInterpolatedColour` use the retail HSL interpolation
     with optional alpha (0x7f238/0x76a10/0x1d27a0);
   - `setVertexShaderParam`/`getVertexShaderParamIndex` (45) and
     `VMSHAPE.bindEntityShader` (33), which drive pulse and flash effects;
     emulate the shader parameters through vertex colour;
   - `TEXTURE.getResizeFactor` (28), `setGeneratedPalette`,
     `convertPaletteToAlpha` and the sub-texture natives;
   - `COLOUR` channel/indexed setters clamp to [0,1], with indexed values
     truncated before scaling by 1/255 (0x6a678/0x6a720 and peers).
     Intensity scales RGB without clamping; grayscale uses RGB magnitude;
     brightness is magnitude / sqrt(3), clamped. Shade lightens when
     brightness is at most 0.5 and otherwise darkens (0xc4e78/0xc4ed0).
     HSL conversion uses normalized hue and the retail conversion paths
     0xc49f8/0xc4c08. The table-backed host retains its separate alpha.
     `makeWithIntensity`, `makeAsGrayscale` and `makeWithShade` create copies.
     `COLOUR_MakeInterpolatedColour` and `ColourManager.makeInterpolatedColour`
     interpolate HSL along the shortest hue arc with a clamped parameter;
     zero selects the second colour and one selects the first (0xc4d20).
     The manager also accepts names/IDs and can update a supplied output
     object in place (0x9f7a8).
     `COLOURSCHEME_GetColour` returns a copy of the active colour, while
     `COLOURSCHEME_GetCOLOURSCHEMEID` uses the retail 47-name index table;
     unknown names select index zero (`debug`) (0x1d0ab0/0x1d0b48/
     0x1d20c4/0x1d26f0). Scheme transition interpolation remains incomplete.
3. **VIDEOHELPER:** `DrawFilledRoundedRectCentered` (153),
   `DrawRoundedRectCentered` (45) and `DrawFilledHalfRoundedRectCentered`.
4. **Video:**
   - `flushStaticSurface`;
   - camera rotation getters and setter;
   - scissor box;
   - render-buffer textures;
   - `getTextureExtX/Y`;
   - `setTexturePaletteColour`.
5. **Audio:**
   - `setVoicePitchBend` (16), `fadeOutVoice` and
     `unloadSound`;
   - `getVoiceVolume` reports the game-thread mirror of the voice gain,
     zero for invalid/retired voices or non-positive master gain (ELF
     0x8603c/0x1d330). The ELF divides the audio engine's current gain by
     two global gain factors; the host models only its master factor.
   - `getVoiceLength` returns the source sample length in integer milliseconds,
     independent of pitch, looping and gate, or zero for an invalid voice
     (0x8681c/0x1db5c).
   - `setVoicePitchBend` stores a target frequency and frequency-per-time
     slope (`0x1d3d0`). The audio service at `0x22e90` applies slope times
     its update delta and clamps to the target, including while a valid voice
     is paused; the service's caller and delta units still need tracing before
     implementing the cadence.
   - `SOUNDEFFECT.setParam`, `createEffectChain`/`SOUNDEFFECTCHAIN.addEffect`
     and `onVoiceEndFree*`;
   - FILTER/FLANGE effect constants.

   Mixer work must stay lock-free on the audio thread and never block the frame.
6. **Performance:**
   - The host enables `gmMachine::SetDebugMode(true)`, which adds line info and
     debug hooks to every compile and call. Make it a build-time option and
     check that the error callstacks we still need remain available.
   - `GameSystem.traceTick` is a no-op in the ELF (0x6ffe4), and
     `getCurrentTick` returns the wrapping update counter incremented before
     each simulation step (0x701e8/0x18a960). The counter advances during
     pause and is independent of the resettable play timer. The audit labels
     `traceTick` as a stub even though that matches the retail implementation.
   - `EntityManager.set/getEntityPerfCost` keeps per-type first and additional
     instance costs and returns a fresh table with `cost`, `firstInstCost` and
     `additionalInstCost`. Missing types return zeroes; omitted or zero
     additional cost uses the first cost (ELF 0x9a0a0/0x9a174/0xc36f8).
     The ELF setter also flushes pending entity-manager operations; the host
     implements the cost accounting only.

### Tier 3: UI, save, online and editor
- **Strings:** `STRINGSTREAM_Create`/`Append`/`GetString`/`Delete` and
  `STRINGHELPER_GetLength`/`GetChar`/`Backspace`/`GetSubString`/`Char`/
  `IsNumeric`/`IsAlpha`/`IsWhitespace` implement the ELF's byte-based
  behavior (0xae5bc–0xae918, 0xa8868, 0xc9d18 and 0xc9710).
  `IsLowercase`, `IsUppercase`, `IsAlphanumeric`, and `IsBackspace` classify
  the low byte of an integer (0xc9ad8/0xc9af8/0xc9bf4/0xc9764).
  `IsEntireStringWhitespace` accepts an empty string and ASCII space, tab,
  newline, vertical tab, form feed and carriage return (0xcaf80 and the ELF
  character table), unlike single-character `IsWhitespace`. The original
  signed-byte lookup has undefined behavior for non-ASCII bytes; the host
  treats them as non-whitespace.
  `MakeLowercase`/`MakeUppercase` convert ASCII strings, but their integer
  overloads return the corresponding case predicate (0xa8e80/0xa9048).
  `GetFirstOccurrence` searches its second string for its first, and
  `BeginsWith` checks the second string as a prefix of the first
  (0xc9640/0xcad14). The whitespace-skipping case-insensitive prefix helper
  skips leading C-locale ASCII whitespace (0xcae38); `StringCompare` returns
  -1, 0 or 1 (0x2bc0f4). `CopyAndSetChar` copies a string and replaces one
  byte with the first byte of a nonempty string, returning null for an
  invalid index or empty replacement (0xa9308/0xc9d78).
  `FormatLevelName` replaces `^`, slash, backslash, newline and braces with
  spaces and trims only spaces and tabs from the ends (0xa7f70).
  `SortAscending` collects string values by default, or string keys when its
  optional integer flag is zero, and returns a new sorted table, preserving
  duplicates and ignoring non-strings (0xa7754/0x31de70).
  Streams accept strings, integers and floats using default C++ stream formatting;
  numeric-format parity for special values and all magnitudes is unverified.
  `STRINGHELPER_MakeHexString` uses lowercase, unprefixed 32-bit hexadecimal
  (`0xa9988`/`0xca5b4`); other helpers, `KEYCODE_GetAscii`,
  `GameMonkey2JSON` and `DumpObject` remain missing.
- **Files and saves:** `FILE_IsExists` defaults to game data, accepts an
  optional save-data area, and tests for a nonzero file length
  (`0xaa2dc`/`0x16fcf0`/`0x16fc00`). The host uses its VFS and save store;
  the ELF's conditional `PS3_`-prefixed lookup is not modeled.
  The `FILE` constructor and type,
  `SAVEDATA_reqLoadFile`/`reqGetFileSize`,
  `SAVEDATA_isRequestDone` (stub), `MakeGMScriptFilename`,
  `Video.loadTextureFromSaveRequest`.
- **Input:** `suppressSharing` (57; a no-op is correct on PC), touch-pad
  natives (`getFrontTouchPos` 37, …; return "no touch"), rumble, pad speaker,
  IME (map to SDL text input), and the `MOUSE_*`/`KEYBOARD_*` constants for the
  editor.
- **GameSystem:** `openConsole`, `isBeingNice`/`setIsBeingNice`,
  `getSimulationSpeed`, `getAllProcesses`, `isLoading`, and the stubbed
  `setIsLoading`/`setIsShouldUpdateEntities`. `PROCESS.setAsPauseProcess` (19)
  should use the existing pause-process machinery.
- **Online:** Watermelon (46 names), Network (25, including `TrophyUnlock` 50)
  and OnlineCoordinator. Implement offline-consistent results: return
  "offline", complete requests with failure, and make trophies no-ops, so the
  community UI shows its offline paths instead of throwing.
- **Editor:** `setEditSensorBox`, `isPlacing`, sauce-base and static-draw
  flags, and `GAME_SetIsUsingSelectionFragmentProgram`/`SelectionPulse`.

### Tier 4: debug only (intentional no-ops)
`debug_setWorldMarker`/`LineMarker`/`clearWorldMarkers`, FPS display and
trace, `artTest*`, `PS3ReloadAnims`, `setDebugID`, `GameMonkeyScript.clean`
and `setIsCheckingInfiniteLoop`, `Audio` recording scripts,
`getNumDiracDSPs*`, `traceFPSInfoNextFrame`, `takeScreenShot`, `restartVideo`.
These should exist and return benign values so debug branches do not throw.

## Compatibility with existing optimizations
- The frame pacer, lock-free audio and cached draw lists all agree with the
  PS3's structure: a fixed 16.667 ms step with ≤3 catch-up steps, and per-list
  recorded commands.
- Native support-geometry caching and the shell/behavior bridge do not conflict
  with any ELF API. The new PHYSICSBODY setters must invalidate the per-step
  support cache the same way existing reconfiguration does.
- Entity update flags (`constructorSetNo*`) must apply to the corresponding
  update phases, not indiscriminately to drawing or collision geometry.

## Resolved regressions
Two native vehicle-contact selftests ("jointed vehicles dispatch exact
persistent ground touches once per timestep" and "masked vehicle ground
contacts cannot trigger retail hazard callbacks") failed after the colinFactory
world-pin rule gave bodies pinned through their own centre `inverseMass = 0`.
The body-versus-ground loop in `stepJointedMotion` skipped such bodies, so a
pinned vehicle never dispatched touches. World-pinned collidable bodies now
run contact detection, mask filtering and touch dispatch, but receive no
contact correction, since the pin fixes their position. The native suite,
`campaign`, `menu`, `pixeljam` and `gm_smoke` pass.

## Validating a fix
For each roadmap item, rerun `run_audit.sh` and confirm the row moves to
`present`. Validate behavior against the ELF and, where applicable, compare
against RPCS3 with the same archive. The existing ad hoc selftest groups are
not a source of truth for PS3 behavior; do not use them as parity evidence.
