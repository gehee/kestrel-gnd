# The ground as a plane in the AR tracker: how it was measured (26 Dec 2026)

It is in `ar/vio.*` behind `VioConfig::plane` (0, off, is the tracker exactly as it was:
the same output to the last digit on 11 stretches; the goggles' switch is `ar_ground_plane`). What it makes, and what the flights hold, stays out of the repo, in
`~/Sandbox/ar-racing-analysis/ground-plane`.

**How it works.** Three more numbers in the filter: how high the ground is under the quad, and its two slopes. A corner that the
pictures alone place well (its height known to 1 m, nearer than 40 m, seen from above) and that lies near that plane is
held to it, loosely (1 m). The plane may change only very slowly: it is one plane for the whole field.
The settings that did best are the defaults now: `--plane 1` is all of them, the barometer trusted a little less
with it (6 m for 4, `--plane-baro`).

## Again

```
S=~/Sandbox/ar-racing-analysis/pose-audit/sfm/bin/python
bash build.sh score_base      # at a clean checkout: the tracker without this
TESTS=1 bash build.sh prod    # this tree; then export BINARY=prod
bash prodscore.sh prod        # with and without, all flights
$S trust.py prod_on IK        # when it is trusted
$S run.py se_on IK --plane 1 --seat 1 && $S seated.py IK se_on   # gates dropped, seated and seen again
$S prep.py I                  # a stretch of a flight (segs.py) made ready: pictures, HUD masked
bash refs.sh I                # its true path from the video, up to half an hour
$S run.py map IK --plane 2 && $S run.py off IK && $S gndscore.py IK off
$S sweep.py IK off= 'baro6=--baro 6' 's1b6=--plane 1'
$S alone.py IK a_off= 'a_s1=--plane 1'   # no GPS, no barometer (of the prototype: the product has no plane then)
$S seat.py IK s1b6            # how far a gate's foot is from the grass
$S relief.py IK               # how flat the field is
python3 room.py               # the made-up room (ti.cpp and its pictures first); made-up ground: tools/test/ar_plane_test.cpp
bash cost.sh
```

A to H: 24 Dec (`pose-audit/d24`), the settings chosen on these. I, J, K: 26 Dec 18:53. L, M: 26 Dec 20:48.
E and F (24 Dec) and L have no true path to be trusted, and are not scored.
J and M are not scored either: J's fit stopped on "database is locked" (run `fit.py J ... fit` alone, then `ref.py J`),
and M's matching was not finished.

## What came out of the prototype (middle value, worst tenth in brackets)

The product is within 0.04 m, 0.03 degrees and 2 px of it: `docs/ar-gates.md`, "What it was tested with".

| | as is | barometer 6 m only | plane + barometer 6 m |
|---|---|---|---|
| height, 24 Dec, six flights, m | 0.99 (2.75) | 0.89 (2.51) | 0.69 (2.14) |
| height, 26 Dec, I and K, m | 1.01 (2.55) | 0.99 | 0.71 (2.24) |
| tilt, I and K, degrees | 1.44 (3.05) | 1.31 | 0.98 (2.91) |
| gates from 10 m, I and K, px of 1080p | 51 (116) | 50 | 40 (100) |
| ground slide, I and K, px/s | 21 (59) | 19 | 17 (51) |
| sideways, I and K, m | 0.59 | | 0.60 |

A gate's foot from the grass, I and K: 1.00 (2.92) m at take-off height; 0.44 (1.17) on the plane; 0.34 to 0.39 (1.8) from the
tracker's own corners there. A plane that follows the ground locally gained nothing. Indoors (made-up room) no setting helped.
Without a GPS: mixed on the flights, twice as bad sideways on the made-up field (`ar_vio_test` fails its limits).
Cost on the Mac: 0.111 to 0.125 ms a picture. Not run on the VRX Pro.
