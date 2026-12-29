# How long the AR takes on the goggles, without flying

A build with `-DKESTREL_AR_REPLAY=ON` plays a video file in place of the radio, a picture at a time, and draws
Floating Island over it live, along poses from a file. Never ship such a build.

    KESTREL_CONFIG=/tmp/replay.yaml KESTREL_PROF=1 KESTREL_REPLAY_FPS=100 KESTREL_AR_REPLAY=poses.txt \
        kestrel-gnd --debug-replay flight.h265

- `flight.h265`: H.265 in Annex B, no B frames. `poses.txt`: `FPS SEED FOV`, then for each picture `p v q` in the
  island's frame (north, east, down; the quaternion w first). Both come from a recorded flight: never commit them.
- The settings file is a copy with an AR game on (`ar_sky_rock: true`), and `ar_style` 0 or 1.
- The log says every 5 s of the flight how long the drawing took (`AR REPLAY`), and `KESTREL_PROF` how many pictures
  were shown.
- What it leaves out: the radio, the gyro and GPS work, recording.
