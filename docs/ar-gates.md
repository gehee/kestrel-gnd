# AR gates and games: how they work

For whoever works on them. To set a quad up and fly, see fpvOS's `docs/AR.md`; to make a game, `modkit/`.

AR Gates (Up on the live picture) draws race gates into the picture, anchored to the world by the
flight controller's GPS, and times laps through them. It is off by
default. The core is `ar/` (no HUD in it); the VRX Pro draws it in its OpenGL
HUD (`hud/osd_ar.cpp`, `hud/ar_vision.cpp`).

## Turning it on: Up, and Up again

On the live picture, the menu closed and the quad disarmed, by the goggles' buttons or the radio's keys:

1. **Up** turns AR on, with the game and extras that were last chosen, and a **strip** comes up at
   the bottom, between the canopy's two blades and cut along their slant: what is on; how the quad knows where it is (GPS and its satellites, or
   VISION ONLY); READY, or in amber what is missing (NO FLIGHT CONTROLLER DATA; LEAVE STILL 2 S, THEN ARM).
   What the buttons do is on a second line for its first 8 s. Its outline is the colour of the blades'
   rails: slate disarmed, and arming draws the accent in from its ends as it does along them.
2. **Up again** raises the **panel**: ten cards - Disabled (no game; nothing but its card says so), AR Gates, Pop-up Gates, Coin Run,
   Freestyle Playground, Air Race, Bando, Snake, Worlds, Lockdown, then the pilot's mods - over a row of settings: Home Point, Ceiling, Mini-Map, Signal Map, and
   All Settings. Without a GPS that row is Room Size, Sounds, Gyro and All Settings. The arrows move, OK chooses a game (that turns the
   last one off), or steps a setting to its next value. Greyed: no use as things are; a game that
   needs a GPS is greyed on a quad without one, says NEEDS GPS and cannot be chosen.
3. **Down** past the last row, **Back**, or OK on the game that is on: back to the strip. **Down or
   Back** on the strip: AR off, all of it. What was chosen is kept for the next Up, and over a restart
   (`ar_on`). Each step takes a press of its own; a held button goes no further.

- **On every card, what the quad still lacks for it,** before you choose: READY; amber for what
  comes by itself (CHECKING, WAITING FOR GPS and the satellites so far, LEARNS THE QUAD FIRST: it is
  learned in the first minutes of flight); an outline for what is to be put right (NEEDS GPS, NEEDS A
  COURSE, NO FLIGHT CONTROLLER DATA, UPDATE THE AIR UNIT). READY says nothing of where you fly.
- **The best** of the game that is on is on its card. AR Gates' is the course's, Coin Run's the
  place's; the others last until the game or the goggles are turned off.
- **AR's own options, whatever the game** (All Settings, and the row under the cards): Room Size, Play Area, Delete Area,
  Ceiling Height, Sounds, Gyro, Barometer, Quad Check; Signal Map, Home Point, Mini-map, Ceiling. A game reads the
  play area, the room and the height limit and cannot change them.
- **Each game's own options** are on a page of its own. OK on a game turns it on, as before; its card then says
  OK: OPTIONS, and OK again opens the page out of the card: a row for each option, Up and Down to move, Left and
  Right to change, kept at once, BACK TO DEFAULTS at the end, Back to the games. A game with no options has no
  page. AR Gates: Course, Course Number, AR Courses, Ghost Quad, Ghost Lines, Pace Rabbit. Air Race: Race Level, Gate Distance. Lockdown: Fire. Worlds: World, and then the world's own: Art Style for the island, Canyon for the canyon.
  The page is drawn from the game's mod (`"settings"` in its `mod.json`), the same for a game that came with the
  goggles and for one the pilot put on; what is chosen is kept for each game by itself, in a file of its own on the recordings partition (`fpvos/mod-settings/<mod id>.conf`, beside the mods in `fpvos/mods`; an update of fpvOS does not touch either), and in the goggles' settings file for while there is no such partition (`mod_<mod id>_<option id>`,
  and for the options that were settings before, under the key they had). Not while armed: arming closes the panel.
- **The pilot's mods** (fpvOS ModKit, `modkit/README.md`): a mod that is an AR game is a card after the others, in
  more rows that scroll. Mods lists every mod on the goggles by kind, to take one off; one of a kind this fpvOS does
  not use yet (a theme) is listed there with the reason and is not a card. They are kept in `fpvos/mods` on the SD
  card; the ones an older fpvOS kept in `ar-mods` are moved there by the goggles.
- **In the air** the strip goes 4 s after the arming, and is back for 8 s when something new is wrong
  (a need not met, lost track), and on the ground. With no quad linked it only shows for 8 s after a key.
- **Armed, the arrows are the game's:** Down restarts the race or the game, Up drops a gate while a
  course is recorded. **While a play area is made** Up and Down are its corners', armed or not, so
  **OK** raises the panel instead, on Play Area, to finish it (Delete Area in All Settings cancels it).
- **On the main screen, live or idle.** With no picture the strip and the panel come up over the idle screen in the same way, so a game can be
  chosen before the quad is powered; not in the gallery. AR's settings are on the Companion's AR page too.
- Up and Down do nothing of this in ANALOG, and nothing at all on receivers without AR.
- While it is on and the quad disarmed, the air unit asks the flight controller as often as for a game, to know all this.

## What it needs

### Goggles

- **A VRX Pro.** Up brings AR on only where the receiver offers it
  (`HudCaps::ar_gates`); the AR9311 receivers' build has none of it (`KESTREL_AR`).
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
- **A GPS**, 4 fixes a second or more. (Pop-up Gates does without one, and without a
  barometer: see "Without a GPS" below.) A 10 Hz M10 is best. Put the HUD's
  GPS satellites figure in a spot (HUD layout): red under 8 or with no fix (not
  enough to take off), amber under 14 (enough to fly, not for the gates), plain
  from 14.
- **A barometer**, for height. The GPS's altitude is used only with
  `ar_baro` off: it drifted 23 m over a flight on an older receiver.
- **A compass is optional.** Without one, north comes from the course flown, from
  how the quad leans against its velocity's change, and from the direction of
  travel seen in the picture; until then the gates are not drawn (NO HEADING YET:
  FLY FORWARD A FEW SECONDS). What a compass says is not believed either, until the
  way flown bears it out: see "The heading at take-off" below. (One test quad's read
  180 degrees off at take-off: check its alignment and calibration in Betaflight, or
  turn it off.)
- **A button on Betaflight's USER1 mode**, to record courses, fly round a play area and
  have a game's targets put up anew: see "USER1: the course button" below.

## Learning a quad

Four things differ from quad to quad and are learned from flying it (`ar/calib`):

| | From | Known after |
|---|---|---|
| What Betaflight's accelerometer reads at 1 g | sitting still | a second or two |
| How the camera sits on the quad: tilt, and a few degrees of yaw and roll | the camera's gyro against Betaflight's; without a camera gyro, the picture's turns against it | some turns |
| How wide the lens sees | the air unit's camera (`known_lens`): 127 degrees with a CV2004 (Ascent Lite), 134 with an OS02K10 (Ascent Lite+, Nexus X5, or a GT Pro 4W fitted with one). The Lite+'s own has not been measured in flight yet. An air unit that does not say its sensor goes by its model. With any other camera, the width at which the world swims least in the picture as it turns | at once; learned, half a minute of turning |
| How often the GPS makes a fix | the fixes | a few seconds flying |

The first flight of a quad shows LEARNING THIS QUAD with how far along it is: fly
and turn normally for half a minute to a minute. No gates are drawn and no laps count until
it is done; then QUAD LEARNED, and the race is on. What was learned is kept in a file
for each air unit (`ar_quads_dir`, `/etc/kestrel/ar_quads/<its address>.txt`), so the
next flight starts with it. It goes on being checked: a camera tilted differently
since is corrected in flight once it is over 2 degrees off, a learned lens over 4 %, and
smaller differences at landing. On the ground a lens that is known is left as it is: a quad
carried back from its landing says it wrong. Only one never known is learned there, by hand. Delete the file to have the quad learned from nothing.

### A quad's own settings, and the Companion's AR page

The fpvOS Companion's Configuration has an **AR** page (`hud/ar_settings`): the settings below, and for each
air unit flown with AR what was learned of it, LEARN AGAIN (its file deleted), and settings of its own. They
are in a second file beside the learned one, `<its address>.own`; with none, or nothing set in it, all is as
without it, and a file from older goggles is read as it was. Changed while the quad is linked, they are taken at
once, or once it is disarmed.

| For one quad | Takes | |
|---|---|---|
| Lens width | 70 to 190 degrees, or as known or learned | goes before `ar_fov_deg`, the known lens and the learned one, which the learned file keeps |
| GPS delay | M10 (60 ms), M8, or 20 to 200 ms | `PoseConfig::gps_delay_exact_s` for this quad; where the air unit does not stamp the answers, 20 ms more, as ever |
| Camera tilt | 0 to 70 degrees, or as learned | with it the camera counts as known |
| GPS rate | 5, 8, 10, 15, 18, 20, 25 a second, faster than it is asked, or as learned | under 5 there is no AR (GPS TOO SLOW), so none is offered |
| Fine tuning: camera turned sideways, camera leaning | 10 degrees either way, or as learned | right is above 0 |
| Fine tuning: accelerometer scale | 256, 512, 1024, 2048, 4096, or as learned | counts at 1 g |
| Fine tuning: Betaflight delay | 0 to 60 ms, 10 by default | `PoseConfig::fc_delay_exact_s`: its attitude and height only; the time of its gyro and accelerometer the tracker finds itself |

What is set goes over what was learned (`ar::Given`, `ar/calib`): it is used in place of it, it counts as known,
so that a quad that never finishes learning can be started on, and the learning goes on underneath. The quad's
file keeps what was learned, and is what it goes back to. The tracker (`ar/vio`) starts from these and still
corrects the camera's angles, the lens and the timing by a little in flight: they are for a start that is too far
off, not to fight it. A recording has what was used (`L`, `LG`, `LF`).

**No M8 has been measured.** Its choice starts from the M10's 60 ms. ArduPilot takes 120 ms for either
(`AP_GPS_UBLOX::get_lag`: the M8's "based on flight logs", the newer ones' not verified), counted from another
moment than ours. A study of public PX4 logs has the M8 later than the M9, by an amount that changes with PX4's
version, and no figure for the M10. Neither gives a difference to put here. To adjust it: fly straight and
fast past something the gate stands beside. The gate slid ahead, the way you fly, means the fixes are older than set: raise it.

