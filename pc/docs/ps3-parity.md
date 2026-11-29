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

The initial registration audit could not use Ghidra: downloading JDK 25 and
Ghidra 12.2 was not permitted. It therefore uses `llvm-objdump` with small
Python analyses for the binary's registration pattern. Subsequent targeted
native-behaviour investigations use the Cell-aware Ghidra project in read-only
mode without rerunning analysis.

Two other steps were not permitted during the initial audit:
- **Adding a temporary event-count probe** to diagnose the native selftest
  failures (since fixed; see "Resolved regressions").
- **Copying the generated reports into `pc/docs`.**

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
    recovery and focused Python contracts now prevent that false value.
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
- Watermelon (44) and Network (25): online/community.
- Video (26 missing), Audio (12), and Input (11).
- SAVEDATA, Input, VMDRAWLIST, STRINGHELPER, KEYBOARD, GameSystem and COLOUR.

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

For a less obstructed comparison, `pc/tests/car_parity_tracks.py DIR` generates
flat and single-ramp `.ZSN` levels for both cars. Each pair differs only in
checkpoint type. The same files were loaded through the native editor's local
save list and the host's `--community-levels` option. On the flat track,
timed RPCS3 death-car captures give approximately `0.0181` unboosted and
`0.0381` boosted world units/ms; PC displacement traces give `0.0182` and
`0.0382`. The boost capture starts after unboosted travel, so these numbers
compare plateaus, not acceleration from rest.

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
calls the same wrapper with 0.01 in the same units via 0x36d00. The host uses
a fixed 16.667 ms normal tick but advances 10 ms on an explicit flush. Its
ordinary joint solver uses at least four substeps with twelve velocity and
twelve position passes per substep. Neither discrepancy is proof of the
jump's cause. Do not tune the solver from the screenshot apex alone; compare
chassis/wheel states around contact and takeoff first.

Direct ELF-to-host comparison confirms broader solver differences. The
retail physics manager constructs a Box2D world at `0x355a0`; body creation,
contacts and the car's revolute joints use that world. The car scripts still
apply gravity and driving velocities themselves. The PC host instead has a
custom solver: its jointed-body path solves joints before each substep, then
integrates and resolves contacts, rather than the native island's combined
joint/contact velocity iterations followed by integration and position
iterations (`0x157bd8`). Native static contacts receive slop-aware partial
position correction (`0x15c350`); the host's jointed-body/static-ground path
immediately removes the full detected penetration. Native contact solving
also supports warm-started impulses (`0x15bad0`); the host's
`resolveBodyContact` initializes its impulses to zero on each call.
These are real implementation differences, not proof that any one causes
the reported car behavior. The retail car's `getVel` and `setVel` bindings
read and write the Box2D linear velocity directly (`0x8eff4`/`0x8f118`);
the host does likewise for car bodies.

On the original tutorial, the first usable death-car probe is checkpoint UID
1161 on screen `(5,1)`, on its solid platform. UID 507 on `(6,0)` hangs above
an absent introductory floor; its falling trace is not a terminal-speed
comparison.

## Reported regressions

Observed by the user; outstanding confirmations are noted below:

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
  went from 1,143 exceptions to none. The `processes` self-test covers the
  fallback.
- On craig3 screen (8,-2), red boxes from both `CraigCompKicker`s slid across
  the corridor and pooled in the opposite side's recess. `CraigCompKicked` is a
  dynamic Box2D body (mass 1, box plus circle, restitution 0.023) that the
  script steers only with `setVel` and its own gravity. It never calls
  `applyForce`, so the host moved it on the frictionless kinematic carrier
  path: vx stayed constant and it never rolled. Fixed: while its body is solid,
  the host marks it force-driven, so the rigid solver applies mixed contact
  friction, restitution and angular response. Sensor-cached boxes are
  excluded. Traced runs now show both kickers' boxes slowing on the shelf and
  falling down the corridor. A `motion` self-test covers the case.

## Verified engine parameters

| parameter | PS3 evidence | host | status |
|---|---|---|---|
| Simulation step | Main loop 0x18a33c: fixed 16.6667 ms steps, accumulator capped at 50 ms (≤3 catch-up steps), time scale at game+3688 | `ScaledFramePacer` | partial: loading, presentation and nonfinite values |
| Sequencer step | 0x16c8b8: `msPerStep = 1000/(bpm/60) × 0.125`; bpm int at +76, steps per pattern at +84 | both sequencers use native float32 operation order; service uses simulation rather than native elapsed time | partial |
| Mixer rate | 48000 Hz (0x27a40); 44100/22050 appear in sample decoding | `audio.hpp` `outRate_ = 48000` | match |
| Physics engine | Modified Box2D 2.1.0 (`Box2d BlockAllocator`, code about 0x150000–0x166000) | custom solver by default; `SS_BOX2D_JOINTS=1` enables the experimental persistent Box2D world | baseline parity not established |
| Box2D version | Modified **2.1.0**; see the version note below | — | record only |
| Physics tick | frame loop 0x18aab8 → manager virtual slot +0x18 → 0x35d28 → `b2World::Step(16.666666 ms, velIters 2, posIters 2)` | fixed 16.667 ms; custom joint solver uses substeps and more iterations | timestep matches; solver differs |
| Physics flush | `GM_PHYSICS_flush` → 0x36d00 → `b2World::Step(0.01, velIters 2, posIters 2)` in the same units as the frame interval | 0.01 ms with the Box2D probe; 10 ms with the default solver | probe timing matches; default differs |
| Body control interval | `0x35d28` → `0x2e860` → `0x31f20` passes the world-step interval to thrust, braking and angular acceleration before the world step | uses that interval with the Box2D probe; default solver retains its fixed 0.01 multiplier | probe interval matches; other pre-step behavior still needs auditing |
| Force integration | `GM_PHYSICSBODY_applyForce` accumulates force and torque; contact updates precede island integration and clearing at `0x157bd8` | the Box2D probe transfers queued forces and forwards callback-time forces to its live bodies; the custom solver pre-applies forces | probe timing covered; full callback lifecycle remains incomplete |
| Gravity | `b2World` built at 0x35848 with gravity (0,0), doSleep = 1; scripts apply gravity | no blanket host gravity | match |
| Box2D tolerances | linearSlop 0.005, angularSlop 2° (0.0349), Baumgarte 0.2 | — | record only |
| Box2D motion and sleep | island solver `0x157bd8`: maximum translation 200 units/step, sleep after 100 ms below linear speed 0.00001 and angular speed 0.0000349066; contact initialization `0x15b4c8`: restitution threshold 0.0005 | vendored Box2D uses these values; custom solver remains default | Box2D probe only |
| Contact position solver | 0x15c350: `C = clamp(0.2 × (separation + 0.005), -20, 0)` | scripted carriers remove approach overlap fully and correct pre-existing overlap by `(pen − 0.005)(1 − 0.8²)` once per tick | Box2D probe only |
| Joint enum | REVOLUTE = 1, DISTANCE = 3, PIN = 9, RELATIVE = 10 | same | match |
| GM debug mode | host calls `SetDebugMode(true)` | | performance candidate (see tier 2) |

The native 0.01 step is specific to `Physics.flush`; the normal step passes
the 16.666666 ms frame interval directly to the same wrapper. The earlier
interpretation of the flush constant as 0.01 seconds was incorrect.

The vendored 2.1.0 source and version/joint contract are under
`pc/third_party/box2d-2.1.0` and `pc/tests/box2d_compat_contract.cpp`. The
opt-in path is only a probe. `pc/src/box2d_world_bridge.hpp` now retains
its Box2D world, bodies, fixtures, joints, contacts, impulses and sleep state
across motion calls, using stable identities and transient GM callback data.
Revolute and distance joints, including non-vehicle joints, and type-9 pins can
coexist in that world; pins map to revolute joints against a persistent world
anchor, using angular limits and motor settings captured at setup. This mapping is not proof
of solver parity with the retail custom pin joint. Type-10 relative joints use
an ELF-derived custom Box2D joint, not a standard revolute or distance joint.
Its constructor records body A's linear velocity;
the type-specific method at `0x1631dc` adds the change since that snapshot to
body B's linear velocity, then refreshes the snapshot. Its vtable slot `+0x1c`
is called for each velocity iteration of the island solver (`0x157bd8`).
`setRelativeVel` (`0x3507c` → `0x163240`) writes a separate vector at
`+0x6c/+0x70`; its role is not established by that solver method, which does
not read it. The accessors at `0x163390` and `0x1633d0` belong to a different
joint's vtable. The host snapshots the first body's velocity at script setup,
even when its Box2D joint is created at the next synchronization; the stored
snapshot persists inside the joint across iterations and steps. No retail
script use of the relative-joint API was found in the base and patch audit.
As with other probe joints, delayed creation, destruction and fallback
transitions are not yet fully native. The world
also runs without joints. Enabled scene entities' dynamic bodies
participate alongside static bodies and separate screen-wall bodies, using live
local fixtures and transforms, including sensors. Managed dynamic bodies are
not integrated a second time by the custom motion passes. The bridge tracks
touching fixture pairs by body/fixture identity, including compound and sensor
contacts, and removes them on native end or fixture retirement. For represented
bodies, collision predicates, entity iteration and collision-info queries use
that map and the native world manifold; fallback geometry still uses the host
queries. For represented fixture pairs, `onEntityCollidePreSolve` runs on
native BeginContact, including sensors; the Box2D PreSolve listener does
nothing. During that callback the first side sees the new contact before the
second side does, as in the ELF. Represented entity pairs dispatch collision on
their first game frame, touch on subsequent frames, and separation on their
last fixture's EndContact, including retirement during synchronization.
Separation queries preserve each side's staged contact visibility. Exact
post-step pair ordering and callback-time retirement are still unverified.
The host still handles moving static bodies outside the Box2D step.
Unsupported snapshots or joint sets fall back to the custom solver. This is not
a complete native world or a Box2D trajectory parity baseline. Do not tune from
it or compare trajectories before matching the world lifecycle and synchronized
initial states.

Retail EndContact (0x376a0) removes each fixture contact from the entity maps
through 0x31308. When the last contact for a pair disappears, 0x31308 invokes
the entity's +0x5c virtual method, resolved to `onEntitySeparate` (0x5d5a0),
before removing the pair record. The probe implements that timing for represented
pairs, although callback-time destruction and fallback transitions remain incomplete.

Retail `PhysicsData.removeBody` (`0x9291c` → `0x2edd8`) selects a nonnegative
argument by the body's object ID, not its position in the body list; any
negative argument removes all bodies. Its body destructor (`0x31af0`) retires
attached joints and calls Box2D body destruction (`0x158cf4`) immediately when
the world is unlocked. The host treats the argument as a list index outside the
opt-in probe; the probe selects by object ID and accepts any negative argument
to remove all. For represented bodies outside a physics step, the probe now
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
than prepending as in upstream Box2D 2.1.0. The probe's vendored Box2D now
preserves creation order, matching the indexed fixture traversal at `0x32470`.

The retail world body list (Ghidra `FUN_00158a4c`/`FUN_00158f3c`; subtract
0x10000 for `disasm.py` addresses) is doubly linked with head at `world+0x210`
(`next` at `+0x68`) and tail at `+0x214` (`prev` at `+100`). New bodies are
prepended at the head. When mass changes a body's static/dynamic type, it is
unlinked and re-inserted at the head if static or the tail if dynamic, so
dynamics are contiguous at the tail. The island solver
seeds from the tail via `prev`, stopping at the first static body (the
world Solve function near export line 186972).
The vendored world now keeps a tail pointer, reorders on type change
(`b2World::ReorderBody`) and seeds islands from the tail. The earlier
handoff's "create at tail" was a misreading; creation matches upstream.
Other whole-list traversals (flag clears, synchronization, continuous
collision) still use head order and have not been audited.

The retail body velocity setters directly mutate live Box2D velocity; transforms
and mass changes are rejected while the world is locked (0x1565a0/0x156720).
The probe forwards represented bodies' setters and exposes live values during
contact callbacks, while rejecting locked transforms and mass updates. Retail
`setSpeed` (0x32c00) can assign velocity without waking a sleeping body; the
probe preserves that state instead of discarding the persistent world. Mutable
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
  32-bit values. The Box2D probe implements these rules; its player flag
  mapping from host entity ownership still needs full lifecycle verification.
- **Polygons** are 0x30 bytes. Their centroid is at `+0x18`, and they hold
  heap pointers to vertex and normal arrays with a stored count. Stock
  polygons have fixed arrays limited to `b2_maxPolygonVertices` (8). The
  vendored port now uses dynamically sized arrays, with a provisional 256
  vertex limit imposed by its byte-sized contact and distance-cache indices.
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
  iterations, still allowing the position solver to exit early. The Box2D
  probe now passes that flag through; other host motion still uses its own
  solver.
- **Joint mutations:** `setRevoluteAngularConstraint` (`0x96620` → `0x350f0`)
  writes the joint definition; `setupJoint` (`0x95c88` → `0x348fc`) creates the
  live joint from it. Changing that definition afterwards does not update an
  existing joint. `setPinAngularConstraint` (`0x3517c`) and `setPinMotor`
  (`0x34e00`) likewise change only their definition. The one-argument motor
  overload writes zero speed and torque. `setIsNeedsHighAccuracy` also writes the definition,
  while `setIsBodiesCollidable` (`0x9600c` → `0x34c44`) changes the live
  joint when one already exists. The probe snapshots the definition at setup,
  even when setters are called before the first physics step; collision changes
  also reach an existing joint immediately.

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

   All script-used constants above are now registered. The time-stretch
   constants do not establish slicker parity. Dedicated spawn/play bindings
   now implement the native prepared-voice lifecycle and independent pitch/time
   controls (see Audio below). Preparation now streams asynchronously; retail
   Dirac waveform parity remains open.
