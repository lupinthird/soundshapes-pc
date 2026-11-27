# Sound Shapes repository guidance

## Build and checks

Run these commands from the repository root unless a command explicitly changes directory.
The PC code requires a C++20 compiler, pkg-config, SDL3 (not SDL2), libpng,
FreeType, OpenGL, zlib, and pthreads. The bundled GameMonkey engine is built
separately as C++14 with `-fpermissive`, using its `platform/linux64` headers
and excluding `gmDebugger.cpp`.

```sh
# Active host, bundled VM library, and archive extraction tool
make -C pc gm_run
make -C pc libgm
make -C pc psarc_extract

# Alternative/custom-interpreter executable
make -C pc

# CMake build of the custom interpreter and standalone bundled-VM checks
cmake -S pc -B pc/build
cmake --build pc/build --target soundshapes gm_smoke

# Run either check independently; neither needs game assets or a window
./pc/build/gm_smoke
./pc/soundshapes --selftest
# If soundshapes was built with CMake instead:
./pc/build/soundshapes --selftest

# Active-host regression checks, also asset-free and window-free
./pc/build/gm_run --selftest
# Run just one group: geometry, motion, contacts, input, processes, visuals, music, or saves
./pc/build/gm_run --selftest motion

# Retail gameplay regression (requires game assets and a graphical session;
# tests spawning, platforms, sticky walking, note counts, and goal/results flow)
SDL_AUDIODRIVER=dummy ./pc/build/gm_run --selftest campaign

# Retail PS3 menu regression (also requires game assets and a graphical session)
SDL_AUDIODRIVER=dummy ./pc/build/gm_run --selftest menu

# One-level integration check for the active host (requires a graphical session)
(cd pc && ./build/gm_run --level campaignTutorial --frames 400)

# Headless integration check for the custom-interpreter executable
./pc/soundshapes --headless --level campaignTutorial --frames 400
```