| For all | Default | Takes |
|---|---|---|
| `ar_area_m` | 120 m | 60 to 300 |
| `ar_air_race_level` | easy | medium, hard |
| `ar_race_gap_pct` | 100 % of the level's own | 70 to 160; for the gates put up from then on |
| `ar_room_m` | 0, not set | 4 to 30 m; -1, outdoors. For quads without a GPS |
| `ar_ceiling_m` | 0, by country | 30 to 150 m |
| `ar_glow_alpha` | 50 % | 20 to 100 |
| `ar_walls_pct` | 100 % of what Bando's, Floating Island's and Sky Canyon's walls cover | 50 to 140, never over 95 % of the picture |
| `ar_canyon_no` | 0, another at each flight | 1 to 999: the canyon's number in Worlds, the same one at every take-off |
| `ar_sounds` | medium | off, low, high ("Sounds" below) |
| `ar_gyro` | auto | camera, Betaflight |
| `ar_together`, `ar_vision` | on | off |
| `ar_ground_hz` | 30 | off, 15, 20 |
| `ar_baro` | on | off: heights from the GPS alone, to see what the barometer is good for; from the next arming |
| `ar_ground_plane`, `ar_record` | on | off, from the goggles' next start |

To add one: a line in `hud/ar_settings.cpp`'s `kItems`. The page draws what the goggles describe, so the Companion needs
no change; if it is not read each frame, take it up in `take_live` (`hud/osd_ar.cpp`) or say `restart`. How much the
tracker trusts each sensor is not there, nor anything of where the quad flies. The path is
`ui/remote_config.hpp`'s, as the HUD layout's: the updater carries the text, and the goggles check every value.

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
| LEAVE THE QUAD STILL FOR 2 SECONDS, THEN ARM | without a GPS: it was armed before it had stood still |
| LOST TRACK OF WHERE IT IS: LAND, THEN ARM AGAIN | without a GPS: no picture for long, or nothing in it to follow |

Without a course out it is said only on the ground.

### The heading at take-off

The heading a flight begins with is only a guess: a compass near a quad's motors and battery can be
anything off, and drawn by it the gates swung round for a quarter of a minute. So nothing is drawn by it
(NO HEADING YET: FLY FORWARD A FEW SECONDS; with only home, the map or the ceiling on, on a plate of
its own). The tracker follows the way flown by the picture and the gyro, which is right in shape
whichever way it is turned, keeps its distances right by the GPS's speed, and lays it on the way the GPS
went. The angle between the two is how far off the heading was. Once that is known to 5 degrees it is put
right in one go, and the gates come up where they belong. That took 4 seconds of flying in a made-up
flight; hovering tells it nothing, so hover first and it takes that much longer.

Landed and armed again the heading is still known, by the camera's gyro (under 0.1 degrees in 10 s on the
ground), for 10 minutes: the gates are there at once. Not after the air unit was off or its samples were
missed; and for a minute only when the gyro is the flight controller's.

INACCURATE HEADING: FLY A BIT TO SETTLE IT is said in the air, whatever is on: the heading was
wrong for all that, and the GPS and the picture are putting it right, so everything drawn turns in the
picture meanwhile. It goes 3 seconds after
the turning stops.

## USER1: the course button

One button on the radio. What it does goes by what is on, the first of these that is:

| | A short press | Held 2 s |
|---|---|---|
| A play area being made | a corner where the quad is | the area is done |
| AR Gates, a course being recorded | a gate where the quad is | the course is finished |
| AR Gates, racing a recorded course | nothing | nothing |
| AR Gates, racing a made course | nothing | its gates are hidden; held again, shown |
| Lockdown, with its option Fire on USER1 | a shot, as it goes down | fires for as long as it is held |
| Freestyle Playground | its stations put up anew, somewhere else | after 1 s: the next height |
| Any other game | its targets put up anew, somewhere else | a mod's things hidden, and shown again |
| None of them | nothing | nothing |

A press counts when the button is let go, so that a hold is never also a press. As Lockdown's trigger it counts at once,
and nothing is put up anew with it: with the menu closed, **Down** starts Lockdown again. Making a play area or
recording a course has the button first, whatever Lockdown's Fire says.

**How late it is.** The button comes through Betaflight, which the air unit asks 14 times a second (10 for a camera without a
gyro). So the goggles see a press about 0.1 s after it: 0.05 to 0.13 s, worked out from the code and not measured. A tap
shorter than 0.1 s can be missed, and taps quicker than about 5 a second run together: hold it instead.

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

## Quad Check

**AR panel > ALL SETTINGS > QUAD CHECK** lists what AR needs from the quad, a line each: OK, or what to put right,
with the line to type in Betaflight's CLI. It only reads: nothing on the quad is changed from the goggles.
At the end of the row under the games the same in short: AR READY, READY SO FAR (something not measured yet), NO GPS
(only the games without one), or how many things there are to fix.

| Line | What it goes by |
|---|---|
| Air unit | whether it sends the flight controller's answers with the video |
| Betaflight | its firmware's name, and that it answers |
| Answer speed | how often its gyro comes. Under 30 a second: `set serial_update_rate_hz = 1000` (F405 boards often need it) |
| Accelerometer, barometer, GPS | what Betaflight says it has found |
| GPS speed | measured in the air, in the first minute, and kept for that quad: Betaflight does not tell what it is set to. Under 4 Hz: `set gps_update_rate_hz = 10` |
| Satellites | 6 or more, with a fix |
| USER1 button | USER1 is among Betaflight's modes, which it is only with a 40 in `pinio_box` |
| USER1 switch | it has a range in the Modes tab. ON NOW while it is pressed |

It cannot tell whether a place in `pinio_box` also switches the camera's or the VTX's power on that board.

## Racing

- **A course:** AR panel > AR Courses > RECORD NEW COURSE, then fly it. Each USER1 press drops
  a gate where the aircraft is; held 2 s, the course is finished, its gates turned
  to face along it. While a course is being raced a press does nothing. Courses are kept by place (`ar_courses_dir`), each with its
  best lap; the page lists the courses near you.
- **A course from the computer:** the fpvOS Companion's Map Editor sends one over USB, and opens or deletes
  the ones here (`hud/ar_courses_page.hpp`). Every line is checked, and one that is wrong refuses all of it.
  Nothing is changed while the aircraft is armed or a course is being recorded. A best lap stays with a course
  for as long as its gates are the same; one that comes with a sent file is not taken. The Companion's own
  comment lines (`# takeoff`, `# class`) are kept through a new best lap.
- **The race:** a pass is the gate's plane crossed within a margin, with streaks
  across the picture. Laps from gate 1, the delta to the best, the lap counter top
  right, and the flight's summary (best, average, last) for 15 s after landing.
  Armed, the menu closed, Down sends you back to gate 1. A lap is at least 2 s; with one gate,
  the quad has to leave it before the next pass counts. The video out for up to 10 s
  does not end the lap.
- **On a slope:** once the goggles have found the ground (see "How the gates are placed"), a gate stands as high
  over the ground as it was dropped, not over the take-off. That is kept with the course, so it holds from
  another take-off spot too. Courses recorded before that stay at their height over the take-off, and are only
  lifted where their bottom would be in the ground. A gate is put there while it is out of the picture and more
  than 15 m away, never while you look or fly at it.
- **The recording:** every input goes to a `.kar` file beside the DVR (`ar_record`,
  on by default; only on the recordings partition, 200 MB a file at most), for `tools/ar_replay` and `tools/ar_overlay`, which draws a
  flight's gates onto its DVR. Its `# clock` lines give its time and the goggles' running clock at
  one picture: the log's `[seconds]`, `.frames.csv` and the DVR's `clock` pairs are on that clock too. Places in it are in metres from the first fix. Recordings
  made before this version also hold the GPS answers as they came (their `S` lines, command 106),
  **with the latitude and longitude of the flight**: do not pass those on.

### Courses the goggles make

AR Gates > **Course**: RECORDED (the pilot's own, as above; the default), or EASY, MEDIUM or HARD: a course of gates the
mod makes (`mods2/ar-gates/maker.luau`, `elements.luau`) and races (`levels.luau`). **Course Number**, 1 to 50, is
another course. Not flown yet: only made-up quads have been round them.

| | Gates | What is in it | Tightest turn it asks for |
|---|---|---|---|
| EASY | 8 m across | wide turns of 60 to 100 degrees, steps of 3.5 m up and down, straights | 15 m radius |
| MEDIUM | 7 m | slalom of four gates, hairpin, 10 m climb, 10 m dive, turns | 11 m |
| HARD | 6 m | **power loop** (through a gate, up and over it, through the one on top, and the first again), **split-S** (a high gate, half a roll, half a loop down to the gate 16 m below), **dive gate** (over the top and straight down through a level gate), and two of: ladder of three gates, tight slalom, tight hairpin | 9 m between figures; 7 to 9 m in them |

- **The figures are those of real race tracks,** the courses are not: no layout is copied. A gate is larger than a real
  one (1.5 to 2 m), as the GPS is some metres off, and all is spaced to match.
- **What is asked next:** the line runs along the way as it is meant to be flown, loops too, 95 m ahead. Under the title:
  GATE 4/12, how far, and the figure the gate is part of, with the one after it: TURN, THEN SPLIT-S.
- **A gate counts from its front only,** within 1.5 m of its rim. A missed one: the line comes round to before it.
- **Where it stands.** On open ground a number is the same course for everybody, ahead of the first take-off, in the
  way the quad looked then: 150 m wide, from 12 to 100 m out. In a play area it is made for that area, clear of its edge.
  It is under the ceiling, not over the pilot, and its lowest gates are 8 m up (14 m for the figures that end low).
- In a small play area some of a level's figures find no room and are left out (at 100 x 60 m mostly the slalom and the dive gate).
- **Too small an area** gives a smaller course, and then NO ROOM FOR HARD 3. 100 x 60 m is enough for every level,
  70 x 50 m only for some HARD numbers.
- **It comes up** right after the first take-off on open ground (those 150 are ready made, `open.luau`; a change of the
  maker or its elements needs `ar_gates_levels_test bake > mods2/ar-gates/open.luau`), in a play area or under a low
  ceiling when it is made, some seconds later. It is kept with the field (30 courses, the newest): the same
  one stands there the next flight, and after the goggles were off. So does its best lap, with the way it went, for
  Ghost Quad and Pace Rabbit.
- **Distance from the take-off** is kept to: under 115 m the course is made smaller, and with too little of it there is
  NO ROOM FOR HARD 3.
- **Take off from where you did the first time.** From less than 9 m beside its way (right under it), or so far from the
  first spot that some of it is past that distance (15 m or more behind), another copy is put up
  ahead of the new spot, with no best yet; from the old spot the old one is back.
- The pilot's recorded course stays selected, and is back with RECORDED. While a made one is out nothing is counted on
  it, and USER1 records nothing.
- **It cannot see trees, wires or people.** A play area is how to say where it may go.

## Which gyro turns the view

AR panel > Gyro (`ar_gyro`):

- **AUTO** (0): the camera's, on an air unit whose camera has one; else Betaflight's, asked 50 to 75 times a
  second.
- **CAMERA** (1): the same choice, but the tile says HAS NONE where Betaflight's is used instead.
- **BETAFLIGHT** (2): Betaflight's, also where the camera has one. The tile says NOT SENT, and the camera's is
  used, where the air unit does not send its answers with the video.

Choose before you arm: a change has the view found anew. The log says "turning by the ... gyro", and a
recording's `T` lines say which it was. The tracker that finds the place from the pictures goes by Betaflight's
gyro and accelerometer whichever is chosen.

The two can be held against each other on one flight, whichever it was flown with:

    ar_ahead --kar flight.kar --gyro camera
    ar_ahead --kar flight.kar --gyro fc

It says how far what is drawn is from where it should be, and how much that changes from frame to frame (what
is seen as shaking), in 1080p pixels. It needs the camera's samples in the recording (`ar_record_imu`), and
its hindsight goes by them, which favours the camera's gyro a little. On the flights of 2026-12-26:

| | camera | Betaflight |
|---|---|---|
| 18:53, off, median / worst tenth | 3.13 / 7.52 | 3.30 / 7.98 |
| 18:53, shake | 0.97 / 3.32 | 1.39 / 4.69 |
| 20:48, off | 2.97 / 11.03 | 3.25 / 11.79 |
| 20:48, shake | 1.16 / 3.39 | 1.48 / 4.68 |

`ar_replay --gyro camera|fc` plays the race and draws the pictures the same way.

## Signal Map

AR panel > Signal Map hangs small dots in the air over the whole field: green, amber or red
for how the video link was there, grey where that has not been measured. It
works with AR Gates on or off, needs all that they need (above), and is off by default.

- **The colours are the HUD's link warning** (the screen's edge and the VIDEO track, by
  `gnd::link_range`), as it was where the quad was: where the edge flashed amber the dots
  are amber; where it flashed red, or the picture froze, red; no warning, green. A flash
  counts however short it was. Flown again without one, the place is green again. In the
  first seconds of a link, when the screen does not warn yet, the map does not either.
