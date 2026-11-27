# Animation playback and sizing

FSA files contain only frames (see [fsa-bci.md](fsa-bci.md)). Frame rate,
looping, layering and colours are all chosen by the scripts that load an
animation. This page documents that contract so new art plays correctly.

## Loading

Scripts load animations with:

- `entity.loadAnimation("Platformer/<path>.fsa")` for entity-owned animations,
  usually through `ENTITYBASE_InstallAnimation(entity, file, t)`.
- `Video.loadAnimation(...)` and `AnimationModule.loadAnimation(...)` for UI
  animations.

Scripts always name the `Platformer/` path. The engine substitutes
`PS3_Platformer/<path>` when that file exists. Each animation file is decoded
once; instances share its frames but keep their own play state.

## Size in the world

`anim.getSourcePixelWidth()` and `getSourcePixelHeight()` return the size in
**source pixels**, which are `Platformer/`-resolution pixels:

| Frame kind | Source width | Source height |
| --- | --- | --- |
| `Platformer/` BCI, W×H bytes | 2·W | H |
| `PS3_Platformer/` BCI, W×H bytes | W (2·W drawn pixels ÷ 2) | H ÷ 2 |
| Embedded PNG | PNG width | PNG height |

The last frame loaded sets these values, so keep every frame of an FSA the
same size. Scripts convert to world units with `PX2SW = 0.61 / 15` (one screen
cell, `SW`, is 0.61 units and 15 source pixels). A 30×30 source-pixel sprite
is therefore 2×2 cells. Art is drawn into a unit quad scaled to that size, so
transparent margins count toward the entity's apparent size.

## Timing

- The **play time** is the duration of one full pass in milliseconds, set
  with `anim.setPlayTime(ms)`. If a script never sets it, the default is
  `frameCount × 1000/30` ms, i.e. 30 fps.
- **Frames advance evenly** across the play time. Frame *k* of *n* is shown
  during `[k/n, (k+1)/n)` of the pass.
- A play time of **0** freezes the animation on frame 0 (or the last frame when
  reversed). SauceBase idle layers use `time=0` for still art.
- `setPlayPosition(ms)` and `getPlayPosition()` seek within the pass.
  `getCurrentFrame`, `setCurrentFrame` and `getNumFrames` work in frames.
- `play(restart?)` loops. `playOnce(restart?)` stops on the last frame and
  `isDone()` then becomes true. `playOnceHide()` hides the animation when it
  finishes. `pause()`/`stop()` hold the current frame.
- `setIsReversed(true)` plays the frames backwards.
- `setAnimSequence(index, {frame0, weight0, frame1, weight1, ...})` defines a
  custom order with relative durations. The weights are normalised, and the
  sequence's total weight becomes its play time unless `setPlayTime` overrides
  it. `LaserTower` uses this for its blinks.

Many scripts derive the play time from the music, for example
`msPerStep * 8` (one bar of 8 steps at the level's tempo). Retail pulse
animations are usually timed this way.

## Idle and pulse layers (SauceBase)

Decorative entities call
`Platformer_EntityPacks_SauceBase_Install(t, idleData, pulseData, z, ...)`.
`idleData` and `pulseData` are arrays of layers:

```gm
{
    filename = "Platformer/EntityPacks/CraigSauce/Clock/craigClock.fsa",
    time     = 1000,        // play time in ms; 0 = still frame
    colour1  = "bg_out",    // outline scheme colour
    colour2  = "bg_fill",   // fill scheme colour
    paletteBank = 0,        // optional runtime palette slot
    ofsxf = 0, ofsyf = 0,   // optional offset as a fraction of the size
    zofs = 0,               // optional depth offset
}
```

- Idle layers loop.
- A musical trigger calls `pulse()`, which plays the pulse layers once. While
  any pulse layer is playing, only the pulse layers are drawn; otherwise the
  idle layers are drawn.
- Consecutive idle layers can be paired as base + overlay with
  `setIdleAnimDataOverlay`. The second layer is attached with
  `attachOverlayAnim` and drawn in the same pass.
- An idle and a pulse FSA are normally separate files (for example
  `*_idle.fsa` and `*_pulse.fsa`).
- Several layers can share one entity to get more than two colours. Craig's
  safe computers, for example, draw `…CO.fsa` with `struct_out`/`struct_fill`
  and `…SO.fsa` with `structVis_out`/`structVis_fill`, on top of each other.

## Colouring

Each draw calls `COLOURSCHEME_SetAnimationPaletteColour(anim, outlineName,
fillName)` and builds the 16-entry ramp from the current scheme; see
[palettes.md](palettes.md). Art therefore never contains final colours, only
roles.
