# How long the AR takes on the goggles, without flying

A build with `-DKESTREL_AR_REPLAY=ON` plays a video file in place of the radio, a picture at a time, and draws
Floating Island over it live, along poses from a file. Never ship such a build.

    KESTREL_CONFIG=/tmp/replay.yaml KESTREL_PROF=1 KESTREL_REPLAY_FPS=100 KESTREL_AR_REPLAY=poses.txt \
        kestrel-gnd --debug-replay flight.h265

- `flight.h265`: H.265 in Annex B, no B frames. `poses.txt`: `FPS SEED FOV`, then for each picture `p v q` in the
  island's frame (north, east, down; the quaternion w first). Both come from a recorded flight: never commit them.
- The settings file is a copy with an AR game on (`ar_sky_rock: true`), and `mod_worlds_art_style` 0 (neon) or 1 (low poly, as it comes).
- The log says every 5 s of the flight how long the drawing took (`AR REPLAY`), and `KESTREL_PROF` how many pictures
  were shown.
- `KESTREL_AR_REPLAY=gates` needs no poses: a made-up course of eight gates is flown, and AR Gates' parts are left out
  by turns, 10 s each (`AR GATES now: no text`), so that `KESTREL_PROF`'s lines say what each costs. Any video will do
  (`ffmpeg -f lavfi -i testsrc2=...`), 80 s of it for all the parts.
- `KESTREL_AR_REPLAY=island` or `canyon` (`island:7`: that seed) needs no poses either: Floating Island or Sky Canyon and
  60 s through it from where it comes up, all made up (`tools/test/ar_world_flight.hpp`), the same every time. Any
  video at 100 pictures a second. The log says every 5 s how long the drawing took on the processor, how many triangles
  that worked out, and how many of models the graphics chip was sent in how many draws.
- `KESTREL_AR_REPLAY=mod:FOLDER`: a mod with a process of its own, flown live by a made-up pilot (to its targets, or in a circle).
  The log says every 5 s what its picture took, and when and why it was stopped.
- `KESTREL_AR_DRAW=old`: as it was before the chip drew models (ar/stage), every triangle worked out on the
  processor, to compare. `KESTREL_AR_LOOK=neon` or `lowpoly` in place of the setting.
- `KESTREL_AR_SHOTS=DIR:N,N,...`: what is drawn at those pictures of the first pass, without the video, as
  `DIR/N-WxH.rgba` (premultiplied, rows from the bottom). A picture may be left out: name three in a row. 8 MB each.
- `MESA_SHADER_CACHE_DIR=/tmp/...`: or the build leaves its programs in the goggles' own cache. The very first time each
  takes the driver 30 to 60 ms, about 5 ms from then on.
- On a PC, with no goggles and no display: `ar_models_shot rock|canyon SEED neon|lowpoly OUTDIR SECONDS [SECOND...]`
  draws the same flight both ways, side by side.
- What it leaves out: the radio, the gyro and GPS work, recording.