- **Green, amber and red mean measured here**: within about 6 m of where the quad has
  flown, on this flight or one kept. **Grey dots have no data**: past 9 m, with a short
  blend between. Grey says nothing of the link there, good or bad.
- **The first dots** come after a few places flown 15 m or more from the pilot, once the
  quad is learned, the grey ones with them: before that there are none, as grey alone
  would only be in the way. The pilot is taken to stand where the quad first took off.
- **The link lost** marks the place red until it is flown again.
- **Kept** after landing, for each quad and place (within 20 m), in `ar_signal_dir`
  (`/etc/kestrel/ar_signal`, the newest 20). Delete a file to start that one again.
  **These files hold the pilot's latitude and longitude**: do not pass them on.
- A place is one figure whatever way the quad was turned.
- In a `.kar` it is the `Y` lines. `ar_replay --signal` draws the dots, from a made-up
  link where the recording has none.

## Home Point

AR panel > Home Point marks where Betaflight has home: a ring on the ground, a post of light
12 m high over it, and HOME with the distance along the ground. Out of the picture, an
arrow points to it from inside the edge. It works with AR Gates and Signal Map on or off,
needs all that they need (above), and is off by default. It has not been flown yet.

- **It is Betaflight's home**, the one GPS Rescue flies to: where the quad was last armed,
  or first armed with `gps_set_home_point_once`. If Betaflight's distance and direction
  (MSP_COMP_GPS) go on saying it is elsewhere, for about a second, it is put there.
- **It is as good as the GPS**: a few metres off at worst with a good fix. The height is
  the ground where the quad was armed, set right later where the goggles have found the ground, while it is out
  of the picture.
- **The distance is Betaflight's**, by the GPS. The canopy's distance is another: the
  radio's, from the goggles to the quad.
- **NO RESCUE HOME**, all in amber: Betaflight has no home (armed with too few satellites:
  the 12-07 flight f10, 6 to 9), so GPS Rescue has nowhere to go. The post stands where the
  quad was armed, and the distance is the AR's own. Betaflight does not say it outright: it
  goes on answering 0 m, which shows about a second after the quad is 10 m away. Before that
  a white HOME does not mean that there is one.
- **Nearer than 4 m** it is not drawn, so it is not in the way at take-off.
- `ar_replay --home` draws it from a recording and lists where it was.

## Games: Pop-up Gates, Coin Run, Freestyle Playground, Bando, Air Race, Snake, Lockdown, Worlds (Floating Island, Sky Canyon)

The games that need no course. They need all that the gates need (above), work with AR
Gates off, and are off by default. **They are new: some have had few flights or none, and say so below.**

**The goggles cannot see trees, wires, buildings or people.** They put targets where the
quad's position says there is air, not where they have seen that it is clear. Fly them over
an open field you know, with a spotter, and leave a target you do not like the look of.

- **One at a time.** AR Gates and the games each want the quad somewhere else, so turning
  one on turns the others off. The extras go with all of them, and with nothing else on.
- **Where targets go:** inside the play area if there is one here (see "Play Area" below).
  Otherwise within 120 m of the take-off (`ar_area_m`). Either way no edge lower than 3 m or
  higher than 60 m over it, and 5 m or more under the height limit when one is known or set,
  the Ceiling on or off. Where the quad has already flown is preferred. Heights are over
  the take-off, and over the ground where the goggles have found it higher than that (Freestyle Playground
  is lifted as a whole). Where it is lower, they stay over the take-off. Until it is found, the ground
  on a slope may be nearer than that.
- **Down**, armed and the menu closed, starts the game again.
- **USER1, a short press,** puts the targets up anew, somewhere else, for when one stands
  where you do not want it. The run and its score start over; the best stays. In Coin Run the
  best goes too, as it was the best over those coins, and without a play area it takes a second
  press within 4 s, as new coins then have to be flown round for. The old coins are only
  forgotten once one of the new ones is taken.

| | |
|---|---|
| **Pop-up Gates** | One gate at a time, 40 to 80 m ahead, with an arrow to it when it is out of the picture and a bar for the time left. Through it, the next comes. A gate is worth as many points as there are in a row, 5 at most; the time gets shorter with the streak. |
| **Coin Run** | 20 coins in any order against the clock, taken within 3 m; the nearest five are bright. The first time at a place, fly round: they are left where the quad flies, up to 4 m higher. Down twice within 4 s sets new ones. |
| **Freestyle Playground** | Three stations up at once, 28 m or more apart, flown in any order for one score: a dive tower, a trick box and a loop gate. Its levels MEDIUM and HARD add structures to fly through. See below. |
| **Bando** | A building of light to fly into: windows, blown-out bays, holes in its floors and roof, one gap lit at a time. See below. |
| **Air Race** | Twelve gates, each to be flown through as it shows: level, banked 45 or 90 degrees, backward or upside down. The nearer to it, the more points. See below. |
| **Snake** | Three pellets in the air, taken within 3 m. The way you flew stays behind you as a snake's body, 15 m longer with each pellet. Fly into it and the run is over; over or under it is fair. The score is the pellets of one run. See below. |
| **Floating Island** | An island of stone hanging in the air, up to 76 m across, with two to four tunnels through it, one entrance lit at a time. In there and out at the other end scores. See below. |
| **Lockdown** | Security machines come up around the quad in waves. Turn to face one and the gun fires by itself. Made for a room, without a GPS; with a GPS all of it is nine times as large and as far away. See below. |
| **Sky Canyon** | Floating land all about the take-off, with a river out of the sky winding through it between high walls, under arches and through caves and tunnels. A run down it against the clock, or just fly. See below. |

### Worlds

**Floating Island** and **Sky Canyon** are one card, Worlds, and its option **World** says which is flown: ISLAND, CANYON,
or SURPRISE ME, one of the two each time the quad arms. The page shows only the options of the world chosen. Each keeps its own rules and its
own bests, as when it was a game of its own. Kept as `ar_sky_rock` (Worlds is on) and `mod_worlds_world` (0 to 2). A settings file with
`ar_canyon` on is read as Worlds with that world.

### Freestyle Playground

- **Height**, on its page: how high the tower's top ring is, 30, 40, 50 or 60 m; 50 if you never chose. All of it goes
  up by the same: tower, floor, box and gate. The higher, the more air under a mistake.

  | Height | Tower's rings | Its floor | Box, from and to | Gate's lower edge |
  |---|---|---|---|---|
  | 30 m | 30, 24, 18, 12 m | 7 m | 14 to 26 m | 10 m |
  | 40 m | 40, 34, 28, 22 m | 17 m | 24 to 36 m | 20 m |
  | **50 m** | 50, 44, 38, 32 m | 27 m | 34 to 46 m | 30 m |
  | 60 m | 60, 54, 48, 42 m | 37 m | 44 to 56 m | 40 m |

  - Why 50: with the throttle off from 3 m over the top ring, a quad is at about 20 m/s in the last one, and needs some
    24 m to be level again (half a second to start, then 1.5 g). From 22 m that ends in the ground, from 32 m 8 m over it.
    Worked out, not flown.
  - **In flight, hold USER1 for 1 s:** the next height, and after 60 m 30 again. The stations stay where they are and stand higher or
    lower at once; the score goes on, a dive or a loop begun does not. It is kept for the next flights, until Height is
    changed on the page, which goes on showing what was chosen there. A shorter press puts all of it somewhere else, as in every game. Held for 5 s
    (in the other games 2 s) the goggles hide the game's things.
  - **Under a lower ceiling** all of it goes up only as far as there is room for: the top ring stays 5 m under the limit. USER1 passes
    over heights that would be the same.
  - Points are the same at every height, and there is one best for all of them (each level has its own). A dive has to end over the floor, wherever that is.
  - Another height chosen on the ground is there at the next take-off. While you are under the floor of a raised one, the
    HUD says CLIMB TO 50 M: near it, it may all be over the picture.
- **The dive tower:** four flat rings 6 m apart, 30 m or more from the take-off, dived from
  the top. Points for speed and for the middle of the rings. The floor is marked 5 m under the last, and PULL OUT
  comes before it. Under a limit of less than 31 m it has three rings, under 25 m they stand closer; too low, and there is none.
- **The trick box:** a cube 12 m wide, and in it a quad of light that flies
  the move it asks for, named over it. Any trick read with the quad in the box (or out of it by 2 m)
  scores the Trick Score's points for it; the one asked for scores twice, and then another is asked
  for: easy ones first, never the same twice running. Under a low ceiling the box is smaller, down to
  8 m; with its foot under 8 m it asks for no split-S, power loop or matty flip. In Angle mode it asks
  for yaw spins alone. The tricks are read whatever HUD > Trick Score is set to, and the HUD's own
  score is not changed by the box.
- **The loop gate:** a ring 6 m wide, with the loop drawn over it. Through it, back over its
  top (no more than 12 m to a side) and through it again the same way, within 6 s: 300 points less 40
  a second, all of them through the middle both times, half at the edge, 60 at least. Either way
  through. Straight into another loop counts again. It needs 10 m over it under the ceiling, or it
  is not put up.
- **One score:** a station scored within 12 s of another one counts double, the next three times, at HARD up to five times.
  The flight's total and its dives, tricks and loops are said after landing; the best flight is on
  the card until the game or the goggles are turned off.
