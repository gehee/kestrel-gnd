# The AR without a graphics chip

The DJI Goggles 3 have none, so the processor would have to draw the AR, beside the radio and the video.
`render/soft_mesh` does that; this measures it. Nothing here is in a release.

```sh
tools/bench/soft_mesh/build.sh OUT && OUT/soft-mesh-bench check && OUT/soft-mesh-bench draw     # 64-bit ARM Linux
ANDROID_NDK_HOME=... tools/bench/soft_mesh/build.sh OUT goggles                                # for the goggles
tools/bench/soft_mesh/run.sh OUT [GAME.mesh...]                                                # on them, by USB
```

`AR Gates` is the gates' own code (`ar/scene.cpp`) on a made-up course. A game is flown by `modkit-check` with `--meshes FILE`,
which keeps some of the pictures: the triangles `ModScene::draw_flat` makes of its models for a 960 x 540 picture. Only the
drawing of those is timed: making them is not (`modkit-check` prints how long that takes on the computer it runs on).

`run.sh` only computes: nothing goes to the goggles' screen, and neither the radio, the decoder nor a file of DJI's is
touched. So the time to hand a picture to the screen is not in the figures.

`check` compares with a plain drawing of the same triangles. Two things are given up for speed:

- the AR is drawn at half the screen's width and height and enlarged: a line under one drawn pixel wide looks broken;
- colours are worked out before enlarging: an edge between something solid and something see-through is a little off.
