# PC settings overlay (experimental)

The Settings screen's Cloud Sync, Delete Cloud Save and Resize Screen buttons
are built by retail scripts, not host natives:

- Cloud Sync and Delete Cloud Save: `Platformer/MainMenu5/CreditsScreenBase.gm`
- Resize Screen (PS3 only): `Platformer/MainMenu5PS3/CreditsScreenPS3.gm`, `setupTabs`

As a trial, modified versions of both files are used instead of the archive
versions. The repository holds only patches (`pc/patches`); `gm_run` applies
them to the user's own retail scripts and writes the results to `pc/overlay/`,
which git ignores. The archives themselves are unchanged. This is still a
test: the decision to keep, rewrite or drop these replacement scripts is
pending.

## Loading

When `pc/overlay` exists, `gm_run` mounts it ahead of the archives (beside
`pc/saves`, i.e. `<build>/../overlay`). `--assets DIR` directories still take
precedence. Delete or rename `pc/overlay` to get the retail Settings screen back.

## Patches

Neither the repository nor builds contain retail scripts, modified or not.
CI builds ship `patches/` (a copy of `pc/patches`), which
`pc/tools/make_overlay_patches.sh` generates from `pc/overlay` and the
retail archives:

- `overlay.manifest` lists each archive path with the SHA-256 of the retail
  script and of the patched result.
- `<archive path>.ed` is a `diff -e` script: line numbers plus the PC-only
  lines, without the retail text it deletes or keeps.

At startup, `gm_run` looks for `patches/overlay.manifest` beside the
executable, then in `pc/patches`. For each entry it reads the script the game
would load (`patch_data<N>.psarc` from highest to lowest, then
`game_data.psarc`), checks its
checksum, applies the ed script, checks the result, and writes it to the
overlay directory above. All entries must succeed or none are written; an
older or different game version leaves the retail Settings screen in place.
The files it wrote are recorded in `overlay/.ss-generated`, so a later patch
refreshes them, while files it did not write (your own edits) are never
overwritten.

To change the scripts: run `gm_run` once so it generates `pc/overlay`, edit
the scripts there, then run `pc/tools/make_overlay_patches.sh` (it needs a
built `ss_assets`, GNU diff, `sha256sum` and python3) and commit the
regenerated `pc/patches`. Never commit the `.gm` files themselves.

## Changes in the patched scripts

Main page: Resolution, Fullscreen, Online Options, Reset Local Progress (retail),
Credits (retail). The retail Home tab and EULA button are unchanged.

- **Resolution** cycles through the monitor's 16:9 modes, largest first.
- **Fullscreen** toggles borderless fullscreen at the desktop mode. The game
  renders offscreen at the selected resolution and scales it to the display
  (with black bars on non-16:9 monitors), so the monitor mode never changes.
- **Online Options** opens a second page: Server URL, Username (`onlineId`),
  Email, Password and Back. Circle/Escape on this page also returns to the main
  page. Each field opens the host text-entry box (Enter: OK, Esc: cancel,
  Ctrl+V: paste, Ctrl+Backspace: clear). The value is written straight to
  `online.json` (see `online.md`); passwords are masked. A new server or account
  is used the next time the game goes online, normally after a restart.

Labels are printed every frame with `printUntranslated`, so they are English only.

## Host support

- `Input.openIME`, `getIMEStatus`, `getIMEResults` and `getStringIME` are the
  retail natives (ELF 0x73b58, 0x7409c, 0x74148, 0x741a4). The text-entry box
  is modal and stands in for the PS3 system keyboard. The `password` table field
  is a host extension.
- `PCHost` is a host-only library used by the overlay: `getResolutionLabel`,
  `cycleResolution`, `isFullscreen`, `setFullscreen`, `getOnlineSetting`,
  `getOnlineSettingLabel` and `setOnlineSetting`.
- Display choices are saved in `pc/display.json` (ignored by git).
  `--resolution`, `--fullscreen` and `--windowed` override it for that run.

## Quitting

Escape or SELECT on the main menu's Home screen opens the retail Yes/No popup
(`GenericYesNoProcess`, called from the host). Yes calls `PCHost.quit()` and the
host leaves its main loop as if the window were closed. The key that opens the
prompt is held back until released so its release cannot answer the popup.
Elsewhere (other menu screens, popups, gameplay) Escape keeps its retail role.
This is built into `gm_run` and works with or without `pc/overlay`.