- The mini-map marks every station. The arrow to the tower shows only during a dive.
- **Level** (its own page): EASY as it comes, MEDIUM or HARD, each with its own best. Nothing has to be earned: all three are there from the start.

  | Level | Stations | The box asks for | Past an opening's edge | Chain |
  | --- | --- | --- | --- | --- |
  | EASY | the three above | easy moves | | x3 |
  | MEDIUM | and a chimney and a crane | harder ones too | 1.5 m still counts | x3 |
  | HARD | and a block, a bridge and a corkscrew | any | 0.8 m still counts | x5 |

- **The structures** each have lines to fly: openings in their order, each the way it is asked, in so many seconds. All the points
  through the middles, half at the edges. The next opening is lit, and the HUD says what comes next.

  | Structure | Line | Points | Within |
  | --- | --- | --- | --- |
  | Chimney | CHIMNEY DIVE: in at the top, down it, out at a window | 400 | 8 s |
  | | UP THE CHIMNEY: in at a window, up and out at the top | 500 | 8 s |
  | Crane | CRANE LOOP: through the frame on its hook, back over the arm, through the frame again | 350 | 8 s |
  | | ROUND THE MAST: through the frame, back on the other side of the mast, through the frame again | 250 | 8 s |
  | Block | SHAFT DROP: down the shaft through three floors, out at any side of the lowest storey | 450 | 8 s |
  | | CUT THROUGH: in at the front and out at the back of the middle storey, or the other way | 200 | 4 s |
  | Bridge | BOTH WINDOWS: through one window of the pylon and back through the other | 350 | 8 s |
  | | ROUND THE DECK: under it, back over it, under it again, on either side of the pylon | 300 | 7 s |
  | Corkscrew | down through eight hoops round a mast, from the top | 600 | 25 s |

  - They are as high as the dive tower and go up with HEIGHT and USER1; their legs, shaft or mast go down to the ground whatever the height.
  - They are not walls: flying through one costs nothing, only a line not flown through its openings is none. Within 16 m they turn
    see-through, down to 28 %, so that what is really there can be seen.
  - They stand 30 m and more from the take-off, clear of each other, and with their openings across the line from it. What there is no
    room for is left out, and the HUD says so at first: NO ROOM HERE FOR. Under a limit of less than 31 m there is none of them.
  - From 55 m on each is drawn from a lighter shape without pictures. All of HARD in one picture: 28,600 of the 30,000
    triangles there may be, at the most, in 64 made-up flights. How long the VRX Pro takes for that has not been measured.
- The trick box, the loop gate and the structures have not been flown: only tested with made-up flights.
- No height over 20 m, no tower of four rings and no USER1 for the height has been flown.

### Bando

A building drawn over the picture, the way an abandoned one is flown: its walls and floors are
dark, with a little of the picture left in them, and what is open in them is left clear.

- **Its size:** bays 8 m wide, storeys 7 m high. Five bays by three and three storeys (40 x 24 x
  21 m) where there is room; four by three or three by two in a small play area; two storeys or
  one under a low ceiling. Its front is turned to the take-off, its nearest corner 30 m or more
  from it.
- **It stands on the ground:** its lowest floor is 4 m over it (1 m over the least the field asks
  for, higher over ground known to be higher), and under that floor its walls go down to the
  ground closed all round, with a bright line where they meet it. Nothing in it asks for flying
  lower than that floor: there is no gap in the closed foot, and flying through that is flying
  through a wall.
