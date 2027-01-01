# AnalogAscention's engine

The analog 5.8 GHz receiver's engine from [AnalogAscention](https://github.com/abdukir/AnalogAscention)
(GPL-3.0-or-later, `LICENSE`), at commit 369c97a (2026-12-31, its branch `feature/sdio`, on 9c9c14a of `develop`): `engine/aa_engine.{c,h}`,
`engine/ardsp.{c,h}` as committed (its `frame_v3.inc` is not taken: `ardsp.c` has it spliced in, and at this commit
`ardsp.c` is the newer of the two - the colour gate's strong-signal thresholds are only in `ardsp.c`), the DMA stream's
stage 1 (`engine/frame_dma.inc`, `dma_wide.inc`, `dma_audio.inc`, `dma_l45.inc`, which `ardsp.c` includes, and
`engine/dma_tl.{c,h}`, `dma_tl4.{c,h}`, `dma_l5.h`), the fast decoder (`engine/aa_fast.{c,h}`, `engine/aaf.{c,h}` and
the parts `aaf.c` includes, `engine/aaf_pairs.inc` and `aaf_split.inc`, with `aa_late.h` and `aa_work.h`), the two-antenna pair stream (`engine/aa_fusion.{c,h}`),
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

Both boxes build this one copy: the VRX Pro (`CMakeLists.txt`, Cortex-A55) and the AR9311 receivers
(`cmake/ascent.cmake`, Cortex-A53, `AAF_PH32`: no half precision in the CPU). The AR9311's radio is on SDIO and sends
mode 59 with its own image, `analogascention-sdio.img`. For it `analog/receiver.cpp` sets, each only if the environment
has no value:
- `AA_FAST_SPLIT=8`, `AAF_PACKS=4`: the decoder in two stages on the two cores, four packs of eight units between them;
- `AA_RDIV=0`: no line timing for the radio. With it the sample stream stopped for 1 to 5 s about once a minute (9 stops
  in 560 s; none in 1093 s without). The antenna still follows the signal, at the radio's own unit boundaries;
- `AA_D53_GST=7`: a time stamp every unit. At the default 5 the radio, without the line timing, stamps under 1 % of them;
- `AAF_JOIN=1`: where the radio's reads stretch by a few clock steps, the stretch goes to the join of two units;
- `AAF_KEEP=2`: a lost row stays the field before's for two fields.

Not taken: its copy of ar_libre's client library (`engine/arlink.c`). The engine runs on the client kestrel-gnd
already links (ar_libre's `libar8030_client`), which has the three calls AnalogAscention added to its copy
(`arlink_post`, `arlink_set_heartbeat`, `arlink_devfd`) from ar_libre's `analog-native` branch on. `arlink.h` here is
that library's header. The engine calls no other function of it than before. (Its copy's change since beta4 - its
timed waits on the monotonic clock instead of the wall clock - is that library's business, not the engine's.)

Changed for kestrel-gnd, in four places, all for the AR9311's two slow cores; a new copy of the engine needs them put
back.

1. With no picture for a while the decoder rests (`aa_rest.h`, a file of ours; in
`aa_engine.c` the lines that name it or `rest_`; `aa_set_rest` and `aa_resting` in `aa_engine.h`). It looks for a
picture in bursts of 40 ms, 0.2 s apart, where on an empty channel it took both cores of an AR9311 whole. Off unless
asked for: `analog/receiver.cpp` asks on the AR9311 receivers, not with No Signal SNOW.
2. Every second field while the menu is open (`least` in `aa_late.h`, `aa_set_half_rate`, `aa_field_stale`): the menu's redraws get the
CPU time. Off unless asked for, as above.
3. No noise filter on a picture without noise (`aaf_nr_idle` in `aaf.{c,h}`, asked in `aa_fast.c`'s `rows_720`): over
28 dB C/N, until under 25. Only with the decoder in two stages.
4. The level colour fix four cells a step (`lf_row`, its table `lf_k`): the same picture to the bit, in less time.

The other files are AnalogAscention's as they are. What kestrel-gnd needs (HD and analog in
one process) is AnalogAscention's own now: each `aa_start()` starts from scratch (queue, sequence counters, threads,
counters, gain, search, the receive filter, the AFC and the narrow filter's AUTO), `aa_stop()` closes the sample
socket (without that, arlink.ko stays in use and the radio cannot be reloaded for HD), frees the demodulator, joins
each thread once and may be called again, and a start that fails after connecting lets the radio go (see
`aa_engine.h`). AnalogAscention tests it with `engine/tests/restart_test.c` (`make apptest`).

kestrel-gnd's side is `analog/` (the receiver: the radio switch, the engine, its fields to the renderer) and
`system/gnd/analog.hpp` (the part the HUD sees).
