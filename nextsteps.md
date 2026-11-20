# PS3 parity: `campaignTutorial` text, entities, and draw path

Sound Shapes PS3 GameMonkey scripts and assets live in `gamedata/NPUA80543/USRDIR/game_data.psarc`. The PC host is [pc/src/gm_run.cpp](pc/src/gm_run.cpp) (`make -C pc gm_run`, run from `pc/` as `./build/gm_run --level campaignTutorial`). Do **not** edit `.gm` scripts or [pc/src/host.cpp](pc/src/host.cpp) (reference only).

## Current user priorities

The user accepts current player motion, vehicle physics and music timing.
Close those tuning/comparison items; do not resume them solely because older
investigation notes below contain unverified parity questions or failing fixtures.
This is playtest acceptance, not proof that every numerical PS3 comparison passes.

1. Shared rendering fidelity: original world-depth constants now keep background
   buildings behind ground and the player behind foreground rooftops. Player colours
   follow each screen's palette, and indexed-animation palettes preserve the original
   partial edge coverage instead of opaque gradients. Preserve the actual-art
   framebuffer checks. Matched screenshot confirmation and geometry antialiasing
   parity remain open; do not add level/entity colour or depth exceptions.
2. Restore UFO flying mode in Extraterrestria; verify the original mode's controls
   and native contracts rather than assuming it shares car/swimming behavior.
3. Fix player-controlled mode collision identity for collectibles: cars currently
   collect notes only when the player ball touches them. Check the actual live
   mode bodies generically; bubbles and UFOs are related cases to verify, not
   confirmed failures.

Vehicle goal/results coverage remains separate from accepted vehicle physics.
Busy-room performance and the remaining generic physics refactor remain open.

## Asset search order

Both PC hosts resolve asset paths through the shared VFS: extracted directories
first, then patch PSARCs, then the base PSARC. The last mount of each kind wins.
Paths use archive-relative names, with case-insensitive lookup and normalized
slashes. Listings merge all sources without duplicate paths. Missing files fall
through; empty, unreadable or corrupt overrides do not.

`patch_data001.psarc` beside the selected `game_data.psarc` is mounted automatically.
Repeated `--patch PATH` options replace that automatic selection and mount patches
in the supplied order. `--no-auto-patch` disables discovery for base-only comparisons.
Repeated `--assets DIR` options mount extracted roots above every archive.
Extracted roots must contain paths such as `Platformer/Main.gm` directly:

```sh
./pc/build/gm_run --level campaignTutorial
./pc/build/gm_run --patch path/to/patch1.psarc --patch path/to/patch2.psarc
./pc/build/gm_run --assets path/to/extracted-base --assets path/to/extracted-patch
./pc/build/gm_run --no-auto-patch --selftest campaign
```

These switches also work with `pc/soundshapes`. The extraction tool still processes
only the archive explicitly supplied to it; extract each archive into its own root
to preserve override ordering.

The installed update resolves correctly, and its retail-build, master-pulse and
English-language entry points are now bound. Vehicle curve/joint support is
implemented. Patched menu runs
still have a DLC notification save-data gap; use `--no-auto-patch` for base-only
menu comparisons.
The base-only checks use the replacement `game_data.psarc` from the same update,
not the previous archive.

## Vehicle DLC

`./pc/build/gm_run --level carTutorial` loads the patched vehicle tutorial.
Use `carTutorial` for vehicle gameplay validation: `carDLC` is a leftover developer
level, not a retail gameplay target.
Arrow keys drive, H/Square boosts, G/J rotate in the air, and X/Cross jumps out.
The original checkpoint scripts create and rebuild the car; actual wheel/chassis
geometry and revolute constraints provide support rather than an anchor radius.
Wheel circles participate in native collision resolution, preventing the chassis
from settling halfway into terrain. The original player draw callback hides the
ball while its controller is a car and restores it on exit.

`--selftest car` runs 1,820 fixed-timestep frames with isolated in-memory saves.
It checks original checkpoint spawning, terrain penetration, actual hidden/restored
player graphics, driving, near-full boost, screen changes while occupied, both
opening jumps in one uninterrupted drive, exit/re-entry, air rotation,
curved-track wheel contacts and climbing, automatic upright recovery, and the
original death/explosion/checkpoint-rebuild path with retired body IDs.
It additionally enters an original ExplodingCarVehicle checkpoint and checks
occupied screen crossing, invisible player graphics and the authored player offset.
Vehicle input, camera tracking and ground touches follow the retail
`getIsVehicle()` trait, not a concrete class name. Entity update selection follows
the same controller as the camera, including when the player proxy is across a
screen boundary. Proxy offsets come from `relativePlayerPos`; the normal car's
living-state offset differs from its initial entry offset.
Native checks cover curve geometry/drawing, rotated compound bounds, callback
aliasing, joint constraints/retirement, and exact mask-filtered vehicle ground touches.
The shared body speed setter preserves travel direction, and `isCollidable`
reports live/disabled/retired state rather than dropping idle sticky adhesion.
Idle sticky friction resolves against live support before position integration,
preventing anchor spring-back while preserving rolling and moving-surface carry.
The regression temporarily makes an original flat rectangle hangable for its
real-player release check, then restores the authored style.
The tutorial's roof-contact rule flips the car upright rather than killing it.
Interactive simulation now uses the same paced 60 Hz timestep as the regressions:
retail car gravity and wheel acceleration contain per-update impulses, so a
variable rendering delta changes their effective acceleration and jump range.
Gravity and the original script's drive/boost tuning remain in charge of uphill
speed; exact PS3 momentum parity still needs comparison.

The continuous second-jump and later boost assertions currently fail after
switching to the authored living-state seat offset. Do not relax those assertions,
restore a hardcoded seat, or claim vehicle parity until comparing against 1.14.

The tutorial goal/results continuation is not yet covered by the vehicle regression.

## PS3 1.14 timing and native comparison

The installed 1.14 executable differs from the older repository `EBOOT.elf`.
Its `getUpdateInterval` entry at `0x70140` calls `0x18bb28`, which returns
16.66666603088379 milliseconds. Its call at `0x572e0` selects flip mode 1,
HSYNC, through the `gcmSetFlipMode` import at `0x3616ac` (NID `0x4ae8d215`).
These establish the exposed script interval and flip mode, not measured display
FPS or missed-frame behavior. The licensed, isolated RPCS3 1.14 reference renders
the title, menus and tested tutorial gameplay at approximately 59.94 FPS.

Initial 1280-by-720, 60-FPS window recordings on `campaignTutorial`'s unobstructed
first floor show approximately 202 pixels/second walking on PS3 versus 274 on PC
(about 36% faster). A 400-ms jump-button hold reaches about 91 pixels above the
standing body center on PS3 versus 104 on PC (about 14% higher). These are initial
image-based measurements, not replacement physics constants; native integration,
friction and input semantics still need tracing. Do not infer maximum speed from
the earlier Hills runs, which encounter a flower. Vehicle trajectories remain
unmeasured, and the existing normal-car second-jump/boost assertions remain failing.

PC-side corrections now preserve scripted hang movement and hanging permissions,
honor terrain's `isHangable()` result, restore the missing ground-friction export
and shape-definition setter, and apply mixed contact friction with circle inertia
instead of bypassing friction during input. The original 1.14 ELF additionally
verifies `BACK_CONVERSION=0.01` (float bits `0x3c23d70a`, initialization around
`0x637ac`) and `BASE_GROUND_FRICTION=0.3` (`0x3e99999a`, around `0x19b8e4`).
The host's old conversion of 0.008 weakened the retail player's gravity.
After restoring those original constants, isolated PC-only clear-floor captures
measure approximately 200 pixels/second walking and 90.5 pixels of jump height
versus the preserved PS3 references of 202 and 91. No constants were tuned to the
recordings. These first-floor results do not establish parity for every surface,
vehicle, jump variant or controller-input magnitude.

