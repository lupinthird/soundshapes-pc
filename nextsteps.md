# Next steps

Goal: run the unchanged PS3 Sound Shapes GameMonkey scripts and assets on PC
through native host code only (`pc/src/gm_run.cpp`). Build, test and
architecture notes live in `.github/copilot-instructions.md`; the PS3 EBOOT
API/constant audit is in `pc/docs/ps3-parity.md`.

## Rules

- Do not edit retail `.gm` scripts (including those inside PSARC).
- `pc/src/host.cpp` is a read-only behavioural reference.
- Keep `SYSTEM_GetOSID()` returning PS3 (`1`).
- Derive behaviour from the PS3 ELF and body/shape/script contracts, not from
  entity type names. Do not add new per-entity exceptions.

## Backlog: remove name-based special cases

The PS3 ELF itself only names `Platformer_Player`, `Platformer_GroundProcessNEW`,
`KickLaser`, `SnareLaser`, `DSBounceThing1-6` and ScaleOfTheWorld's native
methods; grounds arrive through script-called `registerGrounds`. Checks for those
names, process plumbing (`Platformer_Main`) and regression fixtures are fine.
Each item below selects behaviour by entity name and should become generic:

1. [ ] Motion classes: `ridesGround` ("Critter"/"Goomba"/CraigCat terrain
   settling) and the HappyAfricaChaseBass missile path with its exclusions in
   `entityMotionInert` and the carrier pass. The missile path now separates
   overlaps Box2D-style (Collide on contact begin, Touch while sustained)
   instead of reverting, but is still selected by name. BlockCannonBullet is
   done: dynamic sensor bodies use the generic `bodySensorOnly` path. The
   smokestack (`HappyAfricaMGuitarGoomba`, static body) currently relies on an
   interim mass>0 guard.
2. [ ] Ground identification in `groundPolyUncached`: "Ground"/"Wall" substrings,
   BrianMover/BlockCannon/MarshmallowTree admission, Wallpaper/CurvedGround
   exclusion, and per-type GroundResizeNoRotate/SingleCircleGround/TriangleGround
   geometry. Follow `registerGrounds` instead. Bodies with more than one solid
   shape already bypass the single-polygon collapse (beckThePeople pills).
3. [ ] CurvedGround-specific branch in `drawLevelGrounds`.
4. [ ] Flower cases: `surfaceBodyKey` (headpb), `bodyInverseInertia`,
   `flowerHeadShapes`, `entityAnchor` headWidth (SwayingTree/MarshmallowTree).
5. [ ] `dispatchCraigCatTouches` (CraigCat vs DoorGuard/PlatformController), gated
   on the CraigCat global in `main`; should be general non-player contact dispatch.
6. [ ] Stomper-only repeated `onEntityCollide` in `dispatchPlayerTouches`.
7. [ ] KalimbaPinwheel-vs-player predicate mode in `gm_getCollisionInfo`.
8. [ ] `finishGrowingCircleDraw` post-processing.
9. [ ] `stepScriptedEntityDraw`: InvaderPlatform forced draw-list dirty;
   TutorialGraphics hidden while tutorial messages exist.
10. [ ] `revealPlayerWhenSpawned` finds the SpawnPoint by name.

Player identity checks could later use the native `createEntityAsPlayer`/
`isPlayer` registration instead of matching `Platformer_Player`.

## Screen lifecycle

Play mode runs Main's retail `postUpdate`, which owns screen changes
(`destroyBullets`, entity enable/disable and body culling, resurrection, colour
scheme, `enterCurrentScreen`). All enabled entities update, as on PS3; never
reintroduce a host positional cull. Fixtures must enter a screen before using
live bodies there. `activatePlayScreen` remains only for the TAB screen browser.

## Other open items

- [ ] The host snaps the camera to Main's current screen after `postUpdate`,
  overriding the retail camera's own smoothing.

- [ ] beckCities screen (3, 0): missiles at the top render differently from PS3.
- [ ] `--selftest visuals` has six long-standing failures (fire obstacle colours,
  animation strips, vine textures, zero-duration idle, clock pulse).
- [ ] Unverified, carried over: controller-button guidance (`campaignTutorial`
  says Triangle jumps; `editorTutorial` shows `{R1}` literally).
