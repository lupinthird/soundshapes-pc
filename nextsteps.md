# PS3 parity: `campaignTutorial` text, entities, and draw path

Sound Shapes PS3 GameMonkey scripts and assets live in `gamedata/NPUA80543/USRDIR/game_data.psarc`. The PC host is [pc/src/gm_run.cpp](pc/src/gm_run.cpp) (`make -C pc gm_run`, run from `pc/` as `./build/gm_run --level campaignTutorial`). Do **not** edit `.gm` scripts or [pc/src/host.cpp](pc/src/host.cpp) (reference only).

## Goal

Match RPCS3 (NPUA80543) when loading **`campaignTutorial`**: yellow tutorial look, **Welcome to Sound Shapes!**, and `TutorialMessage` copy from play json (`{DPAD} or {LS} to move.`, `{CROSS} or {TRIANGLE} to jump`, etc.). PC host today often shows different billboards/strings (Red things / Hold RUN, grey scheme) because native load/draw/localization paths are incomplete—not because OSID is wrong.

## Newly reported TODOs

- [x] Correct the tiny graphics inside screen-eight notes: unused pulse effects now start inactive instead of drawing miniature explosions; preserve the original note texture proportions.
- [x] Keep the player visually idle when standing still relative to a moving platform.
- [x] Verify ceiling adhesion when respawning at the ceiling-mounted checkpoint midway through the tutorial. The real checkpoint/respawn flow now reattaches overhead; retain regression coverage.
- [x] Treat each enemy's original screen edges as boundary walls. The first red enemy on screen three stays in bounds and uses its retail music-quantized turnaround.
- [x] Draw rolling/non-sticky mode as a ball with a tight-fitting black circular outline, without the pillowy white sticky-mode exterior.
- [x] Confirm screen-fifteen launcher scale: the user reports it looks correct now; no further scale change is needed.

## Already in place (do not regress)

- **`SYSTEM_GetOSID()` → 1 (`OSID_PS3`)** and globals `OSID_PS3`…`OSID_OSX` in `gm_run` main.
- **`EntityManager.getRandomEntity`** → `__ss_procs` (spawn / player lookup).
- **Entity shell**: `setIsInvisible` / `isInvisible` on process table passed into `Platformer_Player(e)`.
- **Selective stepping**: `stepGameplayBehaviors` (player / spawn / tutorial update) and `stepScriptedEntityDraw` (spawn + tutorial **graphics** only); errors logged, frame does not abort on one entity failure.
- **`drawScriptedPlayers`** → `player.testDraw(preDrawList)` between Main `preDraw` and `draw`.
- **Player visibility bridge**: after ~800 ms sim time, clear `_hostInvisible` on entity shell before `testDraw` if spawn state stalls.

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

### 1. Confirm level data load matches Main.gm (play mode)

- Trace `Platformer_Main.configure` → `setupLevelFromJsonFile` / `getCurrentAreaFilename()` in PSARC `Main.gm` (reference [pc/src/host.cpp](pc/src/host.cpp) if needed).
- Ensure `gm_run` + VFS resolve **`Platformer/levels/campaignTutorial.json.z`** (compressed json), not edit json, and that xml/json merge behavior matches retail (json entities win for play).
- Log once per level load: resolved json path, entity count by `entType`, and whether `TutorialMessage` instances were created via `createEntity` / `startProcess`.
- **Acceptance:** Headless or logged run shows `Platformer_EntityPacks_TutorialMessage` spawned from play json; no reliance on xml-only entity set for messages.

### 2. Entity update + draw: include `TutorialMessage`

- `stepScriptedEntityDraw` currently filters **SpawnPoint** and **TutorialGraphics** only. **`TutorialMessage` is excluded**, so json tutorial text never draws on PC.
- Extend stepping (update + draw) to include behaviors whose `_hostProc` or type matches **`TutorialMessage`** (and optionally other non-player entities needed for tutorial parity—keep selective; do **not** reintroduce `stepAllBehaviors` that sets `stop=true` on any script error).
- Mirror retail order where possible: entity `update` → Main update → entity `draw` / message draw lists ([host.cpp](pc/src/host.cpp) entity loop ~5654+ as reference).
- **Acceptance:** `TutorialMessage.draw` runs without GM exception; triangle/text output changes vs current Red-things billboards.

### 3. Localization and `noteText` token expansion

- Bind or implement enough of **`_()` / localization** so `Welcome to Sound Shapes!` resolves (start with [pc/src/gm_run.cpp](pc/src/gm_run.cpp) `gm_localize` stub → load `ExtraStrings.gm` and/or minimal `.mo` lookup for strings used on this level).
- Implement **`TutorialMessage` / drawList `print`** token expansion for **`{DPAD}`**, **`{LS}`**, **`{CROSS}`**, **`{TRIANGLE}`** (and any others in campaignTutorial json)—retail replaces these with platform icons before draw.
- **Acceptance:** On-screen strings match PS3 screenshot semantics (move/jump lines), not raw `{DPAD}` literals or LoadScreens tooltips.

### 4. Avoid wrong tutorial art path

- If **`TutorialGraphicsEntity`** or PNG list still draws on PC while json messages also draw, determine retail precedence (likely messages only on shipped tutorial). Gate or skip duplicate legacy PNG overlays for `campaignTutorial` if scripts expect messages only—**only via host behavior**, not script edits.
- Do not draw **`LoadScreens`** tooltips into the world during play.

### 5. Player sprite (still open)

- Player ball may remain invisible or off-camera after spawn fixes; keep **`drawScriptedPlayers`** + entity shell invisibility logic.
- Verify **`stepGameplayBehaviors`** runs `Platformer_Player` `update` so `FIRSTSPAWN` clears invisibility via spawn `isDone()` when possible; keep visibility fallback as safety net only.

### 6. Colour scheme / look

- PS3 tutorial uses scheme from level screen data (yellow/brown); PC often reports high `scheme` ids from partial load. After json load is correct, verify **`colourSchemeID`** from level data drives `ColourManager` / clear colour so the frame resembles PS3, not grey debug scheme.

## Test commands

```bash
make -C pc gm_run
cd pc && ./build/gm_run --level campaignTutorial --frames 400
```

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
