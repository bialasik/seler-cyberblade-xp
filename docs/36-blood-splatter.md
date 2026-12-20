# Blood splatter and blending costs on the CyberBlade XP

## What drives GPU load

In the saved demo001 at 1024×768, changing `com_blood` and `cg_gibs` together from 1 to 0
raised performance from 25.2 to 26.7 FPS. Across the same 68 slowest intervals from the baseline run,
the average dropped from 72.23 to 55.04 ms. The comparison also includes gibs.
Local data is in `work/results/fx36/{list,off}.LOG` and the corresponding qcon files.

The demo texture list and alpha distribution make it possible to identify object 1233 from docs/09
as `gfx/damage/blood_spurt.tga`, and 1229 as smoke. For 1233, the triangle area before
the Z test across intervals 937–942 is 48.83 million pixels. Of 4096 texels, 2215 have
zero alpha after conversion to RGBA4444. Small drops near the edges limit how much a single
rectangle can help. Filtering and mutual occlusion mean the fraction of empty texels does not
directly determine the possible savings.

## Experimental option

`alphaclip=3` starts from the mode 2 outline. For eligible 64×64 textures, when the base
level is uploaded it computes prefix sums of the counts of texels with nonzero alpha (8450 B RAM).
It runs after the alphazero checks, with constant 1/w, UV in [0,1], while magnifying,
without frontsort for the triangle, and with `zskip=0`. The minimum area is 32 768 px².
In up to 16 horizontal bands, it tightens the scissors from both edges in 8 px steps.
Each step requires an empty rectangle in UV with a one-texel margin.
The original vertices, blend order, Z test, and alpha threshold are retained.
If there is no mask or the gain is small, mode 2 is used. The driver does not check the texture name or game.

In the first trial, a 16 px step and threshold of 8192 + 1500 × number of bands yielded 0 hits out of 901.
With an 8 px step and threshold of 2048 + 350 × number of bands, we got 715 hits and 10 975 bands.
The `cut_kpx` counter sums the area of clipped rectangles, including areas outside the triangle.
This is a profitability heuristic. The cost of extra commands limits the gain.

## GLBENCH u, Tecra 8200, 20.12.2026

Place ALPHA.BIN, 4096 alpha bytes in texture row order, in the program's private directory.
For a local copy of the demo with an uncompressed 64×64 BGRA TGA, the input can be reproduced
from the repository directory with the command

```sh
mkdir -p work/results/ab36
python3 -I - <<'PY'
from zipfile import ZipFile
with ZipFile("work/tecra/q3demo/pak0.pk3") as pak:
    a = pak.read("gfx/damage/blood_spurt.tga")[21:16402:4]
assert len(a) == 4096 and sum(x < 16 for x in a) == 2215
open("work/results/ab36/alpha.bin", "wb").write(a)
PY
```

`GLBENCH.EXE AB.TXT ur` in a 640×480 window, RGB565/Z16, `dither=0`, `cmdreuse=0`,
`zskip=0`, `alphacut=0`. Synthetic colors. Read back color and Z for one
and 12 sprites before measurement. Then 30 identical frames with 12 rotated layers, Clear and SwapBuffers.
Order: 2, 3, 3, 2.

| alphaclip | µs/frame | Average |
|---|---|---|
| 2 | 25 248 and 25 226 | 25.237 ms |
| 3 | 24 064 and 24 075 | 24.070 ms |

Frame time was 4.6% shorter in this scene. The Z checksum was f539fdc5 in both images and both
modes. RGB changes relative to 2 affect 109 pixels with one splash and 435 with twelve, out of
307 200, at most 9/255 per channel. In a private control variant, after each split triangle we
redrew all omitted fragments of its original scissors. Both BMPs were byte-identical to mode 3.
This points to interpolation rounding when scissors change (docs/27).
Local data is in `work/results/ab36/` (2c, 3c, 3cb, 2cb, full).

The CPU test `tools/tecra/tests/alphaband.c` checks disjointness and coverage of all samples with
a nonzero neighbor in the bilinear filter on random masks. Across 200 triangles it retained
623 723 such pixels. It does not simulate card rounding. Mode 2 remains the default.

## Quake III demo001, 1024×768, all effects

One run of mode 3 with `com_blood=1`, `cg_gibs=1`, `r_dynamiclight=1`, `flip=1`
and `lazyfinish=0` yielded 25.3 FPS versus the earlier 25.2 FPS in mode 2.
The total for 1345 intervals fell from 53.30 to 53.18 s, and the average time of the same 68
slowest baseline intervals fell from 72.23 to 71.52 ms. The log confirms use of bands for
932 of 1404 checked triangles (13 637 bands). Such a small difference in one comparison does
not confirm a repeatable gain. Local logs:
`work/results/fx36/list.LOG` and `work/results/ab36/q3/run.LOG`.
