# PS3 parity: `campaignTutorial` text, entities, and draw path

Sound Shapes PS3 GameMonkey scripts and assets live in `gamedata/NPUA80543/USRDIR/game_data.psarc`. The PC host is [pc/src/gm_run.cpp](pc/src/gm_run.cpp) (`make -C pc gm_run`, run from `pc/` as `./build/gm_run --level campaignTutorial`). Do **not** edit `.gm` scripts or [pc/src/host.cpp](pc/src/host.cpp) (reference only).

## Goal

Match RPCS3 (NPUA80543) when loading **`campaignTutorial`**: yellow tutorial look, **Welcome to Sound Shapes!**, and `TutorialMessage` copy from play json (`{DPAD} or {LS} to move.`, `{CROSS} or {TRIANGLE} to jump`, etc.).

## Newly reported TODOs

- [x] Correct the tiny graphics inside screen-eight notes: unused pulse effects now start inactive instead of drawing miniature explosions; preserve the original note texture proportions.
- [x] Keep the player visually idle when standing still relative to a moving platform.
- [x] Verify ceiling adhesion when respawning at the ceiling-mounted checkpoint midway through the tutorial. The real checkpoint/respawn flow now reattaches overhead; retain regression coverage.
- [x] Treat each enemy's original screen edges as boundary walls. The first red enemy on screen three stays in bounds and uses its retail music-quantized turnaround.
- [x] Draw rolling/non-sticky mode as a ball with a tight-fitting black circular outline, without the pillowy white sticky-mode exterior. Match the thicker PS3 reference using an outer radius 1.3 times the body radius.
- [x] Keep the player hidden after the goal triggers. Retail `Player.win()` explicitly hides it; the native spawn-visibility fallback now runs only once instead of revealing it again every frame.
- [x] Confirm screen-fifteen launcher scale: the user reports it looks correct now; no further scale change is needed.
- [x] Restore PS3 menu boot, viewport sizing/confirmation, persistent save requests, and global frame callbacks. Verify first-run tutorial gating and campaign navigation through the real menu.
- [x] Launch Hills n' Spills (`vic1_ver2`) from campaign selection without script exceptions, finish its loading prompt/spawn, and verify player movement. Supply the frame-interval and colour-scheme getters needed by VicVolcano and SafeVine.
- [x] Restore note pitch from screen-local height using the retail scale and stage transposition, including scale-degree offsets and negative-screen wrapping. Cover actual PCM pitch changes and real tutorial melody-note pitches.
- [x] Prevent campaign entry from also selecting a stage: PS3 accept/cancel aliases now share their physical button codes, and repeated/duplicate button events do not generate extra presses.
- [x] Restore Hills n' Spills flower PNG palettes/transparency and paused-animation queries. Treat the live flower heads as solid sticky surfaces, not their sensor roots, and verify right/left walking on a real flower.
- [x] Restore jumping directly from sticky Hills ground, including steep slopes: native adhesion now honours the retail `noPhysicsAfterJumpTime` interval rather than cancelling takeoff.
- [x] Restore all three second-screen swaying flower heads: implement the missing asymmetric triangle-percentage native and palette handling for texture-table draws.
- [x] Make swaying flower heads solid and sticky: preserve their box, two circular lobes and bottom polygon in support and raycasts. Collision queries must use the current flower bodies, not obsolete heads left by reconfiguration.
- [x] Restore all five fourth-screen swaying flowers. Their saved screen bounds span two vertical screens; activation, update and drawing must not filter them by the root's screen alone.
- [x] Reduce later-screen rendering work: cache indexed-animation colour variants instead of re-uploading every frame, and cull offscreen fallback terrain before rounded tessellation. Check warmed later-screen animation, texture, palette and draw-list counts for stability.
- [x] Remove full-level entity-registry scans from shell/behavior resolution. Link entities before constructor/init and use explicit entity/process links for constant-time property and collision lookup. Verify all three Hills guitar enemies still walk, and the real Hills goal reaches fully slid-in, saved and usable results without changing retail animation rates.
- [x] Restore Hills Guitar3 side lethality with body shape-membership queries. Preserve collision masks and reject foreign/retired shapes; exercise a real enemy kill and checkpoint respawn.
- [x] Reduce remaining Hills physics work: reuse exact support surfaces within each native motion step and the querying body's shapes within each collision scan; reject non-wall bodies before building screen-wall geometry. The same three-enemy workload improved from about 3.0 to 2.1 seconds per 100 frames locally, not yet verified at retail framerates.
- [x] Supply Craig drone shape lookup and mutable sensor state. Launch `craig1` (Personnel, CORPOREAL) from the second campaign album after Hills, observe both loading-progress phases and reach live gameplay without exceptions.
- [x] Restore Craig solid-prop support and the lift computer's missing raycasts: implement a nearest-first entity iterator and scoped physics/body queries over exact live shapes, preserve sensors, exclusions and category filters, and respect each prop's original sticky rules. Verify real player adhesion to an original plant and original lift configuration/stream clipping, plus native sensor-transition, mask, self-collision and rotated-shape cases. Keep native terrain queryable after script-body culling.
- [x] Restore Craig plant/guard/elevator interactions through the original scripts: add exact contact-shape membership/pair queries and body-local sensor setters, reset collision categories so guards do not inherit a zero category, restore distinct object-ID/UID entity lookup, and include players in non-player collision iterators. Preserve continuous plant/elevator touches without replaying checkpoint handlers. Verify pot/bush pulses, guard knockdown and opening, closing-door capture, linked-room arrival and control release in the 3180-gameplay-frame menu fixture. Avoid duplicate room activation callbacks after Main has already culled bodies.
- [x] Restore Craig boardroom desk tiled meshes with animation texture extents, per-instance custom shapes, plotted UVs and textured strip drawing. Restore the non-Craig-prefixed ControlledPlatform's live solid support and rolling/sticky vertical carry without double integration. Preserve solid-body filters when appending sensors and exclude zero-category/zero-mask travel-registration sensors from contacts. The extended 3420-gameplay-frame menu fixture draws an original desk and bumps an original controller before checking its descending platform carrying the real player.
- [x] Fix the controlled platform overshooting its return: implement body mass/static velocity reset and honor the original zero-mass STOP state. Restore the spawned computer crate's scripted mass/force gravity, exact solid-box landing, friction and original player pushing. Restore filing-cabinet tones by honoring finite audio repeat counts so muted pre-roll wraps into the audible sample on the next beat. The extended 4000-gameplay-frame menu fixture verifies the platform's full cycle/stationary hold, actual spawner/crate fall/landing/input-driven push, and cabinet pulse with scheduled audible PCM.
- [x] Restore Craig2 cats running into guards/controllers to open doors and activate platforms. Defer configuration until saved parent links exist, and do not invent constructor-time UIDs during shell synchronization. Restore solid-foot cat support and exact, mask-filtered non-player cat/controller contacts without a global all-pairs sweep; respect closed-door solidity and open-door sensors. Supply the `MATRIX4` affine operations needed to finish CraigMainFrame construction, which also resolves its downstream missing animation-data error. The extended 4800-gameplay-frame menu fixture follows both original screen-two cats from behind and verifies real guard/door and controller/platform transitions without moving cats or calling triggers directly; previous Craig1 interactions remain covered.
- [x] Correct Craig decoration palettes by honoring SauceBase's original outline/fill colour order. Retain cached entity and child draw-list geometry, resolve late-compiled child calls at submission, and refresh cached root viewports without replaying hidden/offscreen entities. Verify consecutive original desk/computer draws and visit Craig2's saved mainframe room to check its nested cached graphics.
- [x] Correct Craig background depth without reversing world or modal draw order. Restore PNG-backed FSA computers and preserve their actual dimensions instead of applying BCI normalization, which produced double-width collision boxes. Cover actual alpha-visible charts, background PC piles, later mainframes and all 23 decorations in Craig2's first ceiling-crate room.
- [x] Carry solid crates on moving platforms with exact polygon support, swept obstruction handling and platform-relative integration through stops/reversals. Restore crate inertia, off-center force/contact rotation and precise non-player collision callbacks while preserving flat landings, friction and rotation locks. The menu checks actual Craig1 crate transport and Craig2 ceiling-crate falling/rotation; the user confirmed the falling-crate interaction now works as intended, with no further changes requested.
- [x] Restore album song-ring meshes: honor the authored 101-point curves instead of fixed 16-sided geometry, and update cache-first shapes in place with correct center, depth, elliptical radii and thickness. Reuse existing vertex tables and rebuild reset/resized caches as closed triangle strips. Native visual checks cover creation/update/reset; the actual menu checks all 22 campaign song rings and selected-track thickness changes across the album list.
- [x] Stop elevator clocks spinning continuously: honor explicit zero-duration idle animations and preserve the original timed pulse triggers. Supply native animation frame counts so frame-time-based controller animations keep working. Verify the real clock's static idle, animated pulse and return to idle.
- [x] Restore Hills' red danger-vine stems and petals through retained cached geometry, bound generated-palette textures, complete textured triangle meshes and original PNG UVs. Verify an original saved danger vine across consecutive cached frames without changing its collision or danger rules.
- [x] Restore seamless adjacent sticky transfers by selecting adhesion/tangents using held input rather than axis-normal ordering and rejecting blocked tangents. Preserve rolling, non-hangable terrain and jump departure. Cover native floor/wall/ceiling corners and the real tutorial player's ceiling-to-wall transfer using held down input, without jumping or rolling.
- [x] Match Craig opening-room asset scale to the PS3 screenshots: normalize half-resolution animation source dimensions without rescaling PS3 assets, restore native SauceBase clock/light drawing, and draw wallpaper stripes rather than its solid physics box. Verify elevator draw bounds, ceiling lights, clock, and striped background through the real campaign render path.
- [x] Restore the original Start pause menu with native process, sequencer and voice pause support. Keep the sliding panel and navigation active while gameplay, animations and play time are frozen; resume through Start or Resume without restarting music or unpausing previously paused voices. Run pause cleanup exactly once on termination or process replacement. Optional grief-report screenshot preparation remains a no-op.
- [x] Decode the remaining file-level zlib streams in text `.z` assets after PSARC extraction. All 30 affected real JSON/XML payloads now decode; actual Beck/Colin JSON exposes its entity tables. Preserve binary reads and already-decoded text, with native coverage for compressed JSON/XML, large expansion, plain data, corruption and missing files.
- [x] Return null for missing JSON/XML and non-table JSON instead of fabricating empty level tables. Preserve Main's original fallback/error-popup path and strict `tableCount` contract. An isolated `carDLC_tutorial` launch now opens the retail error popup without the reported attachment/progress table errors.
- [ ] Resolve failed-load finalization still attempting player spawning with no spawn point (`Player.gm:353`). The missing-DLC route reaches its popup but is not entirely exception-free.
- [ ] Supply the actual DLC assets before expecting `carDLC_tutorial` to play: none of the installed archive's 7708 paths contains this level and no DLC archive is installed.
- [x] Restore Beck Cities initialization: supply native `MATHUTIL_DEGTORAD` for the original wrecking-ball constructor/configuration, and initialize session-only `LEVEL_DATA` for direct launches so Ahhh/HiHat shared caches do not fail and cascade into a crash. Preserve existing campaign metadata and do not invent direct-launch campaign progress. Both direct loading and original campaign selection reach gameplay without script exceptions; the extended menu checks all five wrecking balls.
- [x] Restore Beck building solidity using the original TileableBuilding1 and BustedBuilding1/2 bodies. Supply `ShapeDef.addEdges` and circle/edge support without filling concave roof notches or closing open chains. Preserve collision masks, sensors and hangability; cover roof landings on all three actual building variants plus native notches, undersides and sticky wall attachment.
- [x] Restore Beck's appearing Ahhh platform using its original box and sensor transitions, plus the missing clamped line-segment projection used when it appears around the player. Check the real fourth-screen cloud's overlap warp, growth, landing and disappearance.
- [x] Honor `Audio.playSound` gate durations in output time, preserving pitch, loop and pause behavior. Beck's periodically restarted samples now expire instead of accumulating delayed overlapping copies. Cover native gate timing and the original Ahhh loop's scheduled unmute, audible PCM and nine-step expiry.
- [x] Restore original Beck tunnel outlines and radio-tower solid heads without solidifying entrance/bounce sensors or background decorations. Check actual player contact, isolating the tunnel-outline fixture from its enclosing building and lethal spikes.
- [x] Bridge string-indexed entity fields consistently with dot access so original animation installation and selection work across shell/behavior receivers. Fix Kalimba and GrowingCircle music-trigger exceptions; check all seven authored radio-wave transitions, advancing rendered frames and GrowingCircle fire.
- [x] Restore the small puffing chimneys (HappyAfricaMGuitarGoomba) as solid original smokestack outlines, distinct from transport pipes; verify actual roof contact.
- [x] Restore tunnel entry after sustained contact, pulse direction for hiding the controlled player, and sensor-body support bypass while waiting. Verify original music-timed release and camera movement onto the next screen.
- [x] Trigger visible edge-straddling bombs using occupied-screen audibility instead of center-only visitation. Bind current-screen membership on both entity receivers; preserve nearby/unvisited note behavior.
- [x] Dispatch solid terrain and screen-wall contacts to Beck missiles and expose animation reversal state. Verify original turn animation forward/reverse phases and actual movement back away from the wall.
- [x] Preserve created draw-list caches before first use so the campaign song-detail panel retains its original opaque light background and shadow.
- [x] Restore Beck's animated move/turn/break/hurt/lose block as solid support using its live main body, separate break letters and lose platform. Respect sensor transitions and the original red hurt interval, including lethal-state changes during sustained player contact.
- [x] Keep the expanding bomb's flames above its procedural rings/arrows and its central bomb above the flames. Native overlay layering preserves the ring depths and animation palettes without inherited red-outline tint.
- [x] Restore the cranes' swinging wrecking balls by integrating scripted primary/secondary angular velocity before support caching, without double-stepping crate rotation. Use the original truck and arm shapes as sticky ground, exclude the sensor cable and lethal ball from support, and retain ball-specific collision kills during sustained crane contact. Verify full swings and upward arm climbing on all five saved Beck cranes.
- [ ] Reproduce the original Craig-specific Main.gm:4735 `tableCount` argument failure if it persists. Direct Craig loading and the Hills-to-second-album campaign route finish with valid `cdList`; missing-level failures are now handled through the retail popup rather than empty tables. Do not mask errors with permissive `tableCount` behavior.
- [x] Replace the Courier tutorial/UI face with the bundled `HelveticaNeueLTCom-Lt.ttf` sans-serif font.
- [x] Fix the tutorial goal softlock after campaign selection: supply PS3-compatible `Watermelon_PackScore` so results initialization does not throw and repeatedly restart saving. Verify disk persistence, save-icon dismissal and usable results with campaign-menu metadata.
- [x] Restore unbanked notes after death: supply the checkpoint note-state natives, including explicit false visited-screen flags. Preserve banked notes, allow recollection after repeated deaths, and bank restored notes at the next checkpoint.
- [x] Make the first tutorial piston lethal underneath its extended head. Use actual physics shapes rather than housing distance for touches, maintain collision callbacks during persistent contact, and supply normalized death directions for intact death particles.
- [x] Correct checkpoint entrapment and phantom hazard contacts after respawn: dispatch normal collision handlers on entry, not every frame; retain the piston's persistent lethal check only. Ignore disabled/noncollidable hazards and retire old bodies on reconfiguration. Exercise idle survival, sticky checkpoint escape and another screen after a real respawn.
- [x] Stop the tutorial's guitar enemies killing through ground-detection feelers: enforce both bodies' collision masks in shape contacts and do not resurrect filtered-out contacts through broad-radius collision-query fallbacks. Verify a harmless feeler overlap and lethal actual-body contact with the real screen-four enemy.
- [x] Stop invisible enemy copies surviving tutorial screen-three resets: implement the missing editability getter/setter so the retail configure wrapper actually removes old bodies. Repeated resets must leave only the guitar enemy's three current bodies, with no deaths at its old position. Honour disabled update/draw state after retail body culling.
- [x] Restore the five native PS3 startup presentations before viewport/menu initialization: warning, publisher with copyright, Santa Monica, Queasy Games and save warning. Use the fixed cream palette/vignette, checkpoint emblem, native icon/text layouts and timing; omit the obsolete separate legal screen. Preserve minimum warning time, separate skip presses and direct-level bypass.
- [x] Fix title music replaying its intro: implement millisecond voice seeking so the retail menu's periodic resynchronizations resume at the current song position. Verify actual decoded PCM over multiple seconds.
- [x] Identify the title-screen artwork difference: the cream/cyan image with four characters is `winTitle.png`, unlocked by completing the base A-side campaign. Verify both original title states without changing the user's save.

