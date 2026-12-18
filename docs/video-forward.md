# Video forward (goggles that decode the stream themselves)

`radio/video_forward` passes the air unit's video on, unchanged, to goggles
that decode it with their own hardware: DJI Goggles 2 running HaloOS, plugged
into the VRX Pro's USB-C. Nothing is decoded or encoded again on the VRX. Each
H.265 slice leaves the moment the radio hands it over (`VideoSink::on_slice`),
so the goggles see the air unit's own stream one USB hop later. The VRX's own
screen, HUD and DVR run as before.

It costs nothing until goggles ask for it. kestrel listens on UDP 5701 and
sends no video until a hello arrives.

## Connection

The VRX Pro is already a USB network device: CDC-NCM at `192.168.3.1`
(`S30usbgadget`). HaloOS gives the goggles `192.168.3.2`. The same works over
the VRX's WiFi from any address, because the video goes to wherever the hello
came from.

## Protocol

All integers are little-endian.

**Goggles → VRX, UDP 5701** (8 bytes):

| Bytes | Field |
| --- | --- |
| 0–3 | magic `VRXC` (0x43585256) |
| 4 | command: 0 HELLO, 1 IDR (a keyframe, please) |
| 5–7 | 0 |

The goggles send HELLO every second. Three seconds without one, and the
forwarding stops. The first HELLO and every IDR ask the air unit for a keyframe
(`take_keyframe_request`); the radio asks at most every 1.5 s.

**VRX → goggles, UDP to the hello's source address and port (HaloOS: 5700)**.
Each datagram is a 24-byte header followed by at most 1400 bytes of the
stream:

| Bytes | Field |
| --- | --- |
| 0–3 | magic `VRX1` (0x31585256) |
| 4–5 | header length (24) |
| 6 | codec: 1 H.264, 2 H.265 |
| 7 | flags: 1 keyframe, 2 the picture's first datagram, 4 its last |
| 8–11 | picture number (one more for each picture) |
| 12–15 | payload length |
| 16–23 | when the picture's first slice arrived (µs, the VRX's monotonic clock) |

A picture is its slices, Annex-B, in the order they came. A keyframe carries
the stream's VPS, SPS and PPS in front of its first slice. When the radio does
not yet know which slice is a picture's last (while it learns the slice layout),
`on_picture` closes the picture with an empty datagram flagged *last*. A picture
whose end never came is dropped by the goggles when the next picture's first
datagram arrives.

While goggles listen, `needs_stream()` asks the air unit for whole pictures:
the goggles' decoder takes one stream, not strips.

## Checking it on a PC

HaloOS ships `tools/fpvos/vrx_check.py` (Python 3, no extra packages). It does
what the goggles do: says HELLO, reassembles the pictures, counts fps, Mb/s,
losses and keyframes, asks for keyframes, and with `--save out.h265` writes the
stream for `ffplay`.

## The goggles' side

The goggles' side is HaloOS's fpvOS mode, the last row of the aircraft list. It
runs an H.265 receiver into DJI's hardware decoder. The decoder starts on a
keyframe, and after a loss an intra-refresh stream is decoded through. The
receiver asks for a keyframe when it starts and when a stream with regular
keyframes loses one.
