# Best Settings

One card for the screen's mode and the camera's mode together. DISPLAY > Screen
Mode and VIDEO > Video Mode both open it, each on its own side's box; there is
no other list for either. It also holds the radio's priority and the bitrate cap.

A goal picks settings that suit each other, puts them on together and undoes
them unless they are kept:

| Goal | Radio Priority | Frame Mode (VRX Pro) | Modes ranked by |
|---|---|---|---|
| LOW LATENCY | STEADY | EARLY FRAME | in step, frame rate, the smallest size, field of view |
| SMOOTH (first choice) | BALANCED | FULL FRAME | in step, frame rate, size, field of view |
| QUALITY | BITRATE | FULL FRAME | in step, nearest 60 fps, size, field of view |

QUALITY goes to 60 fps to give each picture more time to be exposed, and more
of the bitrate. EARLY FRAME puts whole pictures up some 3 ms sooner at 120 fps
and 2 at 100; it goes with Radio Priority STEADY, in CUSTOM too (`frame_for`). SPLIT is
never picked: it is some ms sooner but not flyable; the
pilot can still set it on its own row. On a 720p screen SMOOTH and QUALITY still
take the camera's larger size, shrunk to fit.

"In step" is the screen's refresh a whole multiple of the camera's rate, in a
mode the screen shows natively, so Refresh Sync can hold them together. Refresh
Sync goes to AUTO. The picture keeps the shape it has (Aspect Ratio stays in the
VIDEO tab). TX power, channel, hop, Max Bandwidth and Max MCS are never touched;
a cap that limits a goal's bitrate is said on the card. Max Bitrate goes to AUTO
with every goal.

## The card

The goals on top; GND SCREEN at the left, AIR CAMERA at the right, RATE SYNC's
lock between them. Each half has a Size and a Rate box, the air's also Radio
Priority and Max Bitrate, with the field of view and the bitrate the link carries
under them. A box with an arrow can be changed; a plain one cannot, and the note
says why. The latency and what a change does to it stand under the lock.

- The stick goes the way it is pushed. ENTER on a box opens its list: UP / DOWN
  shows each on the card at once, ENTER takes it, BACK does not.
- What was changed is not on yet: DOWN goes to APPLY, BACK puts it back, BACK
  again closes. Then "Keep these settings?", 15 s, on a slim bar between the
  HUD's wings, so the picture can be judged.
- A change makes it CUSTOM.

**RATE SYNC** holds the two rates together, never the sizes. LOCKED (always so
when the card opens in step): the lists have only rates that can be in step, and a rate
changed on one side takes the other side along. ENTER on it makes it FREE: every
mode is offered, and a pair out of step is said in amber, not refused. Locking
again brings the screen in step with the camera, else the camera with the screen.

**Radio Priority** (Link Profile before): what the radio does when it cannot have
everything. STEADY has the fewest late pictures, BITRATE the most bits, BALANCED
is between. The range is the same for all three.

With no air unit linked, Screen Mode opens it with the screen's half alone.

The card grows out of the blade it was opened from and, closed with BACK, goes
back into it, on the same row. Kept, it goes onto the picture and not the menu.

## CUSTOM

What a pilot changed and kept is that air unit's CUSTOM (by its radio's MAC), its
screen mode kept for each screen. On a screen it was not kept with, the mode
that suits its camera mode is taken.

**Another air unit than the last** gets its own goal or CUSTOM back 3 s after
its pictures come, disarmed and with no menu open: the camera, the link and Max
Bitrate at once; a screen mode is asked about on the card, 20 s. One that was
armed first is left alone until it links again. One with nothing kept gets the
link on BALANCED and Max Bitrate on AUTO if the last one had something kept.
What is changed by hand in other menus is not remembered.

## When it shows

- After Calibrate Screen ran through: Enter on its list opens it.
- From DISPLAY > Screen Mode and VIDEO > Video Mode, which show what each side
  runs.
- A warning triangle beside the HUD's WiFi and Debug marks: the camera and the
  screen have been out of step for 5 s and a pair in step is there. Only
  disarmed; settings that are in step but not the first choice raise nothing.
  The ARENA HUD has no such marks and shows none; the rows' warning still does.

## Putting a pick on

1. What runs is written down (the setting `best_try`), then the camera and
   the link are asked for (up to 15 s for the pictures to change).
2. Pictures steady at the new rate: Frame Mode, Refresh Sync, the screen mode.
   Another size restarts the VRX Pro's app; the AR9311's session starts again.
3. "Keep these settings?", 15 s. Enter keeps and saves. Back, no answer, a
   screen or a camera that did not follow: all of it goes back, the air unit
   asked again until it says so.
4. Kept: 3 s to settle, then measured for 30 s - the median, the p99, the
   pictures skipped - with the card closed. The goal shows them the next time.
   A change, an arm or a lost link stops it and nothing is saved.

Arming keeps what is on trial and closes the card; an undo not finished waits
for the disarm. After a crash or a power cut in the middle, the next start puts
the camera and the link back from the record.

## The figures

- **Latency, light to screen**: the median from a change in front of the camera to
  the screen showing it: the HUD's figure, which starts at the capture, with half
  a camera frame and 2.5 ms on top (`light_ms`, from a glass-to-glass rig). So it
  is 7 to 11 ms more than the HUD shows. As measured with these very
  settings on this air unit, if they were (the last 12 are kept); else an
  estimate ("~"): a model (`latency_model`) of the frame time, the refresh and
  the picture's size, moved by what the receiver measures now - held as it was
  when the card opened, so settings can be compared. Radio Priority's effect is
  not in the estimate.
- **p99**: one picture in a hundred takes longer. Measured only, said on the bar
  after the 30 s.
- **Up to N Mbps**: what the link carries at this priority and bandwidth, with
  the share left for video, or the cap where that is less. An estimate, on
  Open8030 only.

The code: `screen/best_settings.hpp` (the picks and figures),
`screen/best_flow.hpp` (the steps and what the card says),
`ui/best_card.hpp` (the card: its layout and motion, for both receivers),
`screen/best_rows.hpp` (the two menu rows), `screen/best_store.hpp` (what is kept), `hud/osd_best.cpp` and `app/ascent_main.cpp` (each receiver's side), `tools/test/best_settings_test.cpp`.
Not measured yet: that a goal is really the better one there is to be
measured.