Reference input maps the stick to WASD and the D-pad to arrows separately.
Mapping both to arrows produces duplicate menu navigation. Held-input trials
must retain game-window focus: abort and discard focus-interrupted recordings,
release held keys, and do not count capture FPS as proof of simulation cadence.

Keep scripts and physics at their original cadence for higher-refresh rendering.
The installed ELF's main accumulator adds scaled measured time at `0x18a88c`,
then clamps it at `0x18a890`--`0x18a8a0`. The constants at `0x18a2bc` and
`0x18a2c0` are 16.66666603088379 and 50.000003814697266 ms: at most three fixed
updates before its post-update presentation path. Play time increments by the
fixed interval at `0x18adec`--`0x18adf4`, and the accumulator subtract/loop is at
`0x18adf8`--`0x18ae04`.

The previous PC catch-up policy was incorrect under sustained update overload.
It withheld rendering until deadline debt reached one second; a 25ms update-only
model reproduced a 2.975-second presentation gap. The interactive pacer now
selects a bounded batch of at most three ticks, presents after that batch and
discards excess backlog instead of chasing an unreachable deadline. Startup,
process initialization and loading overlays retain their presentations.
Music cues, animations, script time and physics still use the same fixed PC
tick. This is not proof of complete original clock parity: the original sequencer
service at `0x18ad80`--`0x18add8` passes measured timer time to `0x16d8c0`, not
the fixed simulation delta. Its timer helper at `0x16a38` subtracts timestamps
and converts microseconds to milliseconds. The sequencer service advances at
most one step per call and resets an overdue countdown if adding one step's
duration still leaves it negative; it does not replay an unlimited beat backlog.
The original animation manager at
`0xb7d74` separately passes an explicit delta to `0xb6ff0`, which advances
per-animation elapsed time and completion state; the manager's upstream virtual
caller still needs identification. Do not describe the PS3 as having one
identical clock for everything, or restore independent PC music timing without
addressing unfinished scripted-motion transitions.

An isolated interactive opening-screen Beck run with an injected 25ms cost per
update measured a longest warmed SDL presentation gap of 1741.904ms before and
151.877ms after the correction. Without injected load the corrected opening-screen
run averaged 17.924ms between presentations, with a 34.488ms maximum. These are
offscreen measurements, not screen-fourteen gameplay or proof of smooth play on
busy screens. Bounding catch-up prevents scheduler starvation but cannot make
over-budget updates fit 16.7ms. Rendering interpolation and higher-refresh
rendering remain unimplemented.

## Music timing latency

The user isolated skips, stutters and missed beats to analog-stick movement in
`beckCities`. Profile the movement-dependent script queries and sequencer/audio
clock relationship; keep physics at the original fixed timestep.

The initial deterministic analog trial took approximately 3.8 seconds of wall
time for 2 seconds of simulation, versus 2 seconds while idle. Three movement
raycasts per tick consumed about 15 ms; distant native terrain reached expensive
polygon tests, and shape-ID lookups scanned the entire entity registry. Ray
broad-phase rejection and a GC-rooted shape index remove most of that overhead.
Bounds remain body-local, follow current transforms and refresh on shape append;
native terrain uses its own authored bounds even when script bodies are culled.

Repeated native-method allocations also increased garbage pressure. Bindings now
share machine-rooted native function objects, and incremental GC starts earlier
with enough tracing/reclamation work for the retail tables. A sustained 14-second
analog interval had no full collections or frames above 35 ms, versus the previous
130-185 ms collection spikes. CPU time still varies and can exceed 16.7 ms.
The initial music workaround advanced the sequencer in wall time independently
of fixed physics. That prevented song restarts from lagging during slow rendering,
but let musical state changes interrupt unfinished scripted motion. It is now
replaced by shared fixed-step time with skipped-render catch-up. Pauses still
freeze music, animation and gameplay together; fixtures remain deterministic.
User listening/reproduction remains necessary before declaring stuttering solved.

A separate warmed `gprof` build, instrumenting both host and bundled VM and
excluding the first 180 ticks, sampled 63.77% of CPU time in GM table lookup and
14.52% in string interning over 541 Beck opening-screen ticks. It recorded about
169.7 million table reads; native motion accounted for roughly 54% of attributed
CPU time. These are primarily host/bridge costs, not evidence that the unchanged
retail scripts need replacement. A later busy-scene call profile confirmed
table reads and repeated string interning as the dominant generic costs.

The first steady-state pass snapshots enabled motion candidates once per native
step, caches exact support bounds within that step, and rejects distant geometry
before expensive property/filter work. Sticky proximity still includes its
authored 0.18-unit attraction gap. Behavior writes now mirror `configureData` and
`PhysicsData` onto their verified entity shells immediately, replacing the
per-frame whole-registry synchronization. Default process links are populated
incrementally, with rooted registry identity/count tracking and reset cleanup.
Script property access no longer repeatedly tests ordinary successful reads as
loading screens or re-interns an already-interned missing key. Deferred body
configuration must still include offscreen entities: skipping disabled entities
broke initialization of the original wrecking balls and was reverted.

Across five comparable warmed 120-tick opening-screen windows, mean host work
fell from 15.91ms to 10.27ms (about 35%); window p95 values fell from 18.77-20.23ms
to 12.76-13.99ms. The final offscreen run presented all 720 ticks, with a warmed
16.67ms mean presentation gap and 25.83ms maximum. These are local measurements,
not universal 60-FPS parity. A separate movement fixture entering screen fourteen
still reached roughly 30ms p95 windows and an 89.84ms maximum presentation gap,
including room activation; it later respawned at the opening screen and is not a
sustained screen-fourteen benchmark. Busy-screen/movement costs remain open.

The second pass mixes reference-key pointer bits into table hashes and adds a
bounded field-name interning cache, cleared when its string objects are collected.
Table mutation stamps invalidate cached native terrain polygons and ray bounds
whenever any table dependency changes. Identical writes retain their stamp;
dependency checks run parent-first before accessing potentially collected children.
No live shape pointers or poses are cached across updates. Script `isHangable`
calls are deferred until an actual sticky/contact check needs them.

The repeatable 1500-frame Beck fixture warps to the word-block screen and alternates
walking input, but the player dies and returns to the opening screen. Its final
five 120-frame windows averaged 11.08ms of host work, versus about 16.6ms before
this pass; p95 ranged from 12.68 to 13.70ms and their largest frame was 16.30ms.
Do not treat those post-respawn numbers as sustained word-block-screen performance.
Earlier word-screen windows still reached 25.29ms p95, with up to 6.77ms mean
physics work. Instrumented terrain-cache hits exceeded 99.9%. These are offscreen
dummy-audio measurements, not universal 60-FPS parity: sustained busy-room
physics, activation, GPU presentation and real-device underruns remain open.

PCM decoding remains on the game thread and mixing on SDL's callback thread.
Voices share immutable decoded PCM, with ownership retained on the game thread.
A fixed 512-voice array and SPSC control/retirement rings replace the mixer mutex;
the callback neither allocates voice storage nor frees samples. Only a mixer
without an open device can self-drain controls on the producer; normal playback
never interrupts the callback to process a producer burst. `--profile` reports
callback/mix maxima, command counts, voice peaks, skipped callbacks and overruns.
A 128-voice dummy-device stress run with 1.67 million concurrent controls retained
exact PCM, measured an 874us maximum callback, and recorded zero skips or budget
overruns. The final busy run likewise recorded zero skips/overruns. This does not
detect hardware underruns or guarantee sample-accurate future cue scheduling;
controls still take effect at mix-chunk boundaries.

