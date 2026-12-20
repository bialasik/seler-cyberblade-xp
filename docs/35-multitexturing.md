# Quake III and the cost of two textures when drawing the world

20.12.2026 · Tecra 8200 · CyberBlade XP 9910 · Windows 98 SE · Demo 1.11

## What we measure

`demo001` fullscreen at 1024×768 RGB565/Z16, profile as in [32](32-z16-bands.md).
`r_picmip 1`, GL_LINEAR_MIPMAP_NEAREST, dynamic lights, `flip=1`,
`lazyfinish=0`, `dither=0`, `cmdreuse=0`, `zskip=0`. Each run uses a new
process and the same private DLL in `C:\TRIDTEST\MT35`. The ordinary ICD build
does not include the `worldprobe` switch.

We define the world as drawing with two textures, LEQUAL test and Z write,
without blending, alpha test, stencil, or Z offset. This approximation also includes
some background. We do not identify materials by name. The ICD still prepares
both textures, their state blocks, both sets of UVs, and the same vertex format.
The change happens in [registers and triangle command](../gl/hwtri.c).
Other states, including transparent layers, use the normal path.
Variants 1–6 deliberately change the image and are only for measurement.

[Trials](../tools/tecra/q3/worldprobe.inc) in order 0, 1, 2, 3, 4, 5, 6 (A)
and 6, 2, 1, 0 (B). The game reports 1346 frames. We measure the last 1345
SwapBuffers intervals. For each trial we also calculate the average over the same
68 indices selected from the slowest intervals of 6A0. The time change relative to
0 covers the entire run, including effects from parallel CPU and GPU work.
Savings from separate trials should not be added together.

## Results

Averages from A and B for repeated variants. Positive savings means a shorter frame time.
Variants 3–5 have one measurement each.

| worldprobe | Change | FPS | Time [ms] | Savings [ms] | p99 [ms] | 68 slow [ms] |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 0 | reference | 25.3 | 39.62 | — | 80.87 | 72.07 |
| 1 | disable second unit | 26.8 | 37.31 | 2.31 | 78.40 | 69.72 |
| 2 | disable both units | 28.0 | 35.70 | 3.92 | 77.60 | 68.39 |
| 3 | nearest sample on second | 25.3 | 39.64 | −0.02 | 80.66 | 72.03 |
| 4 | nearest sample on first | 25.6 | 39.05 | 0.57 | 80.25 | 71.47 |
| 5 | second combiner passes previous color, both units enabled | 25.3 | 39.62 | <0.01 | 80.58 | 72.02 |
| 6 | LOD +1 on first texture with mipmaps | 26.2 | 38.18 | 1.44 | 79.52 | 70.73 |

Each timed run recorded 55 363 updates of the tested state, including 54 018
with MODULATE on the second unit. The first used mipmaps in all runs, the second in 1345.
Counters cover state updates in the process. The number of rejected triangles was constant
(1 790 370). The triangle count reported for the whole process was not identical. All timed
trials finished without GPU wait timeouts.

**Conclusion.** Variant 5 barely changed the time despite changing the color.
Variant 1 shortened it by 5.83%. Simplifying combiner behavior alone has little potential.
The measurement does not separate memory-read cost, cache work, and the fixed cost of an active unit.
Variant 6 suggests that the sampled level size of the first texture matters, but reduces detail.
Variant 2 shortened the time by 9.89%. Even with both units disabled on selected surfaces,
7.13 ms is still needed to reach 35 FPS (28.57 ms). Geometry, Z reads and writes, color,
and all remaining layers still have a cost.

## White rectangles on lightmaps

In a separate scan build we tested the hypothesis from [14 §4](14-opengl-mesa-and-frame-time.md).
For each triangle after backface rejection, we check the second texture's UV rectangle,
expanded by one texel at each edge. We read the already converted 16-bit values in RAM.
Every value must be 0xFFFF. Trial 6S0 skipped 104 655 triangles near an edge. In final
6T0, a single nonwhite texel in the rectangle's intersection with the texture was enough
to disqualify a candidate, including at the edge.

| Second unit | Triangles | Sum of geometric areas [Mpix] |
| --- | ---: | ---: |
| MODULATE, nonwhite texel in rectangle | 1 123 008 | 2830.98 |
| MODULATE, entire rectangle white | 0 | 0 |
| MODULATE, unsupported format or unresolved at edge | 0 | 0 |
| Other operation | 50 377 | 457.74 |

All inspected MODULATE textures on the second unit were 128×128 and used a filter
without mipmaps. MODULATE accounts for about 86% of the total area in this group.
This area is before scissors and Z test, includes repeated coverage, and may extend off screen.
A single nonwhite texel could lie outside the triangle. The result rules out a gain from this
specific rectangle rule in demo001. It does not rule out smaller white regions.

**Next measurement.** With UVs, LOD, and filters unchanged, compare the placement of base
textures and lightmaps in VRAM. Separate data access cost from the cost of enabling the second
unit itself with a trial using fixed UVs for the second texture. Check the full image when
changing allocations. Fixed UVs are for diagnosis only.

## Control

In GLBENCH jk in a 640×480 window, 11 scenes per variant were checked. All Z sums
matched variant 0. Only scene 8 (q3) changed color. There the RGBA sum was identical
for 1 and 5 (7319d7c5), different from 0 (babe9c65). The Z sum was 632f1dc5 in all
three. This control applies to GLBENCH scenes. Full demo images were not compared.

## Reproduction

Build in separate directories for each variant. Requirements are the same as for the
[ordinary ICD](07-opengl.md). On the Tecra, the MT35 directory contains a private
QUAKE3.EXE, DEMOQ3 with a copy of PAK0.PK3 and Q3CONFIG.CFG, and TRIDGL.INI with section
`[gl]`, `log=1`, and `worldprobe=0`. The script saves a copy of this INI before the series
and restores it on exit. Use new series letters for subsequent runs.

```sh
make -C gl WORLD=probe B=../work/results/mt35/probe
make -C gl WORLD=scan B=../work/results/mt35/scan
python3 -I tools/tecra/tecractl.py put work/results/mt35/probe/tridgl.dll 'C:\TRIDTEST\MT35\TRIDGL.DLL'
tools/tecra/q3/worldrun.sh 6 A 0 1 2 3 4 5 6
tools/tecra/q3/worldrun.sh 6 B 6 2 1 0
python3 -I tools/tecra/tecractl.py put work/results/mt35/scan/tridgl.dll 'C:\TRIDTEST\MT35\TRIDGL.DLL'
tools/tecra/q3/worldrun.sh 6 T 0
python3 -I tools/tecra/frametimes.py --last 1345 work/results/mt35/6[AB]*.LOG
grep -a worldscan work/results/mt35/6T0.LOG | tail -5
```

Local results are in `work/results/mt35`. ICD logs are cumulative; only the last process counts.
The scan build adds texture analysis in RAM. We exclude its time from comparisons.
