# The second texture unit in Quake III: where the cost comes from

21.12.2026 · Tecra 8200 · CyberBlade XP 9910 · Windows 98 SE · Demo 1.11 · `dither=0`

Starting point: [35](35-multitexturing.md). In `demo001` at 1024×768, disabling the second
unit on the world shortens the frame by 2.31 ms, disabling both units by 3.92 ms. Question:
can part of that cost be removed without changing the image?

**Conclusion.** In the game the second unit costs an essentially fixed amount per world
pixel. Fetching lightmaps does not matter: moving them to AGP does not change the demo time,
and neither does nearest sampling ([35](35-multitexturing.md), variant 3). No way to lower
the per-pixel cost without changing the image was found (sections 1–3). The only lever left
is drawing fewer world pixels, i.e. overdraw (`frontsort`, `bgdefer`,
[09](09-opengl-performance-16bpp.md)). A side finding: a mipmapped texture on unit 1 is
sometimes sampled one level too low (section 4).

## 1. Constant lightmap (host)

Idea: where the lightmap under a triangle has a single colour, draw with one unit and
TEXTUREFACTOR. This generalises the white-rectangle rule from [35](35-multitexturing.md).
`demo001` plays on q3dm7 (`...loaded 5823 faces` in the game log).
[lmconst.py](../tools/tecra/q3/lmconst.py) reads the map from the game package, applies the
game's brightness shift (2, since the game reports "hardware w/ 0 overbright bits") and
RGB565 as Mesa does (truncation). For each triangle it checks every texel the bilinear
filter can read.

| q3dm7 | Triangles with constant lightmap | Area (world units) |
| --- | ---: | ---: |
| 1-texel margin | 8 of 15,853 (0.1%) | 0.0% |
| no margin | 656 (4.1%) | 0.5% |

A lightmap page has 600 to 2370 RGB565 colours (median 1356), so a lossless 8-bit
palette format is ruled out too. Certain for q3dm7.

## 2. Cost breakdown in GLBENCH

New `GLBENCH p` tests P18–P27 ([glbench.c](../tools/tecra/bench/glbench.c)). 640×480 window,
8 full-window layers, ns per pixel after subtracting the empty frame. Two runs of each
version agree within 0.01–0.05 ns/px. The 128×128 lightmap without mipmaps covers the window
(5× magnification), the 256×256 texture is 1:1. From this version GLBENCH uploads only
level 0 of the lightmap, like the game. The `lm` image is unchanged.

| Test | ns/px | Meaning |
| --- | ---: | --- |
| `lin1` | 6.90 | one texture, no Z |
| `lm` | 10.91 | two, no Z: second unit +4.01 |
| `lmc` | 10.58 | as `lm`, constant lightmap UV: 3.68 of it is fixed |
| `lmsame` | 12.02 | same texture and UV on both units: dearer than `lm`, the units do not share fetched texels (probable) |
| `q31` | 12.11 | one texture with Z |
| `q3` | 14.91 | two with Z: second unit +2.80 |
| `q3c` | 13.22 | constant lightmap UV: fixed cost 1.11, lightmap fetch 1.69 |
| `q3n` | 14.13 | NEAREST on the lightmap: −0.78 |
| `q3m10` / `q3m2` | 13.71 / 16.61 | lightmap magnified 10× / 2.5× |
| `q3l8` | 12.99 | L8 lightmap (different content, 1 B per texel): +0.88 |

Without Z the second unit is almost entirely a fixed cost, roughly like the second read of
trilinear filtering (`tri1` 12.27). With Z, the lightmap fetch grows with the amount of data.
The faulty ICD from section 4 confirmed this by accident: unit 1 then read a 256×256 texture
at 5×, 2.5× and 1.25× magnification, giving 15.47, 17.72 and 21.74 ns/px. Assuming lightmap
lines are fetched again on every screen row, that is about 70–90 ns per 32-byte line for
unit 1 under Z traffic. Unit 0 pays 24–30 ns (estimate, model not verified). The L8 lightmap
is cheaper even than constant UV in RGB565. The reason is unknown. Quake 3 lightmaps are
coloured, so this has no use.

`lmsw` and `q3sw` (units swapped) do not measure what they were meant to: unit 1 samples a
lower mipmap level there (section 4). Swapping units remains undecided, but after section 3
there is no reason to pursue it.

## 3. Lightmaps in AGP (`agptex=3`)

Diagnostic `agptex=3` ([hwtex.c](../gl/hwtex.c)): textures with a single level go to AGP
first, everything else to card memory as before. The lightmap then does not compete with Z
and colour for local SDRAM. The images of the 14 tests P10–P27 (`pkr`) are bit-identical to
`agptex=1`.

| GLBENCH, ns/px | `agptex=1` | `agptex=3` |
| --- | ---: | ---: |
| `q3` | 14.91–14.96 | 14.15 |
| `q3m2` | 16.61 | 14.82 |
| `q3m10` | 13.71 | 13.54 |
| `lm` (no Z) | 10.91 | 11.45 |