The VM smoke, native, Pixeljam, tutorial campaign and patched menu checks pass
with these changes. Geometry tests cover nested mutations, classification
changes and dependency replacement followed by full garbage collection.
The tunnel fixture now checks uninterrupted release, nonnegative bounded travel
on every tick and positive final displacement, instead of treating its immediate
contact push-out as a walking-speed measurement. The expanded vehicle group still
fails sticky release, vehicle ownership and subsequent exploding-car checks;
the same 84 cascading exceptions occur with the old conversion restored for
comparison. Do not claim vehicle parity or weaken its assertions.

## Reported depth-order regression

The user narrowed the report to Beck Cities' pale background buildings obscuring
solid foreground buildings. The guessed `BG_Z=-5.8` was ahead of building artwork
at `GROUND_Z-700*BACK_CONVERSION=-6`; the earlier background-band workaround only
kept scenery behind notes/player and missed these authored ground offsets.

The repository's original big-endian `EBOOT.elf` registers `BG_Z=-50` at
`0x19b010` (string VA `0x39028c`, float bits `0xc2480000`). Restore that native
constant rather than changing retail scripts, reversing all depth sorting or
adding building-type exceptions. The initial repair left other depth constants
unchanged. The menu regression renders actual saved second-screen
foreground UID 480 and background UID 4950 separately and together, checking
opaque foreground pixels where they overlap; before the fix only 1 of 107
sampled pixels retained the foreground, versus all 107 after it. Native visuals
and the full patched menu regression pass, including the existing Craig background
and modal-order checks.

The follow-up `PS3_beckCities.png`/`Ours_beckCities.png` comparison exposed
player foreground overlap and incorrect colours. The same ELF's registrations
at `0x19af80..0x19b218` supply the coherent world-depth bands, including
`PLAYER_Z=-17.8`, `GROUND_Z=-10`, `FIREGROUND_Z=-13`, `FRONT_Z=20` and
`ZINCER=0.03`. These replace the remaining guesses without reversing painter
sorting or changing modal process ordering. Actual building artwork is now at
`-17`, ahead of the player at `-17.8`. The retail framebuffer check deliberately
submits original player artwork last: all 39 overlapping roof pixels occlude it.
The existing background test still retains all 107 foreground pixels.

Remove the player's forced-white `player_out` override and rolling forced-black
override: the original scripts request the screen palette for both aura and eye.
Cross-scheme native checks exercise the actual player draw dispatch; the rolling
circle retains its accepted geometry while honouring the requested colour.

The original palette path (`0x1d14c8` -> `0x1cfdc0` -> `0xbc458` -> `0x49dc8`)
also disproves the host's arbitrary opaque gradients. Slots 1..5 and 6..10 are
fill/outline coverage ramps; slots 11..15 are opaque blends. A shared builder now
serves both default and active-host colour palettes. This fixes a generic source
of internal contours and dark sprite fringes, not a Beck flame exception.
Native checks cover decoded colour/coverage and the complete patched menu and
tutorial regressions pass. Do not mask palette/alpha errors with blur.

Dark contours around clouds and sprites came from straight-alpha bilinear
filtering: transparent texels have black RGB. `Draw` now uploads premultiplied
copies of textures, premultiplies vertex colour and blends with
`GL_ONE, GL_ONE_MINUS_SRC_ALPHA`; CPU-side RGBA buffers are unchanged.
The PS3 renders to a 2x multisampled surface: `cellGcmSetTileInfo` at `0x59864`
passes compression mode 7 (`CELL_GCM_COMPMODE_C32_2X1`). The window requests
2x MSAA and falls back to single-sample if creation fails.

`GroundProcessNEW` draws every ground outline at `OUTLINE_Z` (`GROUND_Z`) and
fills nearer, so overlapping danger/fire pieces merge into one silhouette. Native
danger-ground outlines now use `GROUND_Z` instead of the fill depth, removing
internal outlines between overlapping red blobs. The PS3 also uses a stencil for
normal-ground outlines; that path is not yet replicated.

Our frames remain slightly brighter than RPCS3 (sky 96 versus 87), roughly gamma
1.1 on greys. Cause unknown (RPCS3 output or a PS3 overlay); not yet addressed.

## LFO natives, body registry and collision broadphase

Retail `TRIANGLELFO`, `SAWLFO` and `PULSELFO` (EBOOT 0x18810-0x19950, bindings
at 0x40f540) share min/max range, rate `2/period`, contour shaping and
`setPhase`/`setRandomPhase`; SpiderWalker needs `PULSELFO`. Every `createBody`
body is now registered for `PHYSICSBODY_GetBodyByID`/`getObjectID` with the
same counter as contact grounds (Chain2 `positionLinks` needs this).

Per-entity physics geometry (`HostGround` plus conservative bounds of every
shape, including sensors and terrain polygons) is cached in
`EntityGeometryIndex`. The bundled engine's `gmTableObject` watch hook
(`s_watchHook`, invoked on every stamp change and on destruction) invalidates
an entry when any table it was derived from changes; never bypass `Touch()`
when adding table mutations. `getCollidingEntities` queries an 8-unit grid of
those bounds instead of testing every level entity (colinFactory's three-saw
room: scripts 80 ms to 2 ms per frame). Replayed contact snapshots skip culling.
Remaining physics cost (~6.5 ms there) is the motion step's per-entity loops.

## Reported initialization exceptions

`SYSTEM_IsBeta` was missing at `Platformer/MainMenu5PS3/MainMenu5PS3.gm:65`.
It now returns false for the retail host. Patched `Main.gm:1234` also called a
missing `PATCHFILEHELPER_LoadPatchfile`: Main expects the platform to preload
PatchfileHelper, OfflineLevelsTOC and DLCHelper. The host now preloads them only
when the selected Main uses the patch helper, and supplies patchfile splash
tickets or the original missing-patchfile result.

Patched Main no longer handles the old missing-TOC result. Returning that
status left SAVE_DATA null and caused `DLCHelper.gm:475` to fail. Patched saves
now enter the normal save-loading branch even without a user-level TOC ticket;
the unchanged retail TOC loader creates its empty index while preserving the
existing profile and patchfile. Legacy Main retains its missing-TOC status.

For offline PC use, `Network_IsDLCAvailable(pack)` always returns true as
requested. Do not introduce PSN entitlement checks. The installed base/patch
archives contain readable `carTutorial.json.z`, `carDLC.json.z` and DLC
Beat School levels; the earlier missing `carDLC_tutorial` path does not mean
DLC assets are generally absent. Retail `SAVE_DATA.dlc.purchased` and
`.notified` track purchase/release acknowledgments, while scripts still query
the native availability function. Platform login remains offline.

GM diagnostics now retain complete source lines and formatted log entries,
removing the VM's 80-byte source excerpt and 2048-byte formatting limits.
Focused smoke cases cover long messages, source tails and memory-limit resets.
The complete native checks and base-archive menu regression pass.

The 1.14 menu now initializes without these exceptions. Offline service bindings
return an empty identity, empty cached news/featured-search tables and coherent
offline status. A sign-in attempt remains offline and reports the original
unavailable-server error; optional PSN activity posts return false. No service
connection or user identity is invented.