- **On a slope** the floors stay level and the foot follows the ground (the plane of "How the
  gates are placed"). Where that is not known the foot is as high as the take-off. The walls go on 1 m into the ground and fade over another, for
  when the ground is lower than thought.
- **The ground is mostly found after the building is up**, as it is only told from within 60 m. The foot then moves to it at
  0.1 to 0.6 m a second, the slower the nearer the quad is, so that it is not seen to; at once when all of the building is
  behind the camera and some 15 m away. The floors stay, unless the ground turns out to be so high that they are too near to it:
  then the building goes up, but only while it is behind the camera, and as far as the ceiling lets it.
  Until then no gap whose storey starts less than 3 m over the ground is lit; with none left it says TOO NEAR THE GROUND HERE.
- **How dark:** a wall between the pilot and the building covers 62 % of the picture and one behind it 38 %, a floor 24 %;
  over the last 12 m to it these go over to 55 % for every wall and 42 % for every floor, as from inside. What is open covers
  nothing. It is drawn from the back to the front, so the near walls also dim the far ones' lines. Never more than two walls,
  or one and the floors, are over one another: through two walls a fifth of the picture is left or more, and through all there can be
  (from just over the roof straight down through three floors) 9 %. The lit gap comes last, over all of it.
- **Gaps:** windows 6 m wide and 4.5 m high, whole bays blown out, a hole in the roof and in
  every floor under it one over the other (the shaft), a skylight and a floor fallen in
  elsewhere. Every wall has a gap on every storey. Columns stand inside; they are not checked.
- **The lit gap** (in the accent colour, with an arrow to it when it is out of the picture):
  100 points, and another is lit, in another wall where there is one. The next within 15 s
  counts twice, then three times, up to five.
- **Any other gap:** 25 points; the same one again within 3 s, nothing.
- **The shaft dive:** down through the roof's hole and every floor's under it within 8 s: 250
  points more. PULL OUT is said when the quad falls too fast to level out over the lowest floor.
- **Through a wall, a floor or the roof:** no points, the bay flashes amber and the chain is
  over. A pass within 1.5 m of a gap's bay counts as the gap: the GPS is not exact.
- The flight's total, gaps, dives and walls are said after landing; the best flight is on the
  card until the game or the goggles are turned off.
- Not indoors. Like the other games it cannot see trees, wires or people, and the building is
  as far off its true place as the GPS is: 2 to 4 m in the flights measured.
- Flown once, floating and paler (2026-12-27). On the ground and dark it is not flown yet: made-up flights and recordings only. How much its walls cost the VRX Pro to draw
  (they cover the whole picture from inside) has not been measured on one.

**The tower's floor is only as good as the height**, which was 1.2 to 1.4 m off in the
flights measured (0.7 to 1.0 since, in replays), and counts from the take-off, or from the ground where that was
found to be higher: 3 m can be 1.5 m, less where the ground is higher and that was not known yet. Pull out by what you see, not by the ring.

The coins and the best time are kept for each place (within 20 m) in `ar_coins_dir`
(`/etc/kestrel/ar_coins`, the newest 20). **These files hold a latitude and longitude**, as
the signal maps do: do not pass them on. The other games' bests last until the game is
turned off.

### Air Race

The gates are AR Gates' own: the same hoops, 6 m across, hung in the air, with their number and the
racing line. Each also shows:

- **its points,** and in words what it asks for: LEFT 90°, BACKWARD, UPSIDE DOWN;
- **a quad drawn in the hoop as yours is to be,** and an arrow round it from level, or from nose ahead, to
  there; two where either way round will do. Banks and upside down are seen from behind, with the aerial on top.
  Backward is seen from above, up being the way you fly, the nose in colour. Once yours is held
  well enough for all the points the drawing lights up in the accent. In the picture of a quad banked just so,
  the drawing of a bank is level: the picture leans as much as it does.

| Asked for | Points | EASY | MEDIUM | HARD | All of them within | None from |
|---|---|---|---|---|---|---|
| level | 100 | 4 | 3 | 2 | 10° | 45° off |
| 45° left or right | 150 | 8 | 5 | 5 | 10° | 45° |
| 90° left or right | 250 | - | 4 | 3 | 10° | 45° |
| upside down | 400 | - | - | 1 | 10° | 45° |
| backward | 400 | - | - | 1 | 20° | 60° |
| the most of a race | | 1600 | 2050 | 2500 | | |

- **Three levels:** AR panel > Air Race > Race Level (`ar_air_race_level`: 0 EASY, as it comes, 1 MEDIUM, 2 HARD). Twelve gates in each, and a best for each until the game or the goggles are turned
  off. Another level starts another race. `ar_replay --game airrace --level hard` plays one.

- **In between they fall evenly,** in steps of 5. Held to the wrong side is nothing.
- **The sides, the order and the place** are new each time, the first gate level and
  never two of the last three kinds in a row. The course turns next to the side each gate leans to.
- **Backward** goes by where the nose points against the way the quad flies. Leaned over more than 55
  degrees counts against it, so that a flip through is not flying backward. The gate goes out of sight as you
  turn: from 25 m off a small drawing at the top then shows how the nose is, over how it is to be. It is
  wider to hit (3 m of margin, not 1.5), and lined up for beforehand.
- **Upside down,** by a roll to either side or by half a flip: it goes by which way is up.
- **Passed as AR Gates' are:** from the front, 1.5 m of margin but for that one. Where in the hoop does not count. A gate gone
  by beside it, or not reached in 30 s, gives nothing, and the next is on. It is how it is flown that is scored, not the time.
- **Then for 1.6 s:** the points won, the quad as it was over the quad as asked for, and how far off:
  FULL POINTS, 17° SHORT, 12° TOO FAR, 15° OFF LEVEL, WRONG SIDE.
- **At the end, or landed before it,** the score, the gates, the time and the best, and a column for each gate, filled
  as far as its points were won. The next race starts by itself after 8 s.
- **High up:** no hoop lower than 10 m over the take-off, or over the ground where that was found to be higher, less only under a ceiling with no room for it. What a 90
  degree gate costs in height, with nothing holding the quad up, is about 1 m at 8 to 18 m/s (calculated).
- **Upside down costs far more:** 4 m rolled over and back at 800 degrees a second, 6 m at 600, 11 m at 400, with the
  throttle all but shut (calculated); more with it open. So there are 15 m or more under such a gate, and the next is
  lower or as low as any. Where a ceiling leaves no room for that, 45 degrees is asked for instead.
- **Gates so many seconds of flying apart,** at the speed flown (taken as 8 m/s at the least, 14 at the most): 8 s on
  EASY, 6.5 on MEDIUM and 5.5 on HARD, and on MEDIUM 1 s and on HARD 2 s more to and from each of the last three kinds. At 8 m/s
  that is 64 m, 52 to 60, and 44 to 60. It is counted along the way flown, up to 15 % more.
- **In a Play Area** with no room for that ahead the line turns round in it, so the next gate may be nearer as the crow flies
  but takes as long to get to. Then two gates are up at a time and not three, or one where a second would be in the way.
  Only where the area is too small even for that are they closer, as far apart as it allows.
- **Before 2026-12-27** they were 35 to 55 m apart, and in a Play Area as little as 20: in the one flown that day (30 m
  from its middle to its nearest edge) 13 to 25 m, 1.5 to 3.5 s at the 8 m/s flown. Made-up races now, at 8.2 m/s,
  the middle one of all gaps, as the crow flies and in time:

  | | EASY | MEDIUM | HARD |
  |---|---|---|---|
  | open ground | 67 m, 8.5 s | 61 m, 7.8 s | 61 m, 7.9 s |
  | Play Area 100 by 60 m | 44 m, 6.8 s | 43 m, 6.8 s | 43 m, 6.8 s |
  | Play Area 80 by 80 m | 50 m, 7.3 s | 46 m, 6.8 s | 46 m, 7.0 s |
  | Play Area 45 by 30 m | 22 m, 5.6 s | 22 m, 5.5 s | 22 m, 5.5 s |

- They are put up around the quad, inside the Play Area if there is one, and not on a recorded course: those have no banks,
  and their turns would ask for others.
- **Ground that rises:** it is known 60 m about the quad, and gates go up farther off. One that turns out to hang less over
  it than it should is lifted, until the quad is 25 m from it.
- **It is the quad that counts, not the camera,** and against the way it flies, so how far the nose is down makes no
  difference to a bank, nor does 90 degrees. It is taken where the quad crosses the gate, between the pictures before and after.
- **For Acro or Horizon.** In Betaflight's Angle mode, which holds the quad under an angle limit, 90 degrees and
  upside down are not asked for but 45, and the most is less (EASY is the same). Backward stays.
- **Without a compass,** north is found by flying forward, which a race's first gate has you do. In a made-up flight 5 s
  backward after 8 s forward moved it nowhere; backward straight from the take-off put it the wrong way round.
- What a flown gate gives with the tracker's own error in it has not been measured: a made-up pilot, flown as asked
  through it on HARD, gets 2500; 20 degrees off, 1535; never doing any of it, 215. In that flight the tracker's
  north was 20 degrees off by the end: a bank does not go by it, backward does.

### Snake

The quad is the head. Behind it the way it flew stays in the air as a body of six flat sides, 2 m thick,
in the colour of the racing line. **Not flown yet.**

- **Three pellets** are up at a time, the nearest in the accent, with an arrow to it when it is out of the
  picture. Passing within 3 m takes one, as a coin, and another is put up 30 to 70 m from the quad, ahead of it
  where there is room: 15 m or more from the others and from the one just taken, 12 m from the take-off and 8 m
  from the body as it lies then. Their heights are as the coins': where it has been flown there, else about
  the quad's, and nothing of one lower than 3 m.
- **The body is 30 m long at first** and 15 m longer with each pellet, 600 m at most (38 pellets). It is the
  way flown, a point every 2 m, so it lies where the quad really went, turns and heights too.
- **Nearer than 2 m to its middle is a hit,** from any side: 1 m into the air round it. Over or under it by
  more than that is nothing. It is the quad's own GPS track of the last minute, so it is out by far less,
  against the quad, than the GPS is against the ground.
- **The 20 m right behind the quad cannot be hit,** and are drawn growing from nothing: a tight turn does not
  end the run, nor hovering, nor the GPS wandering. Flying straight back the way you came does, after 10 m.
- **Amber** where the way on for the next 1.5 s comes within 5 m of it, and YOUR TAIL IS AHEAD.
- **Hit:** TAIL HIT, the whole body amber and gone in 1.2 s, the score and the best. The next run starts with
  the next pellet taken, which counts as its first, or by itself after 8 s. Nothing can be hit meanwhile.
- **Landing** shows the score and the best. **Down** starts over, and USER1 puts the pellets up anew.
- **Near it is seen through:** thicker than a fifth of the picture's height, it hides less and less, so that
  flying past it or through it does not hide the way on. It is drawn to 150 m, the farthest first, so that
  a loop in front hides the one behind it; at most 300 points of it in a picture, every second from 40 m and
  every fourth from 80.
- **It asks for no low flying:** nothing is put up lower than 3 m, and a pellet left alone stays where it is.
  The body is only where you flew. As all of the games, it cannot see trees, wires or people.
- In made-up flights a pilot who goes for the nearest pellet and climbs over the body where it is in the
  way takes 44 to 110 pellets in four minutes. What it costs is in "What they cost" below.

### Floating Island

A broad island of dark cut stone in the air: flat on top, its sides cliffs of columns broken off each at a depth
of its own, ragged underneath. Another shape each time. **Not flown yet.**

- **Its size:** 76 m across and 28 m from top to bottom with four tunnels, where there is room; else 60 x 26,
  46 x 24, 35 x 20 or 30 x 16 m, the smaller ones with two or three. Its nearest side is 30 m or more from the
  take-off, and it does not come up within 10 m of the quad: FLY CLEAR is said while the only place is where you are.
- **It hangs in the air:** its lowest point is 4 m over the ground (1 m over the least the field asks for,
  higher over ground known to be higher), its tunnels well over that. Nothing asks for low flying.
- **Tunnels** are 6 m wide, the shaft 7 m, with 2 m of stone or more between two of them. At least one of them
  slopes or bends. In the three bigger sizes, with 5 m over the rock under the ceiling, one can be a **shaft**: down
  through the top, and out of the side round a bend. PULL OUT is said when the quad falls too fast for the bend.
- **The lit entrance** has a frame in the accent, and an arrow to it when it is out of the picture. Rings in the
  tunnel show the way on. In there and out at the other end: 100 points for a straight tunnel, 150 for a
  sloping, 200 for a curved one, 250 for the shaft. Then another is lit.
- **The chain:** out of the next lit one within 30 s counts twice, then three times, up to five.
- **Any other tunnel,** or a lit one the other way: 25 points; the same again within 3 s, nothing. Turned round
  inside and out where you came in: nothing.
- **Into the stone:** no points, INTO THE ROCK, an amber flash there, and the chain is over. Up to 1.5 m into a
  tunnel's wall, or beside its mouth, does not count: the GPS is not exact.
- **It is dark, not solid:** the stone hides about six sevenths of what is behind it, so that a bright edge or a
  light still shows through. That is little to see a real tree by: leave it if you are not sure what is behind it.
- The flight's total, tunnels and hits are said after landing; the best is on the card until the game or the
  goggles are turned off. **Down** starts over, and USER1 puts up another island, elsewhere where there is room.
- Not indoors. It cannot see trees, wires or people, and the island is as far off its true place as the GPS
  is: 2 to 4 m in the flights measured.
- Tested with made-up flights: 60 fields, every tunnel flown both ways without touching. How long the VRX Pro
  takes to draw it has not been measured; it covers the whole picture from inside, as Bando does.

### Sky Canyon

Floating land all about you: a river falls out of the sky, winds between high walls, now a pool, now a narrow
corridor, and goes over an edge. Arches and caves span it, and tunnels cut from one bend to another. **Not flown yet.**

- **A run:** in through the falling water starts the clock, out over the edge stops it. 200 points, 300 more
  if no rock was touched. A tunnel may cut a bend off. Out of the gorge for 5 s, and the run is over.
- **The narrows** are 7 to 8 m from wall to wall and wind all the way. Flown from end to end without touching:
  50 points, then 100, up to 250 for the fifth on end. A touch starts that over.
- **To find:** an arch 100 points, a cave 150, a tunnel 250 the first time in a flight, 25 after that. A light hangs
  in each until it is found. Rock passed close by outside the narrows: 10 or 20.
- **Or no aim at all:** nothing asks you to do any of it.
- **Into the rock:** INTO THE ROCK, an amber flash there, 3 s on a run's clock. Up to 1 m into it does not count:
  the GPS is not exact. All that looks solid is, and nothing else but the trees and houses, which do not count.
- **It has a number,** 1 to 999, said as it comes up. Another at each flight; OK on **CANYON** in the panel keeps the one
  you flew last. In a play area the same number is the same canyon if you take off within some steps of the same
  place; without one it is laid round the take-off. **Down** starts over in the same one, USER1 brings another.
- **Where:** all of it inside the play area, 2 m from its edge, or within 120 m of the take-off; its lowest rock 6 m over
  the ground (3 m over the least the field asks for); 10 to 20 m clear all round the take-off, by its size, and open to
  the sky. Four sizes: the river is 300 m long where there is room, 40 m in the smallest. The corridors are as wide in all of
  them. It needs 19 m from its lowest rock to the top: a ceiling of about 30 m.
- **It covers much of the picture,** in the corridors nearly all of it. Rock covers less the nearer it is; **Solid walls** on
  the Companion's AR page makes all of it more or less so. It cannot see trees, wires or people: fly it over a field with none.
- It is as far off its true place as the GPS is, 2 to 4 m in the flights measured. That moves all of it together, and the
  walls are off by as much as that changes on the way.
- Not indoors, and not without a GPS.
- Tested with made-up fields and flights: 140 canyons in 14 shapes of field, all of each inside its field and its river
  clear; 24 rivers flown from end to end without touching. How long the VRX Pro takes to draw it has not been measured.

## How a world comes up

Floating Island, Sky Canyon and Bando come up as one wave (`ar/wave`): a soft front that goes slowly over them, from the left of the picture to
the right, away from you and up. Ahead of it there is nothing; at it edges light up and faces rise and fill in; behind it the world stands as it is.
It takes 7 s from the first edge to the last, whatever the size, and is fixed to the world: turning the quad does not move it. The rings and gates
of the other games come up as they did; Lockdown's machines have a small sweep of light of their own, and are to be shot at as soon as before.

- **It waits for you.** A small diamond, or an arrow to it, says where the world will be. The wave starts when 60 % of the world has been
  in the picture for 0.4 s, and its nearest side is nearer than nine tenths of its own radius (30 m at the least, 60 m at the most).
  Less than 45 % of it, or a third farther away again, and it waits anew.
- **It comes up all the same:** after 1 s where the quad is in it or within 6 m of it, and after 20 s if you never turn to it.
- **Never all at once in front of the quad:** within 8 m of it things fill in over 2.5 s more, less so out to 25 m.
- **What is not all there is not hit, passed or counted,** and a quad that is inside a building or rock as that comes up has not hit it.
- Once up it stays. A new flight, Down, USER1 and a new number bring the wave again; a turned-off and turned-on Art Style does not.
- Tested with made-up fields and flights (`ar_wave_test`): when it starts, and that nothing is hit, passed or counted before it is there.
- The same in both art styles, in recordings and in a game flown over a recorded flight.

## The art style

Art Style on Worlds' own page: LOW POLY, as it comes, or NEON. It is for its island; Sky Canyon looks the same in both. The other games
that come with fpvOS are always neon and have no such option: a LOW POLY kept for one by an earlier build is not read. The engine reads the option
`art_style` from a game's `mod.json`, so another author's game can have it too, for itself alone. It
changes what the AR's things are made of and nothing else: where they are, what is solid, what is open and what counts are the same,
from the same numbers. Not changed while armed, as no game's options are. **Not flown yet.**

- **Neon:** panes and lines of light on dark walls.
- **Low poly** (`ar/lowpoly`): flat facets, shaded a little from corner to corner, lit by one low warm sun and a cool sky, paler far off.
  - **Floating Island** (`ar/sky_rock_art.cpp`) has grass that hangs over its edge, a band of earth, and rock that
    darkens towards its foot; on top pines, broad-leaved trees, bushes, boulders, flowers, three to six small houses with lit
    windows, paths and smoking chimneys, and a stream that falls over the side. The entrance to fly next is a solid ring in the accent, its exit in the data colour, the
    others are pale stone.
  - **What stands on the island is not hit,** in either look: the game knows the rock alone. So it is kept off every
    entrance and the way out of it, nothing tall is within 14 m of the shaft, nothing is over the ceiling set, and it fades from 6 m
    and is gone at 2 m.
  - The rest is for another author's game with that option, made of the same kinds of things. **Gates and rings** (as in AR Gates, Pop-up Gates, Air Race, the playground's tower and gate) are twelve-sided and
    solid, the opening clear. Its flat sides touch the circle that counts; its corners are 4 % farther out.
  - **Bando's building:** brick below, plaster over it, posts, beams, and stone round its openings. The lit gap's
    surround is in the accent.
  - **Coins** are thick and turning, **Snake's** pellets cut stones, its body in two greens. Amber is still the warning.
  - The racing line, Air Race's figure, the trick box, the loop, the tower's floor, the ghosts and the maps are the same in both.