2. **`PX2SW`/`SW` precision.** Done: use the ELF's 0.61 and 0.61/15 (see above).
3. **PHYSICSBODY and MULTIBODYPHYSICSDATA:**
   - `setRestitution` (29, also on PHYSICSSHAPECOLLECTIONDEF),
     `disableRestitutionThisFrame`. The ELF body setter writes every fixture
     (0x3402c), while the one-frame method sets a flag on every fixture
     (0x34084). Definition reset uses restitution 0 (0x380a4). Contact initialization at
     0x15b608–0x15b650 uses zero restitution if either fixture's flag is
     set, otherwise the maximum of the two fixture coefficients, and clears
     both flags. The velocity bias at 0x15b8c0–0x15b8e0 applies restitution
     only when normal relative speed is below -0.0005. The host copies
     definition values into individual fixtures and applies this mixing,
     suppression and threshold to player, mover and jointed/dynamic support
     contacts. Its solver remains an approximation of Box2D, and the native
     flag's full lifetime outside contact initialization still needs tracing.
   - Body `setVelocityDecayRate`, `setRotationDecayRate` and
     `setMaxSpeed`/`getMaxSpeed` now use the ELF's pre-step decay and speed
     limit. The constructor defaults both decay factors to 1 and maximum
     speed to 9999999 (0x31a30–0x31a80); decay setters store
     `clamp(exp(-rate * 1000/60), 0, 1)` (0x32b3c/0x32b94/0xc6988),
     applied once before world integration (0x31f20). Negative maximum
     speeds retain the ELF's signed result. The recovered multibody API does
     not register these setters or the speed getter. Some legacy scripts
     reference `PhysicsData` velocity-decay, max-speed, thrust and brake
     acceleration methods, so their actual receiver needs separate
     investigation rather than assuming a multibody equivalent. Priority:
     compare the player's ball-mode rotation, friction, velocity and inertia
     against the PS3 ELF. The player should rotate like a wheel while rolling;
     that rolling appearance does not apply in sticky mode.
   - body `getMaxRotateSpeed` and multibody `get/setMaxRotateSpeed` use the
     first body, with zero returned for an empty multibody (ELF 0x8fd60,
     0x90dc4, 0x2fb20 and 0x2fb74). The body default is 9999999
     (0x31a78–0x31a80); angular limits, including negative values, are
     applied during the pre-step (0x31d50), not as an inertia lock or after
     contact impulses;
   - `PHYSICSBODY.setAllowSleeping` is a native no-op (0x8faf4). The host
     implements the body sleep getter and explicit multibody sleep/allow
     controls (0x8fafc/0x8c078/0x9551c), including clearing motion and
     accumulated forces on explicit sleep and waking on force or nonzero
     velocity. `createBody` also honors its `sleeping` option (0x9255c).
     Native automatic sleep is island-wide: every dynamic body must allow
     sleep and remain below squared angular and linear velocity thresholds
     1.21846988e-9 and 1e-10 for 100 ms (0x158188–0x1582bc).
     The host now accumulates that quiet interval per dynamic body, sleeps
     whole islands, clears their linear/angular motion, and skips their
     integration and inactive joint solving. Exact live solid contacts and
     ready joints connect dynamic bodies; sensors, masks, retired bodies and
     static shared supports do not join islands. A waking member wakes the
     island, and scripted thrust/rotation or moving static supports also wake
     sleepers. The contact broad phase is a sorted bounds sweep rather than
     an unconditional all-body pair scan. Native contact-edge/island ordering,
     motor wake behavior and full solver equivalence remain open;
   - `setShapeDensity`: the ELF computes the selected fixture's mass data
     from the supplied density (0x33cdc), then resets body mass data from
     all fixture masses, centroids and moments (0x156078). Initial fixture
     mass data is likewise computed from the definition's mass/density value
     (0x157520–0x157544); the definition's mass value defaults to zero
     (0x380ac, 0x380f8). Fixture indices follow append order
     (0x156358–0x156388). Adding a fixture with positive mass or inertia
     triggers the same reset (0x1563a4–0x1563c8); zero-mass fixtures leave a
     prior explicit body mass intact. The host computes fixture-weighted mass,
     centroid and inertia at append and density updates, including sensors,
     and updates velocity for the center shift. Force, dynamic contacts and
     jointed rotation use the resulting center. Explicit `setMass` retains
     signed mass and uses the native inertia override, even when its
     center-adjusted inertia is negative (0x33c60/0x156720); equal-mass calls
     are no-ops. Broader solver parity remains open.
   - `createBody` accepts `fixedRotation` in its definition and initializes
     rotation response accordingly (0x92578–0x92714/0x156990).
   - Body `setIsBullet`/`isBullet` write and read the native bullet bit
     (0x90cd0/0x8ff6c); the setter tests the raw GM value word, and the getter
     returns a float. The Box2D probe synchronizes this bit on creation and
     live changes, including during callbacks; it enables continuous
     dynamic-versus-dynamic collision handling. The default host solver does
     not implement that behavior, and the probe does not yet include all
     dynamic bodies.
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
   - Contact friction: `PHYSICSSHAPECOLLECTIONDEF.reset` (0x8d134 →
     0x38068) sets fixture friction 0.2 (offset 28, accessors
     0x8cab4/0x8cb60), a separate player friction 0.3 (offset 32,
     `setFrictionForPlayer` 0x8cbe4) and restitution 0. Dynamic-body
     contacts in the host solver now mix both fixtures' frictions as Box2D's
     `sqrt(a*b)`, with unset fixtures using 0.2, instead of only the moving
     body's own friction. Using the crate's friction of 2 alone stopped the
     craig2 ComputerBoulder flat on the server tower; with mixing it tumbles
     onto PlatformController 709, which wakes and moves its lift (retail fixture
     `crate`). Player contact friction and `setFrictionForPlayer` are unchanged.
   - Body and multibody `setCollisionGroup` update all existing fixtures with
     a signed 32-bit group (0x333d0/0x2f284). Equal nonzero groups override
     category masks: positive collides and negative does not (0x15a978).
     Raycasts continue to use their own category/mask filters.
   - `Physics.getShapesWithin` constructs a centered box from the supplied
     half-extents, tests broadphase candidates against it, and returns shape
     IDs (0x8b28c/0x36b68/0x2fe518). Filters do not exclude sensors or
     noncollidable fixtures: `setIsCollidable` changes their category and mask
     rather than removing their broadphase proxies (0x33230/0x1551ec).
     The host queries live fixture geometry, excluding retired bodies, and
     returns a snapshot iterator. Its deterministic ID ordering does not
     reproduce the PS3 broadphase traversal order. Shape-ID lookup now
     requires a live registry entry, so retained or restored retired bodies
     cannot resurrect a removed fixture and an unknown ID cannot resolve to
     the player's current ground. Fixture IDs begin at zero and continue
     increasing after removal, like the native counter (zero-initialized at
     0xf67ba4, allocator 0x154e30). Synthetic geometry uses -1 rather than
     conflating a real zero ID with an absent fixture. Integer fixture IDs
     retain their full precision through lookups and contact snapshots, as in
     the native map lookup (0x89b7c/0x154dc8); adjacent IDs above 2^24 no
     longer alias through float conversion. The host's signed sentinel does
     not model counter wrap exactly. Global
     `Physics.getShapeByID` uses the fixture registry directly
     even when there is no owning entity (0x89b7c/0x154dc8).
     `Physics.isShapeSensor` returns true for a missing or retired fixture,
     otherwise its current sensor flag (0x8af30/0x36eec).
   - multibody `isColliding` (`0x8b9c4`) queries a contact map, not a
     fresh overlap test. Physics-data contact tracking flag +73 starts true
     (`0x2e5ac`); contact begin/end check it and the entity's manual flag
     before changing that map (`0x3756c`/`0x3772c`). The
     `constructorSetNoPhysicsCollide`, `constructorSetNoPhysics`, and
     `constructorSetManual` paths clear the flag and remove references from
     other entities' maps (`0xbfbbc`, `0xbfc04`, `0xbfac8`, `0x36f48`).
     Begin records a contact under the other entity ID, then its shape ID,
     with each entry retaining the contact pointer and both shape IDs
     (`0x374e0`/`0x30f28`). End removes only the matching contact pointer,
     drops empty shape entries, and drops the entity entry only when its last
     shape entry is gone (`0x376a0`/`0x31308`). Neither path filters sensors
     itself. Reconfiguration and callback timing still need tracing before
     this can be implemented reliably in the host;
   - `COLLISIONINFO.isMyShapeCollidingWithSensorsOnly` filters contacts by
     the caller's shape ID and checks the other shape's current sensor flag
     (0x97d40/0x2e138/0x36eec). It returns true for no matching contacts and
     for retired shapes. `isAllSensors` also checks live sensor flags
     (0x2e08c). The host uses its existing contact snapshots, so native
     contact-map timing remains an unresolved limitation;
   - Body thrust, reverse thrust, braking and rotation controls now accumulate
     once per direction until the next pre-step (0x8fc40–0x8fd10,
     0x32d4c–0x32e54). The constructor defaults their accelerations to 999
     (0x31aa8–0x31ab0); the pre-step applies thrust along body direction,
     the speed limit, then braking, and uses the native 0.01-second step for
     linear and angular acceleration (0x31f20/0x31d50/0x36d00). Multibody
     controls and rotation-acceleration accessors delegate to the first body
     (0x2f900–0x2fe88); an empty multibody reports zero rotation acceleration.
     The custom solver's world integration is still not Box2D parity. Some
     legacy scripts call thrust/brake acceleration setters on PhysicsData,
     but those setters are not registered on the recovered multibody type.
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
     to be established. `getPosVec` returns a position snapshot (ELF
     `0x8e0a0`), represented by a host vector table. `getWorldPos`/`getWorldDir`, `isShapeSensor`,
     `getShapeType`, `getNumShapeVerts` and `getShapeWorldVert` use the live
     body transform and fixture data (ELF 0x8e354–0x8ed68, 0x91e0c).
   - **PHYSICSSHAPE objects** provide `getType` with the ELF's
     `"circle"`, `"edge"` and `"polygon"` classifications, and mutable
     `setCategoriesToCollideWith`/`setCollisionCategory` fixture filters
     (0x15511c/0x155184). `getVertexCount` returns one for circles and the
     actual vertex count for polygons and edges (`0x8d4dc`/`0x32dec8`/
     `0x32df24`). `getVertexWorldPos` transforms the circle center or the
     indexed polygon vertex through the live body pose (`0x8d6a8`); invalid
     indices and retired bodies raise an exception rather than accessing stale
     geometry.
   - **Others:** ENVELOPE now uses the ELF's sorted time/value points,
     duration-based `appendPoint`, curve interpolation, looping, reset and
     copy semantics (0x15060–0x155c8). List-container `reset` returns the cursor to the first item, including
     filtered and empty lists (ELF 0x31e4c4/0x31ec60).
     `TEXTURE.getTextureExt` returns (1,1) for the host's unpadded textures;
     `TEXTURE.getResizeFactor` returns 1 for the host's unresized PNG uploads
     (ELF `0x7ae68` reads the texture's stored factor). The audit labels this
     constant-returning binding a stub, although no host resizing is performed.
     `COLLISIONINFO.getEntity` returns the queried entity.
   - `GAME_hack_isPlayerFingers` and its setter access the retail flag,
     initially enabled (data byte `0x424d4c`; wrappers `0x1ae68c`/
     `0x1ae71c`, accessors `0x1984b8`/`0x1984c4`). The setter tests the
     argument's raw value bits, including signed floating-point zero.
   - `Audio.setVoicePan` forwards to the active voice, clamping to [-1,1]
     as in ELF 0x861b4/0x208c7c. The host's stereo mixing law remains
     unverified against PS3 output.
5. **Physics, collision and entity queries:**
   - `Physics.getShapesWithin` is implemented as described above.
   - `Physics.deleteAllJoints` retires the entire joint registry while retaining
     the bodies and invalidating held joint handles (0x89cf0/0x358cc–0x359c4).
     Joint destruction wakes both endpoints and resets their sleep timers even
     when already awake, without clearing velocity
     (0x347b4/0x158ba8–0x158bd0); individual/body-driven retirement shares this
     behavior. The replacement registry is rooted while being populated.
     Focused contracts cover multiple joints, ID lookup retirement, retained
     handles across collection, both wake states, velocity preservation and
     empty deletion. Outside physics stepping, the probe now destroys a
     represented joint immediately and wakes its live Box2D endpoints, as
     `0x347b4` → `0x158b20` does when the native world is unlocked. During
     stepping, single-joint retirement remains deferred and bulk requests are
     ignored as a safety policy, not proof of the native wrapper's behavior
     when Box2D rejects destruction. Probe synchronization also prevents
     reentrant native-joint destruction from invalidating its snapshots.
   - `Physics.raycastSimple` returns the nearest fractional distance, with
     `1.0` for no hit, rather than a Boolean (0x8ac5c–0x8adb0).
     Its two-point wrapper disables sensor/start-inside hits and supplies
     zero category filters, which bypass filtering in
     0x2ff178–0x2ff1a4. The fraction starts at float32 `1.0`
     (0x36aa4/0x36aec) and is returned through the output at 0x36b10–0x36b18.
   - `Physics.raycastShapes` returns fixture IDs ordered by hit fraction,
     retaining multiple fixtures belonging to one entity
     (0x8a3a4/0x36900–0x36a50, callback 0x2ff758). It accepts the original
     start-inside and sensor flags, with no category-filter arguments.
     Zero-category sensors remain queryable when requested. Both ray APIs
     share the host's current exact geometry and retirement handling; focused
     contracts cover fractions, reversed-ray fixture order, multiple fixtures,
     empty iterators, sensor/start-inside flags, zero filters and retired bodies.
     Native tree traversal/tie order and full Box2D geometry remain unresolved.
     The refreshed all-method inventory is 359 missing / 756 present; these
     three newly registered APIs have no static retail-script uses, so the
     script-used summary is unchanged.
   - `Physics.flush` performs a physics update, not object cleanup:
     wrapper 0x89d40 calls 0x36d00, which supplies 0.01 to 0x35d28 and the
     Box2D step at 0x15a140. The normal frame loop passes 16.666666 to the
     same wrapper for a 16.666666 ms frame, so the flush interval is 0.01 ms,
     not 10 ms. The default host advances 10 ms; the opt-in Box2D path uses
     0.01 ms. Both process pending controls/forces and collision dispatch,
     even during loading. A flush does not advance the game tick or change
     the normal host timestep. Reentrant flushes during a physics step are
     safely ignored rather than attempting a nested solve.
     These addresses match the current extracted `EBOOT.elf`; `EBOOT.elf.old`
     is a different build and has unrelated code at 0x35d28.
   - Spiral light-bulb physics have now been traced through the original
     type-9 pin joint, not inferred from the chain/claw behavior.
     `PHYSICSJOINT.setupPinJoint` (0x95e48/0x34aec) supplies the bulb body,
     a null second body and the world hinge. The type-9 constructor
     (0x15e450/0x15ff64) records the original body transform; its velocity
     initialization/solve and position solve are 0x1600d0, 0x160300 and
     0x1606f0. These operate on the bulb's mass, inertia, pose and velocity,
     with accumulated joint impulses and a fixed reference transform, not
     on the player or its input. The world wrapper supplies two velocity
     and two position iterations (0x35da4-0x35db4).
     `setVelocityDecayRate` (0x9124c/0x32b94/0xc6988) computes
     `clamp(exp(-rate * updateInterval), 0, 1)`; the host already used
     that exponential factor. Appending shapes recomputes mass and inertia
     including the wire sensor (0x32340/0x156078).
     The bulb's original script adds half the contact-normal-projected
     player x velocity only during a debounced physical impact, and adds
     its own downward velocity while awake.
   - That trace exposed a missing shape-definition
     `getCategoriesToCollideWith` binding. The ELF getter
     (0x8d088/0x38628) returns the unsigned 16-bit mask; reset
     (0x8d134/0x38068) restores 65535. Without the getter, the bulb's
     original `sd.getCategoriesToCollideWith() ^ PLAYER_COLLISION_CATEGORY`
     failed to exclude the player: live PC wire fixtures retained 65535
     instead of 65531. Both shape-definition creation paths now provide
     the getter, preserving solid bulb contacts while excluding wire
     contacts. Focused contracts cover both creation paths, reset,
     compound-fixture filter preservation, a nonzero-velocity retail
     impact, and post-impact pose/velocity replay under neutral versus
     left/right input beside the wire. That separated-body check did not
     exercise the reported sustained contact on the middle bulb's right side.
   - The sustained-contact reproduction exposed a separate joint-solver
     error: all other bodies, including the player, were treated as
     infinitely massive surfaces during jointed-body collision response.
     The actual player mass is about 0.015 versus about 1767 for the
     middle bulb. The native contact constructor/velocity solver
     (0x15b4c8/0x15bc48) include both inverse masses and inertias and apply
     reciprocal impulses to both bodies. Native position correction
     (0x15c350) uses equalized mass/inertia weights, 0.005 slop and the
     island's 0.2 correction factor (0x157bc0), also correcting both bodies.
     The host now uses those finite-body responses in its jointed solver;
     static terrain and kinematic surface handling are unchanged.
     A focused mass-ratio contract checks bounded heavy-body response,
     momentum conservation, reciprocal position correction and preserved
     infinite-surface behavior. The retail `spiral-bulb-contact` fixture
     bumps the actual first-screen middle bulb from its right side, then
     holds right without repositioning the player. It requires sustained
     physical contact, reversal and return through the original rest position.
     Before the fix, the bulb continued left from x=59.67 to x=53.82;
     after the fix it reverses and returns, retaining the original impact
     impulse. Sleeping finite partners wake when they receive an impulse.
     The host's substepped joint iterations still differ from the native
     solver; no global solver/timestep change was made, and exact PS3
     trajectories are not claimed.
   - `ANIMATION.getSourcePixelWidth`/`getSourcePixelHeight` push truncated
     pixel sizes as GM floats (type 2), not ints. SlimeEyes computes its
     touched-body scale as touch/walk size; integer division made vic3's first
     slime body vanish (zero height) when landed on. The `vic3-slime` fixture
     lands on UID 12088 and requires both scales to be at least 0.5.
   - `Video.createPalette` (0x4bbc4) is a zeroed 256-entry RGBA `PaletteImg`.
     `setPaletteColour` (0x31b254) writes byte channels and `setGeneratedPalette`
     (0x31b320 -> 0x47498) writes the 16-entry fill/outline ramp. Draw-list
     `setTextureSubImg` resolves these explicit entries against the indexed
     PNG's own pixel indices at draw time, because scripts fill the palette after
     selecting it. The former empty-table stub made every editor colour-scheme
     thumbnail show raw `schemeTest.png`. Palettes filled only by
     `COLOURSCHEME_SetGeneratedPaletteColour` keep the generated-PNG path; the
     most recent write kind wins. The `editor-palette` fixture draws three real
     scheme cells and requires three distinct non-raw textures. It also requires
     CLUT entries 0..8 (all indices `schemeTest.png` uses) to equal each
     scheme's own `colours.dat` values. Every scheme defines all 13 cell colour
     names; near-black `ground_noClimb_fill` values are authored, not missing.
   - `FILE_IsExists` (`GM_FILE_IsExists` -> 0x16fcf0) checks `"PS3_" + path` before the
     literal path, gated by the same always-set PS3-asset flag (+0x8184) as
     texture loading. DLC toolbox icons exist only under
     `PS3_Platformer/images/EntityMenu/Icons/`; the literal-only check made
     every DLC Decorations/Objects/Terrain/Notes cell fall back to its text
     placeholder. `editor-palette` sets up a real PineNeedles cell and requires
     its icon rather than the placeholder.
   - Text icon tokens resolve against the ELF's FontSpecialChars names
     (U+2510..U+2523, table 0x41f81c via 0x44540): CROSS..TRIANGLE, L1/R1/L2/R2,
     LS/RS/RSX/RSY, START, SELECT, LSX/LSY, DPAD, CASSETTE, SKULL/SKULL_EMPTY.
     The former letters-only filter printed `{L1}`/`{R1}` literally on track
     selection and edit prompts. Non-icon braces such as `{TM}` stay text; the
     `title` fixture checks both.
   - `Physics.setNumFramesToIgnoreCollisions`/`getNumFramesToIgnoreCollisions`
     access the signed counter at physics+92 (0x8b860/0x8b8bc,
     0x36f34/0x36f3c). The unchecked setter copies the argument's raw 32-bit
     value, so a float is bit-reinterpreted, not numerically converted.
     After the world step, a positive counter bypasses post-step collision
     dispatch and decrements once (0x35dbc–0x35dc4/0x35ef4–0x35ef8);
     zero and negative counters are unchanged. Physical response and pre-solve
     callbacks still execute. The host preserves suppression for the whole
     current step, including when the decrement reaches zero, and applies it
     to deferred, player and cat/controller callbacks.
     Focused contracts cover explicit stepping/force consumption during
     loading, unchanged game time, empty-world countdown, nested flush safety,
     continued physical response and pre-solve, resumed post-step callbacks,
     negative counters and the float-bit quirk.
   - Player touch history is now rooted per VM rather than relying on raw
     pointers retained between frames. Dispatch scopes retain current scene
     physics and previous contacts across callbacks and collection; entity
     flush/deletion prunes the retained history. A focused contract removes
     a contacted body's live geometry and scene entry, forces collection, then
     checks safe separation dispatch and history retirement. This fixes host
     lifetime handling, not the outstanding native contact-map timing below.
   - `MULTIBODYPHYSICSDATA.isColliding` accepts zero arguments for any
     contact or an entity for a specific contact (0x8b9c4). The host uses
     mask-filtered live shapes and event snapshots, including sensors and
     entity shells; represented Box2D pairs use native contact records.
   - `COLLISIONINFO.isBodyCollidingWithBody` is bound against both orientations
     of host contact pairs, including sensors (ELF 0x2ddb8); full native
     contact-map lifecycle remains outstanding as noted above;
   - `SHAPECOLLISIONINFO.disableContact` (one-way and pass-through contacts)
     now suppresses the selected fixture pairs in host collision response.
     Its argument matches the other fixture's ID, not
     a vector index: 0x2d7fc compares it with offset 12 in every contact entry
     and sets bit 0 on each matching contact; 0x30f28/0x31204–0x31220 store
     the other ID there. Retail `Player.gm` passes a loop index instead, while
     `EntityBase.gm` passes a shape ID; retain this native quirk.
     Retail BeginContact (0x374e0) inserts each side's contact and invokes
     its entity vtable slot +0x50, resolved to `onEntityCollidePreSolve`
     (0x5d4f0); this happens for each entering fixture pair, including
     sensors. Native Box2D PreSolve (0x2ffbd4) is a no-op. The experimental
     Box2D path now dispatches the callbacks at BeginContact; the fallback
     host solvers still use their earlier per-step approximation. The bit
     `disableContact` sets is Box2D
     2.1.0's contact sensor flag: `b2Contact::Update` (0x15af88) clears only
     the per-step flag and skips PreSolve while bit 0 is set, and only
     `b2Fixture::SetSensor` (0x1572e8) recomputes it. A disabled pair
     therefore stays non-solid until its
     fixtures' fat AABBs (0.1 extension) stop overlapping, either fixture is
     removed or changes sensor state; Begin/End events still fire. The
     fallback solver's pre-solve flags reset each physics step, and internal
     substeps do not repeat an already processed pair. Disabling one
     compound contact leaves the other contacts active, and live geometry
     queries remain independent of solver suppression. Player support,
     platform carry, jointed and force-driven response honor these flags;
     disabled contacts also stay out of sleeping-island connections.
     Callback scopes retain scene tables, bodies and fixtures across collection
     and rebuild geometry after mutations. The fallback solver checks sensors,
     masks and retired fixtures before callbacks, including the reverse
     orientation. Focused Box2D contracts cover sensor and compound-fixture
     entry, per-side visibility, persistent overlap, re-entry and live
     callback-time mutation.
     Focused physics contracts exercise pass-through versus solid response,
     reverse callbacks, compound selection, the ID/index distinction, repeated
     and stationary contact, sensor/mask exclusion and body removal plus GC.
     Scripted carriers (bodies whose scripts set velocity each tick, such as
     vic4_master's FlareBuddyBullet) dispatch `onEntityCollide` only when an
     overlap begins and `onEntityTouch` while it persists, so a contact disabled
     during `ENTITYBASE_InstallNoCollideUntilPassOwner`'s tolerance is not
     replayed as a new impact afterwards. Grounds that keep their only body in
     `PhysicsData` (no `mainpb`, e.g. GroundResizeNoRotate) still expose that
     body's fixture, so PreSolve and `disableContact` apply to them. The
     `vic4-launcher` fixture requires launched bullets to pass their mount and
     travel along their line before a real impact reclaims them. Persistent
     disabling matters on screen (2,11): cannon 2910's bullets spawn across
     three mount circles, and per-step re-enabling let position correction push
     them out of one circle and back into another after the tolerance expired.
     The `vic4-cannons` fixture requires all four cannons' bullets to travel
     at least ten units before reclaim.
     Native persistent-contact ordering and entity-level lifecycle are still
     not fully reproduced. The fallback solver checks stationary pairs absent
     from a motion solver during the final contact/island pass.
   - `REALPOINT.vectorProjectOnto`/`dot`/`isZeroVector`: implemented, along
     with in-place `normalize`, following the ELF's exact zero checks;
   - `MATHUTIL_GetAngleRad360` and the positive/negative angle-distance helpers
     use the ELF's directional wrapping (0xc5e98, 0xc6a48, 0xc6bc0);
     `MATH_ACOS` and `MATH_LN` are also bound.
     `MATHUTIL_GetMinutes` returns fractional minutes from milliseconds;
     `MATHUTIL_GetSeconds` returns the signed fractional-minute remainder
     in seconds (0xc6158/0xc6180).
     `MATHUTIL_GetCentroid` averages the requested indexed points using
     single-precision sums, including the native NaN result for zero points
     (0xa57d8); host vector tables stand in for native REALPOINTs.
     `MATHUTIL_GetClosestDistanceFromLineToPoint` and its segment variant
     use a start point, displacement and query point, with the segment
     projection clamped and a zero displacement treated as a point
     (0xc61c0/0xc6250). Floating-point rounding can differ from the
     normalized-vector calculation on PS3.
   - Global `RANDOM_GetRandomReal`, `RANDOM_GetRandomInteger`, Boolean and
     Sign use the ELF's separately seeded Mersenne Twister, single-precision
     range scaling and bit selection (0xc8d24, 0xc8f80, 0xc90f0,
     0xc9164, 0xc9198, 0xc946c). Integer bounds are not reordered, and
     even singleton ranges consume a sample. Other native consumers of this
     global generator are not all implemented. PowerPC's conversion behavior
     for nonfinite or out-of-range inputs has not been verified.
     `GameSystem` owns a second generator initialized with seed 1 (0x188bec);
     its integer, real (including four-argument interpolation), Boolean,
     sign, sign-and-real, exponential real, angle, and direction bindings use the native range
     operations and consumption order (0x18bb48–0x18bf18). Mixer pan/volume
     uses that same stream. Other host-side random calls and unimplemented
     native consumers can still diverge from the PS3 consumption sequence;
     trigonometric results can differ from the PS3 math library.
     Independent `RANDOM` objects preserve their original integer seed, reset
     their own generator and Gaussian cache, and implement native real,
     float-valued integer and cached polar Gaussian draws (0x64754–0x64cb4,
     0xc9298–0xc93f4). Host `log` and `sqrt` rounding can differ from PS3.
   - `AIHelper.face`, `facePos` and `faceTarget` use the native actor-first-body
     direction and position, with the target supplied before the actor
     (0x9e000–0x9e17c/0xcbc18–0xcbee8). Facing wraps the angle error to
     [-pi,pi], uses the native fixed 16.666666-ms interval, snaps every actor
     body when the acceleration/speed threshold permits, and otherwise queues
     first-body rotation acceleration without replacing an existing request.
     Snapping preserves rotational velocity. Shell and behavior receivers
     resolve to the same physics data. Empty or retired bodies raise a host
     exception rather than following a native null dereference; angle-only
     body storage, trigonometric rounding and the custom solver remain
     approximations.
   - The remaining `AIHelper` queries follow the ELF wrappers and helpers
     (`0x9e198`, `0x9e2d0`, `0x9e474`, `0x9eb8c`, `0x9ec5c`;
     `0xcbf88`–`0xcc8c0`). `leadTarget(actor,target,speed)`
     predicts with current distance divided by speed, returns a normalized
     direction, and also faces the actor; it is not quadratic interception.
     Coincident centers and a prediction at the actor return zero without
     facing. `findClosestPlayer` and `findClosestEntity` scan committed entities
     in insertion order, preserve the first tie, allow self-selection and
     disabled candidates, and optionally subtract compound-body radii.
     The player adjustment requires integer 1 with exactly two arguments;
     the entity adjustment accepts any nonzero integer. Player queries also
     accept a point origin; entity queries support untyped and type-filtered
     overloads. `getWhichSide` preserves signed-angle wrapping and the positive
     pi boundary. `isInFront` tests a forward strip with an inclusive forward
     limit and strict perpendicular limit, not an angular cone; sensor shapes
     contribute to the target radius.
     Focused contracts cover prediction/facing, coincident centers, negative
     speed, radius flags, disabled/self candidates, pending/committed timing,
     nested creation ties, side boundaries and compound sensors. Missing or
     retired bodies are skipped as candidates or rejected as arguments;
     zero/nonfinite lead speed raises a host exception instead of propagating
     native NaNs. Integer type IDs represent the native type descriptors, and
     invalid overload handling is stricter than the original wrapper.
     These five bindings have no static retail-script references in the audit.
     The user confirms the reported flying-enemy behavior is fixed and verified
     on the original level.
   - `ALARM`: the constructor and timer methods, including `randomReset`, use
     the ELF's timer semantics. `randomReset` and `LFO.setRandomPhase` draw
     from the global `RANDOM` stream, independently of `GameSystem`
     (0xc47f8/0x15a18/0xc90f0).
   - the GameMonkey string type library (`.Mid`, `.Length`, `.IsEmpty`, …):
     the bundled `gmBindStringLib` is now registered by `gm_run`.
6. **Entity natives (ENTITYBASE and ENTITY):**
   - Entity and process `refreshFunctionCache` (ELF `0x9c460`/`0x9df64`)
     refresh native callback caches. Host dispatch instead looks up the
     current callback on each invocation, so the binding needs no cache work.
     The audit counts these intentional no-ops as stubs.
   - `ENTITY.getTable` returns the linked behavior table, or null before a
     behavior is linked (ELF `0x9b6a8`). Shell and behavior receivers share
     the same table identity in the host.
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
     selects the sample rather than scaling its volume. Pan and volume draw
     from the `GameSystem` random stream; priority, effects, and recording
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
   - `createEntityAsPlayer` sets the player flag independently of type;
     ordinary `createEntity` does not. `isPlayer`, player iteration, player
     count and random-player selection use that flag (ELF 0xc1980/0xc19b4,
     0xbfc74, 0xc22d0–0xc22f4 and 0x9b230). The host filters its existing
     entity table instead of reproducing the native linked-list lifecycle;
     randomized iteration uses a snapshot. Native random entity/player
     selection draws from the `GameSystem` stream even for a singleton
     (0xc1adc/0x18bb48); random entity selection accepts a type name or ID
     (0x993e0). Randomized player iteration repeatedly draws an index
     from the remaining list and erases that entry, including a final singleton
     draw (0x98f4c–0x99278). The host uses the same stream and selection order,
     but its entity registry order can still differ from the native lists.
     A rounded random value outside the list returns null for direct selection
     or an exception for randomized iteration instead of accessing invalid
     memory; the native iterator's out-of-range behavior is unverified.
   - `isInView`;
   - TELESCOPE's two-argument `setupPhysics` creates
     a body in the entity's physics data with `numSegments` boxes of width
     `segmentWidth` and height `segmentHeight`; their local centers are
     `((i + 0.5) * segmentWidth, 0)`, and the body's position and direction
     come from the arguments (ELF 0x1c8408/0x1c1280). The four-argument
     overload instead translates the supplied polygon by one segment width
     for each successive fixture (0x1c1098). Setup disables all fixtures.
     `setExtensionPerc` truncates `numSegments * percentage` to an integer,
     caps it at `numSegments`, and enables the first that many fixtures;
     `setNumberOfSolidSegments` uses the same fixture ordering (0x1c145c/
     0x1c1558). Disabled fixtures have both category and mask zero rather
     than becoming sensors; enabling restores their saved filters
     (0x1551ec). The getter counts enabled fixtures (0x1c8804). The host
     creates registered live bodies and fixtures, including polygon setup,
     keeps fixture filters consistent with body filter changes and retires
     them through ordinary physics cleanup. Telescope filter setters apply
     at setup; `clearTelescopes` clears telescope records, not physics bodies.
     For safety the host rejects more than 100 box segments, 10000 polygon
     segments or 1024 polygon vertices; invalid and retired native handles and
     non-finite/out-of-range conversion behavior are not fully reproduced.
     General native solver and terrain-support parity remain incomplete.
7. **Animation:**
   - `ANIMATION.getPlayTime` returns the active host duration in milliseconds,
     including an explicitly set zero (ELF 0xa16b8/0xb64d0). Default-duration
     and indexed animation-sequence parity still need investigation;
   - `getNumImages` returns the number of source images, distinct from the
     current sequence's frame count (0xa21ec/0xb6108 versus
     0xa2118/0xb6048). The host currently uses one shared source-image set
     for its sequences; authored per-sequence image sets remain unsupported;
   - `setPaletteBank` selects an asset-shared palette bank
     (0xa0de0/0xb6e84/0xb6d80). Instances using the same asset and bank see
     the same scheme mutations; other banks and assets remain independent.
     New nonzero banks start transparent, as the palette allocation at
     0x4bbc4 clears its storage. Bank zero retains the host's existing default
     palette pending verification of native initialization. Deferred immediate
     draws retain their captured texture variants; cached animation draws
     resolve the current bank at submission. Native draw-list palette capture
     timing and invalid bank indices remain unverified;
   - `COLOURSCHEME_SetInterpolatedAnimationPaletteColour` interpolates the
     outline and fill colour pairs independently in HSL, with both weights
     clamped to [0,1] (0x1d327c/0x1d1ba0/0xc4d20), and updates the selected
     shared bank. Unknown colour names use the host's existing fallback;
   - `setIsHidden`/`isHidden` and `playOnceHide` use the recovered visibility
     flag and playback mode (0xa1a7c/0xa1b0c/0xb6370/0xb70f8). `play` and
     `playOnce` preserve the current position unless their optional reset
     argument is true. Cached draw-list triangles resolve animation visibility
     and frame textures at submission, including through child lists.
   - `setAnimSequence` accepts frame-index/weight pairs, sums their weights
     in float32 and multiplies each by a float32 reciprocal of that sum
     (0xa25b0/0xb6920). It sets the sequence duration to the sum.
     Weighted playback and retained drawing use the selected image, including
     repeated frames. The host rejects empty, negative, nonfinite or invalid
     entries; the ELF's behavior for those inputs is not fully replicated.
     `setCurrentFrame` uses the ELF's sum of preceding normalized weights plus
     1% of the requested weight as seconds (0xb6828), rather than scaling that
     value by the play duration. Default FSA sequences use equal float32
     weights of `1 / frameCount` (0xb8f94–0xb9060).
     `playAnimToFrame`, `setDefaultAnim`, `playAnimDefault` and
     `resumeAnimDefault` select stored sequences, retain per-sequence play
     times and use the ELF's frame-stop and default-transition modes
     (0xb6790, 0xb668c, 0xb670c and 0xb6ff0). The host does not yet decode
     multiple authored sequences from FSA assets, and it accepts explicitly
     stored nonzero sequences without validating the ELF resource's sequence
     count. `attachOverlayAnim` (0xb76b4) retains the overlay animation on the
     base animation; SauceBase skips rows marked `attachedAsOverlay` and draws
     their indexed pixels through the paired overlay program.
     Reversed playback advances time forward and mirrors the selected image
     index (0xb6090, 0xb6ff0); a completed one-shot is not paused until
     explicitly stopped (0xb654c–0xb65e8).
   - `AnimationModule.loadAnimation` preloads without registering for automatic
     updates. Entity loads are owned by the entity and registered while it is
     enabled when the current sequence has more than one frame
     (0xa09b8/0xb9438, 0x9bf50/0xc10ac, 0xb9f40). Entity enable transitions
     register or unregister its animations (0xc07d4–0xc08dc). Module unload
     unregisters without removing entity ownership; entity unload also removes
     ownership (0xa0ce0/0xb9dcc, 0x9c324/0xc11d0). Bulk unload follows the
     corresponding manager or entity list (0xa0d3c/0xb9df8,
     0x9c410/0xc13a8). Retained wrappers and draw-list references remain usable.
     The host retains its separate process/Video animation extension outside
     this manager, and does not yet reproduce native resource reclamation or
     entity-destruction timing.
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
   - Both sequencers' note durations and step periods follow the float32
     operation order in `0x16c8b8`/`0x16d448`, including rounding differences
     from `7500/bpm`. MainSequencer truncates numeric BPM to an integer, resets
     its remaining timer unless the optional second argument is true, and
     returns an integer BPM (`0x674ac`, `0x16bd48`). Unlike the native setter,
     it retains the host's 120 BPM fallback for nonpositive values and rejects
     nonnumeric or unrepresentable values.
     Sixteenth-step queries follow `0x16ceb0`, `0x16d4d0` and `0x16d530`.
     The ELF's `getMSTillNextNoteStep` computes a next position but returns
     zero (`0x16d3f8`); the host preserves that result.
   - Separately constructed sequencers now have independent GC-owned timing
     state, defaulting to 98 BPM, 32 steps and stopped at step -1
     (`0x16be84`); start, stop, immediate restart, BPM and pattern-length
     controls do not modify MainSequencer. Both countdowns follow the ELF's
     at-most-one-step service (`0x16d8c0`), including countdown while stopped
     and dropping excess lag, using the host's simulation delta. A zero-delta
     service still processes a timer that is already due.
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
   - World-scale notes use the four native MAJ, PEN, MIN and CHR tables,
     not the different `scaleList` tables in the script. Position indexing,
     octave wrapping, mode and transpose adjustments, and pitch clamping to
     0–95 follow 0x1a3358/0x1a3454 and the constructor at 0x1a37dc–0x1a3f0c.
     `get/setScaleIndex`, `get/setTranspose`, `get/setModeIndex`,
     `nextScale`/`lastScale`, description, octave size, root note and
     transpose-region queries follow 0x1a45a8–0x1a4f84. The scale index,
     transpose and mode are native members (+2780/+2784/+2788, zeroed at
     0x1a3f00), independent of the script's `currentScaleIndex`,
     `transposeValue` and `modeIndex` fields. The host keeps them in private
     `_host*` fields: `ScaleOfTheWorld.resetChain` zeroes its script field
     every 3 s, which previously reset the level's authored transpose and
     mispitched time-stretched loops (beckCities, -2). Invalid scale
     indices return a host exception instead of accessing outside the native
     array. `getCurrentTransposeIndex` uses the highest player-body Y and
     starts at -9999999 when the player list is empty (0x1a3238–0x1a3324).
     The host skips players without an available body rather than
     dereferencing a missing native body.
   - `SEQUENCE_ToString` and `SEQUENCE_FromString` implement the retail
     `z`-prefixed custom-sequence format (`0xaa83c`, `0xaaa18`). Serialization
     examines at most 1024 positions, omits non-integers and maps integers
     outside 0–3 to zero; value 3 terminates the returned C string.
     Deserialization writes each following byte minus ASCII `0`, updates
     `size`, and leaves other table entries intact. The host rejects invalid
     arguments safely and avoids the native output-buffer overflow.
     The packed-table conversion (`0xaabf0`/`0xaae30`) compacts integer
     entries, packs only complete groups of 16, limits serialization to 512
     positions and reads at most 16 packed indices; decoding skips noninteger
     slots. The host safely handles large outputs and invalid table arguments.

### Tier 2: rendering and audio fidelity
1. **Draw-list render state.** This is the main candidate for the remaining
   depth/blit-order and compositing complaints.
   - Script-visible shape topology values now match the ELF, including line
     strip/loop 258/259 and triangle/strip/fan/quad 4/5/6/7
     (0x61424–0x61504). Host-generated meshes and textured/untextured draws
     use the same values.
   - `VMDRAWLIST.setAttrDepthTest` (250 uses) and `setAttrDepthWrite` (220)
     record per-list state that `push/popAttributes` saves and restores.
     Rendering now uses a real GL depth buffer, as on the PS3:
     - `Default2d_v` (0x4163d8) runs on the GPU: `aViewWorldProjection *
       (aPosition, aZ, 1)`. Draw-list call and live-matrix transforms are
       vertex-shader uniforms; matrix Z becomes the per-vertex `aZ`. Each
       frame's Z extent maps linearly onto depth, larger Z nearer.
     - Every frame starts with LEQUAL testing and depth writes enabled
       (frame setup 0x44a30), so this is also each list's default.
       `setAttrDepthTest(false)` selects GL_ALWAYS and `setAttrDepthWrite(false)`
       disables writes.
     - `TextureTrans_f` (0x41ffa8), the palette programs and `TextureDist_f`
       (0x41f358) kill fully transparent texels (`KIL`), so they neither blend nor
       write depth. Untextured `DefaultTrans_f` (0x41ce18) never discards.
     - The CPU occlusion clipper and the global per-triangle Z sort were
       removed. `drawListTriangles` returns whole, unclipped geometry. The
       editor selection ring now comes from the depth buffer: the translucent
       fill at `FRONT_Z` writes depth over the opaque outline behind it.
     - Host choices: lists keep their own depth state rather than leaking it to
       later lists. Process layers draw in stack order with a depth clear between
       them so modal UI stays above gameplay. Colour-masked depth writes are not
       modelled.
     - Stencil (`setAttrStencil` 0x804d0 → command 0x22): `{func, sfail, zfail,
       zpass, ref, mask}` is copied into the renderer's attribute block
       (+0x88); `push/popAttributes` (0x1a/0x1b) save and reapply it, and a
       list `clear` (command 4) reapplies it. `setAttrDefaultStencil` (0x23)
       applies the default to the GPU without changing the block. VIDEOPARAMS
       ops 0/1 KEEP, 2 ZERO, 3 REPLACE, 4 INCR, 5 DECR, 6 INVERT; functions 7
       NEVER … 14 ALWAYS. The host has an 8-bit GL stencil buffer, clears it
       with depth each frame and honours colour-masked stencil writes.
       CommunityScreen's stencil region hides the title screen's "Home" tab;
       the `title` fixture checks that it draws no pixels.
   - On PS3 they record per-list attribute commands. `setAttrDepthTest(on)`
     records draw op 28 with compare code 2 when enabled and 7 (always-pass)
     when disabled; `setAttrDepthWrite(on)` records op 29 with a boolean write
     flag (0x7e514 and 0x7e5b0). The renderer initializes those fields to 2
     and 1 (`0x44c58`/`0x44c5c`), and its comparison table at `0x431684` maps
     2 to GL_LEQUAL and 7 to GL_ALWAYS (`0x45aac`/`0x45b34`).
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

   - These ordering calls change the draw-list sort key, not its transform.
     The constructor (0x41aa4) sets key `0x200000ff`. `setOrderTransparent(z)`
     stores category 3 and a clamped 16-bit value
     `int(z * 33.333335876464844f) + 65280`. `setOrderAlphaTest(z)` stores
     category 2 and `255 - int(z * 33.333335876464844f)` (`0x41ad0`,
     `0x41b38`). `setOrderLast` ORs category 3 into the key, keeping the other
     bits (`0x82bbc`). The host implements all three. `reset` keeps the key.
   - Frame order (0x4c360): lists execute in submission order. Only the entity
     draw-list block (the ordered map at renderer +0x8190) is reordered, using
     `std::stable_sort` (0x30d488) with an unsigned ascending comparator (0x46a34).
     The host follows this order:
     - Each Video-list command and each other list gets a submission sequence.
     - Entity-queued lists form the sorted block, and equal keys keep host
       entity order.
     - Commands inside a list keep their recorded order.
     Not modelled: the PS3 defers lists with a custom shader (list +16) to the
     end of the sorted range (0x45dec). Entity shaders are evaluated on the CPU.
   - `Video.clearDepthBuffer`/`clearStencilBuffer` are also stubs.
   - `TEXTURE.getSubTexture` (0x62862 in the export) returns the texture's own
     palette object (texture +0x4c), the same object on each call. FactoryGear
     colours it with `COLOURSCHEME_SetGeneratedPaletteColour` and applies it with
     `setTextureSubImg`; without the method a resting gear drew the PNG's raw
     red/green/blue key colours. The `gears` fixture checks every gear.
2. **Text and colour:**
   - `TEXTALIGN_LEFT`, `RIGHT`, and `CENTER` use the native values 0, 1, and 2;
     printing extracts alignment from the low two bits so cutoff flags do not
     change it (0x634b8–0x63500, 0x3f57c).
   - `VMDRAWLIST.print` (parse 0x816c8 → layout 0x40650 → per line 0x3f4b8):
     leading numbers are `x`, `x,y`, `x,y,z` or `left,right,y,z` (a
     horizontal box, not bottom/top; ScrollingString passes
     `(left, right, -h/3, 0)`). Lines step down 1.13×size and break on a
     single `^` or `\n`. It returns 1.13×size×lines (size for empty text).
     PRINTINFO starts with left/right swapped and top = bottom = y, then grows
     to the line extents with `top = y + size` and `bottom = lastY - 0.1×size`.
     Flag 0x10000 truncates with ellipses; 0x20000 scrolls, clipping glyphs to
     the box. Glyph quads use `pen + bearingX×size`, `width×size`, and
     `baseline - yOfs×size`. The PS3 parses float-typed numbers only; the
     host also accepts ints. The scroll offset formula is from the decompile
     and only approximately verified.
   - Fonts are the archive's distance-field atlases (`<font>.json` plus its
     512×1024 `_00.png`, 64px), not FreeType rasterization. Atlas V is
     bottom-up. `setNormalFont`/`setHeavyFont`/`setFont(name)` select
     `HelveticaNeueLTCom-Lt`/`-Hv`/any atlas (default Lt).
   - Distance rendering (RPCS3 fragment cache): kill when `d <= lo`, then
     `alpha = smoothstep(lo, hi, d) × colour.a`. `setFontRenderAttributes` and
     `setDistanceTextureRenderAttributes` share one `(lo, hi)` pair
     (initially 0.35, 0.5, attribute-stacked); only the latter also marks
     ordinary textures as distance textures, and glyphs always use it.
     Open question: the ELF wrapper 0x3e040 appears to transform the pair
     (`a >= 0 ? 0.5 : 0.25`, `(b + |a|)/2`), but the cached GPU constants are
     the raw script pairs (e.g. 0.1/0.9, 0.5/0.55), so the host uses them raw.
     `resetFontRenderAttributes` is only called from commented-out lines. The
     `results` fixture captures the campaignTutorial results slide.
   - `VMSHAPE.getNumVertices` returns the plotted vertex count, including
     after `endShape`, and `reset` clears it (`0x7bad4`, `0x7b924`,
     `0x7bac0`); standalone and draw-list-created host shapes expose it.
   - `VMDRAWLIST.printTranslated` now shares `print`'s translated text
     path, as in ELF 0x81b80/0x81cdc. The host's text layout remains
     approximate, and `printUntranslated` still shares token expansion;
     `printArray`, `splitString`, and
     `resetFontRenderAttributes` (stub);
   - draw-list and Video `setInterpolatedColour` and
     `COLOURSCHEME_SetInterpolatedColour` use the retail HSL interpolation
     with optional alpha (0x7f238/0x76a10/0x1d27a0);
   - `VMDRAWLIST.setColour` records draw command 11 (0x7e6c8 → 0x3da60),
     so colour is execution state: a called list (`callDrawList`, 0x80788)
     that never sets a colour draws with its caller's current colour,
     including through nested calls. `TutorialProcess.preDraw` relies on
     this to draw one cached outline as a dark shadow, then blue. Whether
     a child's own colour is restored for its caller is unverified.
   - Entity vertex programs: `VMSHAPE.bindEntityShader` (0x7af38),
     `ENTITY.getVertexShaderParamIndex` (0x9a728) and draw-list
     `setVertexShaderParam` (0x809d8). The compiled CgBinary programs
     (profile 0x1b5b) embedded in the ELF were disassembled. The host ports
     programs used by retail GPU draws to GLSL; its remaining supported entity
     programs use `plotVertex` x/y/z as `aPosition` and arguments 4/5 as
     `aData`. Uniforms are per draw list and program:
     - SnareLaser/KickLaser body 0x417088: types 2 (passthrough) and 3
       (x scaled by `aTopMinA`); otherwise the half-width is
       `(|aData.y|(1+0.2·rebirth) + signedpow(sin x,0.23)·aMaxAmp)`, scaled by
       the 0.3π–π top taper and `1+0.3·aData.x·hit`, then by the sign of
       `aData.y`.
     - Laser beam 0x417898: x is scaled by
       `aMinHTH + signedpow(sin(aData.x·aPercLen·0.7π + aStartAng),0.7)·aMaxAmp`,
       and y is increased by `aData.x·aLaserLen`.
     - DSBounceThing body 0x416718 and band 0x416b68: the superellipse with
       `aCurve`, and a radial band with `|sin|` amplitude.
     - `FireGroundGraphic2_v` (0x4195c8, record 0xf880a8 with fragment
       0x42612c; `p = aPosition.xy + aData.xy·aAmp`, uniform `aZ` and
       `aColour`) is never executed. Only the native ground renderer loads it, as
       `FireGroundShader2` at renderer+448 (0x1cff58). Its frame pass
       (0x1ce4a0) sets `aAmp` and `aZ` = −10 on it. Every cell mesh, however, is
       created with renderer+460 `Default2d` (0x1cc6d0/0x1cb9b0, 8-byte xy
       vertices). The cell pass overrides its `aZ` to −10 for ordinary/no-climb
       ground and −13 for fire ground (0x1cc518/0x1cc5bc). It uses `GL_LESS`
       (0x1cc4e0) and draws ordinary, no-climb, fire fill, then fire outline
       batches, preserving overlapping silhouettes such as Craig's bottle.
       The host matches these depths, comparison and batch order. `getShader`
       exposes only `SOUNDPREVIEW_SHADERID`, so no script can bind the fire
       shader. The host therefore needs no implementation, the same as for the
       unused `NoteGotCircleGraphic_v`.
     - `FireGroundGraphic_v` (0x419a68; `p = aPosition.xyz +
       (aTexCord.zw·|aFireData.x| + aTexCord.xy, 0)`, uniform `aColor`) and
       `FireGroundGraphic_f` (0x429998) are never loaded. Static initialization
       (0x1d3520) only fills their records at 0xf8849c/0xf884c0. Neither record
       is passed to any of the 26 shader-load calls (0x48288). The only other
       pointer to the program is the rodata relocation table (0x410438). Retail
       fire ground uses the native `Default2d` cell meshes above, not the
       legacy script's `installFireGround` path. No host implementation is
       required.
     - `PlayerGet_v` (0x419e88) is loaded by the native Player class
       (0x19fc44, record 0xf87be0, parameter table 0x424f98) as its entity
       shader 0, but nothing draws with it. `Player.gm` resolves
       `pulsePerc`/`pulseDir` during init and sets them only while
       `pulseDrawList` exists. That list is created solely inside
       `Player.pulse`'s `if(0)` block. No native Player method fetches shader 0
       (0xbfa28 has no caller there). The host nevertheless ports it to the GPU
       (`kPlayerGetVert` in `draw.cpp`, transcribed from the microcode):
       `r = y·(0.061+0.2033·d.y)·pp + B`, with `B = (0.61·d.x+0.61)·pp^7.3` when
       `pulseDir > 0`, else `0.061+0.2033·d.y+0.61·d.x+0.61`. The output is
       `r·(cos(x+2π·pp), sin(x+2π·pp)) + 0.915·z·pp·sgn(s)|s|^0.3·(sin x, −cos x)`,
       where `s = sin(π·y)`, and the object-space z is 0. The powers are
       LG2/EX2, so they are 0 at 0. Shapes bound to it are recorded in object
       space, with the list matrix applied after the program, and colour
       `aColor`.
     - `SineTree_v` (0x41a568) is a superellipse:
       `aRadius·(sgn(cos x)|cos x|^aCurve, sgn(sin x)|sin x|^aCurve, z)` from
       `aPosition`, with uniform `aColor`. A branch on `aPosition.y`'s condition
       code selects `aRadius1` or `aRadius2`; the exact branch condition was not
       decoded, since no caller exists. The program is never loaded. Static
       initialization (0x1d35dc–0x1d360c) only fills its record at 0xf884e4,
       and that record is passed to none of the 26 shader-load calls (0x48288).
       Its sole other pointer is the rodata relocation table (0x415ebc). The archive contains no
       `Platformer_EntityPacks_SineTree` script and the ELF no native class.
       Its only mentions are stale `editPlay/editplay001` entries and a
       commented-out sound limit in `Main.gm`. No script or native path can
       bind it, so no host implementation is required.
     - `ClearScreen_v` (0x41cc48) backs `VMDRAWLIST.clear` (0x800e0): no
       argument records command 4 with flags 9 (`VIDEO_COLOURSURFACEBLEND`),
       one argument records its raw value, and more fail. The command is
       ordered with the list's other draws (dispatcher 0x44f0c → 0x450b4); it
       is not a frame-start clear. It draws the full-screen triangle
       (-1,-1,1), (3,-1,1), (-1,3,1) built at 0x48da8 with the list's current
       colour: `o0 = (aPosition.xyz, 1)`, `o7 = aColor`. Flag 1 enables all
       colour channels (else mask 0), flag 2 writes depth (the test is always
       on with ALWAYS), flag 4 replaces stencil with 0, and flag 8 selects the
       blending fragment record (SRC_ALPHA, ONE_MINUS_SRC_ALPHA); otherwise
       blending is off. The host draws it on the GPU (`kClearScreenVert`) in
       recording order; flag 4 writes stencil 0.
       `Video.clear` (0x759d8) is a separate native that draws nothing for
       the arities scripts use, and the host binds it as a no-op.
     - `Palette4bOverlayTrans_v` (0x42dab8, record 0x43bde0) and
       `Palette4bOverlayTrans_f` (0x42d1e8, record 0x43be04) are the native
       command-9 animation overlay pair. The vertex program transforms the
       base UV and scales a second UV by the base/front texture dimensions.
       The fragment program fetches packed 4-bit indices, selects low/high
       nibbles by output-pixel parity, looks up each 16-entry palette, discards
       only when both layers are transparent, and blends front RGB by its
       alpha while retaining back alpha. The host uploads packed indices and
       palette textures without CPU expansion and executes the paired draw on
       the GPU. `attachOverlayAnim` and SauceBase's `attachedAsOverlay` row
       handling are implemented; the GL contract checks nibble parity,
       front-UV scaling, alpha and discard.
     - `Palette4bTrans_f` (0x42e328, record 0x43bd98) is selected by command 8
       for texture type 5 and uses the shared `Default2d_v`. It rounds the
       sampled alpha byte, selects its low or high nibble by the parity of
       `trunc(u * aSize.x)`, discards palette index 0 and fetches the selected
       palette entry. The type-5 size is twice the stored texture width. The
       host tags indexed BCI frames as 4-bit and submits their packed indices
       and palette to the GPU instead of drawing CPU-expanded colors; the GL
       contract checks parsing, recording, nibble selection, alpha blending
       and transparent-index discard.
     Unknown parameter names return −1. The one-argument
     `getVertexShaderParamIndex(name)` (0x9a728) and three-argument
     `setVertexShaderParam(entity, param, value)` (0x809d8) forms use shader 0;
     other arities return null or do nothing. The host binds both forms and
     maps Player's shader 0 to PlayerGet's two parameters;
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
3. **VIDEOHELPER:** `DrawFilledRoundedRectCentered` constructs the native
   paired triangle strip with the default quality of 61, the smaller half-size
   as its rounded radius, and in-place cache updates (`0x1b77ec`/`0x1acfa8`).
   `DrawFilledHalfRoundedRectCentered` keeps the square right edge and rounds
   the left edge (`0x1b7cfc`/`0x1ad2d8`). `DrawRoundedRectCentered` uses a
   closed line strip with independently scaled axes (`0x1b72dc`/`0x1acd00`).
   Both use the same default quality and update cached shapes in place.