Patched startup additionally preloads CommonCommunityStuff, WatermelonHelperNew
and PersistentDataHelper, restoring the original shared menu/completion functions
instead of replacing them with no-ops. Native string comparison and exact packed
score comparison support campaign launch and results. More notes win before
elapsed time; equal scores do not replace an existing best run.

The complete native checks, patched/base menu regressions (6993 frames each)
and patched campaign regression (1340 frames) pass without script exceptions.
The menu's isolated in-memory fixture acknowledges installed DLC so first-install
purchase dialogs do not intercept its campaign-navigation inputs; this changes
neither user saves nor the real first-install dialog flow. Actual online browsing,
publishing and downloads remain unavailable until separately implemented.

The read-only mapper resolves ELF load segments and native function descriptors:

```sh
python pc/tools/ps3_native_inventory.py /path/to/1.14/EBOOT.elf > native-entrypoints.csv
python pc/tools/ps3_native_inventory.py /path/to/1.14/EBOOT.elf --name '^(setSpeed|getVel)$'
PYTHONDONTWRITEBYTECODE=1 python -m unittest discover -s pc/tools -p 'test_*.py'
```

The matching executable yields 1,607 registration candidates in 60 contiguous
runs. Host references are name-only lexical candidates, including test bindings,
not API coverage or semantic equivalence. Empty references do not prove missing
support: dynamically installed methods and library/type disambiguation require
manual tracing. Keep structural safety checks; replace motion expectations only
when matching PS3 measurements provide a better reference.

## Goal

Match RPCS3 (NPUA80543) when loading **`campaignTutorial`**: yellow tutorial look, **Welcome to Sound Shapes!**, and `TutorialMessage` copy from play json (`{DPAD} or {LS} to move.`, `{CROSS} or {TRIANGLE} to jump`, etc.).

## Newly reported TODOs