- The island is painted a part in each picture before it comes up, about 20 of them, and then only drawn.

## Without a GPS

On a quad whose Betaflight has no GPS or no barometer, **Pop-up Gates** finds its
place from the picture and Betaflight's gyro and accelerometer (`ar/vio`). It comes on by itself;
there is nothing to set. **It has not been flown.**

1. Put the quad down where you take off, and leave it still for 2 seconds before you arm. The place
   it stands is then home, and the way its nose points is ahead.
2. Fly. Each arming starts anew, so whatever it was off by is gone.

- **It wanders**, as nothing tells it where it is, only how it moved. On three recorded flights of
  a quad with a GPS (up to 14 m/s, 70 to 108 s), given the picture, gyro and accelerometer alone and
  held against its GPS and barometer, themselves about a metre off:

  | after | sideways, median (worst tenth) | height, median |
  |---|---|---|
  | 5 s | 1.5 to 2.3 m (3 to 6) | 1.2 to 1.5 m |
  | 10 s | 1.9 to 3.5 m (4 to 8) | 1.4 to 1.5 m |
  | 40 s | 7 to 9 m (9 to 15) | 0.8 to 2.9 m |

  Distances were right to 3 %. These are the DVR's pictures, compressed again and smaller than what
  the goggles have.
- **So only what is put up ahead and soon flown through is offered.** AR Gates, Coin Run, Freestyle Playground,
  Air Race, Snake, Floating Island, Sky Canyon, Play Area, Ghost Quad, Pace Rabbit, Ghost Lines, Signal Map, Home Point and the Mini-map need the GPS; so does
  the **Ceiling**, which says so on the screen: a height some metres off is no use for it.
- **The targets keep away from the ground and near home:** no edge lower than 5 m (3 with a GPS) and
  within 80 m of the take-off (120). The height can still be metres off after a minute, more over
  a slope. Look before you follow them.
- **The video gone for a moment** is got over with Betaflight's attitude; nothing is drawn until the
  speed is known again. Longer than 20 s, and it asks you to land. It also gives up, or is far off,
  where there is little to follow: in the dark, in fog, close over water or snow.
- `ar_no_gps`: 0 never, 1 unless it has a GPS and a barometer (the default), 2 always, to try it on a quad with a GPS.
- **This is with Room Size on OUTDOORS,** which a quad with a GPS but no barometer is on by itself. Otherwise it is taken to be in a room: see In a room, below.
- What it needs of the quad is less: the accelerometer's 1 g (a second standing) and the lens
  (known for the Ascent Lite and Lite+, else learned in the first flight). How the camera sits, and
  how late the pictures are, it finds as it flies.
- **What it costs** has not been measured on the VRX Pro: it looks at 15 pictures a second, in place
  of the 30 of following the ground. `ar place:` in the log says it every 10 s.
- `tools/ar_vio` runs it over a recording and its video.

## In a room

Lockdown and Pop-up Gates for a whoop in a room, with no GPS. There is nothing to turn on: **a quad goes by
the picture unless Betaflight has a GPS and a barometer**, and by the picture it is taken to be in a room (`ar_room_m`; OUTDOORS for the
larger games of above). Lockdown is below. On four recorded indoor flights what is put up had moved by
0.4 m after 5 s, 0.7 m after 10 s and 1 m after 20 s (median); its height alone by 0.1 m after 10 s, 0.4 to 0.5 m in the worst tenth.

**The goggles cannot see walls, furniture or people.** A gate can stand in any of them, room size
set or not. Fly the room you see and leave a gate that is not in the clear; nobody in the room but behind
the take-off.

1. **AR panel**, and Lockdown or Pop-up Gates. **Room Size**, if you like: the side of a
   square of clear floor (`ar_room_m`). OK opens a page with every size on it and the square drawn to scale: Left and
   Right move, OK takes one, Back leaves it as it was.
2. Put the quad down in the middle of one side of that square, its nose to the other side, you behind
   it. Leave it still for 2 seconds, then arm.
3. The first flight of a quad whose lens is not known (all but the Ascent Lite and Lite+) learns it: fly about and
   look **left and right**. In the made-up room that took 18 to 24 s; going round one way only, it was never done.

- **It remembers the room:** corners of what it saw, on the ceiling and the walls too, and where they were. Back in view, five or
  more of them that agree put it back where it was. In made-up rooms its height was then off by 0.12 m for 0.18, and at the worst tenth
  0.30 for 0.59. It helps from the moment a part of the room is seen again: look round now and then.
- **A quad with a GPS** goes by that, and Room Size is on OUTDOORS for it by itself, whatever was set for a quad without. To play
  with one in a room, choose the size with it linked: it goes by the picture for as long as
  the GPS has no fix there (3 s of one, on the ground, and it is the GPS's; never changed in the air). That size is not kept: with a
  fix, or the goggles turned off, it is OUTDOORS again (`ar::RoomSize`).
- **Gates** are 1 m wide, their middle 1 to 1.7 m up, but no more than 0.4 m above or below the quad: its
  own height is one that is free, whatever the height is off by. The game begins 0.4 m off the ground.
- **Pop-up Gates:** 3 to 5 m ahead of where the camera looks, nearer (1.5 m) or to any side if the room
  has no place there.
- **With a room size** the middle of a gate is 1 m or more inside it. The place wanders, and the room with it; when
  the quad seems to be outside, it is the room that is moved. Flown out of the door, it comes along.
  **NOT SET:** ahead, wall or no wall, and 2 m or more from the take-off. One you cannot reach goes when its time is up.
- Everything else about flying without a GPS holds: see above.
- **The tracker has settings of its own for it** (`VioConfig::indoors`), taken up when the quad next stands
  still: no wind, pictures kept farther apart, each corner trusted less. With the outdoor ones it took one metre for two when
  flown slowly round and round.
- **How far a gate moves** in the 5 s after it is put up, 4 m ahead, median, in a made-up room 7 m square, the flight
  controller's answers as few and as noisy as in recorded flights:

  | | outdoor settings | indoor settings |
  |---|---|---|
  | round and round, 0.5 to 2 m/s (settings chosen on this) | 1.8 m | 0.3 m |
  | the same, next to nothing on the walls | 2.7 m | 0.6 m |
  | figures of eight with stops, looking about (not chosen on) | 0.2 m | 0.2 m |

  The figures of eight went up to 5 m/s at their fastest. Flown twice as hard (9 m/s, 4 g, in a room 7 m wide) the
  place was lost, with either settings: fly gently.

  A made-up room has no blur, no dark, no flicker of lamps, nothing that moves, and its quad no knocks: a real one will be worse.
- What was not measured: a real room, a whoop's own shaking and drag (0.1 to 0.8 of drag, and twice the
  noise, were tried: 0.35 m), and what it costs on the VRX Pro. It looks at 15 pictures a second, half of what is looked
  at with a GPS.

### Lockdown

- **Stand in the air and turn.** Only the heading aims: nose up or down is flying forward or back, so the gun finds
  the height by itself, and it fires by itself after 0.12 s on a machine. The middle of a machine counts double.
- **Three machines:** the scout (6 hits, 100 points, 8 off your health), the warden (24, 300, 14) and, last of every fifth wave, the
  overseer (60, 1000, 20). A wave has 2 more than its number, 12 at most, and 2 to 4 of them are up at a time.
- **A machine that takes aim** has a red ring closing round it for 3 s (1.8 in late waves). Any hit puts it off, and one takes aim after the
  other. There is nothing to dodge. Arrows at the edge point to those out of the picture.
- **20 shots,** then 1.5 s to load; it also loads when nothing is in the sight for 0.9 s. 100 health, 15 back after a wave. At 0 the run is
  over, and the next starts by itself after 8 s. For every three downed without being hit, each counts once more, five times at most.
- **Where they are:** in a room 2.4 to 4.2 m from the quad (heavy ones 3.2 and more; all nearer where there is no room for that), 0.3 to 1.4 m over
  the quad and 0.6 m or more inside a room whose size is set. With a GPS nine times that, 14 m or more from the take-off, in the play area.
- **Flying at one gains nothing:** nearer than 1.3 m it goes and comes up elsewhere, as it was; the same past 6.5 m.
- **Drift matters little:** a hit goes by the direction from where the quad is held to be to where the machine is drawn, and the two move together.
- **In a room they keep to the quad's height,** not to one over the floor, following it over 6 s, so that they stand still while it bobs: without a barometer that height
  is off by up to half a metre after 10 s, and they would sink through the floor or leave the picture.

**Fire**, on Lockdown's own page (OK on its card when it is on) and in its group on the Companion's AR page, says who fires (kept as `mod_lockdown_fire`; what a build before fpvOS ModKit kept as `ar_game_lockdown_fire` is still read):

- **AUTO,** as it comes: the gun fires by itself, as above.
- **USER1:** you fire, with the button on Betaflight's USER1 (above; the same one the courses use). A press is a shot at once, and held it goes on, 7 a
  second, until the 20 are gone. No waiting for 0.12 s on the machine, but a shot at nothing is spent like any other. Turning, the middle counting double and
  loading are as with AUTO. With no USER1 in Betaflight's modes the goggles say so in amber, on that page and before take-off;
  it does not go back to AUTO by itself. Not flown yet.

**Auto Aim**, beside it on the same page (kept as `mod_lockdown_aim`), is OFF as it comes. With it ON the gun turns by itself, 150 degrees a second, to a machine
in the picture (50 degrees or less from where the camera looks): first to one that takes aim, else to the nearest to where it points, and it stays on that until it is
down, also while the quad turns. What is left to the pilot is to fly and keep them in the picture. With none there the gun turns back to where the nose points. It
goes with either way of firing. No hit counts double with it, so a machine takes up to twice the shots. Not flown yet.

## Sounds

Every game is heard as well as seen. **AR panel > Sounds** (`ar_sounds`): OFF, LOW, MEDIUM (as it comes), HIGH; choosing one plays it.

