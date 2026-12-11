# PS3 EBOOT parity reference

This is an inventory of everything the retail PS3 executable
(`gamedata/NPUA80543/USRDIR/EBOOT.elf`) exposes to GameMonkey. It compares
that API with the `gm_run` host and the retail scripts (base and patch PSARC),
and records recovered native behavior. Keep fixes generic: no script edits
and no level- or entity-specific exceptions.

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

The initial registration audit could not use Ghidra: downloading JDK 25 and
Ghidra 12.2 was not permitted. It therefore uses `llvm-objdump` with small
Python analyses for the binary's registration pattern. Subsequent targeted
native-behaviour investigations use the Cell-aware Ghidra project in read-only
mode without rerunning analysis.

| tool | purpose |
|---|---|
| `disasm.py` | Disassembles the PPC64 big-endian ELF and annotates string references. The ELF uses 32-bit pointers; VA = file offset + 0x10000; TOC (r2) = 0x424798. |
| `bindings.py` | Finds `gmFunctionEntry {name, fn, userdata}` tables. It splits them at code-referenced addresses and names each table's owner from the registration call (`RegisterLibrary` or `RegisterTypeLibrary`, type names, `li` type ids). Result: 99 tables with 1616 entries. |
| `constants.py` | Recovers integer, float and literal-string values passed to the global and table setters (`0xf2670`, `0xf25e0`), including string allocation and variable-constructor writes. |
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
  - Strings compare exactly. `VERSION_TIMESTAMP` is the literal
    `15:10:01.95 Wed 10/22/2014`, constructed through native string allocation
    and type-37 variable assignment (`0x63e80`–`0x63eb0`, `0x319fa0`).
    The earlier straight-line audit incorrectly reused the preceding
    `VERSION_SEQUENTIAL` integer 483 from that stack slot. Constructor-aware
    recovery prevents that false value.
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
| constants (script-used) | 0 | 4 | — | 233 (+1 ELF value not statically recovered) |
| global functions (script-used) | 91 | — | 15 | 167 |
| methods (script-used) | 86 (+14 bound only on another receiver, 3 unresolved) | — | 35 | 526 |
| constructors (script-used) | 0 | — | — | 11 |

Largest script-used gaps by owner:
- Watermelon (44) and Network (25): online/community. The Watermelon/OnlineCoordinator
  natives have since been implemented (see [online.md](online.md)), along with
  `SYSTEM_subtractUNIXTimestringFromServerTimestamp` (ELF `0xab3f0`: `%lld` on
  both strings, seconds minus server milliseconds/1000, else 0). As at ELF
  `0xab330`, `SYSTEM_getUNIXTimestamp` returns a `%llu` string, not an int.
  `SYSTEM_ServerTimeStampToDayMonthYear` (ELF `0xab58c`) parses `%lld` server
  milliseconds and returns a local-time `{day, month, year}` int table via
  cellRtc, or null on failure.
- `MATH_MINI`/`MATH_MAXI` (ELF `0xa5ed4`/`0xa5fc8`) take the float min/max and
  return it truncated to an int. Returning a float broke table indexing: GM int
  and float keys differ, so the Milkcrate selection `panels[currentSelection]`
  was null after moving through albums.
- Font atlases are keyed by Unicode code point (Cyrillic from U+0400, U+2122),
  so `print` and its measurement decode UTF-8. Invalid bytes fall back to Latin-1,
  and characters missing from the atlas are skipped.
  These counts predate that work.
- Video (26 missing), Audio (12), and Input (11).
- SAVEDATA, Input, VMDRAWLIST, STRINGHELPER, KEYBOARD, GameSystem and COLOUR.

## Deliberate PC compatibility divergences