## Already in place (do not regress)

- **`SYSTEM_GetOSID()` → 1 (`OSID_PS3`)** and globals `OSID_PS3`…`OSID_OSX` in `gm_run` main.
- **`EntityManager.getRandomEntity`** → `__ss_procs` (spawn / player lookup).
- **Entity shell**: `setIsInvisible` / `isInvisible` on process table passed into `Platformer_Player(e)`.
- **Selective stepping**: preserve `stepGameplayBehaviors` and `stepScriptedEntityDraw`, including `TutorialMessage` drawing; errors are logged without aborting the frame on one entity failure.
- **`drawScriptedPlayers`** → `player.testDraw(preDrawList)` between Main `preDraw` and `draw`.
- **Player visibility bridge**: reveal the player once when the spawn animation finishes; preserve later script-controlled hiding, including goal completion.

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

The earlier implementation tasks are complete: retail play-JSON loading and entity logging, tutorial message drawing/localization, duplicate legacy-art suppression, player visibility, and saved screen palettes. Do not reopen these as missing features without a reproducible regression.

Remaining follow-up:

- [ ] Play through Hills n' Spills and investigate other campaign tracks through the PS3 menu. Menu-to-gameplay startup is covered, not completion of every stage. Leave the level-editing tutorial out of scope.
- [ ] Investigate Hills melody-loop notes: collecting notes near the second-screen flowers can expose a null `loopData` in `BaseLoopGatePlant.onPostMusicTrigger`. Keep flower-adhesion fixtures separate from that audio issue.
- [ ] Improve controller-button icons and remaining font-weight/layout fidelity to match PS3. Tutorial copy, token expansion and the bundled normal sans-serif face are in place.
- [ ] Manually compare the tutorial against PS3 and play through the latest fixes, especially screen-eight notes, rolling appearance, idle platform riding, ceiling-checkpoint respawn, and enemy screen boundaries. Record any remaining discrepancies with a screen number and reproduction steps.