| Sound | When |
|---|---|
| go, count | the run, race or first lap begins; three, two, one before the next one (Air Race) |
| pass, point, bonus | through a gate, ring or gap; a coin, pellet, station, tunnel or find; more than that: a chain, a dive, full points, five in a row |
| lap, done | a lap of a course; a run or race to its end, all the coins |
| best | the best so far is beaten, at the moment it is: once a run, in place of the sound it would have been. The first result ever is no best |
| miss | a gate missed, too late, flown for no points; a dive gone wrong |
| crash | through a wall in Bando, into the rock of Floating Island or Sky Canyon |
| over | Snake's tail hit, three rings missed, overrun in Lockdown, a canyon run given up |
| shot, hit, down, aimed, wave, hurt | Lockdown: the gun, its hits, a machine downed, one taking aim at you, a wave, a hit taken |

- **What they come out of:** the screen, over HDMI: its speakers, or headphones on it or on an audio adapter. The goggles' own box has no
  speaker and no headphone jack, and its beeper is for the alarms alone. Heard from the AR panel on a VRX Pro; not in a flight yet. A screen that says it takes no
  sound is named so on the Sounds tile, and the games are silent there.
- **Each game has its own.** They are part of the game's mod: `mods/<game>/sounds.json`, recipes of tones and noise that the program makes
  the sounds from (`synth/`), no recordings. A mod can bring `.wav` files too (`modkit/MOD.md`, "Sounds"). `armod/default-sounds.json`
  is the set for a mod that brings none. A game's sounds are made on a thread of their own when it is chosen.
- **A quiet bed** (wind, a hum) goes round while most of the games are flown.
- **Warnings come first.** For a battery alarm, recording, pairing and the calibration tones the games go quiet within 0.02 s, for as long
  as the beeps last, and come back after.
- **Nothing waits for them.** The game leaves a line in a list, and a thread of its own mixes (`sound/`): 24 sounds at once, written to the
  screen 8 ms ahead. What the screen itself adds is not known. The picture is not touched.
- **One owner of the sound device,** `sound/output`: the air unit's microphone, played live, goes through it too.
- `modkit-check <mod> --sounds out` writes a mod's sounds as `.wav` files.

One list for all games: `ar/cue.hpp`. A C++ game says `cue(Cue::kPass)`, a mod's script `sound.play("pass")`.

## Play Area

Fly round the part of the field you want to use, and the games keep everything they put
up inside it: every coin, gate, ring and pellet, and the whole Freestyle Playground. Courses you recorded are not
moved. Not flown yet.

1. **AR panel > Play Area**, the first under the games (amber, NOT SET, at a field that has none), OK. The menu closes and the HUD says PLAY AREA: FLY TO ITS FIRST
   CORNER. It needs what the gates need (above), and a learned quad.
2. **Fly to each corner and press USER1 briefly.** A post of light stands there, joined to the
   last one, and the mini-map shows the outline (on while you do this, even if it is turned off).
   The corner goes where the quad was as the button went down.
3. **At the last corner hold USER1 for 2 s.** That closes the outline and adds no corner:
   press for the last corner first, then hold. PLAY AREA SET says how large it is.

Without a USER1 button: menu closed, Up puts a corner and Down takes the last one back; OK
raises the panel on Play Area, and OK there finishes. Down does so with a button too.

- **Not taken, and the HUD says why:** a corner within 5 m of another, one whose edge would
  cross another edge, one over 500 m from the take-off, a 17th; and any press while not armed
  or without a good position. **Not finished:** fewer than 3 corners, a closing edge that would
  cross another, or nowhere 10 m wide. The corners stay, to go on from.
- **Landing halfway** keeps the corners while the goggles stay on. Races and games
  wait until the area is done.
- **Cancel** with Delete Area while making it. An area there was before is only replaced
  when the new one is finished.
- **Any shape** will do, a bend or a narrow part too. Targets keep 2 m or more
  from the edge, by their widest part. The heights are as without an area; its corners' heights
  do not count.
- **Too small** for a game, and it says so, with nothing put up outside instead. Freestyle Playground
  needs a place 16 m wide, 30 m or more from the take-off; Air Race over 26 m of width, and 15 m or more from the take-off;
  Snake two places for a pellet more than 15 m apart. Its body is not fenced: it is where you flew.
  Floating Island needs a place 40 m wide, 30 m or more from the take-off, for the smallest, and 86 m for the biggest.
  Sky Canyon has room in 70 x 60 or 80 x 50 m with the take-off at the area's edge, and in 80 x 80 m with it in the middle.
- **Coins** are spread over the area at once, with no first round to fly.
- **Over 30 m outside it**, new targets wait: OUT OF THE PLAY AREA: FLY BACK.
- **One for each field**, used again when the quad takes off in it or within 100 m of it. OK
  twice on Delete Area forgets it. The GPS differs by some metres from day to day, and
  the area with it: **keep the corners well clear of trees and wires.** It fences what is put
  up, not the quad.
- Kept in `ar_areas_dir` (`/etc/kestrel/ar_areas`, the newest 20). **These files hold a
  latitude and longitude**: do not pass them on. In a `.kar` it is the `KA` line, in metres.
- `ar_replay --area N,E;N,E;...` sets one, in metres from the first fix, and
  `--do t,command` gives a command at a time (`again`, say).

## Ghost Quad and Pace Rabbit

- **Ghost Quad:** the best lap as a small quad with a trail and the gap in seconds, in place
  of the ring that otherwise shows it.
- **Pace Rabbit:** another, flying the best lap 1, 2, 3, 5 or 10 % faster.

Both are options of AR Gates (its page in the AR panel), and fly with AR Gates on. Both need a
course selected and a lap flown on it since the goggles were turned on: the way flown is not kept,
only its time. (Before the games had pages they were extras of the panel, and flew with AR Gates
off too.)
Both fade from 5 m and are gone at 2.5 m, so as not to hide what is ahead. Not flown yet.

## Ghost Lines

AR Gates > Ghost Lines draws the way the last flight went, or the last three (the older the
fainter), as lines in the air where they were flown. Brighter spots run along them the way the
quad went. They fly with AR Gates alone, like the Ghost Quad and the Pace Rabbit, but need no course. Not flown yet.

- **A flight is from arming to disarming,** 30 m of it at least. The one in the air is not drawn:
  it is a ghost once landed. Flights are kept with the option off and in the other games too, as long as AR is on.
- **Over a change of battery** they stay; turning the goggles off forgets them. They are in memory
  only: no file holds where you flew.
- **They are as true as the GPS was:** it differs by some metres from one flight to the next, and
  the height is counted from each take-off, so take off from the same place. The start of a flight
  is missing until its heading is known.
- Drawn 0.6 m lower than the camera was, within 80 m, less far where many cross, and gone at 1.5 m.
- A point every 2 m, 4096 a flight; a longer one keeps every second of them. Smoothed
  once the flight is over, against the GPS's small steps.
- `ar_replay --lines 1` draws them from a recording with more than one flight in it.

## Ceiling

AR panel > Ceiling draws a net of light at the height limit from 25 m below it, with how much is
left: amber under 10 m, red above it. Not flown yet.

- **It is an aid, not legal advice, and it does not stop the quad.**
- **The height is over the take-off.** Most rules count from the ground under the quad, so
  over a valley or down a hill the legal limit is lower than the net.
- **Ceiling Height, BY COUNTRY:** the general limit for flying for fun in SYSTEM > Country,
  from `region/height_limits`, each with its source and the date it was read. Zones near
  airports, parks and cities, clubs' permissions and a drone's class are not in it. Rules
  change: check them where you fly.
- **NO LIMIT KNOWN** where the country has none in the table or the source gives no one
  figure: nothing is drawn until you set a height yourself. None is made up.

## Mini-map

AR panel > Mini-map, top left: north up, home in the middle, the way flown (the last 192 points),
the targets of whatever is on, and the quad's heading. The figure is the distance to its edge.

**When the video is lost** the map stays, with a cross where the quad was last seen and the
distance, direction and height from home. After a disarm within 15 m of home it goes. It is
the last place known, not where the quad came down: it may have gone on. Not flown yet.

## What they cost

Building one picture's drawing on the CPU, on a recorded race (60 s of laps), **in Docker on
a Mac, not on the VRX Pro**: read them against each other. The GPU's part was not measured;
the vertices say how much there is to draw. In brackets, the most in one picture.

| | mean | vertices |
|---|---|---|
| AR Gates before all this | 84 us | 16065 (25176) |
| AR Gates | 85 us | 12895 (22512) |
| + Ghost Quad | 87 us | 13114 (23466) |
| + Pace Rabbit | 89 us | 13367 (23616) |
| + Ceiling, always near | 101 us | 15166 (24888) |
| + Mini-map | 94 us | 15186 (24318) |
| + all four and Home Point | 118 us | 18719 (28416) |
| Pop-up Gates alone | 13 us | 1847 (5190) |
| Coin Run alone | 5 us | 874 (1962) |
| Freestyle Playground alone | 39 us | 4400 (13674) |
| Air Race alone, on another flight, where Freestyle Playground took 35 us and 5353 (15882) | 32 us | 4992 (16512) |
| Snake alone, on that flight: its body stays 30 m long, as a recording takes no pellets | 3 us | 402 (2154) |
| Snake in eight made-up flights that take them (4 minutes each, 44 to 110 pellets; its own drawing only) | 14 us | 1866 (10320) |
| Bando alone, on the flight of 2026-12-26, floating and pale | 19.5 us | 1198 (6894) |
| Bando alone, on that flight, on the ground and dark | 21.2 us | 1216 (7110) |
| Floating Island in eight made-up flights through its tunnels (90 s each; its own drawing only) | 82 us | 2256 (8145) |
| Bando in the same eight, for its lit gaps (its own drawing only) | 98 us | 8156 (15084) |
| Lockdown in eight made-up flights in a 6 m room (90 s each; its own drawing only) | 75 us | 4628 (15528) |
| Lockdown in the same eight, on a field | 60 us | 3571 (15426) |
| Sky Canyon in eight made-up flights down its river and back over it (90 s each; its own drawing only), where Floating Island took 68 us and 2255 (8052) | 100 us | 5545 (20679) |
| All off | 0.1 us | 0 |

The two art styles against each other, natively on the Mac: eight made-up flights of 90 s each, its own drawing only.

| | neon: mean, vertices (most) | low poly: mean, vertices (most) |
|---|---|---|
| Floating Island | 69 us, 2255 (8052) | 119 us, 3036 (12252) |
| Bando | 88 us, 8232 (15090) | 77 us, 2946 (5922) |
| Air Race | 54 us, 10603 (16212) | 14 us, 2171 (3792) |
| Freestyle Playground | 49 us, 4591 (23304) | 21 us, 1458 (6216) |

Either is one draw call with everything else of the AR, and no texture. How long the VRX Pro takes has not been measured.

A play area changes a game's figure by what is then in view: on the recording measured from 6 us
less (Pop-up Gates) to 12 us more (Freestyle Playground) a picture. Without one nothing changed.

Snake's two rows were timed with other work running on the Mac: the lowest of five runs, which gave 14 to 45 us.
Its body is at most 300 points of six corners each, the ones behind the camera left out before they are worked out.