`gm_smoke` checks the bundled VM's execution, thread yielding, existence
operators, arrow syntax, and compound assignment. `--selftest` exercises the
different interpreter in `pc/src/gm.cpp`. Those two executables run all their
embedded cases; `gm_run --selftest` supports the groups listed above and covers
native geometry, motion, collision/identity, note touches, held-input behavior,
and process initialization, modal drawing/input, termination, and stack replacement.
The `visuals` group covers rounded terrain, inset hazard outlines, and the
player's sticky white aura/eye and rolling black outline with its screen-specific center colour, complete
moving-platform fans, colour interpolation, and generated texture masks.
The `music` group checks packed sequences, native instrument metadata,
silent sample loading, muted voices, and actual PCM output with master gain.
Voice seeks use source-sample milliseconds, independently of playback pitch;
retain fractional interpolation and clamp one-shot seeks outside the sample.
The title script deliberately restarts voices every eight steps and seeks to
the current song position. A no-op seek replays the intro instead of progressing.
The `saves` group uses an isolated temporary directory to check queued JSON
snapshots, disk reloads, failed-write preservation, cyclic-data rejection,
registered global frame callbacks, and exact PS3 leaderboard score packing.
The separate `campaign` group loads the real tutorial with a fixed simulation
timestep. It checks both lava platforms for solid geometry, scripted drawing,
and music-driven movement, sustained sticky walking with an advancing surface
anchor, and goal collision reaching the retail end-of-level state while keeping the
player hidden after the win script requests it. It also
collects a real note, checks the results counter and continuation button, and
accepts the results to verify the retail continuation process. It also checks
the saved palettes across the first four tutorial screens.
Its 1340-frame run includes a longer screen-fifteen hold to observe both
alternating pistons reaching the floor, then verifies that a collected
retail note starts a voice backed by decoded, non-silent instrument PCM.
It also checks nearby-screen note retriggering, rolling/sticky platform carry,
projectile impact/explosion/cache return, screen-three enemy wall contacts and
music-quantized turnaround, actual ceiling-checkpoint respawn adhesion, and
screen-eight note graphics before and after triggering. Native motion checks
cover platform-relative visual speed and all four screen walls, including
player passage and Main's wall living outside the level entity registry.
The tutorial also checks banked/unbanked notes through repeated real
death/respawn cycles and advancement to another checkpoint, plus first-piston
lethality while standing on independently raycast ground beneath its head.
Checkpoint snapshots require `isGetting` and the audibility visited-screen
getter/setter; an explicit false flag must not become null, which skips restore.
Audibility is computed without a cache, so `forceAudibilityRecalc` is a no-op.
Touch detection must use live physics shapes, not a radius around the housing.
Skip disabled entities and never replace empty/noncollidable physics with an
anchor-radius touch. `removeBody` must retire old geometry and body-ID lookups
before reconfiguration, including when scripts retain old handles.
The retail configure wrapper only calls that cleanup when `saveable` and
`isEditable()` are true. Implement editability against the canonical `editable`
flag (default true), including `setIsEditable`; a null getter silently bypasses
cleanup and leaves invisible lethal enemy bodies after resets.
Disabled entities must not update or draw after retail body culling clears
`mainpb`. Fixtures targeting culled entities must enter their saved screen before
using live body handles. The tutorial repeats real third-screen guitar resets,
checks that exactly three bodies remain, and survives at an old body position
over twenty units from the newly visible enemy.
Ordinary player collision callbacks are contact-entry events: repeating them every
frame reactivates checkpoints and resets their state. Only the Stomper needs a
repeated lethal-state check during persistent overlap; do not replay the player's
general collision handler. Regression coverage includes natural respawn,
idle survival, sticky movement out of a checkpoint and a subsequent screen change.
Craig plants and elevators additionally need their own persistent `onEntityTouch`
callbacks: contact can move from an edit/door sensor onto another solid shape
without ending the entity overlap. Preserve the plant script's pulse debounce.
Scripted carrier contacts follow Box2D begin/persist semantics: dispatch Collide
when an overlap begins (even if PreSolve disabled it) and Touch while it persists.
Replaying Collide makes vic4_master's launcher bullets explode on their own mount
once the no-collide tolerance expires. Grounds with no `mainpb` must still expose
their `PhysicsData` body's real fixture so PreSolve/`disableContact` apply. Remove
approach overlap fully; correct pre-existing overlap only at the Box2D position
solver rate (ELF 0x15c2a8). The `vic4-launcher` contract fixture covers this.
`disableContact` sets the native contact's sensor bit, which persists across
steps (no further PreSolve) until the fixtures' fat AABBs separate, a fixture is
removed or its sensor state changes. Do not re-enable disabled pairs every step:
cannon 2910 on vic4_master screen (2,11) then explodes on its mount circles
(`vic4-cannons` fixture).
Exact shape queries must respect both bodies' collision category/mask filters:
the guitar enemy's ground-only feelers must never deliver player touches.
An empty physical query must stay empty, not regain a hit through coarse anchor
bounds or cached player-ground contacts. Resolve entity shells before deciding
whether physical geometry is available. The tutorial exercises a harmless
ground-feeler overlap and a lethal body overlap on the actual screen-four enemy.
Piston kills also require `getVectorToNormalized` to supply a real death direction.
Resolve entity shells through `_hostBehavior` and process shells through
`__behavior`, never by scanning `__ss_all`. Ordinary table reads/writes and
collision queries use this bridge; a registry search here makes walking-enemy
screens quadratic and also stalls results animations. Link entities before
their constructor/init callbacks, and keep shell reads current after behavior
writes. Native process tests cover forwarding after a constructor replaces the
entity registry, ordinary tables, and process-shell reads/writes.
Entity creation runs the constructor, not `configure`: saved data and parent links
must be assigned first. Shell synchronization must not invent UIDs for an empty
constructor-time `configureData`; those IDs can collide with later saved entities
and cause the loader to reuse the wrong type. Retail configuration assigns UIDs.
The separate `menu` group displays the bundled PS3 startup screens before its
6200 gameplay frames, boots the real PS3 entry, accepts viewport
calibration, verifies first-run tutorial gating, then uses a completed-tutorial
fixture to navigate campaign selection and launch Hills n' Spills. It accepts
the loading prompt, waits for spawning, and checks rightward movement, flower PNG
palette draws, sticky walking in both directions across a live flower head,
takeoff from sticky flowers and steep ground, and second-screen swaying heads.
It checks all five fourth-screen flowers through the actual draw filter, and
attachment/walking on each second-screen swaying head. Preserve all four compound
head shapes (box, two circles and bottom polygon); collision queries must exclude
obsolete bodies left by reconfiguration. Screen activation, update and drawing
must honour the saved multi-screen bounds rather than only the sensor-root screen.
Later-screen checks verify stable warmed animation, palette, texture and draw-list
counts. Indexed animation variants must remain distinct per asset/palette:
instances share source frames, so skipping uploads while mutating shared texture
handles corrupts deferred draws. Native adhesion must honour the retail
`noPhysicsAfterJumpTime` takeoff interval.
The menu also verifies all three guitar walkers remain active and moving, then
reaches the real Hills goal and checks a completed results slide within 30
frames of initialization, finished saving and enabled results controls. This
fixture opts out of online score posting without changing campaign metadata.
Guitar3 side collisions require the main body's `isContainsShape` lookup;
preserve foreign/retired-shape rejection and both bodies' collision masks.
Craig's first track is `craig1` (Personnel, CORPOREAL). Its drones require
`Physics.getShapeByID` to return the actual mutable shape, with sensor changes
visible to both contacts and `Physics.isShapeSensor`. Removed bodies must no
longer resolve through shape IDs. The menu returns from Hills, selects the
second album through the campaign process and reaches live Craig gameplay,
observing real table-valued `cdList` during both loading-progress phases.
Craig solid props need their actual non-sensor compound shapes in native support,
including rotated offsets, both bodies' masks and live drone sensor changes.
Respect the original `isHangable()` result; solid drones are not sticky, and
sensor-only servers and wallpaper must not become support. Exclude a mover's own
shapes. Keep existing native terrain support independent of culled script bodies.
Craig2 cats need solid-foot terrain settling and non-player `onEntityCollide`
dispatch to DoorGuard and PlatformController. Limit pairs to active cats and
those controller types, use the cat's primary solid body, and reject sensors,
retired bodies and masked contacts. Do not sweep every entity against every other
entity or replay general player callbacks. Closed PolicedDoor and DoorGuard
shapes also provide live native support; opening the door makes it sensor-only.
The menu fixture accepts Craig2's loading prompt and follows both original
screen-two cats from behind, checking actual guard knockdown/door opening and
controller/platform movement without moving the cats or calling their triggers.
CraigMainFrame initialization requires `MATRIX4`; reuse affine transforms for its
reset/scale operations and draw-list `multMatrix`, copying rather than aliasing
the source matrix.
`Physics.raycast` returns unique entity behaviors in nearest-first order, with
working empty iterators. Share exact geometry with `Physics.raycastOne`,
`PhysicsData.raycast` and body raycasts; scoped queries must not hit another
entity. Preserve sensor/start-inside flags, category filters and body exclusions.
World raycasts cull through `geometryCandidates` using the ray's bounds, keeping
registry order. Player.gm raycasts every walk direction while input is held, so a
full-registry scan dropped the framerate whenever the stick was held.
The menu checks real player adhesion to an original Craig plant and configures
the original lift computer beneath a ceiling, checking the computed stream length.
Collision info must implement `isShapeColliding` and `isBodyCollidingWithShape`
against actual contact pairs in either orientation, including sensor contacts.
Body-local `setIsShapeSensor` must update the same shape/registry as global shape
lookup; the plant's third shape is only an edit sensor. Reset shape definitions'
collision category to all categories, not a previous caller's zero category:
the elevator guard does not set an explicit category.
EntityManager object-ID and saved-UID lookup are distinct; return the canonical
live behavior and reject deleted IDs. Non-player collision iterators must include
the player, not just ground, so closing elevators can collect doorway occupants.
The menu exercises original pot/bush pulse animations, sensor-to-guard contact,
knockdown/opening, and the full closing/transport/arrival/control-release cycle.
The source elevator's child is a CraigElevatorExit with `parentEntity` back-link,
not another reciprocal child elevator. Room activation callbacks must run only on
enabled-state changes; Main may already have culled bodies before the host's pass.
The menu also draws an original CraigBoardroomDesk and bumps an original
PlatformController, then checks the ControlledPlatform carrying a rolling player.
Desk animations assign per-instance meshes with `setShape`; keep the GM shape
rooted on the animation table, preserve plotted UVs and strip topology, and use
the current palette/frame texture. `getTextureExt` is (1,1) for the host's unpadded
frame textures; custom animation UVs need the same vertical flip as unit quads.
ControlledPlatform is not Craig-prefixed but its live solid body is support.
Append-only sensors must not overwrite an existing solid body's collision filters.
Zero-category, zero-mask travel sensors register bounds, not contacts or ray hits.
Advance controlled platforms before support caching and carry riders; anchored
players integrate relative to that carry so vertical substeps do not move them twice.
The original platform STOP state relies on `setMass(0)` clearing velocity; honor
that static state so the returned platform cannot drift toward the ceiling.
ComputerBoulder inherits GravitySquare's scripted `getMass`/`applyForce` gravity.
Accumulate forces and consume them once per native timestep as F/m, in milliseconds;
do not add blanket host gravity. Integrate the live solid box before player-support
caching, resolve its actual polygon against terrain/props, retain its friction,
and exclude its sensor-only spawn/dematerialization bodies. Keep the original
player `onPush` path. The menu bumps the actual spawner and checks falling,
landing, input-driven pushing, the platform's full return and a stationary hold.
Solid dynamic crates also ride moving platforms using their actual polygons,
not bounding circles or side contacts. Sweep carried displacement against obstacles,
retain platform-relative integration, and preserve world velocity across stops and
reversals without transporting twice. Static/sensor bodies and masked contacts
must not acquire carry. The menu checks the real Craig1 crate through a full cycle.
Crate angular response uses live-shape inertia, force application points, and
clipped contact features; retain two-point flat support so ordinary landings stay
upright. Respect rotation locks and expose actual rotational velocity to scripts.
Only real, mask-filtered crate impacts dispatch non-player collision callbacks;
leave the original controller's activation and bounce rules in charge.
Filing-cabinet tones use muted end-of-sample pre-roll and next-beat unmuting.
`Audio.setVoiceLoopCount(1)` means one additional wrap, not no repeat or an
infinite loop. Preserve fractional source position on wrap and stop after the
requested repeats. The menu checks real cabinet contact/pulse and audible PCM
after its scheduled unmute; native music tests cover finite pre-roll/replay.
`Audio.playSound` gate times are output milliseconds, including muted pre-roll.
Expire voices at the requested output frame regardless of pitch, seeking or
loop count; pausing must freeze the remaining gate. Beck restarts long samples
every eight steps with nine-step gates and next-step unmuting. Ignoring those
gates piles up delayed duplicates. Native music checks cover pitched/looping
gates and pause; the menu checks actual Ahhh PCM and nine-step expiry.
`craig1` has no saved lift computers; `craig2` does. Deferred saved-data
configuration and native MATRIX4 support resolve the former DoorGuard and
CraigMainFrame initialization failures.
Craig has BCI animations without PS3-specific copies. Normalize these half-resolution
frames to the same source-pixel reference as PS3 assets without resizing their
decoded textures or changing existing PS3 sprite scale. The menu checks the real
opening elevator's draw bounds and the clock and both ceiling lights. SauceBase
drawing was moved into the retail engine: entities without script draw methods
need native idle/pulse-layer drawing with registration, body transforms and palette
colours. Dispatch script `drawStatic` callbacks through the depth-sorted draw pass.
The retail entity draw (ELF 0x1c25a0) calls script `draw`/`drawStatic` only when the
SauceBase flag is clear; `setIsSauceBase(true)` entities always use native layers,
even with a script draw. ThePeople BG shapes' own draws pass a null `idleAnim` and
previously emitted untextured white quads; the `beck-people` fixture checks them.
A single ground polygon only represents a one-solid-shape body: compound bodies
(ThePeoplePillGround's two end circles and box) must use the exact per-shape
geometry, or the player falls through every shape except the first.
Draw-list stencil state belongs to the attribute block: `push/popAttributes` and
list `clear` restore it, and colour-masked stencil writes still update the buffer.
CommunityScreen relies on it to hide the title screen's "Home" tab.
`print` takes `x[,y[,z]]` or `left,right,y,z` (a horizontal box), steps lines by
1.13×size, breaks on `^`/`\n`, and returns the text height. Fonts are the archive's
distance-field atlases with bottom-up V, not FreeType. Font and distance-texture
render attributes share one stacked (lo, hi) pair, defaulting to (0.35, 0.5); only
`setDistanceTextureRenderAttributes` marks ordinary textures as distance fields.
`Texture.getSubTexture()` returns that texture's single palette object; gears
otherwise draw raw key colours.
FSA frames can also contain embedded PNGs. Decode their actual pixels/transparency
and preserve their IHDR dimensions without BCI width/height normalization;
otherwise Craig2 PCs become placeholders with double-width collision boxes.
The menu checks all 23 decorations in the first ceiling-crate room, including the
48-by-48 PNG-backed computers, plus later mainframe styles and background piles.
World background depth must accommodate authored `BG_Z+400*BACK_CONVERSION`
offsets above wallpaper but behind notes, players and enemies. Keep modal process
layer ordering independent of world depth.
`VIDEOHELPER_DrawFilledDonut` supports both new-shape and cache-first calls.
Honor center/depth, separate elliptical radii and thicknesses, and authored quality;
update cached meshes in place even when callers ignore the return value.
Album song grooves request 101 paired samples in a closed triangle strip, not a
fixed 16-sided ring. Reuse unchanged-size vertex tables rather than allocating
replacement shapes each frame. The menu checks all 22 real campaign song rings
and their selected-track thickness updates.
Sauce layer `colour1` is outline and `colour2` is fill, matching the original
palette helper. An explicit animation play time of zero freezes looping idle
art; an unset duration uses the default frame rate. Supply `getNumFrames` so
retail frame-time-based animations retain their intended durations. CraigClock
uses a zero-duration idle and a timed pulse; preserve its original pulse triggers.
Animation `getSourcePixelWidth`/`Height` return whole-pixel GM floats, as in the
ELF, not ints: SlimeEyes divides touch by walk sizes, and integer division gives
a zero-height touched body on vic3 (`vic3-slime` fixture).
`Video.createPalette` returns a real CLUT object: `setPaletteColour`/`setGeneratedPalette`
entries apply to indexed PNG pixel indices when the texture is drawn, not when
`setTextureSubImg` is called. Do not create entries before an explicit write, so
name-based `COLOURSCHEME_SetGeneratedPaletteColour` palettes (vines, flowers) still work.
Text `{NAME}` icons use the ELF FontSpecialChars name list, including digit names
such as `L1`/`R1`; other braced text such as `{TM}` must remain literal.
`FILE_IsExists` tries `"PS3_" + path` before the literal path, like the ELF and
texture loading; DLC toolbox icons exist only under `PS3_Platformer/`.
Textured shapes must preserve triangle/strip/fan/quad topology, UVs and vertex
depth. Retail explicit UVs are bottom-origin (v=0 is the image's bottom row), so
every textured shape flips V into the host's top-down textures: animation meshes,
`drawShapeWithTexture` (editor level thumbnails) and bound vine textures alike.
Bind `setTextureByHandle`/`clearTexture` and honor generated palette substitution,
so danger-vine stems and petals draw in their original red scheme.
Wallpaper is decorative, not fallback terrain; drawing its physics box hides the
bottle emblem beneath a large solid rectangle. Preserve its original thin stripes.
Do not silently relax `tableCount` to accept null: the reported Main.gm:4735
failure on the Craig route has not been reproduced. Missing level data must
return null, not an empty table, so Main's original JSON/XML fallbacks and error
popup run instead of configuring a level without `cdList`.
Text `.z` assets can retain a file-level zlib stream after PSARC block decoding.
Inflate that remaining stream in `Vfs::readText`, preserving already-decoded
text and binary `read` behavior. The menu checks all 30 affected archive
payloads and parses actual Beck/Colin entity tables; native `saves` tests cover
compressed JSON/XML, large expansion, plain text, corruption and missing loads.
GM XML loading must type keys and values like retail TinyXML `sscanf`: `%d`
keys are ints (advancing the auto-index), values are int when `%d` equals `%lf`,
else float, else string. `Mixer.gm` skips non-int channel keys, so string keys
silently drop all `mixer.dat` volume/pan/gate data.
The installed archive has no `carDLC_tutorial` data; decompression cannot supply
absent DLC. Its original error popup now opens. The reported attachment/progress
table errors are gone, but failed-load
finalization still attempts player spawning without a spawn point
(`Player.gm:353`); do not claim this path is entirely exception-free.
Direct `--level` launches must initialize a session-only `LEVEL_DATA` table when
none exists; HappyAfrica entities store shared caches there. Preserve existing
campaign metadata, and do not invent a record name or campaign progress for
direct launches. Missing session data caused the Beck Ahhh/HiHat constructor
failures and subsequent native crash.
Supply `MATHUTIL_DEGTORAD` for the original wrecking-ball constructor and rotation
limits. The extended menu selects Beck Cities through its original campaign
action, reaches gameplay and checks all five wrecking-ball configurations.
Beck's BustedBuilding1/2 and TileableBuilding1 are solid ground using their
original body shapes, not decorative bounds. Implement `ShapeDef.addEdges` as
copied adjacent segments, closing only when requested; preserve concave roofs,
body transforms, masks and sensors rather than replacing outlines with convex
hulls. Circle support includes two-point edges. Native motion checks cover roof
notches, underside closure, sticky wall attachment, masks and open chains; the
menu lands the real player on all three original building variants. Activate
the Hills goal's screen before placing the fixture player at its live sensor,
so restored vine edges do not kill it during offscreen goal activation.
HappyAfricaAhhh uses a live box sensor while hidden and switches it to solid in
its BLOWING state. Include that entity's original body in ground support, honoring
each sensor transition rather than supplying a permanently solid rectangle.
Supply `MATHUTIL_GetClosestPointOnLineSegment(start, displacement, point)` with
clamped projection and degenerate-segment handling; its appearance-time player
warp requires it. Keep the existing infinite-line projection unclamped. The menu
checks the actual fourth-screen cloud (UID 688), overlap warp, animated growth,
landing and loss of support on disappearance.
HappyAfricaPipe and HappyAfricaKalimbaPinwheel use their original solid tunnel
outline and radio-tower head. Keep pipe entrance sensors and the tower's larger
bounce sensor non-solid; do not make background houses/bridges or GrowingCircle
hazards safe ground. The menu checks the actual pipe outline in an isolated
collision fixture because its saved position is enclosed by building terrain and
lethal spikes; normal gameplay retains those surrounding bodies.
String-indexed entity fields must use the same shell/behavior bridge as dot
access, including mirrored writes. Original animation installers use computed
keys on either receiver; inconsistent indexing left Kalimba's selected animation
and GrowingCircle's fire animation null. Preserve ordinary non-string table
indexing. Native process tests cover both receivers; the menu checks all seven
authored tower wave cues, advancing rendered frames and GrowingCircle fire.
The small puffing chimneys are HappyAfricaMGuitarGoomba, not HappyAfricaPipe.
Admit their original closed smokestack outlines as ground; the menu lands the
real player on UID 483. Tunnel entry must keep checking sustained entrance contact
when the player starts moving inward after first touching it. Supply pulse
direction (`PULSEPERC.getDir`) for its original hide-on-entry update, and do not
resolve solid support for a player body temporarily made a sensor. The menu
checks delayed entry, hidden controlled waiting and beat-timed exit/camera change.
Entity audibility must recognize saved occupied screens, not only the body
center's screen, so visible edge-straddling GrowingCircle hazards start on music
cues without first visiting an adjacent screen. Bind current-screen membership
on behaviors as well as shells; preserve unvisited-note silence outside bounds.
HappyAfricaChaseBass needs native solid terrain/screen-wall collision callbacks
to enter its original turn state, plus a working animation `isReversed()` getter
to complete both authored turn halves. Substep movement and stop at contact;
preserve sensor/mask filtering, cooldown and rhythmic bursts. The menu checks
wall contact, both animation halves and actual travel back away from the wall.
`Video.createDrawList` caches must survive flushes before their first call.
Otherwise the original QUADSHADOWED song-detail background disappears before the
campaign panel opens. Retain its geometry until reset; the menu resolves the
actual panel's shadow plus two opaque background triangles.
Start uses the original pause process: freeze lower-process updates, entity input,
physics, host animations, play time and sequencer phase, but continue pause UI
updates, drawing and global callbacks. Pause only the voices selected by the
retail script; menu sounds must remain audible, and previously paused voices
must remain paused after resume. Invoke pause destructors exactly once on
termination or stack replacement so suspended voices and sequencers are restored.
Native music/process tests cover these invariants. The menu checks the real
panel's slide, drawing and navigation, then resumes through Start and Cross.
Entity draw lists and referenced child caches retain geometry across flushes.
Queue only an eligible entity's root each draw, refresh its viewport, and never
independently submit idle/pulse child caches. Resolve child calls at submission,
including children compiled after their parent records the call. Immediate lists
still clear at flush; inspect resolved cached graphics through drawListTriangles.
The menu checks consecutive cached desk/computer/vine draws, the original
clock's idle/pulse/idle sequence, and the saved mainframe-computer room.
Sticky adhesion and tangent selection must follow logical input rather than
axis-normal ordering at corners, rejecting tangents blocked by another contact.
Preserve non-hangable styles, rolling behavior and the retail jump exclusion.
Native motion tests cover floor/wall/ceiling transfers; the campaign fixture
holds down across an actual tutorial ceiling-to-wall corner without jump/roll.
Optional grief-report screenshot preparation remains a native no-op.
vector2D values are tables on the host but value types on PS3: infix `->` stores
copy the target vector first (`__ss_vecOwn`, emitted by the bundled code generator),
so aliased vectors such as the editor marquee corners stay independent.
Confirm/cancel buttons (and keyboard Return/Z, Escape) dispatch the physical
`JOYSTICK0_CROSS`/`CIRCLE` event and then the `ACCEPT`/`CANCEL` alias: the editor
picks up on ACCEPT but stamps on CROSS, and UnlockProcess advances only on CROSS.
Native support geometry is rebuilt after platform/secondary-body motion and
reused only within that motion step. Never retain these raw pointers or poses
across script updates or collections. A collision-entity query can reuse its
own exact shapes during its scan; do not replace compound sensor/solid bounds
with the main circle to cull contacts. Screen-wall queries reject non-wall
body categories before constructing world shapes.
Campaign entry must wait for a separate stage confirmation. Both retail groups
ignore external device events so connected controllers cannot affect their input.
Startup is native: `Main.gm` intentionally skips its obsolete splash states
because the PS3 engine already displayed them. Keep startup ahead of script
initialization/save requests, retain the health-warning minimum, consume held
skip input before entering the menu, and bypass it for direct level loads.
The native executable specifies five presentations: warning, publisher with
copyright, Santa Monica, Queasy Games, and save warning. All use the fixed cream
background and original vignette, independent of campaign completion. Queasy
uses the checkpoint emblem plus text, not the obsolete `queasygamestemp.png`.
There is no separate black copyright screen. Unskipped startup takes about
13 seconds; studio screens require 300ms before a new accept press can skip.
The menu checks actual startup framebuffer colours, logos, text placement and
unchanged profile data, then compares
real title-resync PCM against later decoded song offsets. It also checks both
title images through the original save helper's B-side availability gate.
The red title is normal; `winTitle.png` supplies the cream/cyan title and four
characters when that gate succeeds, including its `gHACK_BSIDES_AVAILABLE`
override, not only campaign completion. Do not force
`WIN_ASIDES_CELEBRATION_PERC` or rewrite user progress to match that screenshot.
The menu group uses in-memory saves; the campaign group uses an isolated
temporary disk-backed profile, never the user's saves. The tutorial fixture
must include campaign-menu `recordName`, `levelUnlocks` and `leaderboardURL`
metadata: omitting the URL skips score packing even while offline and hides
results-initialization failures. Verify goal-time run statistics reach disk
and both the save state and disk icon finish before checking usable results.
Integration runs need
`gamedata/NPUA80543/USRDIR/game_data.psarc`; both hosts accept `--psarc PATH`.
For PS3 parity, compare `campaignTutorial` against RPCS3 using the same archive,
and inspect GM errors and the final `frames ... tris ...` output, not just exit status.

The Makefile's `build/libgm.a` rule does not track engine source dependencies.
After modifying bundled engine code, use `make -C pc -B gm_run` to force a
rebuild. Prefer Make for `gm_run`: its current CMake target lacks the FreeType
include/link settings used by that source. Compiler warnings are enabled by
the Makefile with `-Wall -Wextra`.

## Architecture

This is a Linux/x86_64 host for the PS3 game's existing GameMonkey scripts and
assets, rather than a reimplementation of the game logic. The goal is full
PC gameplay compatibility with the PS3 Sound Shapes GameMonkey script files,
building only the PC-side runtime support needed to run them unchanged.
The tutorial campaign currently loads and is mostly playable; remaining work
includes minor bugs and missing behaviors.

- **Active runtime:** `pc/src/gm_run.cpp` embeds the bundled GameMonkey VM from
  `gamemonkeyengine_win/gmsrc/src/gm`. It loads `Main.gm` through `Vfs`, registers
  retail native APIs, bridges script tables to host rendering/audio/physics,
  and drives process initialization, drawing, updates, and input.
  Running without `--level` follows the PS3 startup/menu path. Preserve viewport
  sizing and first-run tutorial gates. Global `GAME_Update`/draw callbacks drive
  save completion and overlays; do not replace them with process-only updates.
  Play mode calls Main's `postUpdate`, which owns screen changes (bullet
  despawn, entity enable/disable and body culling); do not switch screens or
  cull entity updates by position in the host.
  Saves normally live beside the build directory in `pc/saves`; `--save-dir PATH`
  selects an isolated directory without changing completion/unlock flags.
  Host-only keys (consumed before scripts): F12 saves the framebuffer to
  `pc/screenshots/<levelName>_x<screenX>y<screenY>_<YYYY-MM-DD_HH-MM-SS>.png`;
  F9 prints the player's position, velocity, angle and screen to stderr.
  During play (not edit mode), TAB freezes simulation/audio and lets arrows
  activate adjacent screens that exist in Main's `screenData`; TAB/Esc returns
  to the original screen. The `browser` contract fixture covers both.
- **Separate runtime:** `main.cpp` + `host.cpp` + `gm.cpp` build `soundshapes`.
  `App` owns a custom tree-walking VM and host services. Its `Value`/`NativeFn`
  API is not the bundled VM's `gmVariable`/`gmThread` API. `host.cpp` is a
  read-only behavioral reference for active-host parity work, per `nextsteps.md`.
- **Shared services:** `vfs.cpp` reads PSARC assets; `draw.cpp` queues textured
  triangle commands and flushes them through SDL3/OpenGL; `audio.cpp` decodes
  samples and mixes voices through SDL3; `fsa.cpp` decodes animation frames
  and applies indexed palettes. Host bindings translate script draw lists,
  animation handles, and sequencer actions into these services.
- **Engine compatibility:** the bundled engine has local Linux64 and script
  dialect changes. `gmMachine::ExecuteString` calls the rewriter in
  `gmExists.cpp` before parsing. Preserve this path when changing compilation;
  `gm_smoke.cpp` is the focused executable for these compatibility behaviors.

## Current compatibility gaps

These are reported gameplay symptoms, not confirmed root causes. Verify
against PS3 behavior and address them on the PC side without changing scripts.

- Player velocity, jump height, and falling speed do not yet match expected
  behavior.
- Ground-walking enemies instantly scale tall walls that should block them.
- Some flying enemies intended to chase the player remain stationary in
  mid-air, changing only their facing direction as the player passes.
- Some level ledges and blocks render with incorrect geometry or missing
  sections.
- While the rolling/non-sticky button is held, the player graphics appear to
  rapidly alternate between sticky and rolling states. The expected display
  is a continuous ball state until the button is released; confirm whether
  the mismatch is visual only or also affects gameplay state.

## Repository-specific conventions

- Do not modify any PS3 scripts, including retail `.gm` files inside PSARC. Implement
  missing behavior through C++ natives, VM compatibility, or host bridge logic.
  Incorporate `.cursorrules` and `nextsteps.md`; the latter's task backlog may
  lag the current implementation, so confirm behavior in `gm_run.cpp`.
- Bundled-VM bindings use `int GM_CDECL name(gmThread* a_thread)`, validate
  arguments with the existing GM helpers, push script return values onto the
  thread, and return `GM_OK` or `GM_EXCEPTION`. Register global/library
  functions in startup and table methods with `bindMethod`. Allocate strings
  and tables through the machine and retain live objects in GC-visible roots,
  not only raw C++ pointers. `gmVariable()` is uninitialized (the engine leaves
  `GMMACHINE_NULL_VAR_CTOR` off); use `gmVariable::s_null` for null values,
  since storing a default-constructed variable puts garbage references into
  tables and crashes later GC traces.
- `__ss_active`, `__ss_procs`, and `__ss_all` root active/process/behavior
  tables. `_hostProc` and other `_host*` fields bridge native state to those
  tables. Frame-local raw shape pointers are cleared before script execution
  because screen changes can trigger collection.
- TriangleGround's editor bakes rotation into its saved `ax`/`ay`, `bx`/`by`,
  and `cx`/`cy` corners. Translate them by the configured position; do not
  apply `rotationx`/`rotationy` a second time. Moving-platform geometry must
  instead follow the live physics body's position and orientation.
- Preserve PS3 identity: `SYSTEM_GetOSID()` returns `1`, matching `OSID_PS3`,
  even though the host runs on Linux. The VM startup also installs integer
  `true`/`false` globals expected by retail scripts. Prefix `?value` means
  non-null existence, not truthiness: `?0` is true and `!?null` is true.
- Keep entity stepping selective through `procShouldStep`,
  `stepGameplayBehaviors`, and `stepScriptedEntityDraw`. Log individual entity
  exceptions without aborting the whole frame. Preserve player `testDraw`
  between Main `preDraw` and `draw`, and the current draw-before-update order
  needed by loading-screen handling.
- Archive paths are relative to the archive root, not the checkout.
  PSARC lookup is case-insensitive and normalizes separators; optional
  extracted-directory overrides are tried first with their filesystem casing.
  PSARC headers are big-endian, while FSA containers are little-endian.
- For `campaignTutorial` play parity, use
  `Platformer/levels/campaignTutorial.json.z` for retail entity/message data,
  not the editor JSON or XML alone. `TutorialMessage.noteText`, localization,
  and platform-token expansion provide in-level copy; loading tooltips and
  baked `TutorialGraphics` art are distinct paths and must not replace it.
- Asset format specs and modding tools are indexed in
  `pc/docs/formats/README.md`. Build `ss_assets` with `make -C pc ss_assets`;
  its CLI handles FSA/BCI, palettes, WAV/VAG, levels, PSARC, and PC-only
  instrument overlays. The Aseprite extension is in
  `pc/tools/aseprite/soundshapes/`; its square-pixel indexed sprites unpack
  each BCI byte into separate low/high nibble palette-role pixels and repack
  them on export. Preserve palette indices as well as decoded RGBA so runtime
  schemes can recolour animation frames.