- [x] Correct Beck Cities screen-fourteen word blocks' interrupted movement/turns without an entity-specific exception. The earlier real-time-music/fixed-per-render-physics clock split could advance the next musical cue while scripted motion was still incomplete: the original turn retained 0.335976 radians (about 19 degrees) at a simulated 30 FPS. Use a shared fixed PC tick with bounded catch-up; the initial unbounded skipped-render policy caused a separate visual-starvation regression, corrected below. The retail fixture checks both original screen-fourteen blocks through repeated turns under simulated 30 FPS presentation. Scripts and their authored animation durations are unchanged; original clock parity and busy-screen performance remain unfinished.
- [x] Correct scheduler-induced multi-second visual freezes. The PS3 1.14 ELF clamps its fixed-step accumulator to 50ms; the PC now likewise presents after no more than three catch-up updates and drops excess debt. Native regressions cover sustained 17--40ms update costs, a two-second stall and forced presentation during an unfinished batch. Actual isolated overloaded interactive presentation gaps fell from 1742ms to 152ms; this does not establish smooth gameplay under load.
- [x] Remove mixer mutex/allocation contention and reduce generic lookup/geometry costs. Native/retail regressions and concurrent audio stress pass; see the mixed-state benchmark and limitations above.
- [x] Restore correct Beck background/foreground ordering with the original `BG_Z=-50`, not a guessed band or per-entity exception. The original overlapping buildings now retain all 107 sampled foreground pixels instead of 1; visuals and patched menu regressions pass.
- [x] Restore coherent original world-depth bands and screen-selected player aura/eye colours. Actual foreground rooftops now occlude all 39 sampled overlapping player pixels even when player artwork is submitted last.
- [x] Replace arbitrary opaque animation palettes with the original shared coverage ramps and opaque colour blends, preserving edge transparency across assets and schemes.
- [ ] Confirm remaining flame/edge appearance in matched PS3/PC captures and investigate geometry antialiasing separately from palette coverage.
- [ ] Restore UFO flying mode in Extraterrestria.
- [ ] Make notes recognize the controlled mode's actual collision bodies, not only the player ball; verify cars first, then bubbles and UFOs.
- [x] Accept current motion parity, vehicle physics and music timing at the user's request. Retain the fixes and historical findings; reopen only for a new concrete report.
- [ ] Sustain the Beck word-block screen without respawning while profiling. Its active-room windows still exceed the frame budget; the 11.08ms final windows are post-respawn, not proof of busy-room 60 FPS. Reduce remaining native motion/query costs without entity exceptions. Verify real-device presentation and activation hitches; retain completed word turns and bounded render catch-up.
- [ ] Finish the generic physics-contract refactor. Replace native entity-type participation lists with body/shape/script contracts; do not add another type merely to make its existing solid physics work. The first implementation slice below is complete, but specialized motion and non-player dispatch remain.
- [x] Remove `groundGeometry`'s scripted-entity allowlist. Enabled live scripted solids now participate regardless of type name; sensors, registration-only shapes, collision filters, collidable flags and retirement control eligibility. Keep original `isHangable()` independent from solidity, and retain native terrain when retail culling removes its script bodies. The old native terrain/flower geometry adapters remain compatibility paths, not a fully generic terrain implementation.
- [x] Replace BrianMover/ControlledPlatform/Invader primary-motion admission and named-crate integration/carry admission with generic velocity-driven bodies, force-driven bodies and actual support contacts. `applyForce` automatically selects contact/inertia integration without type registration. Track integration within the timestep, preserve zero-mass scripted velocities, and clear velocity on explicit `setMass(0)`. Keep carrier references rooted on body tables; validate prior support before reusing relative velocity, including unnamed riders in either registry order. Cache obstacle geometry within each mover step and reject non-overlapping bounds before exact separation.
- [x] Dispatch ongoing player `onEntityTouch` to both participants without entity-type exceptions. Keep ordinary `onEntityCollide` entry-only and `onEntitySeparate` on exit; use exact live shapes instead of anchor-radius fallback. Arbitrary names containing `Ground`, `Wall` or `Process` no longer suppress real contacts. The Stomper's legacy persistent lethal-state collision check is still explicit and must not be generalized by replaying every entity's collision-entry handler.
- [x] Add unregistered/unnamed regression bodies for circles, compounds, rolling/sticky platform support, fast vertical travel, filtered/disabled/noncollidable/retired geometry, force-driven motion, sensor motion, contact lifecycle, registry-order-independent carry and all four external screen walls. Preserve the retail crane's authored solid ball plus lethal callback rather than excluding that shape by type; cable sensors stay non-solid. Retail scripts remain unchanged.
- [x] Move native motion's collision/touch/death callbacks out of solver snapshots into a rooted post-solve event queue, including primary movers, force-driven bodies, jointed vehicles and projectiles/missiles. Deduplicate substep events and reject bodies retired, disabled or masked before delivery. Preserve exact impact contacts in callback-scoped snapshots: rewound/separated movers still expose the impact's shape/body IDs, normals, positions and sensor flags, while unrelated queries stay live. Restore nested contexts and allow native terrain to remain physical after script-body culling. Focused native cases cover post-solve timing, unnamed sensor/solid pairs, forced GC after replacing the entity registry, stale-event rejection and nested snapshot/mask handling.
- [ ] Unify remaining non-player contact entry/persistence/separation and shape-level transitions. `dispatchCraigCatTouches`, projectile/missile scheduling, force-body collision lifecycles and Stomper's lethal-state workaround still use specialized paths. The shared post-solve queue above makes solver dispatch safe but does not yet replace those participation and lifecycle rules.
- [ ] Replace remaining name-selected enemy locomotion and specialized scheduling with verified body/controller contracts. Generalize secondary/jointed/rotating support transport and stacked carriers, preserving the original player controller, takeoff exclusion, scripted movement and vehicle constraints. Do not equate every zero-mass body with a stopped body.
- [ ] Profile broad-phase scaling on busy screens (including `vic2`) before declaring the refactor complete. Current mover bounds rejection avoids repeated exact distant tests, but it is not a spatial index and still scans candidate entities. Re-run native, Pixeljam, tutorial campaign and patched menu regressions after each behavioral slice.
- [ ] Restore missing campaign level-selection thumbnails.
- [ ] Profile severe `vic2` slowdown; `GoombaCritterGuitar3` is suspected, not confirmed.
- [ ] Verify `vic3` floating ground and wall adhesion; the report does not yet distinguish missing geometry from blocked climbing.
- [ ] Restore `vic4` circular ground as filled, collidable surfaces rather than arcs.
- [ ] Verify and restore collisions for `vic4` cannon-launched creatures.
- [x] Fix the first-screen `pixeljam1` checkpoint respawn lock. `EntityManager.getAllEntities` now resolves numeric type IDs instead of silently enumerating every entity; checkpoint callbacks no longer reach culled InvaderPlatforms and abort/restart respawn each frame. `SDL_AUDIODRIVER=dummy ./pc/build/gm_run --selftest pixeljam` now runs 2,740 fixed-timestep frames with in-memory saves and external controller events ignored, retaining actual checkpoint activation, two natural same-screen death/respawn cycles, and sticky escape in both directions before its later-screen checks. Numeric/name/unknown-type iterator cases and existing native, campaign and patched menu checks pass.
- [x] Restore all five second-screen Pixeljam Invaders' solid support, contact-driven movement and rider carry. Use their live solid box, exclude the long zero-filter travel sensor, preserve player-only collision masks, and integrate their scripted motion before support caching without transporting riders twice. The original scripts start movement when touched; do not make idle Invaders move autonomously. The extended Pixeljam fixture rides all five original routes to their endpoints, checking live sticky anchors and stationary endpoint holds. Native cases cover rolling carry, masked bodies, sensor-only bodies and travel-sensor exclusion. Invader caches also need native invalidation before each original draw: the host bakes their mutable matrices and animation frame into triangles. Without refresh the art stays behind until a state change dirties it; current-frame textured-quad checks now verify the actual artwork stays centered on each moving body throughout transit and endpoint holds. Retail scripts remain unchanged.
- [x] Restore the three smaller fourth-screen Pixeljam Invaders (UIDs 8224, 8225 and 8226). `FloatyInvader` and `FloatyInvaderRise` now share live solid support and pre-support-cache platform integration with InvaderPlatform; retain their original faster scripted vertical motion, player-only masks and non-solid travel sensors. The extended Pixeljam fixture naturally contacts and rides all three through their downward/upward strokes, checking body anchors, final positions and actual rendered current-frame graphics. Native cases also exercise fast rising and descending rolling carry. Do not apply InvaderPlatform's draw-cache invalidation to these types: their original draw already rebuilds each frame.
- [x] Restore solid meteors in the Pixeljam room above the small Invaders. These are `StaticAsteroid`, not decorative `PixelBGAsteroidField` objects. Their retail scripts already create solid, ground-category circles or compound polygons; native raycasts could see them, but `groundGeometry` omitted the type from player support, so collision resolution ignored them. The initial type-specific repair is superseded by the generic support refactor above: retain live transforms, collision masks, sensors and original hangability without registering asteroid types. The Pixeljam fixture lands and walks on all seven real room asteroids (UIDs 7297, 7298, 7300, 7301, 7302, 7336 and 8584), including the larger rotating compound one. Native cases check solid radius, masks, sensor exclusion and decorative-filter exclusion. Retail scripts remain unchanged.
- [x] Bind patched `SYSTEM_IsRetailBuild` as true, preserving retail unlock/tutorial gates instead of aborting SaveDataHelper initialization. Accept and retain `SEQUENCER_SetMasterPulse` without changing sequencer timing, audio gain or script-owned envelopes. The corrected `carTutorial` launch no longer raises the two reported non-function errors.
- [x] Finish updated menu compatibility: restore platform/shared-helper preloads and offline identity/status/cache bindings. Patched/base menu and patched campaign regressions now pass with zero script exceptions; installed DLC remains available without PSN.
- [x] Implement vehicle DLC curved terrain and real joints: authored curve triangles render and provide complete compound support, revolute/pin handles retain real endpoints and angular constraints, and removed bodies retire their joints. The original car uses wheel-velocity acceleration; its motor calls are commented out. Cover actual wheel support, vehicle controls, hidden player graphics, curve climbing, automatic flips and checkpoint reconstruction without changing scripts.
- [ ] Verify the complete vehicle tutorial goal/results, saving and continuation. Vehicle motion/physics comparisons are closed by user acceptance. Do not use the leftover developer `carDLC` level as a retail regression.
- [x] Correct the tiny graphics inside screen-eight notes: unused pulse effects now start inactive instead of drawing miniature explosions; preserve the original note texture proportions.
- [x] Keep the player visually idle when standing still relative to a moving platform.
- [x] Verify ceiling adhesion when respawning at the ceiling-mounted checkpoint midway through the tutorial. The real checkpoint/respawn flow now reattaches overhead; retain regression coverage.
- [x] Treat each enemy's original screen edges as boundary walls. The first red enemy on screen three stays in bounds and uses its retail music-quantized turnaround.
- [x] Draw rolling/non-sticky mode as a ball with a tight-fitting circular outline, without the pillowy sticky-mode exterior. Match the thicker PS3 reference using an outer radius 1.3 times the body radius, retaining the original screen palette's outline colour rather than forcing black.
- [x] Keep the player hidden after the goal triggers. Retail `Player.win()` explicitly hides it; the native spawn-visibility fallback now runs only once instead of revealing it again every frame.
- [x] Confirm screen-fifteen launcher scale: the user reports it looks correct now; no further scale change is needed.
- [x] Restore PS3 menu boot, viewport sizing/confirmation, persistent save requests, and global frame callbacks. Verify first-run tutorial gating and campaign navigation through the real menu.
- [x] Launch Hills n' Spills (`vic1_ver2`) from campaign selection without script exceptions, finish its loading prompt/spawn, and verify player movement. Supply the frame-interval and colour-scheme getters needed by VicVolcano and SafeVine.
- [x] Restore note pitch from screen-local height using the retail scale and stage transposition, including scale-degree offsets and negative-screen wrapping. Cover actual PCM pitch changes and real tutorial melody-note pitches.
- [x] Prevent campaign entry from also selecting a stage: PS3 accept/cancel aliases now share their physical button codes, and repeated/duplicate button events do not generate extra presses.
- [x] Restore Hills n' Spills flower PNG palettes/transparency and paused-animation queries. Treat the live flower heads as solid sticky surfaces, not their sensor roots, and verify right/left walking on a real flower.
- [x] Restore jumping directly from sticky Hills ground, including steep slopes: native adhesion now honours the retail `noPhysicsAfterJumpTime` interval rather than cancelling takeoff.
- [x] Restore all three second-screen swaying flower heads: implement the missing asymmetric triangle-percentage native and palette handling for texture-table draws.
- [x] Make swaying flower heads solid and sticky: preserve their box, two circular lobes and bottom polygon in support and raycasts. Collision queries must use the current flower bodies, not obsolete heads left by reconfiguration.
- [x] Restore all five fourth-screen swaying flowers. Their saved screen bounds span two vertical screens; activation, update and drawing must not filter them by the root's screen alone.
- [x] Reduce later-screen rendering work: cache indexed-animation colour variants instead of re-uploading every frame, and cull offscreen fallback terrain before rounded tessellation. Check warmed later-screen animation, texture, palette and draw-list counts for stability.
- [x] Remove full-level entity-registry scans from shell/behavior resolution. Link entities before constructor/init and use explicit entity/process links for constant-time property and collision lookup. Verify all three Hills guitar enemies still walk, and the real Hills goal reaches fully slid-in, saved and usable results without changing retail animation rates.
- [x] Restore Hills Guitar3 side lethality with body shape-membership queries. Preserve collision masks and reject foreign/retired shapes; exercise a real enemy kill and checkpoint respawn.
- [x] Reduce remaining Hills physics work: reuse exact support surfaces within each native motion step and the querying body's shapes within each collision scan; reject non-wall bodies before building screen-wall geometry. The same three-enemy workload improved from about 3.0 to 2.1 seconds per 100 frames locally, not yet verified at retail framerates.
- [x] Supply Craig drone shape lookup and mutable sensor state. Launch `craig1` (Personnel, CORPOREAL) from the second campaign album after Hills, observe both loading-progress phases and reach live gameplay without exceptions.
- [x] Restore Craig solid-prop support and the lift computer's missing raycasts: implement a nearest-first entity iterator and scoped physics/body queries over exact live shapes, preserve sensors, exclusions and category filters, and respect each prop's original sticky rules. Verify real player adhesion to an original plant and original lift configuration/stream clipping, plus native sensor-transition, mask, self-collision and rotated-shape cases. Keep native terrain queryable after script-body culling.
- [x] Restore Craig plant/guard/elevator interactions through the original scripts: add exact contact-shape membership/pair queries and body-local sensor setters, reset collision categories so guards do not inherit a zero category, restore distinct object-ID/UID entity lookup, and include players in non-player collision iterators. Preserve continuous plant/elevator touches without replaying checkpoint handlers. Verify pot/bush pulses, guard knockdown and opening, closing-door capture, linked-room arrival and control release in the 3180-gameplay-frame menu fixture. Avoid duplicate room activation callbacks after Main has already culled bodies.
- [x] Restore Craig boardroom desk tiled meshes with animation texture extents, per-instance custom shapes, plotted UVs and textured strip drawing. Restore the non-Craig-prefixed ControlledPlatform's live solid support and rolling/sticky vertical carry without double integration. Preserve solid-body filters when appending sensors and exclude zero-category/zero-mask travel-registration sensors from contacts. The extended 3420-gameplay-frame menu fixture draws an original desk and bumps an original controller before checking its descending platform carrying the real player.
- [x] Fix the controlled platform overshooting its return: implement body mass/static velocity reset and honor the original zero-mass STOP state. Restore the spawned computer crate's scripted mass/force gravity, exact solid-box landing, friction and original player pushing. Restore filing-cabinet tones by honoring finite audio repeat counts so muted pre-roll wraps into the audible sample on the next beat. The extended 4000-gameplay-frame menu fixture verifies the platform's full cycle/stationary hold, actual spawner/crate fall/landing/input-driven push, and cabinet pulse with scheduled audible PCM.
- [x] Restore Craig2 cats running into guards/controllers to open doors and activate platforms. Defer configuration until saved parent links exist, and do not invent constructor-time UIDs during shell synchronization. Restore solid-foot cat support and exact, mask-filtered non-player cat/controller contacts without a global all-pairs sweep; respect closed-door solidity and open-door sensors. Supply the `MATRIX4` affine operations needed to finish CraigMainFrame construction, which also resolves its downstream missing animation-data error. The extended 4800-gameplay-frame menu fixture follows both original screen-two cats from behind and verifies real guard/door and controller/platform transitions without moving cats or calling triggers directly; previous Craig1 interactions remain covered.
- [x] Correct Craig decoration palettes by honoring SauceBase's original outline/fill colour order. Retain cached entity and child draw-list geometry, resolve late-compiled child calls at submission, and refresh cached root viewports without replaying hidden/offscreen entities. Verify consecutive original desk/computer draws and visit Craig2's saved mainframe room to check its nested cached graphics.
- [x] Correct Craig background depth without reversing world or modal draw order. Restore PNG-backed FSA computers and preserve their actual dimensions instead of applying BCI normalization, which produced double-width collision boxes. Cover actual alpha-visible charts, background PC piles, later mainframes and all 23 decorations in Craig2's first ceiling-crate room.
- [x] Carry solid crates on moving platforms with exact polygon support, swept obstruction handling and platform-relative integration through stops/reversals. Restore crate inertia, off-center force/contact rotation and precise non-player collision callbacks while preserving flat landings, friction and rotation locks. The menu checks actual Craig1 crate transport and Craig2 ceiling-crate falling/rotation; the user confirmed the falling-crate interaction now works as intended, with no further changes requested.
- [x] Restore album song-ring meshes: honor the authored 101-point curves instead of fixed 16-sided geometry, and update cache-first shapes in place with correct center, depth, elliptical radii and thickness. Reuse existing vertex tables and rebuild reset/resized caches as closed triangle strips. Native visual checks cover creation/update/reset; the actual menu checks all 22 campaign song rings and selected-track thickness changes across the album list.
- [x] Stop elevator clocks spinning continuously: honor explicit zero-duration idle animations and preserve the original timed pulse triggers. Supply native animation frame counts so frame-time-based controller animations keep working. Verify the real clock's static idle, animated pulse and return to idle.
- [x] Restore Hills' red danger-vine stems and petals through retained cached geometry, bound generated-palette textures, complete textured triangle meshes and original PNG UVs. Verify an original saved danger vine across consecutive cached frames without changing its collision or danger rules.
- [x] Restore seamless adjacent sticky transfers by selecting adhesion/tangents using held input rather than axis-normal ordering and rejecting blocked tangents. Preserve rolling, non-hangable terrain and jump departure. Cover native floor/wall/ceiling corners and the real tutorial player's ceiling-to-wall transfer using held down input, without jumping or rolling.
- [x] Match Craig opening-room asset scale to the PS3 screenshots: normalize half-resolution animation source dimensions without rescaling PS3 assets, restore native SauceBase clock/light drawing, and draw wallpaper stripes rather than its solid physics box. Verify elevator draw bounds, ceiling lights, clock, and striped background through the real campaign render path.
- [x] Restore the original Start pause menu with native process, sequencer and voice pause support. Keep the sliding panel and navigation active while gameplay, animations and play time are frozen; resume through Start or Resume without restarting music or unpausing previously paused voices. Run pause cleanup exactly once on termination or process replacement. Optional grief-report screenshot preparation remains a no-op.
- [x] Decode the remaining file-level zlib streams in text `.z` assets after PSARC extraction. All 30 affected real JSON/XML payloads now decode; actual Beck/Colin JSON exposes its entity tables. Preserve binary reads and already-decoded text, with native coverage for compressed JSON/XML, large expansion, plain data, corruption and missing files.
- [x] Return null for missing JSON/XML and non-table JSON instead of fabricating empty level tables. Preserve Main's original fallback/error-popup path and strict `tableCount` contract. An isolated `carDLC_tutorial` launch now opens the retail error popup without the reported attachment/progress table errors.
- [ ] Resolve failed-load finalization still attempting player spawning with no spawn point (`Player.gm:353`). The missing-DLC route reaches its popup but is not entirely exception-free.
- [x] Resolve the reported missing vehicle tutorial filename: the user confirmed `carDLC_tutorial` was an obsolete leftover name. Use `carTutorial`; its patched `Platformer/levels/carTutorial.json.z` loads successfully. Keep exact-path lookup rather than aliasing the old name.
- [x] Restore Beck Cities initialization: supply native `MATHUTIL_DEGTORAD` for the original wrecking-ball constructor/configuration, and initialize session-only `LEVEL_DATA` for direct launches so Ahhh/HiHat shared caches do not fail and cascade into a crash. Preserve existing campaign metadata and do not invent direct-launch campaign progress. Both direct loading and original campaign selection reach gameplay without script exceptions; the extended menu checks all five wrecking balls.
- [x] Restore Beck building solidity using the original TileableBuilding1 and BustedBuilding1/2 bodies. Supply `ShapeDef.addEdges` and circle/edge support without filling concave roof notches or closing open chains. Preserve collision masks, sensors and hangability; cover roof landings on all three actual building variants plus native notches, undersides and sticky wall attachment.
- [x] Restore Beck's appearing Ahhh platform using its original box and sensor transitions, plus the missing clamped line-segment projection used when it appears around the player. Check the real fourth-screen cloud's overlap warp, growth, landing and disappearance.
- [x] Honor `Audio.playSound` gate durations in output time, preserving pitch, loop and pause behavior. Beck's periodically restarted samples now expire instead of accumulating delayed overlapping copies. Cover native gate timing and the original Ahhh loop's scheduled unmute, audible PCM and nine-step expiry.
- [x] Restore original Beck tunnel outlines and radio-tower solid heads without solidifying entrance/bounce sensors or background decorations. Check actual player contact, isolating the tunnel-outline fixture from its enclosing building and lethal spikes.
- [x] Bridge string-indexed entity fields consistently with dot access so original animation installation and selection work across shell/behavior receivers. Fix Kalimba and GrowingCircle music-trigger exceptions; check all seven authored radio-wave transitions, advancing rendered frames and GrowingCircle fire.
- [x] Restore the small puffing chimneys (HappyAfricaMGuitarGoomba) as solid original smokestack outlines, distinct from transport pipes; verify actual roof contact.
- [x] Restore tunnel entry after sustained contact, pulse direction for hiding the controlled player, and sensor-body support bypass while waiting. Verify original music-timed release and camera movement onto the next screen.
- [x] Trigger visible edge-straddling bombs using occupied-screen audibility instead of center-only visitation. Bind current-screen membership on both entity receivers; preserve nearby/unvisited note behavior.
- [x] Dispatch solid terrain and screen-wall contacts to Beck missiles and expose animation reversal state. Verify original turn animation forward/reverse phases and actual movement back away from the wall.
- [x] Preserve created draw-list caches before first use so the campaign song-detail panel retains its original opaque light background and shadow.
- [x] Restore Beck's animated move/turn/break/hurt/lose block as solid support using its live main body, separate break letters and lose platform. Respect sensor transitions and the original red hurt interval, including lethal-state changes during sustained player contact.
- [x] Keep the expanding bomb's flames above its procedural rings/arrows and its central bomb above the flames. Native overlay layering preserves the ring depths and animation palettes without inherited red-outline tint.
- [x] Restore the cranes' swinging wrecking balls by integrating scripted primary/secondary angular velocity before support caching, without double-stepping crate rotation. Use the original truck and arm shapes as sticky ground, exclude the sensor cable and lethal ball from support, and retain ball-specific collision kills during sustained crane contact. Verify full swings and upward arm climbing on all five saved Beck cranes.
- [x] Restrict Beck radio pushes to actual wave contact with the player's solid shapes, preserving collision masks and ordinary empty collision-info objects. Reject distant pulses and auxiliary-player-sensor overlaps; cover inward/outward contact boundaries and sticky travel after both real tunnel exits without recapture or distant launches.
- [ ] Reproduce the original Craig-specific Main.gm:4735 `tableCount` argument failure if it persists. Direct Craig loading and the Hills-to-second-album campaign route finish with valid `cdList`; missing-level failures are now handled through the retail popup rather than empty tables. Do not mask errors with permissive `tableCount` behavior.
- [x] Replace the Courier tutorial/UI face with the bundled `HelveticaNeueLTCom-Lt.ttf` sans-serif font.
- [x] Fix the tutorial goal softlock after campaign selection: supply PS3-compatible `Watermelon_PackScore` so results initialization does not throw and repeatedly restart saving. Verify disk persistence, save-icon dismissal and usable results with campaign-menu metadata.
- [x] Restore unbanked notes after death: supply the checkpoint note-state natives, including explicit false visited-screen flags. Preserve banked notes, allow recollection after repeated deaths, and bank restored notes at the next checkpoint.
- [x] Make the first tutorial piston lethal underneath its extended head. Use actual physics shapes rather than housing distance for touches, maintain collision callbacks during persistent contact, and supply normalized death directions for intact death particles.
- [x] Correct checkpoint entrapment and phantom hazard contacts after respawn: dispatch normal collision handlers on entry, not every frame; retain the piston's persistent lethal check only. Ignore disabled/noncollidable hazards and retire old bodies on reconfiguration. Exercise idle survival, sticky checkpoint escape and another screen after a real respawn.
- [x] Stop the tutorial's guitar enemies killing through ground-detection feelers: enforce both bodies' collision masks in shape contacts and do not resurrect filtered-out contacts through broad-radius collision-query fallbacks. Verify a harmless feeler overlap and lethal actual-body contact with the real screen-four enemy.
- [x] Stop invisible enemy copies surviving tutorial screen-three resets: implement the missing editability getter/setter so the retail configure wrapper actually removes old bodies. Repeated resets must leave only the guitar enemy's three current bodies, with no deaths at its old position. Honour disabled update/draw state after retail body culling.
- [x] Restore the five native PS3 startup presentations before viewport/menu initialization: warning, publisher with copyright, Santa Monica, Queasy Games and save warning. Use the fixed cream palette/vignette, checkpoint emblem, native icon/text layouts and timing; omit the obsolete separate legal screen. Preserve minimum warning time, separate skip presses and direct-level bypass.
- [x] Fix title music replaying its intro: implement millisecond voice seeking so the retail menu's periodic resynchronizations resume at the current song position. Verify actual decoded PCM over multiple seconds.
- [x] Identify the title-screen artwork difference: the cream/cyan image with four characters is `winTitle.png`, unlocked by completing the base A-side campaign. Verify both original title states without changing the user's save.

