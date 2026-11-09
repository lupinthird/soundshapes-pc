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
# Run just one group: geometry, motion, contacts, input, processes, visuals, or music
./pc/build/gm_run --selftest motion

# Retail gameplay regression (requires game assets and a graphical session;
# tests spawning, platforms, sticky walking, note counts, and goal/results flow)
SDL_AUDIODRIVER=dummy ./pc/build/gm_run --selftest campaign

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
The separate `campaign` group loads the real tutorial with a fixed simulation
timestep. It checks both lava platforms for solid geometry, scripted drawing,
and music-driven movement, sustained sticky walking with an advancing surface
anchor, and goal collision reaching the retail end-of-level state. It also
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
  not only raw C++ pointers.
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
- Animation format notes are in `pc/docs/fsa-bci.md`; consult `fsa.cpp` for
  current decoding behavior, since the notes describe an earlier fallback
  for compressed frames. Preserve palette indices as well as decoded RGBA
  so runtime colour schemes can recolour animation frames.
