# Sound Shapes repository guidance

## Build

Run from the repository root. Prefer CMake 3.21+ and Ninja for Linux,
Windows and macOS builds; see `pc/docs/building.md` for platform presets
and static vcpkg dependencies. The PC code requires a C++20 compiler,
SDL3 (not SDL2), libpng, FreeType, OpenGL, zlib, libcurl and platform threads.
The bundled GameMonkey engine builds separately as C++14, using its
portable 64-bit `platform/linux64` headers and excluding `gmDebugger.cpp`.

```sh
cmake --preset default
cmake --build --preset default
ctest --preset default
make -C pc gm_run
make -C pc libgm
make -C pc psarc_extract
make -C pc ss_assets
make -C pc
cmake -S pc -B pc/build
cmake --build pc/build --target soundshapes
```

Both hosts accept `--psarc PATH`; normal gameplay requires the retail archive
at `gamedata/NPUA80543/USRDIR/game_data.psarc` and a graphical session.
After modifying bundled engine code, use `make -C pc -B gm_run`: the
Makefile's `build/libgm.a` rule does not track engine source dependencies.
CMake tracks engine sources and includes the active runtime's FreeType and
Box2D dependencies. Both build systems enable `-Wall -Wextra` on GCC/Clang.

## Architecture

This is a Linux/x86_64 host for the PS3 game's existing GameMonkey scripts and
assets, rather than a reimplementation of the game logic. The goal is full
PC gameplay compatibility with the PS3 Sound Shapes GameMonkey script files,
building only the PC-side runtime support needed to run them unchanged.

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
  to the original screen.
- **Separate runtime:** `main.cpp` + `host.cpp` + `gm.cpp` build `soundshapes`.
  `App` owns a custom tree-walking VM and host services. Its `Value`/`NativeFn`
  API is not the bundled VM's `gmVariable`/`gmThread` API. `host.cpp` is a
  read-only behavioral reference for active-host parity work.
- **Shared services:** `vfs.cpp` reads PSARC assets; `draw.cpp` queues textured
  triangle commands and flushes them through SDL3/OpenGL; `audio.cpp` decodes
  samples and mixes voices through SDL3; `fsa.cpp` decodes animation frames
  and applies indexed palettes. Host bindings translate script draw lists,
  animation handles, and sequencer actions into these services.
- **Engine compatibility:** the bundled engine has local Linux64 and script
  dialect changes. `gmMachine::ExecuteString` calls the rewriter in
  `gmExists.cpp` before parsing. Preserve this path when changing compilation.

## Repository-specific conventions

- Do not modify any PS3 scripts, including retail `.gm` files inside PSARC. Implement
  missing behavior through C++ natives, VM compatibility, or host bridge logic.
  Incorporate `.cursorrules` and confirm behavior in `gm_run.cpp`.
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