## Already in place (do not regress)

- **`SYSTEM_GetOSID()` → 1 (`OSID_PS3`)** and globals `OSID_PS3`…`OSID_OSX` in `gm_run` main.
- **`EntityManager.getRandomEntity`** → `__ss_procs` (spawn / player lookup).
- **Entity shell**: `setIsInvisible` / `isInvisible` on process table passed into `Platformer_Player(e)`.
- **Selective stepping**: preserve `stepGameplayBehaviors` and `stepScriptedEntityDraw`, including `TutorialMessage` drawing; errors are logged without aborting the frame on one entity failure.
- **`drawScriptedPlayers`** → `player.testDraw(preDrawList)` between Main `preDraw` and `draw`.
- **Player visibility bridge**: reveal the player once when the spawn animation finishes; preserve later script-controlled hiding, including goal completion.

## Root cause summary (verified in PSARC)

| Source | Role |
|--------|------|
| `Platformer/levels/campaignTutorial.json.z` | **Play** entity list: `TutorialMessage` (4×) with `noteText` above; `SpawnPoint`, ground, win. **This is what PS3 retail uses for on-screen tutorial text.** |
| `Platformer/levels/campaignTutorial.xml.z` | **Different** layout (Beck/drum/ground mix, no `TutorialMessage`). Do not treat as sole level source for play mode. |
| `campaignTutorial_edit.json.z` | Editor WIP strings (RED / things hurt you / `{LSX}`)—not retail play copy. |
| `localization/ExtraStrings.gm` + `localization/*/strings.mo` | **Welcome to Sound Shapes!** and other `_()` strings. |
| `Platformer/EntityPacks/TutorialGraphics/*.png` | Legacy **baked** tutorial art (scr*_TEXT). Not the same as json `noteText`. |
| `LoadScreens.gm` | Loading tooltips (`Red things are dangerous!`, etc.)—must not substitute for in-level `TutorialMessage`. |

