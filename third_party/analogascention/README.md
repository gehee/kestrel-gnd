# AnalogAscention's engine

The analog 5.8 GHz receiver's engine from [AnalogAscention](https://github.com/abdukir/AnalogAscention)
(GPL-3.0-or-later, `LICENSE`), release v0.1.0-beta3: `engine/aa_engine.{c,h}`, `engine/ardsp.{c,h}`
(with `frame_v3.inc` already spliced in, as the release ships it), `engine/aa_latdbg.{c,h}` and
`engine/arlink_uapi.h` (ar_libre's driver interface, unchanged).

Not taken: its copy of ar_libre's client library (`engine/arlink.c`). The engine runs on the client kestrel-gnd
already links (ar_libre's `libar8030_client`), which has the three calls AnalogAscention added to its copy
(`arlink_post`, `arlink_set_heartbeat`, `arlink_devfd`) from ar_libre's `analog-native` branch on. `arlink.h` here is
that library's header.

Changed for kestrel-gnd, each marked `kestrel-gnd:` in `aa_engine.c`: the engine is started again after each
`aa_stop()` (HD and analog in one process), so `aa_start()` sets `running`, `aa_stop()` frees the demodulator and
closes the sample socket (without that, arlink.ko stays in use and the radio cannot be reloaded for HD), and a start
that fails after connecting lets the radio go.

kestrel-gnd's side is `analog/` (the receiver: the radio switch, the engine, its fields to the renderer) and
`system/gnd/analog.hpp` (the part the HUD sees).
