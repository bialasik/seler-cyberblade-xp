# Shorter glFinish wait by limiting Z16 reads

19.12.2026 · Tecra 8200 · CyberBlade XP 1023:9910 rev. 63h · Win98 SE

**Decision.** Leave `zskip=0` as default. `zskip=4` helps at 1024×768, especially with overlapping effects. At 640×480 it lowers average FPS.

In [measurement 31](31-triangle-command-continuation.md), the final GPU wait in `glFinish` took about 13 ms at 1024×768. The chip needs some of this time to execute the last list. We measure whole-frame time. Merely moving the wait to an earlier call would make the counter look better. In these trials `glFinish` still waits for drawing to finish.

## How the option works

New `zskip` values in `[gl]` require a rebuilt ICD. Default remains 0. Variant 4 enables bands, and 5 additionally compares boundaries against Z16 in the card before every sixteenth presentation. Reads in 5 are expensive; use 4 for performance measurements. Variants 1–3 are described in [W2.3](27-performance-plan.md).

1. When writing depth, the ICD maintains lower Z bounds in RAM for 16×16 tiles. For small outlines, vertex minimum with a margin is enough. For larger outlines with gradient below 512 Z16 units/px, [zb_band_write](../gl/zband.h) adds a plane-derived bound. Steps between tiles have eight fractional bits and are rounded down. The inner loop adds integers. Writes with unknown depth lower the bound to zero.
2. A candidate is a triangle with area at least 16 384 px² before scissors, with blending, Z16, LESS or LEQUAL, no Z write, stencil, or depth offset. GL_FLAT and the `sqclip` path are among those disabled. After `alphaclip=2`, tightened scissors are considered.
3. For each horizontal band, check tiles in the triangle range with two-pixel margin at edge intersections. The triangle's upper Z bound with margin must pass against every lower bound. With LESS, equality requires keeping the test. Margin is based on interpolation measurements in GLBENCH q from W2.3; at 4 and 5 minimum `zmargin` is 8.
4. Merge adjacent bands with the same decision. [zs_emit_bands](../gl/hwtri.c) emits original vertices in disjoint scissors, preserving layer order. It disables Z testing only in bands with proof. If there is no proof anywhere in the triangle, use normal emission.

## Rejected queued variant

The first version wrote XYZ to RAM and calculated bounds while waiting for the previous list to be fetched. It calculated remaining bounds before the first large effect. Of 2 501 434 writes, only 63 805 (2.55%) were processed during the wait. In `demo001` at 1024×768, total intervals rose from 53.305 to 53.807 s despite final wait dropping from 13.35 to 9.89 ms. The queue and wait-loop changes were removed. Logs `Q1024A1`, `Q1024B1`.

## Validation

The host test checks LESS and LEQUAL cases, partial Clear, surface generation changes, guard band, and random geometry. Across 160 241 trials, it produced 1581 partial splits. The test compares pixel depth to a reference model. It also checks that new bounds after writes did not exceed W2.3 bounds. It also passed with ASan and UBSan.

New scene `GLBENCH i` in a 640×480 window includes an occluder and eight blended layers, alternating LESS and LEQUAL, application scissors, and a final triangle with Z write. Over 30 measured frames, average time dropped from 22.30 to 16.53 ms. Including warmup, 496 triangles split into 1488 bands. Color sums `23cfda6a` and Z16 `a8b09c77` match baseline in both versions. Standard GLBENCH jk in the first version matched in 11/11 scenes, but had no split candidates.

In both versions, `zskip=5` ran 86 Z16 checks in Quake III at 1024×768. Each series checked 264 192 tiles, with no bound overstated (`ZCHECK`, `TCHECK`). This read checks Z state at selected points. Full game images were not compared. Changing scissors may change interpolation rounding, as in [W2.1](27-performance-plan.md).

Local results in `work/results/z32`. Each ICD log also contains earlier processes; read the last one. `S0`, `S4`, and `S42` are respectively baseline, queued, and final versions of the occluder scene.

## Quake III Arena Demo 1.11

Private DLL in `C:\TRIDTEST\Z32` from 19.12 at 21:03:23, identical for A (`zskip=0`) and B (`zskip=4`). Fullscreen, RGB565/Z16, `demo001`, Z profile as in [31](31-triangle-command-continuation.md), `flip=1`, `lazyfinish=0`, `cmdreuse=0`, `dither=0`, `log=1`, `frametimes=1`. Each measurement starts a new process. Game reports FPS for 1346 frames. Sum and percentiles cover last 1345 intervals. Column 5% covers the same 68 indices selected from slowest A1 frames at each resolution. `finish` counter is process average including startup.

