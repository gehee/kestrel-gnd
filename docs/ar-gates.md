# AR race gates (prototype)

HUD > AR Gates draws race gates into the picture, anchored to the world by the
flight controller's GPS, and times laps through them. It is a prototype and OFF
by default. The core is `ar/` (no HUD in it); the VRX Pro draws it in its OpenGL
HUD (`hud/osd_ar.cpp`, `hud/ar_vision.cpp`).

## What it needs

### Goggles

- **A VRX Pro.** AR Gates and AR Courses are in the HUD tab only where the
  receiver offers them (`HudCaps::ar_gates`); the AR9311 receivers do not.
- Nothing to set: the quad's own values are learned as it flies, see "Learning a
  quad" below. `ar_fov_deg` gives the lens's horizontal field of view (the whole
  sensor's width) instead of having it learned; 0, the default, learns it.

### Air unit

- **kestrel-air with KA_CMD_AR** (protocol/kestrel_air.h, sky 0x47; `ar=1` in its
  info). While AR Gates is on it polls the flight controller's attitude, height,
  GPS and IMU often, and sends every answer in the video's SEI with the time it
  came on the air unit's clock. With AR Gates off it polls as it always has. An air
  unit that does not say `ar=1` gets no gates: UPDATE THE AIR UNIT FOR AR.
- **With a camera IMU: the Ascent Lite** (ICM-40609-D, kestrel-air `--imu`). The
  camera's gyro, 1000 samples a second on the same clock as each picture's capture
  stamp, holds the gates on the picture.
- **Without one: the Ascent Lite+ and the P1 Air.** Betaflight's gyro, asked 75
  times a second, stands in for it: see "Betaflight's gyro instead of the
  camera's" below. Less steady, and not flown yet.

### Flight controller

- **Betaflight**, linked to the air unit over MSP, its accelerometer on.
- **A GPS**, 4 fixes a second or more. A 10 Hz M10 is best. Put the HUD's
  GPS satellites figure in a spot (HUD layout): red under 8 or with no fix (not
  enough to take off), amber under 14 (enough to fly, not for the gates), plain
  from 14.
- **A barometer**, for height. The GPS's altitude is only recorded: it drifted
  23 m over a flight on an older receiver.
- **A compass is optional.** Without one, north comes from the course flown, from
  how the quad leans against its velocity's change, and from the direction of
  travel seen in the picture; until then the gates are not drawn (NO HEADING YET:
  FLY FORWARD A FEW SECONDS). A compass that is wrong is worse than none: check
  its alignment and calibration in Betaflight (one test quad's read 180 degrees off
  at take-off).
- **A button on Betaflight's USER1 mode**, to record courses: see "USER1: the
  course button" below.

## Learning a quad

Four things differ from quad to quad and are learned from flying it (`ar/calib`):

| | From | Known after |
|---|---|---|
| What Betaflight's accelerometer reads at 1 g | sitting still | a second or two |
| How the camera sits on the quad: tilt, and a few degrees of yaw and roll | the camera's gyro against Betaflight's; without a camera gyro, the picture's turns against it | some turns |
| How wide the lens sees | the width at which the world swims least in the picture as it turns | half a minute of turning |
| How often the GPS makes a fix | the fixes | a few seconds flying |

The first flight of a quad shows LEARNING THIS QUAD with how far along it is: fly
and turn normally for about a minute. No gates are drawn and no laps count until
it is done; then QUAD LEARNED, and the race is on. What was learned is kept in a file
for each air unit (`ar_quads_dir`, `/etc/kestrel/ar_quads/<its address>.txt`), so the
next flight starts with it. It goes on being checked: a camera tilted differently
since is corrected in flight once it is over 2 degrees off, a lens over 4 %, and
smaller differences at landing. Delete the file to have the quad learned from nothing.

## What it says when something is missing

Nothing is drawn, rather than gates in the wrong place, and the panel says why:

| | |
|---|---|
| UPDATE THE AIR UNIT FOR AR | the air unit's software does not send what they need |
| NOTHING FROM THE FLIGHT CONTROLLER | no MSP answers: the wiring, or MSP not on for that port |
| AR NEEDS BETAFLIGHT | other firmware (INAV) |
| NO ACCELEROMETER / GPS / BAROMETER IN BETAFLIGHT | not there, or turned off |
| GPS TOO SLOW: SET IT TO 5 HZ OR MORE | under 4 fixes a second |
| WAITING FOR GPS: n SATELLITES | no fix yet, or fewer than 6 |

Without a course out it is said only on the ground.

## USER1: the course button

A button on the radio records courses: while AR Courses is recording, each press
drops a gate where the quad is, and holding it 2 s finishes the course.

