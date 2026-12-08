# Sound Shapes PC host

An unofficial, work-in-progress PC host for **Sound Shapes**, aimed at owners
of the game on PlayStation Vita, PlayStation 3, or PlayStation 4 who are
interested in preservation, experimentation, and running it on a PC.
It is not affiliated with or endorsed by Sony or the original developers.

The host runs the game's existing GameMonkey scripts and assets, supplying
the rendering, audio, input, physics, and native APIs they expect. It is not
a ground-up recreation of the game. The runtime is **`gm_run`**.
Compatibility and exact PS3 behavior are still being developed.

**The current asset-loading path targets PS3 data.** Owning the Vita or PS4
edition does not mean that edition's files have been verified to work here.
You need a compatible, lawfully obtained PS3 archive; this project does not
provide game data, decrypt console packages, or establish permission to
download another edition.

## Bring your own game files

Supply your own readable `game_data.psarc`. Without `--psarc`, `gm_run`
looks for it relative to the **current working directory**, so run it from
the repository root with this layout:

```text
gamedata/
  NPUA80543/
    USRDIR/
      game_data.psarc
      patch_data001.psarc   (optional, if present in your game/update data)
```

`NPUA80543` is the directory the default search expects, not a claim that all
regions or editions are compatible. You can keep an archive elsewhere and
select it with `--psarc PATH`. The host automatically mounts
`patch_data001.psarc` beside the base archive when present. Additional
archives can be supplied with repeated `--patch PATH` arguments.
Do not unpack or edit the retail GameMonkey scripts to build this project.
An `EBOOT.elf`, console firmware, and retail files are not needed to compile
or run the included build tests.

Game scripts, artwork, music, and archives remain their respective owners'
property. Do not include them in source or binary releases. Only obtain and
use data you are legally entitled to access.

## Build prerequisites

Use a 64-bit, little-endian target, **CMake 3.21+**, **Ninja**, Git, and a
C++20 compiler. The bundled GameMonkey engine builds separately as C++14.
CMake generates a native build; it does not supply another OS's compiler
or SDK.

The platform presets below use a pinned
[vcpkg](https://github.com/microsoft/vcpkg) dependency baseline. Configure
installs SDL3, libpng, curl, zlib, and their dependencies
automatically. These libraries are linked statically; OS libraries,
frameworks, graphics drivers, and compiler runtimes are still required.
See [code-bom.md](code-bom.md) for versions and platform dependencies.

Run all commands from the repository root unless noted otherwise.

### Linux x86_64

Install a C++20-capable GCC or Clang. On Ubuntu/Debian, install the build
tools and native headers (other distributions need equivalent packages):

```sh
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build git curl zip unzip tar \
  pkg-config autoconf autoconf-archive automake libtool libltdl-dev \
  libgl1-mesa-dev libegl-dev libx11-dev libxext-dev libxrandr-dev \
  libxrender-dev libxcursor-dev libxi-dev libxfixes-dev libxss-dev \
  libxtst-dev libwayland-dev libxkbcommon-dev libasound2-dev libpulse-dev \
  libudev-dev libdbus-1-dev
```

Bootstrap vcpkg and build:

```sh
git clone https://github.com/microsoft/vcpkg.git vcpkg
git -C vcpkg checkout fc07ea0b24fc2c8d8a6524f7e148b81a6286ab21
./vcpkg/bootstrap-vcpkg.sh -disableMetrics
export VCPKG_ROOT="$PWD/vcpkg"
cmake --preset linux
cmake --build --preset linux --parallel 2
ctest --preset linux
```

### Windows x64

Install Visual Studio 2022 or its Build Tools with **Desktop development
with C++** and a Windows SDK. Install Git, CMake 3.21+, and Ninja, and make
them available on `PATH`. Use an **x64 Visual Studio developer PowerShell**
so the MSVC compiler and SDK are configured.

```powershell
git clone https://github.com/microsoft/vcpkg.git vcpkg
git -C vcpkg checkout fc07ea0b24fc2c8d8a6524f7e148b81a6286ab21
.\vcpkg\bootstrap-vcpkg.bat -disableMetrics
$env:VCPKG_ROOT = (Resolve-Path .\vcpkg).Path
cmake --preset windows
cmake --build --preset windows --parallel 2
ctest --preset windows
```

This uses `x64-windows-static-md`: dependency libraries are static, but the
MSVC runtime is dynamic. Machines running a distributed build need the
matching Microsoft Visual C++ Redistributable.

### macOS (Apple Silicon or Intel)

Install the Xcode command-line tools and a current Apple Clang with C++20
support. With Homebrew available:

```sh
xcode-select --install
brew install cmake ninja pkg-config
git clone https://github.com/microsoft/vcpkg.git vcpkg
git -C vcpkg checkout fc07ea0b24fc2c8d8a6524f7e148b81a6286ab21
./vcpkg/bootstrap-vcpkg.sh -disableMetrics
export VCPKG_ROOT="$PWD/vcpkg"
cmake --preset macos
cmake --build --preset macos --parallel 2
ctest --preset macos
```

On an Intel Mac, replace `macos` with **`macos-x64`** in all three CMake/CTest
commands. The host requests an OpenGL 4.1 core context on macOS and OpenGL
3.3 core elsewhere.

These are the configured native build paths, not a guarantee of gameplay
parity on every platform. Linux has been built and run locally; Windows
and macOS also need native build/runtime verification. The
[CI workflow](.github/workflows/build.yml) is started manually from the
Actions tab, with a checkbox for each of Linux, Windows, and Apple Silicon
macOS; its presence alone is not evidence that a run passed.

### Using system-installed libraries instead

Install the development packages for SDL3 (not SDL2), libpng,
OpenGL, zlib, curl, and platform threading support, then run:

```sh
cmake --preset default
cmake --build --preset default --parallel 2
ctest --preset default
```

This does not pin dependency versions or require static linkage.
See [the build guide](pc/docs/building.md) for custom dependency prefixes,
other generators, and build options.

## Run

From the repository root, after placing the game data as above:

```sh
./pc/build-linux/gm_run
```

Use `./pc/build-macos/gm_run` or `./pc/build-macos-x64/gm_run` on macOS.
In Windows PowerShell:

```powershell
.\pc\build-windows\gm_run.exe
```

For a differently located archive, append
`--psarc "/path/to/game_data.psarc"`. A graphical session and a compatible
OpenGL driver are required. Normal startup follows the game's menu path.
Saves normally go in `pc/saves`; `--save-dir PATH` selects another directory.
The PC Settings screen (resolution, fullscreen, online options) is shipped as
patches, not game scripts: `pc/patches` in the repository, and a `patches/`
folder beside the executables in CI builds. On first run, `gm_run` applies
them to your own retail Settings scripts and writes the results to `overlay/`
one level above the executable's folder (`pc/overlay` for a source build).
This needs the updated game data (`patch_data001.psarc`).
See [the settings overlay notes](pc/docs/settings-overlay.md).

Each build also produces `psarc_extract` and `ss_assets` tools.
See [command-line options](pc/docs/command-line.md),
[asset-format documentation](pc/docs/formats/README.md),
[AI collaboration](AI.md), and the [code bill of materials](code-bom.md).
