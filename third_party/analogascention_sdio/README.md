# AnalogAscention's engine

The analog 5.8 GHz receiver's engine from [AnalogAscention](https://github.com/abdukir/AnalogAscention)
(GPL-3.0-or-later, `LICENSE`), at commit 98f4807 (2026-12-20, release v0.1.0-beta10, its `main`): `engine/aa_engine.{c,h}`,
`engine/ardsp.{c,h}` as committed (its `frame_v3.inc` is not taken: `ardsp.c` has it spliced in, and at this commit
`ardsp.c` is the newer of the two - the colour gate's strong-signal thresholds are only in `ardsp.c`), the DMA stream's
stage 1 (`engine/frame_dma.inc`, `dma_wide.inc`, `dma_audio.inc`, `dma_l45.inc`, which `ardsp.c` includes, and
`engine/dma_tl.{c,h}`, `dma_tl4.{c,h}`, `dma_l5.h`), the fast decoder (`engine/aa_fast.{c,h}`, `engine/aaf.{c,h}` and
the table `aaf.c` includes, `engine/aaf_pairs.inc`), the two-antenna pair stream (`engine/aa_fusion.{c,h}`),
`engine/aa_latdbg.{c,h}`, `engine/aa_rxlog.{c,h}` and `engine/arlink_uapi.h` (ar_libre's driver interface, unchanged).
They are built as its Makefile builds them: `-O3 -ffast-math`, `aaf.c` without `-ffast-math` (its reference arithmetic
models the CPU's half-precision floats exactly), but without `AA_FUSION` (see below).

Since v0.1.0-beta9 (the copy before, at bcb07a7), as its `CHANGELOG.md` has it - in the fast decoder (`aaf.{c,h}`,
`aa_fast.{c,h}`), `aa_engine.{c,h}`, `ardsp.h`, and three new files (`aa_fusion.{c,h}`, `aaf_pairs.inc`):
- the level colour fix in the fast decoder, PAL and NTSC (`aa_picture_t.levelfix`, already in the API; the engine's
  own default stays 0, OFF): bright colours come out as the camera sends them instead of pale or turned. It fades out
  by itself on a weak signal (at pit-mode level the same picture as OFF) and costs the decoder 15 - 20 us a frame at a
  strong signal, nothing at a weak one; no display delay. AnalogAscention's own receiver turns it ON by default from
  this release on. The classic decoder does not take it;
- no picture jump after a deep dip: the weak-signal stage below about 10 dB no longer moves the whole picture two rows
  down while it is on (`AAF_WKC` in the environment, default 1; 0 the old stage), and the weak-signal level rule
  follows a transmitter whose carrier moves with the picture's brightness;
- the two-antenna pair stream (AnalogAscention's SIGNAL > RECEPTION > Antennas FUSION, experimental), which needs its
  own radio image (`analogascention-dmafuse.img`). kestrel-gnd builds `aa_fusion.c` (the engine calls a few of its
  functions) but not with `AA_FUSION`: the engine then has the do-nothing versions of the pair stream's radio side
  and never starts it, whatever the environment says;
- carrier placement that follows the picture's brightness, opt-in (`AA_PLACE=1`; off by default).
`aa_engine.h` only gained `aa_fusion_active()` (0 here, always): nothing kestrel-gnd calls changed.

Not taken: its copy of ar_libre's client library (`engine/arlink.c`). In PandoraOS the engine has a client of its own,
ar_libre's source built into the program under other names (`third_party/ar_libre/README.md`): the HD link keeps the
`libar8030_client.so` it always had. That source has the three calls AnalogAscention added to its copy
(`arlink_post`, `arlink_set_heartbeat`, `arlink_devfd`) from ar_libre's `analog-native` branch on. `arlink.h` here is
that library's header. The engine calls no other function of it than before. (Its copy's change since beta4 - its
timed waits on the monotonic clock instead of the wall clock - is that library's business, not the engine's.)

Changed for PandoraOS (each place is marked `PandoraOS:` in the code):
- `ardsp.h`, `ardsp.c`, `dma_wide.inc`, `aa_engine.c`: three run-wide switches are variables (`ardsp_run_debug`,
  `ardsp_run_sweep`, `ardsp_run_dmaw`) instead of environment variables set with `setenv` while the process has other
  threads; the wide stage's switch follows each run instead of the first one of the process;
- `aa_engine.{c,h}`: `aa_status_t.samples`;
- `aa_engine.c`: the sharpness, detail and chroma gate setters do nothing without a running demodulator;
- `aaf.c`, `aaf_split.inc`: holes in the stream (the radio threw samples away): the lines in them are neither found nor
  missed, a picture is carried over up to 178 ms, and the rows in them keep the field before's luma and colour. Holes of
  up to 10 lines are made again from the rows around them (`hole_span`), and holes without a lock are counted too;
- `aa_level.h`, `aa_engine.c`: the P1's angle stream has its gain set for a smaller carrier (the VRX Pro's as before), and
  `aa_set_level_trial()` compares the two in testers' builds;
- `aaf.c`, `aaf_split.inc`: the step over the gap between two bursts is told by three steps on each side (`gap_weights`), and
  the time stamps place a unit behind a hole or without a stamp before it (`tl_confirm`); `aa_fast.{c,h}`, `aaf.h`: counters of both;
- `aaf.c`, `aaf_split.inc`: the reads' places, the medians and the slot rows with fewer instructions, the pictures bit for bit the same;
- `aaf.c`, `aaf_split.inc`: the slots at a unit's change (147 a field) from the steps on both sides and the carrier's phase (`demod_hole`);
  the noise threshold no longer lowers every colour (`cfirm`); the stage 2 row filter comes in later (`wk_eval`);
- `aaf.{c,h}`, `aaf_split.inc`: a row whose picture is gone stays the field before's for two fields at most, by the clock
  (`keep_row`; a longer loss shows the signal as it comes, as before), and a dip of a few lines on a strong signal gets the
  weak signal's click repair, noise filter and median, those lines alone (`fade_scan`, `line_end`);
- `aa_engine.c`: how much stronger the other antenna has to be follows the signal (`rdiv_hy`);
- `aa_shed.h`: frames the radio threw away count in a field left out; `aa_way()` also gives the radio's own processor's time;
- `aa_late.h`, `aa_engine.c`: mode 59 with the decoder on the reader's thread (the VRX Pro): frames that waited longer than
  20 ms are thrown away instead of decoded, a decoder too slow for the stream leaves out whole fields, and
  `aa_field_stale()`, `aa_way()` speak for that mode too. (The P1's angle stream: `aa_shed.h`.)

Changed here, on top of PandoraOS's:
- `aaf_split.inc`: the packs under way between the decoder's two threads are 2 to 8 (`AAF_PACKS` in the environment, 2 as
  before when it is not set). kestrel-gnd runs with 4: with the HUD and the display's work on the same two cores, the
  first stage waited for the second with 2.
- `aaf.c`, `aaf_split.inc`: where the windows' top moves (`T1`, up to once a field), the black level of the line being
  drawn moves with the slots. It did not: the rest of that line came out up to 20 levels darker. On one thread that is
  in the vertical blanking; on two the move comes some packs later, a dark line in the picture (rows 15 - 32 with 2
  packs, 49 - 68 with 4).
- `aaf.c`: the level colour fix costs an AR9311 no measurable time (it took every second field before). Its table was
  made again about 40 times a field for a few 10 kHz of noise in the levels: now by the field's first row, and within it
  only where they moved by 0.15 MHz (about 8 times). Every 4th level of it is worked out, and a colour cell takes the
  entry at its four pixels' mean level instead of the mean of four entries. Against the old way: 0.3 - 0.7 levels mean.
  On a colour chart the hue error went from 33 to 16 degrees rms with the fix.
- `aaf.c`: on a strong signal a line's start is where its sync edge is half way, by the line's own two levels, no longer
  the share of sync level in the 24 slots around it: the radio's notch at the LO and an AC coupled carrier moved that by
  up to 0.37 us down a field, and the picture's top bent sideways. Now 0.014 us at most on five recordings.
  Only over 23 dB C/N (`strong_now`): one crossing is noisier than the share. Nor where the level before it is far below sync
  level or the two are 8 slots apart: after a disturbance it was a dip before the sync (one field 1.8 us off).
- `aaf.c`, with `AAF_JOIN=1` (kestrel-gnd sets it on the AR9311; off by default): where the radio's reads stretch by a few
  clock steps, the stretch goes to the join of two blocks unless the next block's first reads clearly say otherwise, and
  that is settled before the block's end is decoded; a step back followed by a stretch is no longer netted off; the whole
  block's check comes right after a block without a stamp or a long stretch, not up to 63 blocks later. The coloured
  and white dashes on a plain wall: 173 -> 18 and 481 -> 50 in two 0.45 s recordings. About 5 % more decoder time.
- `aaf.c`, `aaf_split.inc`: header byte 25 bit 7 says that the radio's DMA wrote both blocks of a frame in one transfer
  (its image from 2026-12-30 on: half the long pauses at the joins gone, 2.7 - 4.1 -> 1 %). Between them is then a
  burst's gap, 336 bins, not 672, and a frame is 4538 slots, not 4540. Streams without the bit decode as before, bit
  for bit; a decoder without this shows such a stream badly, so the radio's image and this belong together.
- `aaf.c`, with `AAF_JOIN=1`: that image delays a read by 1 or 2 steps at the same place of every frame (bursts 5, 8, 93),
  too little for one block's signal to show exactly where. The place found most often is learnt and taken where the
  block's own evidence is not clearly against it: 72 -> 39 dots in three 0.45 s recordings (63 with the image before).

kestrel-gnd also sets `AA_FAST_SPLIT=8` and, on this radio, `AA_RDIV=0`: with the engine's line-timing messages to the
radio the sample stream stopped for 1 to 5 s about once a minute (9 stops in 560 s; none in 1093 s without them). Where
the radio's firmware waits was not found. The antenna still follows the signal, at the radio's own unit boundaries.
With `AA_RDIV=0` goes `AA_D53_GST=7`, a time stamp every unit: at the default 5 the radio then stamps under 1 % of the
units, and the decoder guesses the reads' places (burst noise 0.44 - 0.77 instead of 0.04, colour noise 15 - 17 levels
instead of 4 - 5, on raw recordings of one transmitter at 33 dB; the decoder's load is the same).

The rest is AnalogAscention's as it is. What kestrel-gnd needs (HD and analog in
one process) is AnalogAscention's own now: each `aa_start()` starts from scratch (queue, sequence counters, threads,
counters, gain, search, the receive filter, the AFC and the narrow filter's AUTO), `aa_stop()` closes the sample
socket (without that, arlink.ko stays in use and the radio cannot be reloaded for HD), frees the demodulator, joins
each thread once and may be called again, and a start that fails after connecting lets the radio go (see
`aa_engine.h`). AnalogAscention tests it with `engine/tests/restart_test.c` (`make apptest`).

kestrel-gnd's side is `analog/` (the receiver: the radio switch, the engine, its fields to the renderer) and
`system/gnd/analog.hpp` (the part the HUD sees).