4. **Video:**
   - `VMDRAWLIST.setDebugID` is a no-op in the ELF (`0x7be9c`) and is
     classified as a stub by the audit;
   - `isPointInView` only emits a warning and returns no value in the ELF
     (`0x79044`); the host does the same;
   - `flushStaticSurface` sets a native invalidation flag (`0x7a640`). The
     host has no cached static framebuffer, so its binding is a no-op;
     exact native capture/invalidation timing remains unimplemented.
   - camera rotation getters and setter;
   - scissor box;
   - render-buffer textures;
   - `getTextureExtX/Y` return 1 for the host's unpadded textures
     (ELF wrappers 0x7a328/0x7a44c read the texture's stored extents);
   - `setTexturePaletteColour`.
5. **Audio:**
   - `loadSoundSlicker` delegates to sound loading (`0x84da8`/`0x84984`);
     the optional load flags retain the ordinary host loader's limitations.
     `spawnSoundSlicker(path, gateMs, noteOffsetFromC4, timeFactor, positionMs)`
     reserves a silent, valid voice ID (`0x84dc8`/`0x24928`), rather than playing
     a filename immediately. Its position truncates floats to integers, wraps
     by the source's integer-millisecond length, then converts to source frames
     (`0x27878`–`0x279dc`). Pitch is `2^(noteOffset/12)` and the duration factor
     is independent (`0x27ce0`–`0x27cf8`); no retail-note root adjustment applies.
     Unplayed reservations expire after 2000 audio-service milliseconds
     (`0x24b8c`, `0x22d0c`–`0x22d20`), and stop/all-stop release them.
     `playSoundSlicker(id, gateMs, pan, volume)` starts that same ID
     (`0x85008`/`0x244b8`), with an output-time gate and ordinary voice controls.
     Invalid or non-slicker IDs return zero. Argument counts are exact (five
     and four); the host safely rejects invalid types instead of unchecked reads.
   - The startup configures seven slicker slots (`0x25e28`–`0x25e70`,
     `0x26fd4`); preparations and active slickers share that limit.
     `getNumDiracDSPs`, `getNumDiracDSPsUsed` and `getNumDiracDSPsFree`
     expose the total, occupied slots and their difference.
     `getNumDiracDSPChannelsUsed` reads the same occupied-slot counter, not
     a sum of source channel counts, and `checkDiracPoolIntegrity` is simply
     true when no slots are occupied (`0x254fc`–`0x25558`).
     The host counts logical live reservations/playbacks; native delayed
     retirement timing remains unverified.
   - Slicker's FMOD stream has a virtual length derived from the preparation
     gate times 48000, with no milliseconds-to-seconds conversion
     (`0x27a40`–`0x27a84`, `0x2741c`–`0x27444`). For mono PCM16 inputs this
     reports approximately `preparationGateMs * 1000` milliseconds once playing,
     not the source clip's length; before playback `getVoiceLength` is zero.
     The host models that virtual timeline separately from repeating source PCM.
     Loop counts limit virtual-stream wraps, not each short source repetition;
     seeking and later playback gates operate on the stream timeline.
   - The host uses bounded offline resampling plus a phase-vocoder fallback,
     not the proprietary Dirac/SPU implementation. Like the PS3's SPU stream
     (Main.gm spawns a step early "to allow time for dirac to spin up"),
     the stretch renders on a detached worker that publishes finalized output
     frames progressively; the mixer plays published frames and outputs
     silence past them, and an abandoned render stops once its sample is
     released. Synchronous rendering stalled craig2 for ~715 ms on every
     eighth sequencer step. Audio callbacks never allocate,
     lock or free; generation-tagged retirement preserves sample ownership
     when a slicker ID is restarted. Offline input/output intermediates are
     limited to 120 seconds at 48 kHz and 90000 spectral frames; non-finite,
     non-positive or oversized requests fail safely. Native DSP transients,
     cache lengths for non-PCM16 source formats, streaming latency, preparation
     scheduling and exact PS3 PCM remain unverified. Focused audio contracts
     check silent reservation, same-ID activation/restart, expiry, source seek,
     gates, virtual loops, cleanup and independent pitch/duration on generated PCM.
   - `unloadSound` removes the named sound from the native cache
     (0x84ac4/0x232d4). The host evicts its decoded sample and keeps it alive
     while queued or active mixer voices still reference it; native active-voice
     behavior on unload is not yet verified.
   - `unloadAllSounds` only warns and returns in the ELF (`0x84be8`);
     it does not unload samples or stop voices;
   - `fadeOutVoice` resets a per-voice multiplier to one and subtracts
     simulation-step milliseconds divided by the requested duration on each
     audio-service tick, including while paused. At zero, the voice stops on
     the following tick (`0x1d59c`, `0x22f08`). A negative duration disables
     the fade; zero reaches silence on the next tick. Volume changes apply
     immediately and the next fade tick again multiplies the configured gain.
     Actual PS3 audio output and command latency are not verified.
   - `getVoiceVolume` reports the game-thread mirror of the voice gain,
     zero for invalid/retired voices or non-positive master gain (ELF
     0x8603c/0x1d330). The ELF divides the audio engine's current gain by
     two global gain factors; the host models only its master factor.
   - Ordinary `getVoiceLength` returns the source sample length in integer milliseconds,
     independent of pitch, looping and gate, or zero for an invalid voice
     (0x8681c/0x1db5c).
   - `setVoiceSpeed` sets frequency relative to the voice's base frequency;
     `getVoiceSpeed` returns the current frequency divided by that base, or zero
     for an invalid voice (0x86550/0x1d8c8 and 0x86620/0x1da90).
     A nonzero optional float duration starts a linear frequency transition;
     an integer third argument is ignored. The host retains its existing
     restriction to finite speeds greater than 0.01 until native frequency
     limits and reverse playback are established. Its game-thread mirror does
     not reproduce native audio-engine errors or command latency.
     The backend clamps frequency against configurable bounds at offsets
     72 and 76 (`0x20a098`); their constructor defaults are 1 and 44100 Hz
     (`0x217674`). The configuration path can replace both (`0x217794`), so
     the defaults alone do not establish the bounds used by game voices.
   - `setVoicePitchBend` stores a target frequency and frequency-per-time
     slope (`0x1d3d0`). The audio service at `0x22e90` advances it and
     clamps to the target, including while a valid voice is paused. The main
     loop calls the audio manager with its fixed 16.6667 ms simulation step
     (`0x188f20`/`0x188f30`, `0x18a7ec`, `0x18acf0`); the host does so
     after script updates, using lock-free mixer commands. Zero duration
     reaches the target on the next service step, and note 96 is an ordinary
     bend target rather than the unpitched sentinel used by `setVoiceNote`.
     The host uses double-precision pitch ratios rather than float frequency,
     clamps negative playback speed to zero, and does not model audio-engine
     command latency or error handling for extreme frequencies.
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
     The setter also flushes pending entity-manager operations, following
     `0x9a154 → 0xc3e70`. A focused contract checks same-call commitment of a
     pending controller and removal of a tagged committed controller.
   - `EntityManager.flush` processes queued additions and deletions rather
     than discarding every entity (0x99ed4/0xc3e70). The host retains untagged
     entities and their fixture registrations, and retires tagged entities'
     bodies and cached player contacts. Deletion now calls the original
     script destructor once, before discarding physics, following the flush
     virtual-deleter path (`0xc3f30`–`0xc3f4c`). This lets retail cleanup
     unregister music callbacks; otherwise the editor tutorial's deleted
     template notes kept receiving cues after losing their bodies.
     Rooted deletion snapshots survive destructor-driven registry replacement
     and collection. `deleteAllEntities` also retires
     live bodies, UID/object-ID registrations and cached contacts; retained player
     handles cannot reinsert destroyed entities on the next flush.
     Deletion takes a rooted, deduplicated snapshot of the live registries, so
     entities remain deletable even after replacement of the host's entity list.
     Deferred update/draw membership and full native manager lifetime
     semantics remain incomplete.
    - Object IDs are assigned before the entity factory runs, following the
     native seed-one counter and allocation-time increment
     (`0xc16ec`, `0xbfc9c`–`0xbfcb0`). The getter uses the stored integer ID,
     not mutable script `objectID` fields (`0x9b130`). GC-rooted committed and
     pending maps replace the host's entity-list scan. `getEntity` searches
     both sets (`0x98594`/`0xc3acc`); `isEntityIDValid` checks only committed
     membership (`0x9a438`/`0xc3b94`). Flush commits pending IDs before removing
     deleted entities (`0xc3e70`), and tagging alone does not invalidate a
     committed object ID. The native `getEntity` wrapper reads raw argument
     bits, while validity checks truncate floats; the host preserves that
     distinction and exact integer IDs above 2^24.
     Contracts cover factory-time allocation, pending/committed lookup, field
     mutation, tagging/flush, large adjacent IDs, retained handles, factory
     failures, and forced GC during construction and registry-only retention.
     Live shells are temporarily rooted during construction; failed factories
     retire their registrations and bodies. A separate rooted pending queue
     records successful creation completion order, then appends to the
     committed order at flush. Nested child creation therefore precedes its
     parent in nearest-query ties despite receiving a later object ID.
     Repeated flushes do not append duplicates; deletion compacts the order
     and delete-all clears both queues.
     The native fixed-step loop invokes the manager's virtual update before
     scripted updates (`0x18a9bc`–`0x18aa30`, vtable slot `0x3a2cbc`,
     descriptor `0x416b98` → `0xc3fb0`). That update runs GM and then flushes
     (`0xc3fe0 → 0xc3e70`). The host now flushes queued operations after VM
     execution and before global/game updates, skipping clean frames.
     `getAllEntities`, player iterators and random entity/player lookup use
     committed order, not the host's constructor-rooting list
     (`0x986dc → 0xc3bf0`, `0x98c04 → 0xc3c08`,
     `0x993e0 → 0xc3cc0/0xc3c88`). Constructor-time enumeration therefore
     does not expose the newly constructing entity. Contracts cover a
     replacement constructor that tags only earlier committed instances.
     Counts are deliberately different: `getNumEntities` includes committed
     entities plus successfully queued additions, with optional exact type
     filtering (`0x99af8`, `0xc3d0c/0xc3d3c/0xc3dc8`). It excludes process
     tables and the constructor currently running, retains tagged entities
     until flush, and accepts either a type name or integer type ID.
     The host still assigns process
     IDs lazily and does not reproduce the native whole-engine allocation
     sequence or update/draw insertion queues.
   - Entity UID lookup uses a GC-rooted registry rather than scanning current
     `configureData`: `ENTITYBASE.setUIDData` stores a numeric ID on the entity
     shell and registers it in the manager's UID map (0x1c6ad4/0xc4070), while
     `EntityManager.getEntityFromUID` reads that map (0x98604/0xc4314).
     Both receivers share registrations, float setters truncate, and integer
     IDs retain full precision. Saved-data mutation alone does not register
     or change a UID. Lookup resolves the currently linked behavior, including
     registration before the entity constructor runs. The
     setter clears the **new** key before overwriting it when an ID was already
     assigned; it does not explicitly remove the old key. Entity destruction
     removes the stored current key (0x1c231c), even if another entity has
     overwritten it. The host preserves reassignment aliases while an entity
     is live but removes its own aliases on destruction to avoid dangling
     pointers; that cleanup is a deliberate safety difference. Tagging alone
     does not invalidate UID lookup: `0xc4314` reads the map without checking
     deletion flags. Original editor selection cleanup still inspects tagged
     stamps before flush. Destroyed entities never resolve, and delete-all
     clears the registry. The focused UID contract covers both sides of flush.
     The setter reads the argument's type tag only to truncate floats
     (`fctiwz`, saturating); any other type stores its raw payload, so null
     registers ID 0 rather than raising an exception.
   - Saved UIDs are never invented by the host, and the host never re-runs
     `configure` after Main's `configureEntities`. In play mode GroundBase
     nulls `configureData.uid` after configuring, and `EntityBase.configure`
     then assigns `EntityBase_nextUID`, which Main has already advanced to the
     next saved UID. A second configure therefore stole a pending saved UID,
     and Main reset that ground instead of creating the real entity; this lost
     about a third of colinFactory's grounds, Beck Cities checkpoints and
     buildings. Both levels now create every saved entity.
     Deferred manager timing remains incomplete.

### Tier 3: UI, save, online and editor
- **Logger:** `logText`, `getOutput`, `getChangeID` and `reset` implement
  the native 512-slot, 64-byte ring (0xcf634/0xcf740/0xcf978).
  Traces split at newlines and 63-byte boundaries; explicit empty input stores
  a newline. Output is a fresh 512-entry table ordered oldest to newest,
  including unfilled empty slots, with `size=512` (0x6fd50). Reset clears
  text but retains the cursor (0xcf5e8); the wrapping change counter starts
  at one and advances once per log call or reset (0xcfe94). GameSystem
  traces and VM print callbacks feed the ring without suppressing stdout.
  Native formatting of special VM objects, file output and full console
  process routing remain incomplete.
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
  `ConvertToInt` and `ConvertToReal` use the native `%d`/`%f` scans, accepting
  whitespace, signs and numeric prefixes, and return null on failed conversion
  rather than silently producing zero (0xa97b8/0xa96dc).
  `ConvertMSStringToSecondInt` scans a signed 64-bit decimal, divides by 1000
  with truncation toward zero, and returns the low signed 32-bit result
  (0xa9894–0xa996c). Overflowing scans and platform-specific special-number
  spellings remain unverified.
  `MakeTimeString` now formats absolute integer milliseconds as
  `MM:SS.hh`, retaining the ELF's float32 operation order and minute-only
  upper clamp (0xa839c/0xc97f0). `MakeTimeTable` returns the actual four-entry
  localization table, not a string: `%1:%2.%3` and three singleton
  `untranslated` fragments, with magnitude capped at 5999990 ms
  (0xa849c/0xc9920). Float inputs truncate before formatting; nonfinite or
  out-of-range float inputs raise a host exception.
  Draw-list printing accepts these tables and resolves nested indexed
  fragments, singleton untranslated text, `%%`, and signed/multidigit
  placeholders (0x81cdc/0x10e28/0x10b88/0x14678).
  Cycle/depth and invalid-placeholder guards avoid the native unsafe paths.
  Full translation-dictionary lookup, plural-table selection and native
  buffer/markup behavior remain incomplete. Focused contracts cover
  conversion failures/prefixes, large millisecond strings, negative and capped
  times, retained tables across GC, literal-percent substitution, cycles, and
  identical plain/localized text geometry through both print overloads.
  `STRINGHELPER_MakeHexString` uses lowercase, unprefixed 32-bit hexadecimal
  (`0xa9988`/`0xca5b4`). `GameMonkey2JSON` uses a separate retail-style writer
  (`0x1afb58`/`0x115f0`): arrays require keys encountered in consecutive
  order from zero, including the empty table; floats use five significant
  digits, and unsupported values or non-string object keys can produce
  incomplete JSON as in the native writer. Cycles and excessive nesting are
  rejected instead of risking native recursion or writer overflow. The save
  request serializer remains separate. The host JSON reader decodes control
  escapes, Unicode escapes and surrogate pairs; embedded NUL strings remain
  limited by the bundled VM's C-string interning.
  `GameMonkeyScript.loadTableFromJsonString` parses strings into tables, as
  used for community liner notes (`0x6d990`/`0x1153c`); an empty string returns
  an empty table. The host parser's malformed-input and scalar-root behavior
  have not been verified against the native parser. Other helpers and
  `DumpObject` remain missing.
  `MakeGMScriptFilename` replaces every underscore with `/` and appends
  `.gm` (ELF `0xae91c`/`0x59da0`).
- **Files and saves:** `FILE_IsExists` defaults to game data, accepts an
  optional save-data area, and tests for a nonzero file length
  (`0xaa2dc`/`0x16fcf0`/`0x16fc00`). The host uses its VFS and save store;
  the ELF's conditional `PS3_`-prefixed lookup is not modeled.
  Existing JSON save tickets expose `getSize` (ELF `0xae1a0`) using the
  queued byte count. Compressed JSON save requests use zlib level 9
  (0x6f028/0x10230). Ticket bytes are stored in a GC-visible binary-safe
  representation, and `loadTableFromCompressedJsonSaveRequest` inflates them
  (0x6eba4/0x10330). JSON file loads in the save-data area read those bytes and
  inflate `.z` streams, with the native five-megabyte output limit
  (0x6e9c0/0x16df2c/0x10330). Direct level launches use the game-data
  area for VFS assets, including the virtual community-level mount.
  `SAVEDATA_reqGetFileSize` and `SAVEDATA_reqLoadFile` queue requests, and
  tickets expose their original filename, size, completion and error flags
  (0xad234/0xad440/0xae348/0xae1a0/0xae2b0/0xae220). The load capacity is either an
  integer or another request's current size. The PS3 status callback snapshots
  the initial file list (0x191b90): a missing size query returns zero without
  error, while a missing load fails and retains its requested size; an
  undersized load fails with size zero. Successful loads report the file size.
  The host models these cases and keeps loaded bytes binary-safe.
  `SAVEDATA_reqSaveFromLoadRequest` snapshots the source bytes when queued
  (0xac824), and `SAVEDATA_reqDelete` queues deletion of an existing file
  (0xac618/0x191b90/0x191ee8). Missing delete targets produce an error ticket.
  `Video.loadTextureFromSaveRequest` decodes PNG ticket bytes and uses an 8x8
  transparent fallback for failed, empty or invalid requests
  (0x77c2c/0x49968). After decoding, the PS3 looks up the ticket's filename
  in the savedata-area texture cache, reusing an existing texture if present
  (0x77f2c–0x77f98/0x4b730). Unload-by-handle removes the matching cache
  entry (0x782f0/0x4a62c); texture references outlive that removal. The host
  now models saved-ticket cache reuse, area-specific eviction by name or
  handle, and the shared fallback, keeping old handles usable after eviction.
  `TEXTURE.isValid` rejects null and the shared fallback, rather than testing
  for a GPU handle (0x7aa1c); the host tracks decoded textures separately from
  uploads, so headless loads and evicted but retained textures remain valid.
  Savedata-area `Video.loadTexture` and `Video.getTexture` share that cache:
  the native load and lookup paths use the same area-indexed map
  (0x77910/0x4ab18 and 0x762c0/0x4bd50). The host does not yet reclaim
  evicted GPU textures when their last script/draw reference disappears.
  `SAVEDATA_doRequest` rejects a second submission until the previous batch is
  processed; an empty queue returns success without starting a batch
  (0x18ea3c). The common native admission helper also rejects creation of
  new tickets whenever the service's low three state bits are nonzero
  (`0x18e688`); host request factories now return null without enqueueing
  in that state. The earlier contract incorrectly permitted a new ticket
  after submission but before processing, and has been replaced with
  native-derived rejection and idle pending-preservation cases.
  A zero-byte write invalidates the entire submission: every queued ticket
  becomes done/error, no writes occur, processing returns 130, and the list
  remains available for explicit clearing (`0x18eb0c`–`0x18ec78`,
  `0x18f0e4`–`0x18f128`). The host models this separately from filesystem
  failures. `SAVEDATA_isRequestDone` reports idle or completed service state
  (0x18f1e4). `SAVEDATA_processRequest` returns 1 without a completed batch,
  otherwise aggregates ticket error flags and discards completed requests;
  its argument selects whether unfinished requests are discarded too
  (0x18f03c/0x18ecf4). `SAVEDATA_clearRequest` applies the same discard rule,
  and `SAVEDATA_resetLastRequests` clears retained ticket flags for retry
  (0xadc68/0x18f144). The host executes file operations synchronously, retains
  rooted tickets until processing, and preserves requests on host filesystem
  failures for retry. Exact asynchronous timing, service-level error and
  cancellation flags, zero-length loads and other file-service edge cases
  remain unverified.
  `SAVEDATA_reqSaveString(filename, text[, compress])` snapshots raw strings
  into ordinary write tickets; a nonzero optional integer selects immediate
  compression (`0xacb00`/`0x31ada4`). An empty plain string is a zero-byte
  write and triggers the submission rule above; an empty compressed string
  has a valid nonempty zlib stream. `SAVEDATA_reqCreateSave` rejects a busy
  service, sets its create flag and queues the original `ICON0.PNG` bytes
  from `PS3_Platformer/SaveIcon/ICON0.PNG` (`0xad704`/`0x18e76c`).
  PS3 title/description and OS save-container metadata are not modeled.
  `SAVEDATA_calcNeededSpace` sums all retained kind-zero write sizes as a
  wrapping 32-bit byte count, excluding load/size/delete and legacy-list
  entries (`0xad9e8`/`0x18f244`). Completed write tickets remain in the sum
  until processing removes them; this is not free space or a quota estimate.
  Ticket writes now share the protected, unique-temporary atomic writer with
  legacy SaveAll. Contracts cover raw and compressed data, GC retention,
  busy admission, zero-write batch rejection, icon persistence and byte totals.
  `SAVEDATA_showOsMsgDialog` is now registered as the PS3's actual no-op
  (`0xadf8c`: `li 3,0; blr`), not a substitute for the separate unimplemented
  free-space dialog. The audit correctly counts this native no-op as a stub.
  `FILE([area])` and all six methods now use a GC-owned stream
  (`0x9ff94`, `0xa0164`, `0xa0234`, `0xa03b4`, `0xa0484`, `0xa05a8`,
  `0xa08b8`, destructor `0xa0924`). The default area is game data (1).
  Opening closes the previous stream, including when the replacement fails;
  write and append use `"w"` and `"a"`, and a second integer zero selects
  binary `"rb"` for reads. `readAll` consumes the remaining stream, returns
  empty when closed, and retains native C-string truncation at embedded NUL.
  `write` returns one for an open stream even when the underlying write fails,
  and zero when closed; read errors raise a host exception. Close is idempotent
  and GC closes and flushes unreferenced streams.
  The native path builder supplies `/app_home/savedata/` for area 0 and
  `/app_home/` for area 1 (`0x16f438`/`0x16f598`). The host maps these to the
  selected save directory and physical game-data root (last directory override
  or base-archive parent); `FILE` does not read PSARC entries as virtual files.
  Isolated in-memory profiles use private temporary streams and commit to the
  memory save store on close; concurrent memory-stream and buffer timing are
  not native filesystem parity.
  Host safety rejects unsupported areas, path/symlink escapes and physical writes to
  `.gm` or `.psarc` assets, rather than reproducing native unchecked paths.
  Argument checks are stricter than native unchecked wrappers. Focused
  contracts cover replace/append/read, failed reopen, closed and empty results,
  embedded NUL, failed writes, GC descriptor release and disk-free memory saves.
  `FILEHELPER_LoadString(name[, area])` defaults to game data and reads a
  physical binary stream, preserving native C-string truncation at embedded
  NUL (`0xabf30`/`0x16e16c`). Empty files return empty strings. The host
  safely returns null for failed opens instead of forwarding a null pointer
  into the native unchecked string allocator. `FILEHELPER_EnsurePathExists`
  creates the physical parent directories, but returns false even on success:
  the native recursive mkdir helper discards syscall results and returns zero
  (`0xac030`/`0x17025c`/`0x17018c`). Existing save-area filename flattening
  remains a host adapter, and memory profiles do not create disk directories.
  `FILEHELPER_GetFileListing(directory[, area])` returns indexed basenames
  plus `size`, excluding child directories and including zero-length files
  (`0xab85c`/`0x16fda4`). The native file-info directory bit is tested at
  `0x16fefc`. Host game-data listings use the merged VFS so archive and
  override resources are visible; save-area listings use the selected physical
  or memory store. Native provider ordering, archive/OS directory attributes
  and missing-directory logging are not reproduced.
  Its focused contracts also exposed a Linux64 VM defect: null creation can
  leave stale upper reference bits, while generic reference equality compared
  the whole pointer-width payload. `gmRefOpEQ`/`gmRefOpNEQ` now compare nulls
  by type, without changing reference identity or numeric operator behavior.
  A poisoned-null contract and real script comparison after failed file opens
  cover both equality orientations and inequality. The bundled VM was
  force-rebuilt before checking these cases.
  `FILEHELPER_CopyFile(source, sourceArea, destination, destinationArea)`
  opens the source before the destination and returns no script value
  (`0xabb70`/`0x16e218`). Missing sources leave the destination unchanged.
  The host preserves binary bytes with bounded one-megabyte chunks. It
  deliberately rejects self-copy rather than truncating the source, and writes
  the actual final read length rather than reproducing the native stale-buffer
  tail on files larger than one megabyte with a partial final chunk.
  Contracts cover embedded NUL, that partial chunk and disk-free copying.
  `SAVEDATA_AddString` and `SAVEDATA_AddCompressedString` snapshot raw strings
  into a separate legacy list and return Boolean acceptance, not tickets
  (`0xac2ac`/`0x190134`, `0xac3cc`/`0x18fbe4`). Compression happens immediately
  through the level-nine helper with an input-length-plus-128 output buffer
  (`0x10230`); empty strings produce valid compressed streams, while output
  exceeding that buffer is rejected. JSON save tickets now share this bound.
  The optional integer defaults to area 1, but the PS3 SaveAll callbacks do
  not read that stored field: these files go to the selected save directory.
  The legacy filename helper (`0x18f8b4`) converts `.xml.z`/`.json.z` to
  `.ZML`/`.ZSN`, uppercases ASCII, replaces other non-alphanumeric/non-dot
  characters with underscores, truncates the extension to three characters,
  and retains the final eight stem characters. This is deliberately separate
  from the host's existing ticket filename convention.
  `SAVEDATA_SaveAll` consumes plain strings before compressed buffers, in
  insertion order within each group (`0xac588`/`0x19082c`,
  callbacks `0x18dbd8`/`0x18df08`). Its list lock at object+100 is set before
  the native save call and cleared after buffer disposal (`0x1908f8`,
  `0x190d8c`); it is not the separate ticket service's object+40 flag mask.
  The host likewise keeps the queues and locks independent. Native SaveAll
  returns one after an attempted save even when OS writes fail, clears the
  attempted entries, and returns zero only for an already locked list.
  Host failures are logged, with protected-asset/symlink guards and unique
  temporary files for atomic replacement rather than destructive writes.
  Focused contracts cover raw/non-JSON snapshots, empty compression, filename
  conversion, group ordering, independent busy flags, disk persistence and
  failure cleanup. Legacy SaveAll's automatic icons, screenshots, quota/dialog
  callbacks and exact OS save timing remain unimplemented. Original isolated
  startup and subsequent tutorial profile-reload runs after the admission/null
  fixes completed without GM exceptions; they do not exercise the legacy
  editor-save path or confirm the user's reported save error.
- **Input:** `suppressSharing` is intentionally a no-op, as in the ELF
  (`0x74838`); the audit counts it as a stub. `KEYCODE_GetAscii` implements the
  native unshifted and shifted byte maps (`0xa9ef0`/`0x3a4e8`/`0x3a92c`)
  against the ELF keyboard key IDs 0–100, including the native shifted-slash
  result `|`. All native keyboard constants and `JOYSTICK0_*` constants are
  registered. The joystick registrations at `0x60990`–`0x610e0` use
  directions 101–112, physical buttons 113–124, and distinct menu Accept=125
  and Cancel=126. Button names share their native physical aliases, including
  L3/R3; additional buttons 12–22 use 144–154 rather than sequential values
  following button 11. SDL button enums are translated to named PS3 controls,
  not treated as PS3 button indices. Right shoulder remains a host rolling
  shortcut through `KEYBOARD_Z` without falsely pressing Square/Button2.
  Focused input contracts check native event IDs, physical aliases, separate
  menu actions, shoulder/stick mapping, and held keyboard input surviving a
  simultaneous gamepad press/release. Nonstandard extra buttons and exact
  native menu-action generation still need device comparison.
  Peripheral input registrations use the native PS4 touch codes 127–137,
  front/back touch 141/142 and shake 143 (`0x611b0`–`0x61400`); these codes
  stay unpressed without corresponding device support.
  Dynamically allocated host input IDs start at 155, above all native
  keyboard, joystick and mouse ranges.
  The host dispatches unmapped physical keyboard keys to focused
  processes, while keys mapped to controller actions still dispatch only the
  controller event to avoid duplicate actions. This PC-specific compromise is
  not verified against native keyboard routing: mapped letters cannot be
  entered as text, key repeat is suppressed, and SDL text input and IME
  remain unsupported.
  Shift, Control and Alt queries report either side's held state, matching
  the paired native keyboard-state bytes (`0x39f80`–`0x39ff0`).
  SDL mouse motion and the three primary button transitions feed the existing
  process-input route and held-key query. The button IDs are the ELF's
  138–140; mouse positions are normalized to the window with the top-left at
  (0,0), as expected by `SYSTEMHELPER_GetMouseWorldPos`. The PS3 mouse
  implementation and native key-type event routing still need comparison.
  The touch position and tap, hold and movement queries now expose a no-touch
  host (`0x733bc`, `0x7348c`, `0x737f4`, `0x738d0`, `0x73a14`); default
  base position accessors return zero (`0x3a188`–`0x3a278`); the PS3
  subclass's no-touch behavior has not been independently confirmed. Actual
  touch devices are not supported. Remaining work includes rumble, pad speaker,
  and IME (map to SDL text input).
- **GameSystem:** `getAllProcesses` returns a rooted snapshot of the host
  process stack (`0x70b54`/`0x188008`); native insertion/removal timing may
  differ. `getSimulationSpeed` and `setSimulationSpeed` expose the native
  initially-one, unclamped speed (`0x189524`, `0x18a2b0`, `0x71bbc`/`0x18bb40`).
  The host multiplies elapsed wall time by speed and caps its accumulator at
  50 ms (`0x18a888`–`0x18a8a4`), performs no simulation or presentation
  below one fixed step (`0x18a8bc`–`0x18a8d0`, `0x18ae08`), and presents
  after each catch-up batch. Loading, startup and initialization retain the
  host's forced frame pacing; exact native timing around those transitions
  remains unverified. Nonfinite speeds are stored but freeze the host
  accumulator; native nonfinite behavior is unverified.
  `openConsole`, `closeConsole`, `check`, and `PS3ReloadAnims` are no-ops,
  and `isConsoleOpen` returns false, matching the ELF (`0x6fff4`/`0x186a28`,
  `0x70040`/`0x18b480`, `0x6ffec`, `0x6ffd4`, and `0x7008c`/`0x18b484`).
  The audit classifies these as stubs. `isLoading`/`setIsLoading` preserve the native
  false-by-default flag (`0x188d1c`, `0x188364`, `0x18c20c`), suppress
  host physics while loading (`0x18aaa0`), and force a presentation rather
  than a catch-up batch (`0x18a894`). Other native loading-dependent
  subsystems and exact timing still require verification.
  The update flag defaults to true, round-trips through
  `setIsShouldUpdateEntities`/`isShouldUpdateEntities` (ELF
  `0x188d58`, `0x18a2a8`, `0x18c1e8`), and gates each entity update
  (`0x33e4fc`); it does not stop the physics step (`0x35db4`).
  Native collision-event gating (`0x35dd0`, `0x33e80c`) and its contact
  lifecycle are not yet modeled. `isBeingNice`/`setIsBeingNice` preserve
  the native false-by-default flag (`0x188d50`, `0x189d64`, `0x18c1e0`);
  the host always uses its own frame pacer rather than the native conditional
  sleep (`0x18aee4`). `PROCESS.setAsPauseProcess` targets its receiver
  (`0x19f850`), while `GameSystem.setAsPauseProcess` takes an explicit
  process (`0x70e48`). Both select one process from the process list or
  clear the selection; a true request for a process outside the list leaves
  the selection unchanged (`0x188084`/`0x33ef84`). Host pause cleanup remains
  associated with previously selected processes even after replacement or
  clearing. The native queues selection changes; the host applies them
  immediately, so exact transition timing remains an approximation.
- **Effect flags:** `GAME_IsEffectOn` and `GAME_SetIsEffectOn` read and write
  the two initially clear effect bytes (`0x1adfbc`/`0x1ae070`,
  `0x194484`/`0x194494`). Invalid IDs are rejected rather than accessing
  adjacent native memory. These flags do not implement the corresponding
  host post-processing effects.
- **Online:** Watermelon (44 names), Network and
  OnlineCoordinator. Implement offline-consistent results: return
  "offline", complete requests with failure, and make trophies no-ops, so the
  community UI shows its offline paths instead of throwing.
  Without a PS3 trophy service, `Network_TrophyUnlock` returns -1 and does not
  enqueue an unlock, matching the native unavailable-service branch
  (`0x1b01fc`/`0x1760f4`); `Network_GetIsTrophyQueueFull` returns false for
  the host's empty queue (`0x1b02b4`). No platform trophies are awarded.
  `Localization_IsSCEE` returns false for the analyzed North American
  NPUA80543 executable: the native region check (`0x1aeacc`/`0x1a54e4`)
  examines its embedded content ID, which begins with `U`. Other regional
  executables are not modeled.
  `Watermelon_UnpackScore` fills and returns the supplied table with the
  inverted 15-bit token count and signed low 32-bit time (ELF `0x1b9198`);
  malformed nonnumeric input raises an exception instead of using an
  uninitialized native result.
  `Watermelon_BaseKeyValue` splits at the last slash and last subsequent colon
  into `base`, `key`, and `value`, mutating and returning the supplied table
  (`0x1b8a18`/`0x1d37a0`). The host safely truncates each component at 199
  bytes without splitting UTF-8 characters; oversized or malformed native
  inputs can instead overflow or fail to make progress.
  `Watermelon_ParseLevelObjectString` fills `levelId` and `uploadId` from the
  segment after the penultimate colon through the next slash, and the text
  after the last colon, respectively (`0x1b88a8`/`0x1d3640`). Each field is
  limited to 99 bytes. With only one colon, the native skips the first byte
  when deriving `levelId`; a leading colon is handled safely by the host.
- **Editor:** `GAME_SetIsUsingSelectionFragmentProgram`/`SelectionPulse`.
  The editor API inventory is not an end-to-end analysis or implementation.
  The editor tutorial is now in scope, superseding the earlier exclusion in
  `nextsteps.md`. Its original launcher uses `editorTutorialPS3` with mode
  `editPlay`, not `edit` (`Platformer/MenuLauncher.gm`).
  Direct-launch bootstrap is repaired: missing selection setters are bound,
  `SAVE_DATA` is initialized through the original save helper, and
  `VIDEOHELPER_DrawThickLine2D` plus returned/cached rectangle shapes support
  the original editor geometry. Selection alpha retains the native unclamped
  store (`0x1ae22c → 0x1944f8`). Selection now reaches native ground geometry
  and retained entity/child draw lists without modifying shared caches.
  ELF fragment programs establish RGB interpolation toward selection colour
  and independent alpha scaling (`Selection_f`, `0x42c278–0x42c318`;
  `TextureSelection_f`, `0x42cad8–0x42cb58`). Textured selection ignores vertex
  colour and preserves texture transparency. Four-bit single-palette art has
  the additional alpha-dependent RGB interpolation (`0x42bc68–0x42bd58`);
  indexed PNG frames retain the source bit depth to select that variant.
  The native triangular pulse spans 0.65–1 with default rate 700ms; selection
  uses its complement. Disabling pulse freezes phase, uses 0.5 and switches
  from `edit_selected` to `screenClear`. GPU fixtures check selected plain,
  textured and four-bit palette output plus subsequent unselected draws;
  focused contracts check phase/reflection/pause and shared-cache isolation.
  The blank `default_new_level.json.z` payload was present; the apparent
  `Main.gm:2420` loading failure followed earlier constructor exceptions.
  The original tutorial now loads that blank level, builds its guided
  content, enters wizard/editor mode and advances through accept input
  without GM exceptions. Original `addToSelected`/`removeFromSelected`
  methods also exercise selection flag propagation in the retail fixture.
  The `editor-stick` fixture goes beyond introductory popups: mapped SDL
  right-stick axes move to the next screen and back, allowing the original
  tutorial to advance both scrolling exercises. The mapping was present;
  native gameplay camera-follow was overwriting the editor's camera target.
  Wizard mode now runs Main's original `postUpdate` camera/screen path
  (`Platformer/Main.gm`, camera update and post-update) instead of following
  the ball. No tutorial flags, target screens or completion steps are forced.
  Mapped SDL gamepad axes are authoritative even at zero. The previous raw-axis
  fallback interpreted a resting trigger as a leftward right stick, making
  the original camera action return immediately. The scrolling fixtures now
  hold neutral input on the right screen for 90 frames and check the original
  "Great! Now go back to the left" decorator and its visible graphics before
  deliberately moving left; an unrelated raw axis at -32768 cannot override
  mapped neutral input.
  Native entity creation runs the constructor without automatic configuration.
  Entities start disabled: reset stores zero at byte 13
  (`0xbf9b4`, `0xbfa04`), read by `isEnabled` (`0x9a5b8`, `0x9a600`).
  Constructor-time enable changes survive linking the shell and behavior.
  The original editor's ten sound-preview notes consequently remain unconfigured
  and invisible until its preview code configures/enables them. Captured script
  callbacks remain callable, while callback reads/writes through either shell
  access syntax reflect the canonical behavior, including assignments to null.
  This lets `populateSoundPreviewPool` disable update/music callbacks as written,
  rather than playing or drawing an unconfigured note at the origin.
  Texture requests now prefer an existing `PS3_` asset over the generic file
  (`0x4ace0–0x4ad6c`). Automatic substitution uses resize factor 0.5;
  ordinary or explicitly PS3-prefixed requests use 1. Decoded pixels retain
  their original size. `getDimensions` multiplies by that factor and truncates
  (`0x7ac7c`); `getResizeFactor` reads it (`0x7ae68`). `Video.loadTexture`
  reports the same scaled/truncated metadata (`0x4b048–0x4b09c`).
  The tutorial's original PS3 note outline is 90x90, not the generic 62x62,
  matching its authored (-45,-46) offset. Draw contracts cover preference,
  odd-size truncation, explicit PS3 requests and unchanged source dimensions.
  `editor-note` checks the actual outline centre and dormant previews without
  placement. `editor-toolbox` moves the cursor with mapped left-stick input,
  places the four original guided notes through Cross, opens the toolbox with
  Triangle and sustains original drawing without GM exceptions. This exercises
  both preview graphics and selection `PhysicsData` access without null masking
  or retail-script changes.
  Normal startup no longer creates the command-line authoring flag
  `TUTORIAL_RECORD`. Main tests its existence, so even an integer zero enables
  `playAndRecord`; the previous unconditional registration enabled authoring
  automation, bypassed outline matching and suppressed the editor grid.
  Original `BaseEditEntityScriptLine` and `TutorialProcess.checkOutline` now
  wait for the user's gestures rather than accepting unmatched outlines.
  `editor-manipulation` follows the original toolbox navigation, terrain
  placement and selection, holds both move and stretch prompts at neutral for
  120 frames, then completes them with mapped left-stick/right-stick input.
  No tutorial state or completion flags are forced.
  `Video.getScreenWidth/Height` expose the native 1920x1080 render reference,
  not the host window size. ELF initialization stores that reference at
  `0x8168/0x816c` (`0x56874–0x5688c`) and copies it into the script-facing
  `0x81a4/0x81a8` fields (`0x569b4–0x56a84`), read by `0x74d38/0x74dc0`.
  This fixes the original toolbox's pixel-to-world icon scale without changing
  window dimensions or texture resize factors.
  Process `postDraw` callbacks receive their stack overlay layer even when
  they do not steal input focus. The tutorial popup therefore remains above
  the focus-owning toolbox; the fixture checks original popup geometry and
  its actual framebuffer colour, alongside icon bounds within their cells.
  `editor-note` checks the original large edit grid and translated playhead
  in Main's actual pre-draw geometry. Thin native lines retain fractional
  projected coverage instead of disappearing between pixel centres: below
  one pixel, their footprint expands and alpha scales by their perpendicular
  pixel width. A GPU contract checks two subpixel positions, restored colour
  state and unchanged thick-line geometry. This is a host rasterization
  approximation; exact PS3 line-width/global-state semantics remain unverified.
  Direct launches preserve existing profiles and completion flags, including
  explicit false values; focused contracts check forwarding across garbage
  collection. No level tables or unlock progress are fabricated.
  Original menu placement, group movement and wizard/playtest return now
  execute in the `editing` fixture. A direct `default_new_level --mode edit`
  follows the original new-level configuration (`myLevels`, null name,
  savedata area), rather than treating the blank template as a campaign
  asset. The original compressed-JSON/PNG/JEF request pipeline now finishes
  successfully, returns input and reaches the save-ready state. The fixture
  checks the moved entity's saved UID/position, decodes the PNG, checks JEF
  output and catalogue byte sizes, then starts a new original Main process
  and reloads `myLevels/0.json.z` through the savedata loader. The moved
  entity and wizard mode survive that round-trip.
  `Network_LiveAreaReplaceFrame` is an unconditional integer-1 return on
  PS3 (`0x1b15c4–0x1b1618`), not an omitted required platform operation.
  The host now matches that wrapper, removing the last save exception.
  Screenshot requests capture and encode actual pixels, retaining save-ticket
  lifetime and queued-write completion (`0xacf50 → 0x4ea6c/0xce95c`);
  exact native downsampling remains unverified.
  Audio recording writes the native `FunctionObjectRecorderV4` text format,
  its 37-signature registry, local/global token references, duration, sound
  base-note map and virtual voice IDs starting at 2000000001
  (`0x878dc → 0x179ac`, `0x879c0 → 0x17c20`, `0x87b4c → 0x17fd0`).
  Actual play/voice changes are recorded; focused contracts cover nonempty
  events and finalized save requests. Full effect-chain reconstruction,
  preexisting-voice snapshots and native wall-clock timing remain outside
  this baseline recorder. JEF interoperability has not been tested in RPCS3.
  These fixtures cover core workflows, not every editor gesture/tool or
  every ground-style selection pass.
  Build the original-script fixtures with
  `make -C pc build/retail_parity_contract_test`, then run
  `SDL_VIDEODRIVER=offscreen SDL_AUDIODRIVER=dummy ./pc/build/retail_parity_contract_test CASE`
  for `car`, `ufo`, `fireflies`, `bubbles`, `editor`, `editor-stick`,
  `editor-note`, `editor-toolbox`, `editor-manipulation`, `editing`, `selection`
  or `crate` (craig2: the button-spawned ComputerBoulder must tumble off the
  server tower, wake PlatformController 709 and move its lift; set
  `SS_CRATE_TRACE=1` to log the crate's pose) or `lift` (craig2: wake
  PlatformController 1867; its horizontal platform must reach the door guard,
  return to STOP at home and the controller must sleep again; set
  `SS_LIFT_TRACE=1` to log platform states).
  `GAME_CalculateFillVerts` chamfers quad fill corners (radius
  `min(edge*0.4, 0.2318)`); the host's ground outlines must match, or the
  craig2 lift snags on sharp corners near its home and oscillates.
  `Video.getTextureMemFree` reports the PS3 texture heap: a 0x0AA00000-byte
  capacity (`0x173c58`) minus 64-byte-aligned allocations (`0x7a680 →
  0x4f23c`, `0x30eba4`). Texture creation (`0x57e50`) charges indexed 8-bit
  textures w*h bytes plus a 1024-byte palette, and 24-bit textures 4 bytes per
  pixel. Other formats are charged w*h*bpp/8, rounded to 4 bytes. The host
  charges PNG, FSA-frame and saved textures when they are first created, and
  releases them when they are unloaded. `purgeUnusedTexturesDelayed` only
  queues a request (`0x7a72c`). Without this getter,
  `EntityMenuTopBase.getIsOverTextureLimit` reported "Over Limit" when the
  editor tutorial placed its first object.
  Sauce-base and static-draw flags default to false and are independent
  (`0x1c5758`–`0x1c587c`). `redrawSauceBase` invalidates the native
  scheme cache (`0x1c8058`); the host rebuilds its sauce layers on drawing,
  so the binding does not cache or invalidate that data.
  `isPlacing`/`setIsPlacing` use a false-by-default flag independent of
  editing state (`0x1c1b6c`, `0x1c5908`, `0x1c5954`).
  `setEditSensorBox` appends a zero-mask box sensor to the supplied body,
  retaining its local offset and body reference (`0x1c6708`). The native
  uses fixture density 0 for static bodies and 0.0001 otherwise; the host
  includes that sensor density in fixture-mass recomputation.
  Selection handling for the stored sensor is not implemented.
  Editor fixes (verified against RPCS3 and the retail editor scripts):
  - Explicit-UV textured shapes use a bottom-origin V convention, like
    animation meshes and `drawTextureByHandle`. `EditScreen2PS3` draws saved
    level thumbnails with `drawShapeWithTexture` (bottom vertices v≈0), and the
    PS3 saves thumbnails upright (RPCS3 `LEVELS_0.PNG`, written top-down like the
    host's). `emitTexturedShape` therefore flips V for every caller; previously
    only animation meshes did, so grid thumbnails were upside down.
  - A gamepad Cross/Circle press dispatches the physical `JOYSTICK0_CROSS`/
    `CIRCLE` key, then the `ACCEPT`/`CANCEL` alias. TouchEditProcessPS3 picks up
    objects on ACCEPT and stamps them on CROSS; ACCEPT-only dispatch meant a
    picked-up object could never be placed again.
  - PS3 vectors are value types. The host's table-backed vector2D now copies
    the target before an infix `->` store, so the marquee's start and current
    corners no longer alias and dragging backwards draws a proper box. The
    `selection` contract fixture covers re-stamping and reverse marquees.

### Tier 4: debug only (intentional no-ops)
`debug_setWorldMarker`/`LineMarker`/`clearWorldMarkers`, FPS display and
trace, `artTest*`, `PS3ReloadAnims`, `setDebugID`, `GameMonkeyScript.clean`
and `setIsCheckingInfiniteLoop`,
`getNumDiracDSPs*`, `traceFPSInfoNextFrame`, `takeScreenShot`, `restartVideo`.
These should exist and return benign values so debug branches do not throw.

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