For play-mode levels with no `formatVersion` or a value below 2, retail
`Main.gm` clears ground `configureData` as a garbage-collection optimization.
That makes the next ground reset lose its saved geometry. The PC host skips
that clear only for registered entities' configuration tables in legacy play
loads; unrelated tables, editor mode and format-2 levels keep retail behavior.
This keeps old community and development levels playable without patching
version-specific GameMonkey scripts. See
[level format notes](formats/level.md#legacy-play-mode-behavior).

## Car/player colour and motion comparison

Native player drawing (`0x1a17a4`/`0x1a2100`) selects `ground_fill` for the
sticky aura/eye and `ground_noClimb_fill` while rolling. The obsolete
`Player.testDraw` requests `player_out` instead. The host corrects only the
actual player's aura/eye handles, preserving caller alpha/colour, particles,
the `player_fill` centre and vehicle layering. The audited rolling radius is
`1.33 * radius`, rather than `1.3`.

The player remains visible in the native death car, including while airborne.
The host no longer treats vehicle control itself as invisibility; explicit
script visibility requests still apply. Square boosts the car and also
switches the player to rolling mode. The comparison fixture now uses that
same controller button; keyboard `H` boosts without switching player mode.

Renderer initialization (`0x566a8`, float at `0x56698`) explicitly calls
`cellVideoOutSetGamma(CELL_VIDEO_OUT_PRIMARY, 1.1f)`. The host now applies that
display gamma after framebuffer blending and multisample resolution, not to
palette entries. This explains the remaining centre/background tint difference.
With the same base and patch archives, corrected PC and RPCS3 `carTutorial`
captures have matching background `(205,178,66)`, ground `(42,33,15)`, boat
fill `(210,190,153)` and checkpoint outline `(239,224,218)` RGB values.
Empty screenshot flushes must neither apply gamma twice nor clear a
letterboxed image. Intermediate captures retain the uncorrected framebuffer
for subsequent blending and apply gamma only to their captured output.

Timed RPCS3 gameplay captures at approximately 59.94 FPS put the regular car's
flat-ground plateau near `0.0183` world units/ms without boost and `0.0368`
with boost; PC traces are approximately `0.0183` and `0.0367`. These are
coarse travel measurements, not frame-synchronized proof of acceleration or
all-terrain parity. Script thresholds are soft: do not replace their damping
and one-tick overshoot with invented hard caps or solver tuning.

Flat and single-ramp comparison levels were loaded through the native
editor's local save list and the host's `--community-levels` option.
Timed flat-track RPCS3 death-car captures give approximately `0.0181`
unboosted and `0.0381` boosted world units/ms; PC traces give `0.0182`
and `0.0382`. These compare plateaus, not acceleration from rest.

For the unboosted death car, the first eight native flat-track captures cover
acceleration from rest through the plateau. Aligning the screenshot skull
centroid against the PC chassis trace with a constant horizontal offset and a
21.5 ms time shift gives a maximum residual of about `0.03` world units over
these samples. The shift accounts for unsynchronized input and capture; sprite
movement and 100 ms sampling limit precision. Boosted acceleration, braking,
coasting and reverse remain unverified.

Both cars' boosted ramp jumps were also captured on RPCS3 and PC. The regular
car looks close on this ramp, but the death car shows a possible remaining
difference: fitting the same-coloured skull artwork's screenshot centroid
gives an approximate visual apex of `9.04` world units on PC versus `8.69`
on RPCS3. The native images are sampled at 100 ms intervals, and the centroid
also changes with rotation; these are not synchronized body telemetry. This
observation does not establish whether takeoff, contact resolution, mass,
rotation, or another cause differs, nor prove parity on other ramps. The PC
chassis itself peaks around `8.2` world units for the regular car and `9.3`
for the death car. No vehicle physics was changed on the basis of these
comparisons. The retail script repositions the controlled player and assigns
the chassis velocity without creating a player-car joint. On takeover it sets
all car bodies to `PLAYER_COLLISION_CATEGORY`; that category's retail mask
excludes `PLAYER_COLLISION_CATEGORY`, which is also the normal player's
category. Thus ordinary player-car fixture contacts are filtered out during
control rather than coupling the player's mass to the car.

The native body mass rebuild (`0x156078`) accumulates every fixture's stored
mass and inertia without excluding sensors, then recomputes the centre of mass
and adjusts velocity for its shift. The host also includes sensors in its
density-based rebuild. This rules out simply omitting sensor mass as a
justified fix, but does not establish matching fixture densities or inertia.

The native body friction setter (`0x90f40`/`0x33fd4`) updates existing
fixtures, not future ones. Car construction sets roof friction before adding
the other chassis fixtures; the host now preserves each fixture's friction
and mixes the actual contact pair. This fixes roof contacts, but leaves the
measured death-car ramp trajectory unchanged and is not its explanation.

On the death-car ramp, a rough fit to the visible wheel discs also puts both
PC wheels about `0.4` world units higher near the top of the jump at matched
horizontal positions. The skull's image orientation is similar there, so
rotation alone does not appear to explain the entire difference. These wheel
estimates are still based on partially obscured screenshots. Repeating the PC
probe with Square instead of keyboard boost changes the player artwork but
produces the same chassis trajectory.

The skull centroids are much closer near takeoff: at `x` around `56.6`, PC
interpolation and RPCS3 images differ by roughly `0.05` world units, while
near `x=67` the PC image is roughly `0.4` units higher. This is consistent
with a difference accumulating after takeoff, but sparse captures and
changing sprite frames do not distinguish takeoff velocity from the timing
of the script's airborne-gravity transition.

In that PC probe, the death car's rear wheel is still on the ramp at frame
105, and the script reports 66.7 ms airborne by frame 110. Its chassis rises
from `y=7.18` to `y=8.21` across those samples. The host resolves joints and
terrain repeatedly in motion substeps. These PC-only timings do not establish
which solver or contact difference causes the measured image difference.

Subsequent native body telemetry narrows the screenshot concern. The native
car had moved before the earlier boosted capture: its settled chassis was at
`x=13.584`, while the PC fixture started at `x=10`. A temporary PC copy of
the same ramp with only the checkpoint moved to `x=13.584` starts both cars
approximately at rest at the same position, with right and Square held.
The native chassis mass is `3.348900` and each wheel mass is `2.869213`,
matching the PC values. A quadratic fit to four native chassis samples near
the apex gives `y=9.153`, versus the PC's per-frame peak of `y=9.151`.
The original PC start instead peaks at `y=9.294`. Thus the screenshot apex
does not demonstrate a higher PC jump under matched starting conditions.

The debugger pauses and resumes RPCS3 between samples, so this is not a
frame-synchronized proof of full parity. Native rear-wheel contact is present
at chassis `x=55.861` and absent at `x=57.651`; the PC script still reports
grounded around `x=55.9` and approximately 49 ms airborne at `x=57.651`.
The native contact flag was checked against the narrow-phase contact update,
not inferred from a broad-phase contact alone. Later in the descent, chassis
horizontal speeds still differ by approximately `0.001` world units/ms and
the vertical positions diverge at matched `x`. Contact timing, solver behavior,
braking, reverse and other terrain remain unresolved; these measurements do
not justify a physics change on their own.

The normal native frame loop calls the physics manager's virtual update at
0x18aab8–0x18aad8 with the fixed 16.666666 ms interval when the game is not
paused or in the excluded update modes. The manager constructed at 0x35894
uses the vtable at 0x3a0c24; its slot at +0x18 resolves through descriptor
0x413760 to 0x35d28. That wrapper passes the same interval and two velocity
and two position iterations to Box2D at 0x15a140. `Physics.flush` instead
calls the same wrapper with 0.01 in the same units via 0x36d00. The PC host
steps its Box2D world with the same 16.666666 ms interval and the same 0.01
flush, with two velocity and two position iterations. Do not tune physics
from the screenshot apex alone; compare chassis/wheel states around contact
and takeoff first.

The retail physics manager constructs a Box2D world at `0x355a0`; body
creation, contacts and the car's revolute joints use that world. The car
scripts still apply gravity and driving velocities themselves. The PC host is
a strict Box2D host: bodies, contacts and joints are solved only by the
vendored, ELF-modified Box2D island solver (`0x157bd8`), with its slop-aware
partial position correction (`0x15c350`) and warm-started impulses
(`0x15bad0`). Any remaining non-Box2D motion code in `gm_run.cpp` is legacy,
is not a parity reference, and is being removed. The retail car's `getVel`
and `setVel` bindings read and write the Box2D linear velocity directly
(`0x8eff4`/`0x8f118`); the host does likewise for car bodies.

On the original tutorial, the first usable death-car probe is checkpoint UID
1161 on screen `(5,1)`, on its solid platform. UID 507 on `(6,0)` hangs above
an absent introductory floor; its falling trace is not a terminal-speed
comparison.

## Reported regressions

Observed by the user; outstanding confirmations are noted below:

- Downloaded level `offline_19`, screen (10,-1): the player died on an empty-looking
  curved path ("kill player.  i am Platformer_Player null"). That is Main.gm's
  "entering the void" rule: entering two screens in a row whose
  `getEntityCostPerc() <= 0` kills the player. The cost includes
  `groundProcess.getGroundCountOnScreen`, a native GroundProcessNEW method
  (ELF 0x1d0920 -> 0x1ced4c) that the host lacked, so terrain-only screens read
  as void. The host now counts unselected `isGround()` entities whose body AABB
  covers the screen, using the ELF's registration rule (0x1cd798): screens from
  floor(min*k) to floor(max*k), k = 1/39.04 and 1/21.96.

- Credits text showed literal `{(C)}`, `{TM}` and `{(R)}`. The ELF text
  decoder (0x44540) maps these to U+00A9, U+2122 and U+00AE before checking the
  FontSpecialChars icon names; the host now does the same, and the Helvetica
  atlases contain all three glyphs. Other braced text that is not an icon name
  still prints literally.

- In `colinUFO`, reaching the UFO checkpoint no longer spawns the ship.
  Previously, even when the ship spawned, input still moved the player ball
  rather than transferring control to the UFO. The user additionally reports
  that none of the alternate forms work. The host never performed the native
  frame-boundary entity-manager flush, leaving checkpoint vehicles pending and
  invalid for both checkpoint activation and the player's controller-lifetime
  check. Automatic flushing restores vehicle lifetime; committed-only
  enumeration also prevents a constructing SpawnPoint from tagging itself for
  deletion. UFO activation additionally required `isEnabled`/`setIsEnabled`
  to resolve entity shells through `_hostBehavior` and mirror enabled state
  back to the owning shell. Otherwise the original BubbleVehicle contact
  handler still saw a disabled entity after its behavior had been enabled.
  Repository-native fixtures now exercise original car, UFO and firefly
  contacts, sustained takeover, input-driven movement and jump exit. Original
  underwater bubbles use `whoToBubble` rather than controller takeover; their
  fixture checks repeated buoyancy/boost effects and natural sensor exit.
  The firefly movement probe disables the two authored spiral-hazard types
  so hazard timing does not masquerade as a takeover-lifetime failure.
  Retail-script inventory finds exactly three active callers of
  `ENTITYBASE_InstallCommonVehicleBehaviour`: `CarVehicle.gm:422`,
  `BubbleVehicle.gm:124` and `SpiralFireflies.gm:121`; these are the complete
  vehicle-form set, all covered. `Bubbles` is a force-field effect, not a
  fourth controller. Other active `setIsEntityControlled(true,...)` users are
  scripted transport (`PipeBase`, `CraigElevator`, `CraigElevatorExit`,
  `ThePeopleKettleScream`) and the experimental `Chain2`; `DoorSensor`
  controls boulders, not the player. `GravitySquare`/ComputerBoulder install
  a boulder facade but do not transform the actual player. Commented-out
  MelodyStream/WidowsWeb takeovers are not active forms.
  Fixtures use original scripts with isolated profiles and neutral external
  controller input. This does not constitute coverage of every level or
  transport sequence.
- Notes stopped collecting, although checkpoints still worked. Clearing the
  live player fixture registry during entity flush reproduced the note's
  `isAllSensors` rejection; retaining surviving fixtures restores collection
  of an original tutorial note in an isolated runtime probe. The user confirms
  collection is now verified on other levels and play paths as well.
- In `pixeljam2`, the fifth disappearing meteor on the right is missing, and
  a purple meteor between shooting invaders no longer moves back and forth.
  An isolated 600-frame load found no script exceptions, but did not identify
  or exercise the reported screen. A follow-up runtime probe was denied;
  the symptoms were not diagnosed by that probe. The user confirms both
  symptoms are now fixed; the fix details are not recorded here. Static inspection identifies moving
  asteroid UID 13605 on screen (6,0) among six shooting invaders, and finds no
  duplicate saved UIDs. Moving-body impact snapshots now precede separation,
  and the original pre-solve callbacks are dispatched, but neither change is
  a verified fix for these symptoms.
- Startup splash text is misaligned. Native startup text calls still passed
  alignment 1 after the general print API was aligned to the ELF's right=1,
  center=2 values. They now request center explicitly. A focused contract
  exercises the real startup draw path with controlled glyph metrics and checks
  both publisher lines, Queasy Games and the save warning for centered geometry.
  An unmodified 850-frame startup/menu run completed without GM exceptions;
  the user confirms that exact PS3 font metrics, baselines and framebuffer
  comparison are complete and match.
- A save operation reports `attempt to call non function type` at
  `parent.saveState.changeState(parent.SAVESTATE_SAVECOMPLETE)` in `Main.gm`.
  Fresh startup and a subsequent reload of the same isolated profile did not
  reproduce an exception. The user now reports constant failures on campaign
  menu screens, preceded by `Save Error is: 1`. Empty submissions reproduce
  the exact `Main.gm:162` exception through the original retail save states:
  native `SAVEDATA_processRequest` returns 1 without a completed batch
  (`0x18f068`), but the retail error table has no handler for that status.
  The failing call is `SAVE_ERRORS[parent.lastSaveError]()`, not a missing
  `changeState` method; the VM attributes it to the later line. The host now
  supplies a no-dialog handler for status 1 alongside the existing status-0
  handler, without changing native request results or overriding script
  handlers. Retail completion releases the busy state and reports failure
  to the callback for status 1, rather than falsely claiming a save succeeded.
  Focused contracts cover repeated idle completion, a subsequent successful
  write and preserved script error handlers. An isolated runtime driver also
  verifies two idle completions followed by a successful disk write through
  the unmodified retail save states. The user confirms the specific menu action
  has been identified and the reported issue is resolved; details are not
  recorded here.
- colinFactory slowed progressively around its BuzzSawSmall screens and stalled
  for 0.6–0.9 s on entering the ten-gear room. `EntityManager.getEntitiesNear`
  and `getEntitiesRoughlyWithin` were aliased to the all-entities list, so every
  per-entity proximity query scanned the whole level. Both now perform the
  retail spatial query against live physics bounds. World-pinned gears skip the
  jointed pre-solve pass, and motion steps cull motion-inert bodies. The `gears`
  fixture walks the original route and requires a median frame of at most 20 ms;
  the worst entry frame fell from 924 ms to about 60 ms. Steady-state profiles
  show drawing about 1 ms, scripts 5–6 ms and physics 8–9 ms per frame: the
  stalls were CPU-side algorithmic scans, not missing GPU acceleration.
- In colinUnderwater, the player could not enter water: it stopped dead at the
  surface as if it were a wall. `ColinQuicksand.doQuicksand` computes
  `down*downSpeed+forward*lateralMovement`, a vector-by-vector product, which
  the host's vector multiply returned as null; `setVel(null)` then zeroed the
  velocity every step. Vector×vector multiplication is now component-wise,
  matching the script's intent (`forward` (1,0) × lateral (vx,0) → (vx,0)).
  This is the only retail vector×vector use. The retail REALPOINT operator
  registration has not been located in the ELF, so component-wise semantics are
  inferred rather than disassembly-verified. The `water` fixture drops the
  player into the first pool and requires a sustained quicksand touch plus at
  least one unit of sinking. The pool's floor is authored FIRE ground (style 2),
  so touching it kills a player without fire immunity, as the scripts dictate.
- RAM ballooned during play and after completing colinUnderwater. Each
  animation instance deep-copied its source's decoded palette-index frames, and
  instances are never reclaimed. One colinUnderwater session held about 978 MB
  of copies of 24 MB of unique frame data. Index frames are now immutable and
  shared between instances.
- craig2's horizontal lift (platform 1866) turned back at DoorGuard 1863, but
  the guard never fell. Moving-platform obstacle contacts only notified the
  platform; they now notify both entities, as Box2D begin-contact does. The
  `lift` fixture requires the guard to reach FALL and the lift to return home.
- craig2 DoorSensors threw `getdot failed` at `DoorSensor.gm:121`. Retail claims
  crates ("boulders") in `onEntityCollide`; that line, reached only when a
  scanned crate is unclaimed, references an undefined `who`. Force-driven
  bodies' sensor overlaps with non-player entities never dispatched
  `onEntityCollide`. They now dispatch once on overlap entry to both entities.
  The `doorsensor` fixture drops spawned crate 9819 into sensor 9812 and
  requires the claim and SensoredDoor 9811 opening, with no exceptions.
- `touchPeopleTest` threw `getdot failed` every frame at
  `BaseNotePlant.gm:822` (`update`) and `:921` (`draw`) once its
  `BeckTouchPeople_HillsKick` notes (x 1-31 and 274-377, away from the spawn
  at x 196) became active. `HillsKick` and `DrumSquarePercussion` call
  `this.createCircleNoteGraphic(...)`, which no script in the base or patch
  archive defines and the EBOOT does not name, so `graphic` stayed null. The
  retail `Deadmau5Test` variants comment that call out in favour of
  `createCoryExplosionGraphic`. Fixed: the host installs a native
  `createCircleNoteGraphic` fallback on entity behaviors, unless a script
  defines one. It returns the plant's own `createCoryExplosionGraphic` with
  `BaseNotePlant`'s default ADSR table. Its circle parameters are ignored because
  their semantics are unknown. With the spawn moved beside the notes, 200 frames
  went from 1,143 exceptions to none.
- On craig3 screen (8,-2), red boxes from both `CraigCompKicker`s slid across
  the corridor and pooled in the opposite side's recess. `CraigCompKicked` is a
  dynamic Box2D body (mass 1, box plus circle, restitution 0.023) that the
  script steers only with `setVel` and its own gravity. It never calls
  `applyForce`, so the host moved it on the frictionless kinematic carrier
  path: vx stayed constant and it never rolled. Fixed: while its body is solid,
  the host marks it force-driven, so the rigid solver applies mixed contact
  friction, restitution and angular response. Sensor-cached boxes are
  excluded. Traced runs now show both kickers' boxes slowing on the shelf and
  falling down the corridor.
- In sticky mode the player often stuck on bumpy surfaces and steep walls, or
  failed to attach to ceilings (downloaded level 13, screen 0 ceiling).
  `Player.gm` `checkHangTime` blocks a walk direction if any of three
  2·`BACK_CONVERSION` rays hits. Those rays start exactly on the player's own
  circle (`myPos + dir*radius`). The host's `segmentCircle` fell back to the
  exit root, so float rounding let the middle ray hit `Platformer_Player` at
  lambda 0. Both tangents were then blocked, leaving no `bestWalkDir`. Fixed:
  circle rays use only the Box2D entry root (`a = -(c+√σ)`, `0 ≤ a ≤ rr`).
  Starts inside a circle still follow the ELF hit-2 rule, ignored unless
  `alreadyColliding`. Closed polygons report only faces the ray enters, as
  in `b2PolygonShape::RayCast`. Level 13 now attaches to the ceiling on contact
  and walks its full length. The former floor-ledge stall at x≈−2 is gone.

## Verified engine parameters

| parameter | PS3 evidence | host | status |
|---|---|---|---|
| Simulation step | Main loop 0x18a33c: fixed 16.6667 ms steps, accumulator capped at 50 ms (≤3 catch-up steps), time scale at game+3688 | `ScaledFramePacer` | partial: loading, presentation and nonfinite values |
| Sequencer step | 0x16c8b8: `msPerStep = 1000/(bpm/60) × 0.125`; bpm int at +76, steps per pattern at +84 | both sequencers use native float32 operation order; service uses simulation rather than native elapsed time | partial |
| Mixer rate | 48000 Hz (0x27a40); 44100/22050 appear in sample decoding | `audio.hpp` `outRate_ = 48000` | match |
| Physics engine | Modified Box2D 2.1.0 (`Box2d BlockAllocator`, code about 0x150000–0x166000) | persistent vendored Box2D world (strict Box2D host) | library audit in progress; see below |
| Box2D version | Modified **2.1.0**; see the version note below | — | record only |
| Physics tick | frame loop 0x18aab8 → manager virtual slot +0x18 → 0x35d28 → `b2World::Step(16.666666 ms, velIters 2, posIters 2)` | `b2World::Step(16.666666, 2, 2)` | match |
| Physics flush | `GM_PHYSICS_flush` → 0x36d00 → `b2World::Step(0.01, velIters 2, posIters 2)` in the same units as the frame interval | `b2World::Step(0.01, 2, 2)` | match |
| Body control interval | `0x35d28` → `0x2e860` → `0x31f20` passes the world-step interval to thrust, braking and angular acceleration before the world step | uses the world-step interval | interval matches; other pre-step behavior still needs auditing |
| Force integration | `GM_PHYSICSBODY_applyForce` accumulates force and torque; contact updates precede island integration and clearing at `0x157bd8` | queued forces are transferred to the live Box2D bodies before the step; callback-time forces go straight to live bodies | timing covered; full callback lifecycle remains incomplete |
| Gravity | `b2World` built at 0x35848 with gravity (0,0), doSleep = 1; scripts apply gravity | no blanket host gravity | match |
| Box2D tolerances | linearSlop 0.005, angularSlop 2° (0.0349), Baumgarte 0.2 | — | record only |
| Box2D motion and sleep | island solver `0x157bd8`: maximum translation 200 units/step, sleep after 100 ms below linear speed 0.00001 and angular speed 0.0000349066; contact initialization `0x15b4c8`: restitution threshold 0.0005 | vendored Box2D uses these values (default path) | match on the Box2D path |
| Contact position solver | 0x15c350: `C = clamp(0.2 × (separation + 0.005), -20, 0)` | vendored `b2ContactSolver::SolvePositionConstraints` | match |
| Joint enum | REVOLUTE = 1, DISTANCE = 3, PIN = 9, RELATIVE = 10 | same | match |
| GM debug mode | host calls `SetDebugMode(true)` | | performance candidate (see tier 2) |

The native 0.01 step is specific to `Physics.flush`; the normal step passes
the 16.666666 ms frame interval directly to the same wrapper. The earlier
interpretation of the flush constant as 0.01 seconds was incorrect.

The vendored 2.1.0 source is under `pc/third_party/box2d-2.1.0`, and
`pc/src/box2d_world_bridge.hpp` owns the host's single persistent `b2World`:
bodies, fixtures, joints, contacts, impulses and sleep state persist across
steps, using stable identities and transient GM callback data. Enabled scene
entities' dynamic bodies, static bodies and the separate screen-wall bodies all
live in that world, using live local fixtures and transforms, including sensors.

Joints map one-to-one onto the ELF joint factory (`0x15e450`): revolute (1),
distance (3), PIN (9) and relative (10). The PIN joint is its own class
(`b2PinJoint`, vtable `0x3a3340`; ctor `0x15ff64`, init `0x1600d0`, velocity
`0x160300`, position `0x1606f0`). It is a single-body joint whose second
"body" is the pinned body's own pose captured at construction: it holds the
anchor to that point and measures its angle as `(initialAngle − angle) − ref`,
with an optional limit and motor. It is not a revolute joint to a ground body.
Retail users are `SpiralLightBulb`, `SpiralStaircaseLightBulb` and
`DrumSquare2` (`GoAroundGuy`'s pin is disabled). The relative joint is an
ELF-derived custom joint: its constructor records body A's linear velocity;
the type-specific method at `0x1631dc` adds the change since that snapshot to
body B's linear velocity, then refreshes the snapshot. Its vtable slot `+0x1c`
is called for each velocity iteration of the island solver (`0x157bd8`).
`setRelativeVel` (`0x3507c` → `0x163240`) writes a separate vector at
`+0x6c/+0x70` that the solver method does not read. No retail script uses the
relative-joint API. The host snapshots joint definitions at script setup and
creates the native joint at the next synchronization; a PIN recreated later
(for example after its body is rebuilt) re-pins at the body's current pose
while keeping the setup angle offset. The game's prismatic (2) and type 11
joints have no host mapping; no retail script was found that uses them.

The bridge tracks touching fixture pairs by body/fixture identity, including
compound and sensor contacts, and removes them on native end or fixture
retirement. Collision predicates, entity iteration and collision-info queries
use that map and the native world manifold. For represented fixture pairs,
`onEntityCollidePreSolve` runs on native BeginContact, including sensors; the
Box2D PreSolve listener does nothing. During that callback the first side
sees the new contact before the second side does, as in the ELF. Entity pairs
dispatch collision on their first game frame, touch on subsequent frames, and
separation on their last fixture's EndContact, including retirement during
synchronization. Separation queries preserve each side's staged contact
visibility. Exact post-step pair ordering and callback-time retirement are
still unverified, and the host still moves scripted static bodies outside the
Box2D step. Do not tune or compare trajectories before matching the world
lifecycle and synchronized initial states.

`PhysicsData.getCollisionInfo(other)` (ELF `0x8bb5c`) looks up the entity-pair
contact record and returns null when none exists; the host previously always
returned an info table. Craig drones (`CRAIG_DRONE_ChangeToKnockdownPhysics`)
swap their solid standing shape for the seated one only when
`!?getCollisionInfo(player)`, so the knocked-down CraigBoardroomExec2 on craig1
screen (3,0) kept an invisible standing hitbox that the player rested on.

Retail EndContact (0x376a0) removes each fixture contact from the entity maps
through 0x31308. When the last contact for a pair disappears, 0x31308 invokes
the entity's +0x5c virtual method, resolved to `onEntitySeparate` (0x5d5a0),
before removing the pair record. The host implements that timing for represented
pairs, although callback-time destruction remains incomplete.

Retail `PhysicsData.removeBody` (`0x9291c` → `0x2edd8`) selects a nonnegative
argument by the body's object ID, not its position in the body list; any
negative argument removes all bodies. Its body destructor (`0x31af0`) retires
attached joints and calls Box2D body destruction (`0x158cf4`) immediately when
the world is unlocked. The host likewise selects by object ID and accepts any
negative argument to remove all. For represented bodies outside a physics step, the host now
destroys the native body immediately, dispatching staged separation callbacks
before retiring host geometry. Reentrant destruction and physics stepping are
guarded while those callbacks run; retirements requested during the step or
that callback still wait for synchronization. Retail `removeShape`
(`0x92ce4` → `0x2f180` → `0x324a8`) selects a fixture by index and calls
Box2D fixture destruction (`0x156410`), also subject to the world lock. These
API and callback-lifecycle differences remain open; the host does not yet bind
`removeShape`. Locked wrapper teardown must be audited separately rather than
assuming deferred destruction matches it.

Retail fixture creation (`0x1562a0`) appends to the body's fixture list rather
than prepending as in upstream Box2D 2.1.0. The vendored Box2D
preserves creation order, matching the indexed fixture traversal at `0x32470`.

The retail world body list (`0x158a4c`/`0x158f3c`) is doubly linked with head at `world+0x210`
(`next` at `+0x68`) and tail at `+0x214` (`prev` at `+100`). New bodies are
prepended at the head. When mass changes a body's static/dynamic type, it is
unlinked and re-inserted at the head if static or the tail if dynamic, so
dynamics are contiguous at the tail. The island solver
seeds from the tail via `prev`, stopping at the first static body (the
world Solve function near export line 186972).
The vendored world now keeps a tail pointer, reorders on type change
(`b2World::ReorderBody`) and seeds islands from the tail. The earlier
handoff's "create at tail" was a misreading; creation matches upstream.
The flag clear (`0x159db8`), synchronization (`0x15a0b0`) and continuous
collision (`0x1591b0`) traversals are ported; see the library audit below.

Contact-core audit: the
vendored world matches the ELF for `b2Contact::Update` (`FUN_0015af88`: sensor
bit gating PreSolve, continuous flag from static/bullet bodies, wake-up on
manifold loss, impulse carry-over by contact id, Begin/End on pointCount
transitions), the contact-type registry (`FUN_0015ac64`: only circle/circle,
polygon/circle and polygon/polygon exist, no edge shapes), the
polygon-versus-circle manifold (`FUN_00150000`), and the contact-solver
constructor (`FUN_0015b4c8`: per-fixture friction override, one-shot
restitution disable, -0.0005 restitution threshold, equalized mass, block
solver condition number 100). A lost ceiling contact at the sticky corner is
therefore not a Box2D core difference; remaining suspects are the host layer:
shape conversion, `setVel`/anchor sequencing, and player body configuration.

Physics path: the host is strict Box2D. After the native world step,
`stepHostMotionStep` adds no adhesion, friction, carry or other motion:
massless bodies are static in retail and Player.gm owns sticky/hang behaviour
through contacts. Movers carry real fixtures and retail masses (`setMass` is
a density; bullets 999, GoombaCritter 0.1). Circles rest 0.005 outside
polygon edges, overlap is removed gradually, screen walls use
`SCREENWALL_COLLISION_CATEGORY` (1024), and bullets stop through the retail
`bulletCache.reclaim` effects rather than host logic. Box2D reports contacts
only after a world step. `Physics.flush` performs a 0.01 ms step, and the
retail `getCollidingEntities` iterator exposes live contacts. Box2D has no
instantaneous downward carry; the rider follows through Player.gm gravity.

Large-level profiling on carDLC screen (12,-1) found that rebuilding every
enabled static fixture dominated the native bridge preparation. Static body
specs are now cached against their GM-table mutation stamps, and each successful
Box2D step includes only geometry candidates in the swept/correction bounds of
active dynamic bodies. Ground geometry is gathered only for those candidates;
a rejected native sync still gathers the full set. Cached entity slots and the
motion-inert partition also avoid repeated table lookups while scanning the full
registry for dynamic bodies; relevant static entities are visited in registry
order. With a temporary spawn overlay to reach the target screen, the latest
600-frame run averaged 497 bodies and 756 fixtures (down from about 6,060 bodies
and 7,506 fixtures), with 473 candidate grounds. The final warm 120-frame window
averaged 21.1 ms of work, including 2.6 ms of physics and 13.9 ms of scripts,
with a 27.1 ms p95. The motion partition (static/inert/disabled entity classes)
is now maintained per slot: an invalidated entity entry flags only its own slot
for reclassification instead of forcing a whole-registry rebuild, which had run
every frame. Filtered ground gathering visits only candidate slots. Screen (12,-1)
now averages 13.7 ms of work (p95 15.6 ms) and the bubble-heavy screen (9,0)
14.0 ms (p95 15.3 ms).

The bubble-heavy carDLC screen (9,0) exposed another whole-registry scan:
`PhysicsData.getCollidingEntities` searched all 7,323 entities on every call,
including empty native contact queries. Fourteen active CarBoost entities spent
roughly 59 ms per frame in their updates. Empty queries now return immediately;
nonempty queries resolve owners through the GC-rooted Box2D entity identity map
and cached registry slots, preserving registry order, screen-wall handling,
contact visibility and the existing validation/fallback path. Temporary runtime
comparison against the original traversal reported no mismatches over at least
1,080 nonempty queries on screens (9,0) and (12,-1); that diagnostic was removed.
CarBoost updates now cost about 0.4 ms per frame, and screen (9,0)'s final warm
window fell from 94.0 ms work / 105.9 ms p95 to 25.4 ms / 41.1 ms. The same fix
reduced CarVehicle updates on (12,-1) from about 14 ms to 1.2 ms per frame.
These runs still show residual host update/draw overhead and frame-time spikes.
The popping sound was not the bottleneck: decoded PCM is cached and shared,
the original Bubbles script elects a single pop-loop emitter per screen, and
audio profiling showed 1-4 total voices with no callback budget overruns.

Step measurement: `SS_BOX2D_STATS=1` prints `box2d steps native N fallback M`
after the final `frames` line, plus one-time `box2d: sync rejected` /
`world unsupported` reasons; any nonzero fallback count is a host bug to fix,
not an alternative physics path. Joints whose bodies belong to disabled
(culled) entities are dropped, as the retail body destructor retires them.
After the library audit, `campaignTutorial`, `hotwheels`, `colinFactory`,
`carDLC`, `craig2`, `vic4_master` and `beckSpiralStaircase` (live PIN joints)
each ran 900 frames natively with 0 fallbacks and no script errors.

The retail body velocity setters directly mutate live Box2D velocity; transforms
and mass changes are rejected while the world is locked (0x1565a0/0x156720).
The host forwards represented bodies' setters and exposes live values during
contact callbacks, while rejecting locked transforms and mass updates. Retail
`setSpeed` (0x32c00) can assign velocity without waking a sleeping body; the
host preserves that state instead of discarding the persistent world. Mutable
`getPosRef`/`getVelRef` writes now update live represented bodies; a position
reference changed during a locked callback is applied after the step unlocks.
Fixed-rotation behavior and full custom-joint solver parity still require audit.

**Box2D version.** The executable is stripped, so it has no Box2D class names
or version string. The version was identified from the code instead, by
comparison with the 2.1.0 (`b2_version = {2, 1, 0}`), 2.1.1 and 2.1.2 sources:

- **Shape types:** the contact factory (`0x15acd8`) indexes a 2×2 register
  table at `0xf68020`. Its initializer registers only circle–circle,
  polygon–circle and polygon–polygon. Box2D 2.2 would register a 4×4 table
  including edge and chain shapes.
- **Contact constructor (`0x15aea0`):** it sets `e_sensorFlag` (0x01) and
  `e_continuousFlag` (0x02, when either body is static or a bullet). Touching
  is 0x10. This matches 2.1.0 exactly. 2.1.1 and later use island 0x01,
  touching 0x02 and enabled 0x04, and have no contact sensor/continuous flags.
- **Body:** a `uint16` flags field followed by `int16` type, with
  `e_staticType == 0`, bullet 0x08, and contact destruction clearing
  `e_sleepFlag` (0x02), all as in 2.1.0.
- **Transforms:** a 6-float form with a `b2Mat22` rotation; 2.2 uses `b2Rot`.
- **Polygon collision:** uses the stock relative/absolute tolerances
  0.98/0.001.

The game uses a modified build, not stock 2.1.0:

- **Fixtures** (`b2Fixture::Create`, `0x157460`) have extra fields: a value at
  `+0x34` from the definition, a 32-bit field at `+0x40` after the filter
  shorts, flags at `+0x45`/`+0x46`, and `m_isSensor`/`m_userData` at
  `+0x44`/`+0x48`. They also store a fixture back-pointer at `shape+0x14`.
  The native sensor setter (`0x1572e8`) wakes the owner and updates each
  associated contact's sensor flag from **both** fixtures. The filter setter
  (`0x1573d0` → `0x157388`) flags existing contacts for filtering; it does not
  itself buffer a broadphase proxy. How stationary overlaps re-enter after a
  filter change remains to be verified across the complete native call path.
- **Fixture materials:** the definition reset (`0x38068`) defaults friction to
  0.2, player friction to 0.3 and restitution to zero. The contact solver
  (`0x15b4c8`) mixes the ordinary friction coefficients, except that a
  player's opposite fixture uses its player-friction coefficient. If both are
  players, the solver selects fixture A's player friction and fixture B's
  ordinary friction. Either fixture's one-shot flag suppresses restitution
  and both flags are cleared when the solver initializes that contact.
  `disableRestitutionThisFrame` (`0x34084`) sets every existing fixture's flag;
  it remains set until a contact is solved. Collision groups are signed
  32-bit values. The vendored Box2D implements these rules; its player flag
  mapping from host entity ownership still needs full lifecycle verification.
- **Polygons** are 0x30 bytes. Their centroid is at `+0x18`, and they hold
  heap pointers to vertex and normal arrays with a stored count. Stock
  polygons have fixed arrays limited to `b2_maxPolygonVertices` (8). The
  ELF and the vendored port use dynamically sized arrays without a vertex
  limit; byte-sized contact features and GJK cache indices wrap identically.
  `Set` (`0x154038`), `ComputeCentroid` (`0x153f20`) and `ComputeMass`
  (`0x154a40`) are ported with the ELF's fused arithmetic and missing
  asserts (degenerate centroids scale by 2^22). `Normalize` uses the Cell
  `frsqrte` estimate plus three fused Newton steps at all 21 ELF sites. The
  library is built with `-DNDEBUG -mfma -ffp-contract=fast` to match the
  GCC 4.1.1 assert-free, FMA-contracted build. Script-built polygon and edge
  fixtures pass their vertices directly to the matching Box2D setters, keeping
  concave and clockwise polygons and zero-length edges unchanged; only
  synthesized legacy fixtures retain host convexity validation.
- **Position correction:** the maximum is effectively 20 (see the contact
  position solver row), with the clamp applied after multiplying by Baumgarte.
  Stock 2.1.0 clamps before multiplying, so changing only the shared
  `b2_maxLinearCorrection` would not reproduce the native contact solver.
  The distance-joint position solver (`0x15d5b0`) also clamps to ±20.
- **Motion, sleep and restitution:** `0x157bd8` caps translation at 200 per
  step and sleeps after 100 ms with linear/angular speed below 0.00001 and
  0.0000349066. `0x15b4c8` uses a 0.0005 restitution velocity threshold.
  These replace stock 2.1.0's 2, 0.5, 0.01, 0.0349066 and 1 respectively.
- **High-accuracy islands:** `setIsNeedsHighAccuracy` (`0x97250` → `0x353ac`)
  sets the joint definition flag unconditionally, regardless of its argument;
  `0x15e3d8` copies it into the joint. During normal island solving
  (`0x157bd8`), any flagged joint selects 60 velocity and 81 position
  iterations, still allowing the position solver to exit early. The host
  passes that flag through.
- **Joint mutations:** `setRevoluteAngularConstraint` (`0x96620` → `0x350f0`)
  writes the joint definition; `setupJoint` (`0x95c88` → `0x348fc`) creates the
  live joint from it. Changing that definition afterwards does not update an
  existing joint. `setPinAngularConstraint` (`0x3517c`) and `setPinMotor`
  (`0x34e00`) likewise change only their definition. The one-argument motor
  overload writes zero speed and torque. `setIsNeedsHighAccuracy` also writes the definition,
  while `setIsBodiesCollidable` (`0x9600c` → `0x34c44`) changes the live
  joint when one already exists. The host snapshots the definition at setup,
  even when setters are called before the first physics step; collision changes
  also reach an existing joint immediately.

**Library audit (ELF vs. vendored source).** Every Box2D function in the ELF's
physics range has now been compared with the vendored source; fixes were
ported with `// PS3 ELF 0x...` comments. Results beyond those listed above:

- **Dynamic tree / broad-phase / contact manager:** the tree's node pool
  starts at 0x20000 nodes (`0x152340`) and doubles. Fat AABBs extend by 0.1
  with a 2× displacement multiplier (`0x1529b0`, `0x152cd8`). `MoveProxy`
  treats NaN bounds as still contained, and `InsertLeaf`/`RemoveLeaf` follow
  the ELF's NaN-sensitive min/max/abs and descent (NaN cost descends child1).
  The ELF has no `Rebalance` or `ComputeHeight`; neither is called. Queries
  use a shared 1024-entry stack; a zero-length ray returns before searching.
  Pair sorting (`0x32fe90`: proxy A then B), dedupe, `AddPair` (`0x156ca8`:
  same body, both static, existing contact, connected joint, then filter;
  head insertion into the world and both bodies' lists), `Collide`,
  `FindNewContacts` and the signed-group default filter (`0x15a978`) match
  stock. A filter change only flags existing contacts: a stationary overlap
  previously rejected is not re-paired until a proxy leaves its fat AABB or
  the fixture is recreated. The bridge recreates fixtures when their geometry
  changes, which re-pairs stationary overlaps; that is a host-side path.
- **Body / fixture / contacts / circles:** the body constructor is `0x156910`
  (both sweep centres copy the position). `ResetMass` (`0x156078`) and
  `SetMassData` (`0x156720`) share the ELF's centre/velocity update, keep NaN
  masses and inertias, and treat a body as static only when both inverse mass
  and inverse inertia are zero. `SetTransform` (`0x1565a0`) synchronizes each
  fixture with a single-transform AABB and zero displacement (`0x157810`);
  `SynchronizeFixtures` (`0x156af4`) and fixture `Synchronize` (`0x1576cc`,
  NaN keeps the first box) are ported. Fixture `+0x34` is restitution, `+0x45`
  one-shot restitution suppression and `+0x46` the player flag. Circle
  collision (`0x14ff00`) and circle `TestPoint`/`ComputeAABB`/`ComputeMass`/
  `RayCast` (`0x153800`–`0x153a80`) follow the ELF, including a ray starting
  inside a circle reporting a hit at fraction 0 with a zero normal (the ELF
  stores `hit = 2`; all retail callers only test nonzero). The contact
  factory, constructor, `Update`, `Evaluate` and `ComputeTOI` (`0x15b308`)
  match.
- **World / island:** constructor (`0x158888`), `CreateBody`/`DestroyBody`
  (`0x158a4c`/`0x158cf4`), `Solve` (`0x159d10`), `SolveTOI` and the island
  constructor, report and `SolveTOI` (`0x158370`) match. The ELF destructor
  (`0x1589e4`) only releases the broad-phase and allocators. `Step`
  (`0x15a140`) computes no tree height and, for a NaN timestep, still records
  `inv_dt` and runs `Solve`. `CreateJoint`/`DestroyJoint` (`0x15900c`/
  `0x158b20`) accept a null second body (treated as static, with no edge).
  `RayCast` (`0x15a450`) uses the ELF's fused hit-point order. The island's
  angular sleep threshold is the ELF bit pattern `0x30a77719`, two ulp above
  `b2_angularSleepTolerance`. Controller lists in the ELF world are always
  empty and are not ported. `DestroyBody` re-reads the joint list head after
  each joint so a single-body PIN joint (both edges on one body) is safe.
- **Joints:** distance (`0x15d0d8`/`0x15d3d0`/`0x15d5b0`) and revolute
  initialization/position solving (`0x1635a8`/`0x163dc8`) are ported,
  including NaN-faithful limit tests and PPU clamps. Revolute velocity solving
  (`0x1638a8`) uses PPU-ordered fused/subtracted arithmetic in the shared
  2x2/3x3 solves. The base joint's position method (`0x15e91c`) returns true;
  `e_unknownJoint` maps to a no-op joint with that result. Warm starting scales
  impulses by `dtRatio` (or clears them). Joint edges are prepended.
- **Circle/polygon collision:** `b2PolygonAndCircle` (`0x150000`) now retains
  the ELF's transform and dot-product order, including its three Newton
  refinements when normalizing a vertex contact.

Remaining Box2D-library gaps are ELF bookkeeping with no solver effect (shape
ID registry, copies of category/mask on shapes, a live-fixture counter, and
controller lists). Host-side parity (world lifecycle, scripted static-body
motion, fixture recreation) is tracked above.

The Make-built runtime is Box2D-only: the legacy-solver environment override
is ignored, and failed native synchronization/steps are reported without
falling back to host motion. The old fallback implementation remains in
`gm_run.cpp` but cannot be selected by the active host build.

A host port should therefore start from 2.1.0 and reapply these differences.
2.1.2's TOI solver and contact flags must not be substituted.

## Value mismatches

The remaining mismatches are `OSID_*` (ELF: PS3 2, NGP 3, WIN32 0,
OSX 1). Controller codes now use the recovered native registrations.

Level JSON contains no category or enum fields, and scripts pass only literal `0`
to category setters, so these are low risk. Align them only when touching the
affected native; keep the `SYSTEM_GetOSID() == OSID_PS3` invariant.
`OSID_PS4` and `OSID_VITATV` use their ELF values, 4 and 5. The host retains
its PS3 value of 1 and assigns OSX 6 so all platform identifiers stay distinct.
All remaining script-used constants now have native values, including playback
styles, effect parameters, text/render-buffer flags, tutorial recording mode,
`NULL=0` and retail version metadata. Registration does not implement the
corresponding missing effects, render modes, recording or touch-device behavior.
The refreshed audit has no missing script-used constants; its four deliberate
platform-ID differences and unresolved invalid-voice backing value remain.

The numeric mismatches that matter:

| constant | ELF | host | note |
|---|---|---|---|
| `PX2SW` (248 uses) | 0.0406667 (= SW 0.61 / 15) | 0.0406667 | Aligned with the ELF, together with `SW`. |
| `BASE_NOTE` (53) | 96 | 96 | Retail uses this as an unpitched sentinel, not as the C4 sample root. |
| `SIXTEENTH/EIGHTH/QUARTER_NOTE` | 1/2/3 | 1/2/3 | Sequencer quantization translates enum IDs to steps and skips the current boundary (ELF 0x16ceb0, 0x16cffc). |
| `PHYSICSJOINTTYPE_PIN` | 9 | 9 | The host pin setup and solver do not depend on the old value. |
| `ALL_COLLISION_CATEGORIES` | 65535 | 65535 | Aligned with fixture filters. |
| `SELECTED_ENTITY_DESCRIPTION` | 2 | 2 | Distinct from the ground-description bit (1). |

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

## Compatibility with existing optimizations
- The frame pacer, lock-free audio and cached draw lists all agree with the
  PS3's structure: a fixed 16.667 ms step with ≤3 catch-up steps, and per-list
  recorded commands.
- Draw commands recorded only while an entity constructor runs are setup-time
  cache data, not a draw pass. Do not submit those lists unless a later draw
  calls or queues them. Likewise, `Video.beginShape` results are cached geometry:
  `endShape` must not also paint them into the immediate Video list. This avoids
  construction-time text and shape geometry leaking onto loading screens while
  preserving their later cached draws.
- Native support-geometry caching and the shell/behavior bridge do not conflict
  with any ELF API. The new PHYSICSBODY setters must invalidate the per-step
  support cache the same way existing reconfiguration does.
- Like Box2D, the host only pairs contacts involving non-static bodies: a
  spatial index of entity geometry culls player touches and sleeping-island
  checks, and motion-inert entities are skipped. Player-touch culling must
  refresh its candidates after any callback changes geometry (a checkpoint
  moves the player onto its vehicle within the same pass). Contact-event
  dispatch suspends GC for its lifetime instead of rooting physics tables.
- Script GC pacing is a host-only concern: retail scripts never call the GC
  natives. Scripts allocate about 0.9 MB per frame in ordinary play. GameMonkey
  allocates black while tracing and destroys a cycle's garbage only after the
  next trace, so usage swings by about two cycles of allocation. With GM's
  auto-limits, the gap between the soft and hard limits was too small for that
  swing. The hard limit then forced a ~25 ms `FullCollect` about once a second,
  seen as a rolling stutter on craig1 (3,0).
  `ScriptGcPacer` disables auto-limits and sets soft = 1.25 × the live heap
  measured after each full collection (minimum 16 MB). It sets hard = soft +
  max(64 MB, live heap). It speeds up tracing only over the last quarter of the
  gap. Do not let the soft limit drift below the live heap: GC would then trace
  the whole heap every few frames. Do not derive limits from post-reclaim usage
  either: GM destroys garbage lazily while usage is above the soft limit, so
  that feedback ratchets memory upward.
- Entity update flags (`constructorSetNo*`) must apply to the corresponding
  update phases, not indiscriminately to drawing or collision geometry.
- Large levels (for example, `carDLC_metal`: 5,215 entities, ~3,400 enabled)
  exceeded the 16.7 ms frame budget, which made the pacer drop about half of
  the presented frames. Retail Main enables most entities, as on PS3. The cost
  came from host passes that rediscovered static facts about every `__ss_all`
  entry with string-keyed table lookups each step or frame. These caches remove
  that cost; all of them are invalidated by table writes:
  - A per-slot motion partition (quiet-disabled / quiet-inert / other) sits on
    the watched geometry entries. Sleeping islands, pre-physics, carrier
    clearing, and the step/draw passes skip the quiet classes.
  - Per-slot step/draw facts (`EntityStepFacts`) are validated against the
    `gmTableObject` stamps of the behavior, its link, flag owner and voice
    owner. Stamps change on every real mutation and are unique per
    allocation.
  - Player ground support skips grounds whose cached bounds miss the player,
    unless a PreSolve callback ran.
  - Ground drawing queries the geometry index for the view.
  - Spawn reveal and music registration skip their registry scans while
    nothing is pending.

  The frame cost fell from ~16.7 ms (p95 21.8) to ~7.8 ms (p95 9.4). Rendered
  output is pixel-identical. A higher `tris` total only means fewer frames
  were dropped. Any new whole-registry pass should use these caches rather
  than per-entity `Get` calls.
