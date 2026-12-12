# Screen calibration: LEAD on every screen

The stutter on fast yaw is the camera and the screen out of step: pictures
land on the refresh edge for minutes and are skipped in bursts. Refresh Sync
LEAD fixes it by holding the air unit's camera to the screen - but only where
the screen's refresh is a whole multiple of the camera's rate, and no faster
than the camera can catch up (the cv2004's 1080p100 mode reaches 100.27 fps,
its 60 fps mode about 60.6). So the goal of calibration is not "a 100 Hz mode"
but a refresh, shown natively, that the camera can be held to.

## What calibration finds

For each rate - the camera's, then 100, 120 and 60 Hz - a timing the screen
shows natively at the video's size, tried best first:

1. the mode the screen lists at that rate;
2. FAST: a faster listed mode's own pixel clock and lines, the frame made
   longer with blank lines (the front porch). The screen sees a line rate it
   already knows and only a longer vertical blank - the likeliest way to get
   100 Hz out of a 120 Hz screen. Built from every faster listed mode, not only
   the fastest (a 240 Hz-based one may be refused where the 120 Hz-based one
   is taken), each saved as `WxH@100F` (from the fastest) or `WxH@100F120`
   (from the listed 120 Hz);
3. the standard CEA timing (1080p100 at 297 MHz), where not listed exactly.

Every generated timing lands on the rate or just under it - never over: the
camera slows down freely but speeds up only by its sensor mode's headroom.

The EDID rules out what it says the screen cannot take.

## How it runs

In the menu, on DISPLAY > Calibrate Screen itself - no restart, and the same
on every engine that draws the menu. Each mode goes on the screen in turn
with a beep, and the row asks about it: seeing the question is seeing the
mode. Enter: seen. Back: not. No answer in 15 s: not (a black screen cannot
be answered from). An arrow stops it, nothing saved; so does arming.
Once a FAST timing is seen at a rate, the rest at that rate are skipped.
Then Refresh Sync FOLLOW, in the fastest listed mode: to the pictures, or
with none coming (no air unit) to made-up ones at the camera's rate (100 fps
if not known), a little uneven as a link's are (DisplayLock's
g_display_lock_sim_mhz). "Preparing...": its mode held 5 s on its own timing
for the screen to lock on, then FOLLOW on and Enter if the picture
stayed steady. One panel in the middle of the screen throughout, listing
every step and how it went (PASS, FAIL), the list again at the end.

The steps are plain logic (`display/calibration.hpp`, host-tested), the
answers one per-screen record (`display/screen_profile.hpp`), and the display
only sets the mode it is asked for (`Display::calibrate_show`).

Not tested: whether a mode seen is shown natively. Many TVs and XR glasses
convert a 100 Hz input to their panel's 120 Hz, a frame shown twice now and
then, which LEAD cannot help. A motion test for it (a bar stepping each
refresh) was tried and dropped: inside the HUD the overlay changes only with
the video's frames, not each refresh, and a grey patch swapped each refresh
flickered on native modes too.

## On the AR9311 receivers

The same panel and steps (display/ascent_calibration.hpp, run from
app/ascent_main.cpp) over the six HDMI modes the firmware drives -
1920x1080 at 60 and 50 Hz, 1280x720 at 120, 100, 60 and 50 Hz - every one
the firmware takes, whether or not the screen's EDID lists it, where the UI
assets for its size are installed. A mode change starts the display session
again (a few seconds of black), so the run is kept across sessions and each
step's 15 s start with the session that shows it; a mode the display cannot
start at all is a no. The LT9611 bridge loses lock over frames of changing
length, so FOLLOW here trims the pixel clock instead, and its step - last, in
the mode the screen was in - moves the clock as FOLLOW does (its slew, a
ramp over each second, up and down around where it was), with no camera
needed. Not every screen takes that, so as on the VRX Pro FOLLOW is offered
only once this step saw it steady.

What it found is the screen's profile, by EDID ID as on the VRX Pro. Screen
Mode then offers every mode seen, the unlisted ones included (the screen is
allowed them at start), and hides listed ones that were not seen; Screen Mode
itself stays as it was. Arming stops it, nothing saved.

## Refresh Sync

- NUDGE is removed: LEAD does the same job by moving the camera instead of the
  screen, and screens hate frame-length changes. A saved NUDGE becomes AUTO.
- New: AUTO, the default - FOLLOW where calibration saw the screen take it,
  else LEAD (which holds wherever a mode is in step, and does nothing
  elsewhere). Calibration leaves the screen on AUTO.
- FOLLOW is still tested in calibration (in the fastest listed mode).
- Where LEAD cannot hold, its help names the camera rates it could hold at on
  this screen ("in step at 60 or 120 fps: VIDEO > Video Mode").

The row is the same on every receiver (screen/refresh_sync_menu.hpp), and so
is LEAD (display/lead_runner.hpp, run by the VRX Pro's display lock and the
AR9311 screen). FOLLOW is offered on both only where Calibrate Screen saw the screen take
it; how it moves the screen differs:

- VRX Pro: the screen's frame length moved, offered once calibration saw the
  screen take it.
- AR9311s: the pixel clock trimmed (display/clock_lock.hpp). AUTO, where
  calibration saw it, runs it, and LEAD where the trim is pinned at its
  limit (a camera more than ~0.25% off the refresh) and LEAD can hold - a
  100 fps camera on 720p100, say. Out of FOLLOW the trim is never moved:
  held where it is, and none at all at start where FOLLOW will not run. No
  trial on picking it: calibration already saw it steady.

## Required on a new screen

A screen with an EDID ID and no calibration on record is offered calibration
once a run, 5 s into the pictures, whatever its listed modes - Back skips it
for this run, and it is offered again next time. Until then Screen Mode Auto
uses what the screen lists and Refresh Sync AUTO is LEAD (safe: it never
touches the screen's timing).

## Caveat: the P1 Air

The P1 Air holds its camera only with the SC231AI driver that takes a frame
length range (fpvOS `screen-lock` b84b70e, not on `next` yet). Until that
lands, a P1 Air has no LEAD - and with NUDGE gone, no Refresh Sync but FOLLOW.