OS-gated script paths (`editorTutorialPS3`, `MainMenu5PS3`, `GetTutorialPostfix()`) already see PS3 via `SYSTEM_GetOSID()`. Remaining gaps are **host natives and frame loop**, not flipping OSID.

## Plan for next agent

The earlier implementation tasks are complete: retail play-JSON loading and entity logging, tutorial message drawing/localization, duplicate legacy-art suppression, player visibility, and saved screen palettes. Do not reopen these as missing features without a reproducible regression.

Remaining follow-up:

- [ ] Play through Hills n' Spills and investigate other campaign tracks through the PS3 menu. Menu-to-gameplay startup is covered, not completion of every stage. Leave the level-editing tutorial out of scope.
- [ ] Investigate Hills melody-loop notes: collecting notes near the second-screen flowers can expose a null `loopData` in `BaseLoopGatePlant.onPostMusicTrigger`. Keep flower-adhesion fixtures separate from that audio issue.
- [ ] Improve controller-button icons and remaining font-weight/layout fidelity to match PS3. Tutorial copy, token expansion and the bundled normal sans-serif face are in place.
- [ ] Manually compare the tutorial against PS3 and play through the latest fixes, especially screen-eight notes, rolling appearance, idle platform riding, ceiling-checkpoint respawn, and enemy screen boundaries. Record any remaining discrepancies with a screen number and reproduction steps.