| Trial | FPS | Total [s] | p95 / p99 [ms] | 5% [ms] | ≥40 ms | finish [ms] |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| T1024B1 | 25.6 | 52.59 | 56.7 / 77.0 | 68.16 | 466 | 11.99 |
| T1024A1 | 25.3 | 53.27 | 58.9 / 81.2 | 71.94 | 480 | 13.07 |
| T1024A2 | 25.2 | 53.34 | 59.0 / 80.8 | 72.02 | 486 | 13.21 |
| T1024B2 | 25.6 | 52.57 | 56.5 / 76.7 | 68.15 | 461 | 12.17 |
| T640B1 | 50.0 | 26.93 | 27.5 / 34.6 | 31.67 | 3 | 1.34 |
| T640A1 | 50.9 | 26.43 | 27.5 / 35.9 | 32.32 | 7 | 1.92 |

At 1024×768 both banded runs shortened the demo. Average interval sum fell from 53.306 to 52.579 s (−1.36%, about 0.54 ms per frame). Across the 68 heaviest frames, average fell from 71.98 to 68.15 ms (−5.3%). Intervals 937–942, zero-based, fell from 96.38 to 89.38 ms (−7.3%). In both B trials, log shows 16 167 candidates, 10 195 hits, and 32 351 emissions for those hits. `finish` dropped from 13.14 to 12.08 ms, and `kickwait` from 10.79 to 9.55 ms. Some savings are consumed by the driver itself tracking depth and extra emissions.

For 151 intervals where earlier trace from [14](14-opengl-mesa-and-frame-time.md) indicates at least 2 Mpix blending with a destination other than ONE, average dropped from 60.42 to 57.72 ms (−4.5%). This compares the same frame numbers at lag 0. Area comes from a separate trial. Across 673 fast frames, average remained 31.8 ms.

One pair was run at 640×480. Despite p99 improving, total interval time rose 1.89%. List launches increased from 13 729 to 22 998. Further work should limit Z tracking in scenes where CPU is already falling behind while preparing commands.

## Reproduce analysis

```sh
make -C gl
make -C tools/tecra/bench check
cc -std=c99 -O2 -Wall -Wextra -Werror tools/tecra/tests/zbound.c -o /tmp/zbound && /tmp/zbound
python3 -I tools/tecra/frametimes.py --last 1345 work/results/z32/T1024{A1,B1,A2,B2}.LOG
python3 -I tools/tecra/frametimes.py --last 1345 work/results/z32/T640{A1,B1}.LOG
python3 -I tools/tecra/q3/impact.py --lag 0 work/results/q3/q35-persp.tridgl work/results/z32/T1024{A1,B1,A2,B2}.LOG
```

## Repeat after [ZPLACE](34-zplace.md) · 20.12.2026

In private Z32 on the same ICD build, four runs of demo001 were made in order A1, B1, B2, A2. A means `zskip=0`, B means `zskip=4`. Other settings as above. The 5% column uses 68 indices from the **earlier** T1024A1 or T640A1, regardless of new series. Times and list launch counts are averages of two runs per variant. Runs cover the whole process; times cover the last 1345 intervals.

| Mode | Console FPS (1 / 2) | Total [s] | p99 [ms] | 5% [ms] | List launches |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1024×768 A | 25.3 / 25.3 | 53.288 | 81.05 | 72.07 | 6456.5 |
| 1024×768 B | 25.6 / 25.6 | 52.556 | 76.75 | 68.17 | 6940.5 |
| 640×480 A | 50.9 / 51.0 | 26.409 | 36.81 | 32.14 | 13 758.5 |
| 640×480 B | 49.6 / 49.8 | 27.085 | 34.97 | 31.78 | 24 715.5 |

At 1024×768, bands shortened demo time by 1.37%, slowest group by 5.41%, and intervals 937–942 by 7.40%. Across 151 intervals with large blend area per earlier trace, time fell from 60.44 to 57.71 ms. Both B logs show 16 167 candidates, 10 195 hits, and 32 351 emissions.

At 640×480, demo time rose by 2.56% despite p99 improving by 4.99%. Both B runs had 8229 candidates, 4725 hits, and 15 727 emissions. List launches rose by about 80%. This supports a separate measurement of split and Z tracking cost. Keep default 0.

All processes exited with code 0, without GPU timeouts. No image comparison was performed. Private INI was restored and checked byte-for-byte. Logs and game consoles are in `work/results/q3z34`.

```sh
python3 -I tools/tecra/frametimes.py --last 1345 work/results/z32/T1024A1.LOG work/results/q3z34/1024*.LOG
python3 -I tools/tecra/frametimes.py --last 1345 work/results/z32/T640A1.LOG work/results/q3z34/640*.LOG
python3 -I tools/tecra/q3/impact.py --lag 0 work/results/q3/q35-persp.tridgl work/results/q3z34/1024*.LOG
```
