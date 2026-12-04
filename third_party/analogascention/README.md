# AnalogAscention's engine

The analog 5.8 GHz receiver's engine from [AnalogAscention](https://github.com/abdukir/AnalogAscention)
(GPL-3.0-or-later, `LICENSE`), at commit 90c63e0 (2026-12-04: release v0.1.0-beta4 plus one engine fix for restarts
in one process, branch `engine-restart-reset-beta4`, for its next release): `engine/aa_engine.{c,h}`, `engine/ardsp.{c,h}`
(with `frame_v3.inc` already spliced in, as the release ships it) and `engine/frame_dma.inc` (which `ardsp.c`
includes), `engine/aa_latdbg.{c,h}`, `engine/aa_rxlog.{c,h}` and `engine/arlink_uapi.h` (ar_libre's driver interface,
unchanged). Since v0.1.0-beta3:
- the engine can be started and stopped any number of times in one process (below);
- the picture settings have wider ranges and more of them (`aa_picture_t`: gamma in hundredths, white level, colour
  temperature, tint; sharpness up to 7), and Colour OFF gives black and white;
- the receive gap no longer wanders into the picture after a long weak signal (the sweep's two guards);
- the read period of each stream frame is taken from its stamps, so the engine reads both the radio image of
  v0.1.0-beta3 (46 cycles a read, one chain) and the newer ones (chain B read as it is, 48 cycles), and per-line
  diversity's chain flags when an image sends them;
- faster sync, always on: a fade (a hand over the antenna, a turn of the quad) is coasted through with the lock's
  levels instead of acquired again from cold, a transmitter switched on after noise is checked against the noise's
  stale window, and the first field after a lock is placed at once;
- weak-signal decoding, always on and acting only below its C/N threshold: robust tracker levels, click repair, sync
  acquisition at low C/N;
- an LO AFC (the tracked sync tip steers the LO, at most +-1.5 MHz; `AA_AFC=0` turns it off), a stalled-step guard,
  and the automatic gain stops at hint 97;
- options that are off until called, and that kestrel-gnd does not call yet: the narrow receive filter
  (`aa_set_narrow`: 0 off, 1 AUTO, 2 ALWAYS), the weak-signal assist, the fade hold, the diversity scheme
  (`aa_set_diversity`, `aa_set_weak_assist`, `aa_set_fade_hold`), and a reception log (`aa_rxlog_*`). AnalogAscention's
  own receiver turns narrow AUTO, assist AUTO and a 1 s fade hold on by default (its settings version 6);
- a second sample path (`aa_config_t.sample_path` = 1, DMA) for a variant of the radio image that fpvOS does not
  install. `aa_config_default()` gives 0, the CPU path on the radio image fpvOS installs, as before;
- `aa_status_t` has more fields at its end (`narrow`, `afc_khz`, `sample_path`).

Not taken: its copy of ar_libre's client library (`engine/arlink.c`). The engine runs on the client kestrel-gnd
already links (ar_libre's `libar8030_client`), which has the three calls AnalogAscention added to its copy
(`arlink_post`, `arlink_set_heartbeat`, `arlink_devfd`) from ar_libre's `analog-native` branch on. `arlink.h` here is
that library's header. The engine calls no other function of it than before.

Not changed for kestrel-gnd: the files are AnalogAscention's as they are. What kestrel-gnd needs (HD and analog in
one process) is AnalogAscention's own now: each `aa_start()` starts from scratch (queue, sequence counters, threads,
counters, gain, search, the receive filter, the AFC and the narrow filter's AUTO), `aa_stop()` closes the sample
socket (without that, arlink.ko stays in use and the radio cannot be reloaded for HD), frees the demodulator, joins
each thread once and may be called again, and a start that fails after connecting lets the radio go (see
`aa_engine.h`). AnalogAscention tests it with `engine/tests/restart_test.c` (`make apptest`).

kestrel-gnd's side is `analog/` (the receiver: the radio switch, the engine, its fields to the renderer) and
`system/gnd/analog.hpp` (the part the HUD sees).