1. **On the radio:** put a spring-loaded switch (a Radiomaster's SH, say) on a free
   channel in Mixes.
2. **In Betaflight's CLI**, make USER1 available (it is hidden until then):

   ```
   set pinio_box = 255,255,255,40
   save
   ```

   If the board already uses PINIO4 (`resource` lists it), put the 40 in another
   free slot: some boards switch the VTX or camera power with one.
3. **In the Modes tab:** add USER1 on that channel, over the pressed position.

Hold each press a moment (about 0.2 s) so it is not missed.

## Racing

- **A course:** AR Courses > RECORD NEW COURSE, then fly it. Each USER1 press drops
  a gate where the aircraft is; held 2 s, the course is finished, its gates turned
  to face along it. While a course is being raced a press does nothing. Courses are kept by place (`ar_courses_dir`), each with its
  best lap; the page lists the courses near you.
- **The race:** a pass is the gate's plane crossed within a margin, with streaks
  across the picture. Laps from gate 1, the delta to the best, the lap counter top
  right, and the flight's summary (best, average, last) for 15 s after landing.
  Menu closed, Down sends you back to gate 1. A lap is at least 2 s; with one gate,
  the quad has to leave it before the next pass counts. The video out for up to 10 s
  does not end the lap.
- **The recording:** every input goes to a `.kar` file beside the DVR (`ar_record`,
  on by default; only on the recordings partition, 200 MB a file at most), for `tools/ar_replay` and `tools/ar_overlay`, which draws a
  flight's gates onto its DVR. Places in it are in metres from the first fix. Recordings
  made before this version also hold the GPS answers as they came (their `S` lines, command 106),
  **with the latitude and longitude of the flight**: do not pass those on.

## Signal Map

HUD > Signal Map hangs small dots in the air over the whole field: green, amber or red
for how much the video link has left there. It works with AR Gates on or off, needs all
that they need (above), and is off by default. It has not been flown yet.

- **The colours** are the VIDEO track's: dB left before the link's lowest rate goes
  (`gnd::link_left_db`: SNR, channel width, AUTO power still to give, less for errors).
  Amber under 15 dB, red under 9.
- **Bright dots** are near where the quad has flown. **Dimmer ones are estimates**: the
  signal falling with distance from the pilot, and a weak place taken to be weak behind
  too, seen from the pilot. An obstacle nobody has flown behind is not known.
- **The first dots** come after a few places flown 15 m or more from the pilot, once the
  quad is learned. The pilot is taken to stand where the quad first took off.
- **The link lost** marks the place red until it is flown again.
- **Kept** after landing, for each quad and place (within 20 m), in `ar_signal_dir`
  (`/etc/kestrel/ar_signal`, the newest 20). Delete a file to start that one again.
  **These files hold the pilot's latitude and longitude**: do not pass them on.
- A place is one figure whatever way the quad was turned, and close to the pilot the SNR
  stops rising, so far places are guessed too weak rather than too strong at first.
- In a `.kar` it is the `Y` lines. `ar_replay --signal` draws the dots, from a made-up
  link where the recording has none.

## Home Point

HUD > Home Point marks where Betaflight has home: a ring on the ground, a post of light
12 m high over it, and HOME with the distance along the ground. Out of the picture, an
arrow points to it from inside the edge. It works with AR Gates and Signal Map on or off,
needs all that they need (above), and is off by default. It has not been flown yet.

- **It is Betaflight's home**, the one GPS Rescue flies to: where the quad was last armed,
  or first armed with `gps_set_home_point_once`. If Betaflight's distance and direction
  (MSP_COMP_GPS) go on saying it is elsewhere, for about a second, it is put there.
- **It is as good as the GPS**: a few metres off at worst with a good fix. The height is
  the ground where the quad was armed.
- **The distance is Betaflight's**, by the GPS. The canopy's distance is another: the
  radio's, from the goggles to the quad.
- **NO RESCUE HOME**, all in amber: Betaflight has no home (armed with too few satellites:
  the 12-07 flight f10, 6 to 9), so GPS Rescue has nowhere to go. The post stands where the
  quad was armed, and the distance is the AR's own. Betaflight does not say it outright: it
  goes on answering 0 m, which shows about a second after the quad is 10 m away. Before that
  a white HOME does not mean that there is one.
- **Nearer than 4 m** it is not drawn, so it is not in the way at take-off.
- `ar_replay --home` draws it from a recording and lists where it was.

## How the gates are placed

- **The camera's gyro** (or Betaflight's, without one) turns the gates with the
  picture, read at each picture's capture time on the air unit's clock; its bias is
  learned at rest.
- **A Kalman filter** (`ar/pose_ekf.cpp`) holds place, velocity, level and north,
  from the GPS fixes (timed on the receiver's own period, and worth less when the
  receiver says they are poor), Betaflight's
  accelerometer (its velocity between fixes), the barometer and Betaflight's
  attitude.
- **North:** the compass or the course at first; then the lean against the
  velocity's change, and the picture's direction of travel (`ar/flow`, a few
  pictures a second, `ar_vision`).
