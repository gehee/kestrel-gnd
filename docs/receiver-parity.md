# Receiver parity

Where the VRX Pro and the AR9311 receivers (Ascent VRX, SteadyDigital, the P1
ground units) differ: the code still written twice, and the features one
receiver has and another doesn't. Update it as each gap closes.

Engines: the VRX Pro draws with GLES (`hud/` + `render/`), the AR9311
receivers with LVGL (`ui_lvgl/`). What they share is in `ui/`, which has no
drawing code.

Last updated 2026-12-08, at 6d98cb37 on `shared-ui-model`.

## Shared so far

| Area | Commits |
|---|---|
| Menu model, controller, rows, keys | d8f8ac2d … 9d725f84, 0bf295f0 |
| Front buttons (NativePanel) | 294bf280 |
| Engines kept apart: `ui/` has no drawing code | bc5bbd22 |
| Battery tracks, CELL/SAG, LOW BATT / LAND NOW | 9cead884 |
| Receiver supply warning and its rows | 63e439a2 |
| Keyboard and terminal keys, link edge warning, alert colours | aa8a06bb, 1ac774bc, 2b167aa5 |
| Channel page, Channel Hop row | 05fd813a, 2d4ec35d |
| Trick Score | cf050514 |
| Right panel VTX and rate lines | 90d331d5 |
| Low-battery beep (new on the VRX Pro) | 0d949554 |
| VRX Pro preferences held in the shared form | fe56f7ed |
| Idle and lock screens: when and what they say | 463a44f3 |
| Betaflight OSD offered on the VRX Pro (was ASSETS MISSING) | 231fbfc3 |
| SoC temperature: one reader (`platform/temperature.hpp`), each board naming its sensor | 6d98cb37 |

## Still written twice

| Piece | VRX Pro | AR9311 | What sharing it would take |
|---|---|---|---|
| Drawing the HUD, menu and pages | GLES | LVGL | Nothing: two engines by design. Only layout numbers could be shared. |
| Betaflight OSD glyphs | Drawn in code with Cairo (`msp/betaflight_glyphs.cpp`) | Loaded from a generated atlas (`ui_lvgl/betaflight.cpp`) | One glyph source. Having two caused ASSETS MISSING on the VRX Pro (fixed in 231fbfc3). |
| Gallery | Strip with a stats tile, on its own side of the menu | Grid with export and delete, from a DVR row | A design decision first |
| What sends the unit to the idle screen | Background video, then the zoom into the picture | The video pipeline's own stall rules | Tied to each video pipeline; the words and timing are shared |
| FPS counter | Missing (`fps_counter = false`) | ✓ | Small: draw it on the VRX Pro from the shared row |
| HUD styles | Canopy, Arena | Canopy; Vector only with `--vector`, never in the menu | Each style drawn in the other engine, or Vector dropped |
| Radio firmware switch | ✓ in the menu | Read-only row | AR9311 code to do the switch; the row is shared |

## Features by receiver

✓ = has it · ✗ = doesn't · *italics* = has it, but it works differently.

| Feature | VRX Pro | Ascent VRX | SteadyDigital | P1 ground units | Why |
|---|---|---|---|---|---|
| Low receiver battery beep | ✓ | ✓ | ✗ | ✓ | SteadyDigital: no supply reading or beeper (hardware) |
| Receiver battery rows | ✓ | ✓ | *shown, no reading* | ✓ | Same as above |
| Right panel VTX power text | ✓ | ✓ | ✓ | ✓ | Shared |
| Lock screen | *on every connection without a picture* | *stage line, until the first picture* | same | same | Words shared; the trigger depends on the video pipeline |
| Idle clock | ✓ | ✓ | ✓ | ✓ | Shared |
| Betaflight OSD | ✓ | ✓ | ✓ | ✓ | Glyphs drawn two ways |
| SoC temperature on the HUD | ✓ | ✓ | ✓ | ✓ | Shared reader |
| FPS counter | ✗ | ✓ | ✓ | ✓ | Software |
| HUD styles | *Canopy, Arena* | *Canopy* | same | same | Software |
| Radio firmware switch from the menu | ✓ | ✗ | ✗ | ✗ | Software |
| Gallery | *strip* | *grid, export/delete* | same | same | Design |
| Video decode | *slice by slice, early tops* | *whole frame* | same | same | Not checked whether the AR9311 could do slices |
| Refresh Sync | ✓ | ✗ | ✗ | ✗ | Not checked whether the AR9311 display controller can |
| Picture Size | ✓ | ✗ | ✗ | ✗ | AR9311 display driver doesn't scale yet (software) |
| Background video | ✓ | ✗ | ✗ | ✗ | Probably hardware: no GPU, memory bandwidth limits |
| Screen recording | ✓ | ✗ | ✗ | ✗ | Not checked whether the AR9311 has an encoder |
| WiFi phone view | ✓ | ✗ | ✗ | ✗ | Not checked whether the AR9311 boards have WiFi |
| Screen modes | *many, VRR, Auto* | *1080p50/60, 720p50–120* | same | *fixed panel (Nano VRX: HDMI)* | Fixed panel is hardware; more modes is driver work |
| Brightness | *HDMI picture control* | ✗ | ✗ | *VR04 HD only* | Hardware |
| Analog receiver | ✓ | ✗ | ✗ | ✗ | Hardware |
| Beeper, supply reading | ✓ | ✓ | ✗ | ✓ | Hardware |

## Not checked on hardware yet

- The Ascent VRX and the P1 ground units haven't run this branch.
- VRX Pro:
  - low and critical beeps;
  - the lock screen on a reconnect;
  - every HUD setting surviving a restart;
  - Betaflight OSD switching on and off (231fbfc3);
  - the VRX temperature after the shared reader (6d98cb37).
- AR9311:
  - the stage line during ACQUIRING;
  - BOUND and ALREADY LINKED while linked.
