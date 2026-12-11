# Running `gm_run`

Run from the `pc` directory, for example `./build/gm_run --fullscreen --display 2`.

## Display options

| Option | Meaning |
| --- | --- |
| `--resolution R` | Window size in real pixels: `720p` (default), `1080p`, `1440p`, `2160p`/`4k`, or a 16:9 `WIDTHxHEIGHT` such as `2560x1440`. On scaled desktops the window is sized so the image still has this many pixels. |
| `--fullscreen` | Borderless fullscreen on the desktop mode. A chosen resolution (`--resolution` or the Settings screen) sets the render size, scaled to the display; otherwise it renders at the display's own resolution. |
| `--display N` | Open on display `N` (numbered from 1). With `--fullscreen`, this picks the monitor that becomes fullscreen. |
| `--no-vsync` | Present frames without waiting for the display refresh (for testing; may tear). Game and music timing are unaffected. |
| `--list-displays` | Print the display numbers, names, pixel sizes and refresh rates, then exit. |

The window stays 16:9 when resized. A display wider than 16:9 (21:9, 32:9)
shows a centred 16:9 image with black bars at the sides; 16:9 displays use
the whole screen. Taller displays such as 16:10 also fill the screen, so the
picture is stretched slightly vertically.

The game scripts always see the PS3 engine's fixed 1920x1080 screen
reference, so changing the resolution only makes the picture sharper; it does
not change layout or gameplay.

## Other options

| Option | Meaning |
| --- | --- |
| `--level NAME` | Start a level directly instead of the menus. |
| `--psarc PATH` | Use a specific `game_data.psarc`. |
| `--save-dir PATH` | Keep saves in another directory (default `pc/saves`). |
| `--community-levels DIR` | See [community-levels.md](community-levels.md). |
| `--online-config PATH` | Online service settings (default `pc/online.json`). See [online.md](online.md). |

For scripts requested as `Platformer/<path>.gm`, the host searches
`PS4_Platformer/`, then `PS3_Platformer/`, then `Platformer/`. Explicit
console paths and root scripts such as `Main.gm` are loaded as requested.

## Asset tools

Build `ss_assets` with `make -C pc ss_assets`. Its specs and authoring guide are
in [formats/README.md](formats/README.md). For example:

```sh
pc/build/ss_assets fsa info Platformer/EntityPacks/Asteroid1/Asteroid01.fsa
pc/build/ss_assets fsa export Platformer/EntityPacks/Asteroid1/Asteroid01.fsa /tmp/asteroid
pc/build/ss_assets audio normalize input.wav output.wav --mono --peak -1
pc/build/ss_assets level unpack Platformer/levels/campaignTutorial.json.z /tmp/tutorial.json
```

Retail archive paths are accepted when the file is not present on disk.
`--psarc`, `--patch`, and repeatable `--assets` select alternate archives or
asset overlays. `ss_assets --help` and `ss_assets <command> --help` list all
actions and options.

## Host keys

These keys are handled by the PC host and never reach the game:

- **F12** saves a screenshot to `pc/screenshots/<level>_x<screenX>y<screenY>_<date>_<time>.png`.
- **F9** prints the player's exact position, velocity, body angle and current
  screen to the console.
- **TAB** during play (not in the editor) freezes the game and audio so you can
  look at other screens of the level with the arrow keys. **TAB** or **Esc**
  returns to your screen and resumes.

Game controls are mapped in `hostKey` and `hostPadButton` in
`pc/src/gm_run.cpp`.