- **The ground, followed in the picture** (`ar/ground`, 30 pictures a second,
  `ar_ground_hz`, 0: off). Up to 96 corners, most of them on the ground near by, and
  where each stands in 3D, are worked out live with the last few pictures; from them
  comes how far off the filter's pose is, and every pose drawn is moved by that. With
  nothing to follow it fades, and the gates are where the filter has them. The way of
  it, and the marker reader, are from [fr0gOS](https://github.com/fr0gzero/fr0gOS)'s
  Live AR (MIT).
- **A printed marker**, if there is one: see below.
- **At rest** on the ground, place and height hold still, so the gates do not
  wander with the GPS.
- **The VRX Pro's screen** drops HUD pixels of zero alpha over the video (the
  screen DVR keeps them): glows carry some (`ar_glow_alpha`, 50%).

## A marker by the course (optional)

A printed marker sets the gates right where it stands, and takes out some of what the
GPS is off by from one day to the next.

1. Print [ar-marker.svg](ar-marker.svg) at 100 % on A0: the black square is 670 mm
   across. Another size will do, with `ar_marker_mm` set to it; smaller is read from
   less far. Matt paper, flat on a board, the white edge kept. (Any AprilTag 36h11,
   number 0 to 99, is read; two by the same course need two numbers.)
2. Stand it by a gate where the camera sees it flying in: nearer than about 12 m for a
   second. It may lean or lie flat, but must not move.
3. Record the course as always (AR Courses > RECORD NEW COURSE) and fly past it:
   MARKER 0 SET says its place is known. It is kept with the course.

On later laps and days, seen again, it corrects the gates about it. That lasts some
seconds, not the lap: in the two flights measured the pose was off by a metre
another way 2 to 4 s later. So stand one where it matters most, or several round the
course.

## What it was tested with

- An Ascent Lite on kestrel-air, Betaflight 2026.6, a VRX Pro.
- GPS: an M10, with a compass.
- Measured against a reference built from the DVR (a structure-from-motion model
  of the field, aligned to the real white goal frame on it): about 0.8-1.0 m
  horizontally, 1.2-1.4 m in height; gates 10 m or more away within about 50 px
  (median), with 4-13 px of wobble.
- Learning a quad: replayed on five recorded flights of that quad and on three of
  their videos, from a tilt, a lens and an accelerometer unlike its own. The tilt came
  out the same from either side (17.7 to 17.9 degrees on two flights; 12.1 to 12.2 on
  three later ones, the camera having been moved), the lens at 127 degrees, and the
  laps as with the values known.
- Following the ground, replayed live-wise on two of those flights' videos against the
  same reference (median, and the worst tenth, 1080p pixels):

  | | without | with |
  |---|---|---|
  | flight 1, gates 10 m or more away | 55 (122) | 48 (92) |
  | flight 1, nearer | 200 (398) | 164 (309) |
  | flight 2, gates 10 m or more away | 45 (99) | 37 (77) |
  | flight 2, nearer | 153 (462) | 137 (345) |

  Most of it is the height. Sideways the picture did no better than the GPS.
- The marker, its corners put into the same two flights by calculation, not printed:
  the same day, flight 1 no better, flight 2 from 37 to 31 px; with the GPS moved by
  1.8 m as on another day, flight 1 no better (68 to 67 px), flight 2 from 63 to 43.
- **Not flown since.** Following the ground, the marker, learning, the messages above and the timing of the answers by
  the air unit have been replayed and tested on made-up flights, not flown.
- Not tried: another quad, another GPS or lens, other Betaflight versions, the Lite+
  and the P1 Air, other goggles.

## Still the same for every quad

What the recorded flights could not tell apart, so it is not learned:

| | Value | Where | When wrong |
|---|---|---|---|
| The GPS's delay | 60 ms from the air unit's stamp (an M10) | `PoseConfig::gps_delay_exact_s` | the gates run ahead of or behind the quad: 1 m at 36 km/h for each 100 ms |
| Drag | 0.43 /s | `thrust_drag` | north from the lean a few degrees off, until the picture's direction of travel corrects it |
| How much the filter trusts each sensor | | `ekf_*`, `stand_*` | more wobble, or slower to follow |

A recording of a quad the gates sit wrong on (`.kar`, and its DVR) is what it takes to
do better: `tools/ar_overlay` draws the one onto the other.

## Betaflight's gyro instead of the camera's

On an air unit without a camera IMU, `ar/fc_gyro` turns Betaflight's gyro into the
camera's axes by the mount learned. Tried on the Ascent Lite's flights, its camera's
gyro left out and kept as the reference, at 50 answers a second (it now asks for 75):

- between two pictures 0.1 s apart, 0.12 to 0.18 degrees off (median);
- the pose it gives, against the one with the camera's gyro: level within 1.3 to 1.7
  degrees and north within 0.6 to 1.2 (median; 2.5 to 4.6 and 4 to 11 at worst, 95 %),
  place within 0.2 m (0.4 to 0.7 m); the same laps counted.

So gates sit a little off and wobble more, most in fast turns and after a tumble.
Correcting it by the turns seen in the picture did not make it better, so that is not done.
