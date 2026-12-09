# Building the PC hosts

CMake supports native Linux, Windows and macOS builds, including Intel and
Apple Silicon Macs. It generates build files for the selected compiler; it
does not supply a cross-compiler or an SDK for another operating system.
Use CMake 3.21+, Ninja and a C++20 compiler (GCC, Clang, Apple Clang or modern
Visual Studio 2022). All supported targets are 64-bit and little-endian.

## System dependencies

Install SDL3 (not SDL2), libpng, OpenGL development files, zlib and
libcurl. CMake uses package targets, with pkg-config as a fallback for SDL3.
From the repository root:

```sh
cmake --preset default
cmake --build --preset default
ctest --preset default
```

Nonstandard dependency prefixes can be supplied with `-DCMAKE_PREFIX_PATH=...`.
The existing `cmake -S pc -B pc/build` entry point also works. For generators
such as Visual Studio, pass `--config Release` to the build and `-C Release`
to CTest.

## Version and build metadata

The root `VERSION` file is the source of truth for the project version
(currently `0.9`). Update it when preparing a new project version.
Both CMake entry points set `PROJECT_VERSION` from this file and generate
`build-info.txt` in the build directory with the project version, build
number, combined version, and source revision.

Local builds default to build number `0` and revision `unknown`. To supply
these explicitly:

```sh
cmake --preset default -DSS_BUILD_NUMBER=123 -DSS_BUILD_REVISION="$(git rev-parse HEAD)"
```

CI supplies GitHub Actions' automatically increasing `github.run_number`
and the full commit SHA. All platforms in a run share the same build number;
rerunning a workflow keeps that number. The counter belongs to the workflow
and does not reset when `VERSION` changes. CI artifacts include `build-info.txt`
and use names such as `soundshapes-0.9.123-windows`. No version-bump commits
or repository write permissions are needed. The legacy Makefile is unchanged;
use CMake for versioned build metadata.

## Static dependencies on each platform

Clone [vcpkg](https://github.com/microsoft/vcpkg), check out the revision in
the root `vcpkg.json`'s `builtin-baseline`, and run `bootstrap-vcpkg.sh`
(Linux/macOS) or `bootstrap-vcpkg.bat` (Windows). Set `VCPKG_ROOT` to that
checkout. The manifest installs dependencies automatically during configure.
On Linux, vcpkg also needs zip/unzip, autoconf, autoconf-archive, automake,
libtool and the system OpenGL/windowing/audio development headers; the
Linux step in `.github/workflows/build.yml` lists the Ubuntu packages.
On Windows, run from an **x64 Native Tools Command Prompt** or equivalent
Visual Studio developer shell with Ninja on PATH.

Use `windows`, `linux`, `macos` (Apple Silicon), or `macos-x64` (Intel) in
place of `PLATFORM` below:

```sh
cmake --preset PLATFORM
cmake --build --preset PLATFORM
ctest --preset PLATFORM
```

These presets select static vcpkg libraries and require SDL3's static target.
GameMonkey, the bundled Box2D, VFS and media services always build as static
libraries linked into the executables, regardless of `BUILD_SHARED_LIBS`.
Static dependency builds still use operating-system libraries/frameworks
(OpenGL, audio/windowing APIs and the C/C++ runtime). They are not fully
static, standalone binaries. Windows uses the dynamic MSVC runtime consistently
with `x64-windows-static-md`; install the matching Visual C++ redistributable.
When supplying dependencies yourself, `-DSS_STATIC_DEPENDENCIES=ON` requires
static SDL3, but you must also supply static PNG, zlib and curl with
their transitive dependencies.

The CI workflow runs only when started manually (Actions > Build PC hosts >
Run workflow), with a checkbox per platform. It builds all executables and
runs the GameMonkey compatibility and recursive asset JSON smoke tests
natively on the selected Linux, Windows and Apple Silicon macOS runners.
Retail assets are not required for these tests.

CI caches vcpkg's compiled packages and downloaded sources/tools separately
for each runner OS, architecture, and preset. The first run builds dependencies;
later runs reuse packages whose vcpkg ABI hashes match, rebuilding when the
compiler, features, or dependencies change. Cache snapshots are saved even
when a later build or test fails (but not when cancelled). Older snapshots
can seed builds after manifest changes; vcpkg still checks compatibility.
GitHub may evict caches under its storage/retention limits. System packages
and project build directories are not cached.

## Outputs and gameplay

The executables are `gm_run` (the retail-script runtime), `psarc_extract`,
and `ss_assets`.
Root presets place them in `pc/build-PLATFORM/`; configuring `-S pc`
places them directly in the selected build directory. Keeping the executable
one directory below `pc` preserves the runtime's `pc/overlay`, `pc/saves`,
`pc/screenshots` and configuration-file discovery. With multi-configuration
generators, pass `--assets pc/overlay` and `--save-dir pc/saves` explicitly
when running from the extra `Release` or `Debug` subdirectory.

```sh
pc/build-default/gm_run --psarc gamedata/NPUA80543/USRDIR/game_data.psarc
```

Gameplay needs your own retail archive and a graphical session. macOS uses a
forward-compatible OpenGL 4.1 context; other platforms use OpenGL 3.3 core.
SDL3 handles gamepads on every platform; the `/dev/input/js*` fallback remains
Linux-only. The runtime retains the PS3 script identity on every host OS.

Box2D is built with assertions disabled, matching the retail runtime.
Hardware FMA is off by default so binaries do not require newer x86 CPUs.
For an FMA-capable x86 machine, `-DSS_BOX2D_FMA=ON` enables the Make build's
physics-parity optimization (MSVC uses AVX2 and fast floating point). Leave
this off on ARM; compiler floating-point differences can affect exact parity.
