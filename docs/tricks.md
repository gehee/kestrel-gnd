# Freestyle tricks

HUD > Trick Score reads freestyle tricks from the air unit's camera IMU and
scores them over the picture. It is AUTO by default:

| Trick Score | |
|---|---|
| AUTO | scores only while the aircraft is armed (or always, with no flight controller link to say) |
| ON | scores armed or not: for trying it on the bench, turning the quad in the hand |
| OFF | reads nothing and shows nothing |

It reads the air unit's IMU wherever it has one: the Ascent Lite's camera has
an ICM-40609-D, sampled 1000 times a second at +-2000 deg/s and carried to the
ground in the video (kestrel-air `--imu`); the Lite+ and the P1 Air have only
the flight controller's, which kestrel-air polls 50 times a second
(`MSP_RAW_IMU`, `--fc-imu-hz`), in the firmware's units (Betaflight's gyro
counts, 16.4 a deg/s; INAV's deg/s, told apart by `MSP_FC_VARIANT`).

It is on every receiver: the VRX Pro draws it in its OpenGL HUD
(`hud/hud_tricks.cpp`, `hud/hud_trick_library.cpp`), the AR9311 receivers (Ascent
VRX, P1 goggles, Nano VRX, SteadyDigital) in their LVGL one
(`hud/lvgl/view_tricks.cpp`) - the same look, kept to three small areas there,
the score band, the popup band and the card, each repainted only while it moves,
as those receivers repaint a whole 1080p frame in about 30 ms. HUD > Trick
Library is on both too.

## What it shows

- **The trick just landed**: its name, a third of the way down the picture,
  does the trick on its way in - a flip flips it over, a roll rolls it, a yaw
  spin spins it, a power loop swings it round a loop, a split-S half-rolls and
  half-flips it - then lands with a burst of rays and a shock ring (two rings
  for a trick of 300 points or more), its points popping in under it. It comes
  about a quarter of a second after the trick ends, holds, and its points fly up
  into the combo.
- **The flight's score**, small, at the top, once the first trick of the flight
  has landed. When a combo is banked its points fly into it, and it counts up,
  pulses and bursts, with a word for the combo: NICE! (x2), SICK! (x3), HUGE!
  (x4), INSANE! (x5).
- **The combo** under it: its points, which bump as a trick's points land, and
  its multiplier, which pops; and the time left to chain the next trick as a
  bar, going amber, then red and blinking, as it runs out.
- **The flight's card** on disarming: it grows in, the score counts up from
  nothing, the figures come in one after the other, and NEW BEST - when it beat
  the best flight, kept in the settings as `trick_best` - pops with a burst and
  pulses. It stays 10 s, or until the aircraft is armed.

All of it stays in the top third of the picture and is over within a second and
a half of a trick. Nothing is drawn while the menu is open, and nothing at all
until a trick lands.

## The tricks

| Trick | What it is | Points |
|---|---|---|
| BACKFLIP / FRONT FLIP | a quick turn about the pitch axis, nose up / nose down | 100 |
| ROLL | a turn about the roll axis, either way | 100 |
| YAW SPIN | a quick turn about the yaw axis (150 deg/s or faster), upright | 60 |
| INVERTED YAW SPIN | the same, upside down | 150 |
| POWER LOOP / FRONT LOOP | a slow turn about the pitch axis (1.2 s or longer), over the top | 200 |
| BARREL ROLL | one slow roll with the nose pulled up 120 degrees or more through it | 150 |
| TRIPPY SPIN | a yaw spin with a flip or a roll turning in it | 300 |
| SPLIT-S | half a roll from upright, then half a loop pulling the nose through | 120 |
| HALF MATTY | half a roll from upright, then half a loop with the nose pushed forward: out flying backwards | 150 |
| IMMELMANN | half a loop up from upright, then half a roll back upright: out higher, facing back | 150 |
| ORBIT | a full turn about the vertical, banked 20 to 110 degrees, slower than a spin (240 deg/s) | 50 |
| SIDEWAYS FLIP | a quick flip (300 deg/s or faster) with the quad on its side the whole way | 150 |

Several turns in one go are worth more than as many singles: a double is three
singles, a triple six, a quad ten (DOUBLE BACKFLIP 300, TRIPLE ROLL 600). A turn
up to 50 degrees short still counts.

**Combos**: a trick landed within 2.5 s of the last one joins its combo; the
combo's points are multiplied by how many tricks it has, up to x5, and added to
the score when 2.5 s pass without another (or on disarming).

## How they are read

`motion/tricks.cpp`, fed every IMU sample on the IMU reader's thread:

1. The camera's rates are turned into the aircraft's - pitch, yaw, roll - with
   the camera's tilt on the airframe taken out (the tilt is measured each time
   the aircraft is armed; see `motion/cam_tilt.hpp`).
2. Each axis is cut into **runs**: turning one way faster than 120-150 deg/s,
   counted from where it passed 40 deg/s, through pauses up to 120 ms. A pause
   longer than that, or turning back, ends a run - two flips with a breath
   between them are two flips (a combo), not a double.
3. Which way is **down** is followed from the gyro through it all, and set again
   from the accelerometer whenever the aircraft hangs still at 1 g (on the
   ground, hovering). It tells a power loop, which goes over the top, from a
   steep orbit, which pitches the aircraft round as much but about the vertical;
   and an inverted yaw spin from an upright one.
4. A run is read about a quarter of a second after it ends, once nothing that
   turned with it is still turning (half a second more after a half roll, for
   the half loop of a split-S). Runs that went together make one trick - a
   trippy spin, a barrel roll, a split-S; the rest are whole turns about one
   axis.

In AUTO only an armed aircraft scores (MSP_STATUS, polled by the air unit): a
quad turned over in the hand scores nothing. With no flight controller link at
all - or in ON, while disarmed - the first trick starts a flight and 5 s at rest
- still, and without the motors' buzz on the accelerometer - ends it. Arming
starts a flight and disarming ends it in either mode.

Each trick is logged (`tricks: DOUBLE BACKFLIP +300 (718 deg in 0.84 s, peak
905 deg/s)`), and each flight's total when it ends.

## Testing

`tools/test/tricks_test.cpp` flies the tricks above, and moves that must not
score (orbits, a slow 360 yaw, half rolls, a busy hover, a long hover with no
arm state), in a small simulator that reads them as the Lite's camera does - at
1000 samples a second, the camera tilted, gyro noise and the motors' vibration -
including a picture lost mid-flip. `hud_shot` ends each style with a trick, a
combo and the flight's card.