`demo001` at 1024×768, fullscreen, private game copy in MT35, settings as in
[35](35-multitexturing.md) (`flip=1`, `lazyfinish=0`, `frametimes=1`, `worldprobe=0`).
Order 1, 3, 3, 1. 52 single-level textures went to AGP (peak 1924 KB), including the
22 lightmaps.

| `agptex` | Sum of 1345 intervals [s] | fps | p99 [ms] | slowest 5% [ms] |
| ---: | ---: | ---: | ---: | ---: |
| 1 (first run) | 52.65 | 25.6 | 81.8 | 71.37 |
| 3 | 52.55 | 25.6 | 79.5 | 70.26 |
| 3 | 52.55 | 25.6 | 79.4 | 70.22 |
| 1 | 52.55 | 25.6 | 79.9 | 70.43 |

No difference. On screen in the game the lightmap is magnified much more than in GLBENCH,
so little lightmap data is fetched (consistent with `q3m10` and variant 3 in 35).
`agptex=3` stays as a diagnostic option. The default `agptex=1` is unchanged.

## 4. Register 0x2D34 and a mipmapped texture on unit 1

**Test.** In `lmsw` (unit 0: 128×128 lightmap, one slot; unit 1: 256×256 mipmapped texture
in slots 1–9; 1:1 scale) the checkerboard edges have a two-pixel transition with 25% and 75%
weights. That is level 1 magnified twice (certain from the image). `lmsame` does not show it,
but there the unit-1 chain is truncated to one slot. The hypothesis that bits 0–9 of 0x2D34
are a unit-1 LOD bias (as in 0x2D30) rather than a slot number turned out false. An ICD
writing the LOD bias there drew slot 0 on unit 1: in `lm` and in scene 8 of `GLBENCH z` the
base texture instead of the lightmap (307,200 pixels differ from the reference). **Bits 5–8
of 0x2D34 select the first slot of unit 1** (certain, as in [08](08-3d-registers.md)). The
change was reverted; the system ICD on the Tecra was not touched.

**Open.** Why a mipmapped texture on unit 1 takes a level too low. Check with differently
coloured levels (as in `GLBENCH m`) on unit 1, with unit 0 using 1, 2 and 3 slots. Rare in
Quake 3, because lightmaps have no mipmaps (the "mipmap chain truncated … 8 + 8" log entry
appears once per frame). It affects other programs with mipmapped textures on the second unit
(detail textures).

## 5. What is left for multitexturing

| Idea | Result |
| --- | --- |
| White or constant lightmap → one unit | 0.0% of area (section 1, [35](35-multitexturing.md)) |
| 8-bit palette for lightmaps | 600–2370 colours per page |
| Simpler combiner, nearest lightmap sampling | no change in time ([35](35-multitexturing.md)) |
| Lightmaps in AGP | no change in time (section 3) |
| CPU: lightmap changes, `eval_tex` | about 0.1 ms ([27](27-performance-plan.md), W4) |
| Two more UV words per vertex | with a shared edge (9–10 words) below the 15-word threshold from `TRICOST`, so no cost ([33](33-d3d-plan.md)). At most about 0.1 ms for triangles with three new vertices |
| LOD +1 on the base texture | −1.44 ms, changes the image (`lodfix` keeps the OpenGL rule) |

Only drawing fewer world pixels will reduce the multitexturing cost in Quake 3. After
`frontsort` about 227k world overwrites per frame remain. Ordering individual triangles removes
about 29k of them ([09](09-opengl-performance-16bpp.md), "World draw order"), about 0.35 ms.
A full Z prepass would cost more than it saves (estimate from the `z`, `zodrz` and `q3` costs).

## Reproduction

```sh
python3 -I tools/tecra/q3/lmconst.py work/tecra/q3demo/pak0.pk3 2
make -C tools/tecra/bench build/glbench.exe
make -C gl -j8 B=../work/results/mt38/agp                  # agptex=3 in the INI
make -C gl -j8 WORLD=probe B=../work/results/mt38/q3probe  # ICD for MT35
```

GLBENCH in `C:\TRIDTEST\MT38` together with a private `TRIDGL.DLL` (the library in the
program directory takes precedence over the system one). INI and log are shared
(`C:\TRIDTEST\TRIDGL.INI`), with `agptex=1` or `3` added for the series. Local results in
`work/results/mt38` (`p1`, `p2` system ICD; `C1`, `D1`, `C3`, `D3` with `agptex`;
`img1`, `img3` images; `q3/` game logs). ns/px columns: (frame time − `pusty`)
/ (8 × 640 × 480). After the series the DLL and INI in MT35, the shared INI and the previous
`C:\TRIDTEST\GLBENCH.EXE` were restored. The new GLBENCH stayed in MT38.
