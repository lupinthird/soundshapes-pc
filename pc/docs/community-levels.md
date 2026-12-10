# Community levels

Put the editor's `.ZSN` files in a directory and launch a level by its
filename without the extension:

```sh
make -C pc gm_run
./pc/build/gm_run --community-levels /path/to/levels --level FFLINE_0
```

For example, this loads `/path/to/levels/FFLINE_0.ZSN`. Filename matching is
case-insensitive. The game archive is still required; use `--psarc PATH` if
it is not found automatically. The directory is read-only and separate from
the game's profile saves.

The updated retail scripts use `entitiesB` when present, falling back to
`entities` for older levels.

Levels saved in the older XML format use `.ZML` instead of `.ZSN` and are
launched the same way; when both exist, the `.ZSN` wins, matching the retail
JSON-then-XML load order.

The `.ZSN` must contain zlib-compressed level JSON (`.ZML`: zlib-compressed
GameMonkey XML). The sibling `.PNG` is a
thumbnail, and `.JEF` contains recorded audio events, not XML. The current
host does not display community thumbnails or play back those recordings.
Levels may therefore sound different. This is direct launch support, not an
in-game level browser or editor save/import support.