## Main-menu entry point

The retail entry is `Main.gm` without level autoload: run `./build/gm_run` from `pc/`. The native host first displays the five native PS3 startup presentations (about thirteen seconds unskipped), then hands off to viewport sizing if prompted and the retail title/menu flow. Their cream palette/vignette is independent of campaign completion. The health warning has a five-second minimum; subsequent screens accept separate Cross/accept presses after 300ms to skip. Direct `--level` loads bypass startup. `Platformer_MainMenu5` selects `GetMainMenuProcessTablePS3()` from `Platformer/MainMenu5PS3/MainMenu5PS3.gm`. `Platformer_MenuLauncher` is the return-to-menu intermediary used after results. Accept the selected stage's loading-screen prompt to begin gameplay.

The normal title uses the red `logo.png`; the supplied cream/cyan PS3 reference is the completed-campaign `winTitle.png`. Retail `SAVEDATAHELPER_IsBsideAvailable()` gates that artwork and its music blend after all base A-side tracks are complete. Preserve that distinction rather than forcing the celebration flag. Title music intentionally recreates its voices every eight steps and calls `Audio.setVoicePosition` to continue the song; the mixer now implements that seek in source milliseconds.

Preserve the retail first-run tutorial gate rather than forcing completion/unlock flags. Existing profiles load from `pc/saves`; save requests snapshot JSON and replace files through temporary writes. `--save-dir PATH` selects an isolated profile directory. The menu selftest uses an in-memory profile; the tutorial selftest uses its own temporary disk-backed profile. Neither uses the user's saves.