## Main-menu entry point

The retail entry is `Main.gm` without level autoload: run `./build/gm_run` from `pc/`. The native host first displays the five native PS3 startup presentations (about thirteen seconds unskipped), then hands off to viewport sizing if prompted and the retail title/menu flow. Their cream palette/vignette is independent of campaign completion. The health warning has a five-second minimum; subsequent screens accept separate Cross/accept presses after 300ms to skip. Direct `--level` loads bypass startup. `Platformer_MainMenu5` selects `GetMainMenuProcessTablePS3()` from `Platformer/MainMenu5PS3/MainMenu5PS3.gm`. `Platformer_MenuLauncher` is the return-to-menu intermediary used after results. Accept the selected stage's loading-screen prompt to begin gameplay.

The normal title uses the red `logo.png`; the supplied cream/cyan PS3 reference is the completed-campaign `winTitle.png`. Retail `SAVEDATAHELPER_IsBsideAvailable()` gates that artwork and its music blend after all base A-side tracks are complete. Preserve that distinction rather than forcing the celebration flag. Title music intentionally recreates its voices every eight steps and calls `Audio.setVoicePosition` to continue the song; the mixer now implements that seek in source milliseconds.

Preserve the retail first-run tutorial gate rather than forcing completion/unlock flags. Existing profiles load from `pc/saves`; save requests snapshot JSON and replace files through temporary writes. `--save-dir PATH` selects an isolated profile directory. The menu selftest uses an in-memory profile; the tutorial selftest uses its own temporary disk-backed profile. Neither uses the user's saves.

For direct stage investigation, `./build/gm_run --level vic1_ver2` loads **Hills n' Spills**, the first campaign track. Its previously reported VicVolcano and SafeVine native errors are fixed; broader stage parity still needs playtesting.

## Test commands

```bash
make -C pc gm_run
./pc/build/gm_run --selftest
SDL_AUDIODRIVER=dummy ./pc/build/gm_run --selftest menu
SDL_AUDIODRIVER=dummy ./pc/build/gm_run --selftest campaign
cd pc && ./build/gm_run --level campaignTutorial --frames 400
```

The `menu` regression checks actual framebuffer colours, vignette, logos and text placement for all five startup presentations before its 6200 gameplay frames, checking that startup leaves profile data unchanged. It verifies both title images through the original save helper's B-side availability gate, and compares real title playback against decoded PCM at advancing resynchronization offsets. It then confirms viewport sizing, saved scale, the fresh-profile tutorial gate, campaign selection waiting for a separate confirmation, Hills n' Spills loading/spawn, recoloured flower PNG draws, sticky movement in both directions, jumping from a flower and steep ground without rolling, all three second-screen swaying heads, and stable warmed rendering resources on three later screens. It also checks all five fourth-screen flowers through the real screen-filtered draw path, plus attachment to the live head and rightward walking on each second-screen flower. All three guitar walkers must remain active and moving; the real Hills goal must finish sliding its results panel within 30 frames of initialization, finish saving and expose enabled results controls. The fixture opts out of online score posting. It then selects the second album, reaches Craig gameplay, opens the real pause menu, checks frozen gameplay/music phase with active panel drawing/navigation, and resumes through both Start and Resume. Craig1 checks cover plants, elevators, desk rendering, the platform's full cycle, spawned crate physics/pushing and transport, and cabinet PCM. Craig2 checks follow both original cats into the door guard and platform controller, verify visible charts/piles/mainframes and PNG-backed computers, and exercise an original ceiling-crate drop. Finally, it selects Beck Cities through the real campaign action and verifies gameplay startup and all five original wrecking-ball configurations. Both retail regressions ignore external device input. Native music/process tests cover exact paused PCM continuation, sequencer phase and exactly-once pause cleanup. Native `saves` tests exercise real isolated disk writes, reloads, write failures, cyclic-data rejection, and registered frame callbacks. `SS_SHOT_FRAME` selects the frame written by `SS_SHOT` (default 40).

The 1340-frame `campaign` regression supplies the tutorial's campaign-menu metadata, including `recordName`, `levelUnlocks` and `leaderboardURL`. It verifies real goal-time progress persistence, save-state/icon completion, results note counting and continuation. Omitting the leaderboard URL hides the previously missing score-packing native even while offline. Native `saves` tests also cover the PS3 decimal 64-bit score format and note-count cap.

The same tutorial regression banks a collected note at a real checkpoint, collects another note, and verifies that the first piston kills the player standing on independently raycast ground below it. Repeated death/respawn cycles restore the unbanked note for recollection without clearing the banked note; reaching the next checkpoint preserves both. Native contact tests cover an extended piston far from its housing and arming during an existing overlap.
It also allows a checkpoint respawn to advance normally, idles, moves away using sticky input and enters another screen without additional deaths. Native contact checks prevent repeated checkpoint activation, disabled-body fallback touches and invisible geometry surviving hazard reconfiguration.

Compare visually or via logs with RPCS3 on the same **`game_data.psarc`** (NPUA80543). Same level id on both: **`campaignTutorial`**.

## Done when

- Tutorial UI copy aligns with PS3 (Welcome + move/jump message lines from json, not Red-things / Hold RUN billboards).
- Record player + spawn animation + tutorial labels visible; player sprite visible when retail shows it.
- No frame abort from a single entity script error during normal tutorial play.
- Report: `frames N tris M`, any remaining `getdot` / GM log lines, and which host changes were made.

## Do not

- Edit `.gm` files in PSARC.
- Edit `host.cpp` except as read-only reference.
- Force OSID to non-PS3 values for this task.
- Reintroduce full-entity stepping that aborts the Main loop on first entity exception.
