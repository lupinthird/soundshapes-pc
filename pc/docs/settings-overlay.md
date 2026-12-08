# PC settings overlay (experimental)

The Settings screen's Cloud Sync, Delete Cloud Save and Resize Screen buttons
are built by retail scripts, not host natives:

- Cloud Sync and Delete Cloud Save: `Platformer/MainMenu5/CreditsScreenBase.gm`
- Resize Screen (PS3 only): `Platformer/MainMenu5PS3/CreditsScreenPS3.gm`, `setupTabs`

As a trial, modified copies of both files live in `pc/overlay/` and are used
instead of the archive versions. The archives themselves are unchanged. This
is still a test: the decision to keep, rewrite or drop these replacement
scripts is pending.

## Loading

When `pc/overlay` exists, `gm_run` mounts it ahead of the archives (beside
`pc/saves`, i.e. `<build>/../overlay`). `--assets DIR` directories still take
precedence. Delete or rename `pc/overlay` to get the retail Settings screen back.

## Changes in the copies

Main page: Resolution, Fullscreen, Online Options, Reset Local Progress (retail),
Credits (retail). The retail Home tab and EULA button are unchanged.

- **Resolution** cycles through the monitor's 16:9 modes, largest first.
- **Fullscreen** toggles fullscreen at the selected resolution (exclusive mode
  when a resolution was chosen, otherwise borderless at the desktop size).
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