For direct stage investigation, `./build/gm_run --level vic1_ver2` loads **Hills n' Spills**, the first campaign track. Its previously reported VicVolcano and SafeVine native errors are fixed; broader stage parity still needs playtesting.

## Test commands

```bash
make -C pc gm_run
./pc/build/gm_run --selftest
SDL_AUDIODRIVER=dummy ./pc/build/gm_run --selftest menu
SDL_AUDIODRIVER=dummy ./pc/build/gm_run --selftest campaign
cd pc && ./build/gm_run --level campaignTutorial --frames 400
```

The `menu` regression checks actual framebuffer colours, vignette, logos and text placement for all five startup presentations before its 6200 gameplay frames, checking that startup leaves profile data unchanged. It verifies both title images through the original save helper's B-side availability gate, and compares real title playback against decoded PCM at advancing resynchronization offsets. It then confirms viewport sizing, saved scale, the fresh-profile tutorial gate, campaign selection waiting for a separate confirmation, Hills n' Spills loading/spawn, recoloured flower PNG draws, sticky movement in both directions, jumping from a flower and steep ground without rolling, all three second-screen swaying heads, and stable warmed rendering resources on three later screens. It also checks all five fourth-screen flowers through the real screen-filtered draw path, plus attachment to the live head and rightward walking on each second-screen flower. All three guitar walkers must remain active and moving; the real Hills goal must finish sliding its results panel within 30 frames of initialization, finish saving and expose enabled results controls. The fixture opts out of online score posting. It then selects the second album, reaches Craig gameplay, opens the real pause menu, checks frozen gameplay/music phase with active panel drawing/navigation, and resumes through both Start and Resume. Craig1 checks cover plants, elevators, desk rendering, the platform's full cycle, spawned crate physics/pushing and transport, and cabinet PCM. Craig2 checks follow both original cats into the door guard and platform controller, verify visible charts/piles/mainframes and PNG-backed computers, and exercise an original ceiling-crate drop. Finally, it selects Beck Cities through the real campaign action and verifies gameplay startup and all five original wrecking-ball configurations. Both retail regressions ignore external device input. Native music/process tests cover exact paused PCM continuation, sequencer phase and exactly-once pause cleanup. Native `saves` tests exercise real isolated disk writes, reloads, write failures, cyclic-data rejection, and registered frame callbacks. `SS_SHOT_FRAME` selects the frame written by `SS_SHOT` (default 40).

The 1340-frame `campaign` regression supplies the tutorial's campaign-menu metadata, including `recordName`, `levelUnlocks` and `leaderboardURL`. It verifies real goal-time progress persistence, save-state/icon completion, results note counting and continuation. Omitting the leaderboard URL hides the previously missing score-packing native even while offline. Native `saves` tests also cover the PS3 decimal 64-bit score format and note-count cap.

The same tutorial regression banks a collected note at a real checkpoint, collects another note, and verifies that the first piston kills the player standing on independently raycast ground below it. Repeated death/respawn cycles restore the unbanked note for recollection without clearing the banked note; reaching the next checkpoint preserves both. Native contact tests cover an extended piston far from its housing and arming during an existing overlap.
It also allows a checkpoint respawn to advance normally, idles, moves away using sticky input and enters another screen without additional deaths. Native contact checks prevent repeated checkpoint activation, disabled-body fallback touches and invisible geometry surviving hazard reconfiguration.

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