Floating Island's and Bando's were timed together, with other work running on the Mac. From outside the island is at
most 6900 vertices, from inside at most 8600. Finding a shape and its tunnels is spread over the pictures before it
comes up (13 on average with room for the biggest, 54 at most), about 1 ms of work in each on the Mac. All of it is the
CPU's work on one picture: no memory is asked for while drawing.

Ghost Lines came later and are not in the table: at most 600 points a picture, some 14000 vertices, by day.
On a real second flight they had about a thousand. Not timed on the VRX Pro.

**On the VRX Pro itself** (2026-12-29: a test program run beside the app, nothing installed; the processor at 1992 MHz, the GPU a Mali-G52 at up to 800 MHz, a 1920 x 1080 picture
drawn off screen, made-up flights; ms a picture, the mean and what 95 of 100 are under). At 100 pictures a second there are 10 ms for all there is to do.

| | processor | while the wave goes over it | GPU |
|---|---|---|---|
| Sky Canyon | 2.5, 4.0 | 2.3, 5.3 | 2.3, 3.3 |
| Floating Island | 0.7, 0.8 | 1.4, 2.0 | not measured |
| Bando | 1.5, 1.7 | 1.5, 2.8 | 3.2, 4.1 |

The larger of the two art styles each time. An empty picture is 0.5 ms of the GPU's. Once a world is up the wave costs nothing.

No game, nor the ceiling, map or Home Point, allocates memory while drawing. No thread was
added; the coins are read and written on the file thread the courses use.
Bando's two rows were timed in turn, on another build than the rest, the middle of four runs each. On the flight of 2026-12-27, round and
through it, it has 4303 vertices a picture on average and 16200 at most (4253 and 16302 before).
Freestyle Playground's trick box and loop gate came later and are not in the table.
`ar_replay --bench` measures it again, `--ghost`, `--rabbit`, `--game`, `--ceiling` and
`--map` draw each from a recording.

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
- **One tracker puts it all together** (`ar/vio`, `ar_together`, 30 pictures a second, `ar_ground_hz`):
  the corners followed in the picture and Betaflight's gyro and accelerometer say how the camera
  moved; the GPS's place and speed, and the barometer's height, say where that is. It is the tracker
  a quad without a GPS goes by (see above), given more to go on, so there is nothing to choose: a GPS
  is used when there is one.
- **The Kalman filter starts it**, once it knows north, on the ground or in the air, and is what the
  gates go by when the tracker has nothing: in the dark, before it has begun, while the quad is
  being learned.
- **The ground is one plane** (`ar/vio`, `ar_ground_plane`, on by default), outdoors and with a GPS: its height and its
  two slopes are found from the corners that lie on it, and those are then held to it, loosely (1 m). It
  holds the height and the level, so the barometer counts for a little less with it (6 m, not 4). It is one
  plane for the whole field: a bank, a roof or trees are not on it, and are left as they are.
  - It takes a few seconds in the air until it is trusted (4 to 8 on the flights measured). Until then, and with it lost for a while,
    what was put up stays where it is.
  - Gates, the home point and the play area's posts stand on it. They are moved to it only out of the picture and more
    than 15 m away, by 2 m a second at most. The Ceiling, the height on the HUD and the play area's own
    heights stay over the take-off.
  - North found to be wrong, and the world turned for it, the plane is found anew.
  - Flights without a GPS do not have it: there it made the place worse.
  - `ar_ground_plane` false is the ground at the take-off's height, as before. In a `.kar` it is the last five figures of an
    `OS` line, and a gate's height over it the sixth of a `K` line. `ar_replay --no-seat` plays one without.
- **The GPS lost in flight:** the tracker goes on without for 10 s, 2 to 2.5 m off over that
  stretch on two recorded flights (the worst tenth 3 to 4); after that nothing is drawn until there is a fix again.
- `ar_together` false is the way before: the filter's pose, corrected by **the ground followed in the
  picture** (`ar/ground`). That code is from
  [fr0gOS](https://github.com/fr0gzero/fr0gOS)'s Live AR (MIT).
- **What the pictures cost** (VRX Pro, the way before, a flight of 2026-12-24, before this was cut): the direction
  of travel 87 % of one processor core and the ground 79 % of another, most of the second
  copying the picture out of the decoder's memory (28 ms each). `ar vision:` and `ar ground:`
  in the log say it every 10 s. With the one tracker the
  direction of travel is not read once it has begun. A recorded flight played through it on the
  VRX Pro: 4.8 ms a picture, the ground 2.1, reading the picture not counted (`ar place:` has it, not
  seen in flight yet). On a PC it is 0.2 ms, twice the ground's.
- **At rest** on the ground, place and height hold still, so the gates do not
  wander with the GPS.
- **The VRX Pro's screen** drops HUD pixels of zero alpha over the video (the
  screen DVR keeps them): glows carry some (`ar_glow_alpha`, 50%).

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
- The one tracker (`ar_together`), the same two flights and reference, by `tools/ar_score`, which
  gives a picture's result 50 ms late as the goggles would (so the figures are not quite those above):

  | | GPS and barometer | with the ground followed | one tracker |
  |---|---|---|---|
  | flight 1, gates 10 m or more away | 55 (122) | 41 (89) | 30 (79) |
  | flight 1, nearer | 200 (398) | 157 (317) | 125 (307) |
  | flight 2, gates 10 m or more away | 45 (93) | 36 (83) | 36 (82) |
  | flight 2, nearer | 152 (436) | 152 (364) | 124 (319) |

  Sideways it is as far off as the GPS, about 0.8 to 1 m. How much each sensor counts was chosen on
  these same two flights; other choices near by gave 29 to 41 and 33 to 45 px for the far gates.
- **Not flown since.** The one tracker, following the ground, learning, the messages above and the timing of the answers by
  the air unit have been replayed and tested on made-up flights, not flown.
- Not tried: another quad, another GPS or lens, other Betaflight versions, the Lite+
  and the P1 Air, other goggles.
- **Flights nothing was tuned on** (24 December, weights left alone). The path flown was worked out from
  the video, levelled by the accelerometer; stand-in gates every 15 m of it. Five flights (7 minutes)
  whose path passed its checks (accelerations within 5 %, moved under 0.5 m by a GPS made 1.8 m wrong),
  1080p pixels, median (worst tenth):

  | | GPS alone | following the ground | the one tracker | as the goggles drew it live |
  |---|---|---|---|---|
  | gates 10 m or more away | 72 (182) | 60 (139) | 53 (127) | 51 (126) |
  | nearer | 249 (591) | 188 (445) | 163 (398) | 160 (404) |
  | shake, far gates | 3.0 (19) | 3.7 (16) | 3.7 (16) | 3.4 (15) |
  | sideways, m | 0.83 | 0.84 | 0.80 | 0.81 |
  | height, m | 1.81 | 1.37 | 0.99 | 1.03 |

  The first three are replays from the DVR, whose picture has the HUD on it, masked; the last is the
  corrections recorded in flight (following the ground, from the clean picture). In the same replay the
  one tracker did better on the far gates in each flight, and shook no more; against what was drawn live
  it is about even. A sixth flight narrowly missed the checks (50 against 71 far, 78 live); two failed them.
- **The ground as a plane**, replayed (`tools/ar_score`, `tools/ground-study`), not flown. Its figures were chosen on six
  flights of 24 December; two of 26 December were kept aside. Median (worst tenth), 1080p pixels:

  | | 24 December, without | with | 26 December, without | with |
  |---|---|---|---|---|
  | height, m | 0.99 (2.75) | 0.73 (2.17) | 1.01 (2.55) | 0.72 (2.25) |
  | level, degrees | 1.28 (3.21) | 1.01 (2.23) | 1.44 (3.05) | 0.99 (2.93) |
  | gates 10 m or more away | 52 (125) | 45 (105) | 51 (116) | 40 (99) |
  | the ground's slide, px a second | 26 (71) | 21 (60) | 21 (59) | 17 (51) |
  | sideways, m | 0.83 (1.78) | 0.84 (1.78) | 0.59 (1.17) | 0.61 (1.22) |
  | a gate's height when seen again, against where it was dropped, m | 1.68 (4.15) | 0.87 (2.30) | 1.40 (2.75) | 0.87 (2.03) |

  No gate was moved while in the picture. On a flight whose compass was about 120 degrees off for its first 20 s
  the plane was trusted from 33 s, after north had been put right.
- **The pictures' times matter.** An earlier count here had the one tracker shaking half as much again
  (6.2 px) and a heading 17 degrees off for three seconds. Its pictures had been stamped 40 ms wrong in
  the test, with a banner of the HUD left in: ffmpeg's `fps=10` hands over the picture of up to half a step later, and the path was timed by
  those. Stamped right, the banner masked, both are gone.
- Marks that stay put in the picture (a made-up banner and dirt on the lens, unmasked) cost it little:
  far gates 51 to 58, 49 to 46 and 70 to 72 px on three flights. Leaving out corners that stay put did not
  better that, nor did other noise for the corners (0.7 to 1.2 px): neither is done.

## Still the same for every quad

What the recorded flights could not tell apart, so it is not learned:

| | Value | Where | When wrong |
|---|---|---|---|
| The GPS's delay | 60 ms from the air unit's stamp (an M10); a quad's own can be set | `PoseConfig::gps_delay_exact_s` | the gates run ahead of or behind the quad: 1 m at 36 km/h for each 100 ms |
| Drag | 0.43 /s | `thrust_drag` | north from the lean a few degrees off, until the picture's direction of travel corrects it |
| How much the filter trusts each sensor | | `ekf_*`, `stand_*` | more wobble, or slower to follow |

A recording of a quad the gates sit wrong on (`.kar`, and its DVR) is what it takes to
do better: `tools/ar_overlay` draws the one onto the other.

## Betaflight's gyro instead of the camera's

On an air unit without a camera IMU, `ar/fc_gyro` turns Betaflight's gyro into the
camera's axes by the mount learned. Tried on the Ascent Lite's flights, its camera's
gyro left out and kept as the reference, at 50 answers a second (it now asks for 75).
Its answers are 5 to 6 ms older than their stamps, on all six flights, and taken as that
(`FcGyro::kLateS`): uncorrected, over 0.1 s of a turn faster than 250 degrees a second it was 0.6 to 2.6 degrees
off on four of them.

- between two pictures 0.1 s apart, 0.12 to 0.18 degrees off (median);
- the pose it gives, against the one with the camera's gyro: level within 1.3 to 1.7
  degrees and north within 0.6 to 1.2 (median; 2.5 to 4.6 and 4 to 11 at worst, 95 %),
  place within 0.2 m (0.4 to 0.7 m); the same laps counted;
- a quad learned from nothing, the pictures' turns in place of the camera's gyro (three
  videos): ready 30 to 42 s after arming with the lens known, 43 to 54 s with it learned
  too; with the camera's gyro 17 to 19 s.

So gates sit a little off and wobble more, most in fast turns and after a tumble.
Correcting it by the turns seen in the picture did not make it better, so that is not done.
