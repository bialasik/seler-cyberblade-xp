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
[09](09-opengl-performance-16bpp.md)). A side finding was an ICD bug: a mipmapped texture on
unit 1 was sampled as many levels too low as unit 0 has slots. The cause was the meaning of
bits 0–9 of 0x2D34; fixed (section 4).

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

`lmsw` and `q3sw` (units swapped) in these runs do not measure what they were meant to: unit 1
sampled a lower mipmap level there (ICD bug, section 4). After the fix the image is right,
but swapping units is ruled out anyway: in perspective unit 1 picks different levels than unit
0 (section 4), so the world image would change.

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

**Symptom.** In `lmsw` (unit 0: 128×128 lightmap, one slot; unit 1: 256×256 mipmapped texture
in slots 1–9; 1:1 scale) the checkerboard edges have a two-pixel transition with 25% and 75%
weights. That is level 1 magnified twice (certain from the image).

**Cause (certain).** The meaning of bits 0–9 of 0x2D34 depends on the unit-1 mipmap filter.
The original driver (the function that sets up the stage-1 texture) writes the slot number
into bits 5–9 only when stage 1 has no mipmap filter. With a mipmap filter it leaves the
stage-1 LOD bias there, as 0x2D30 does for unit 0, and the first slot then comes from 0x2D38
(bits 24–27). The ICD always wrote `first1 << 5`. Without mipmaps that correctly selects the
slot, which is why Quake 3 lightmaps were drawn correctly. With mipmaps the chip reads it as a
LOD bias of +first1 levels, i.e. the number of unit-0 slots. The earlier attempt that wrote a
LOD bias into these bits for every texture broke lightmaps (without mipmaps the field selects
the slot, and zero gave slot 0: the base texture instead of the lightmap in `lm` and in scene 8
of `GLBENCH z`).

**Fix** (`gl/hwtri.c`, `build_tex_block` and `eval_unit`): with a mipmap filter, bits 0–9 of
0x2D34 = unit-1 LOD bias (including `lodfix`, as for unit 0); without mipmaps, bits 5–9 = slot
number. The LOD bias field of both units is sent only with a mipmap filter, as in the original.

**Check on the Tecra** (`GLBENCH m y`: the `m` test with differently coloured levels on unit
1, with a white 1×1, 2×2 and 8×8 texture on unit 0, i.e. 1, 2 and 4 slots; ICD = HEAD with
and without the fix, private DLLs in `C:\TRIDTEST\MT38` and `MT38H`):

| | 1 slot | 2 slots | 4 slots |
| --- | ---: | ---: | ---: |
| without fix: rectangles different from GL (of 25) | 21 | 25 | 25 |
| without fix: level shift | +1 | +2 | +4 (up to the truncated chain) |
| with fix: rectangles different from GL | 0 | 0 | 0 |

Both filters (`NEAREST_MIPMAP_NEAREST` and `LINEAR_MIPMAP_NEAREST`) give the same result. With
the fix, `m` (unit 0) is unchanged (0 differences, same rows in perspective), the 9 `GLBENCH
z` images are identical to the `g4b/vr1` reference, and `lm` and `lmsame` are identical to
before the fix. `lmsw` and `q3sw` differ from `lm` and `q3` only by rounding of the product
(3.6% of pixels, by 1 LSB of a 5-bit channel); before the fix `lmsw` differed in 34% of pixels.

**Level selection in perspective (probable, a chip limitation).** On the plane of the `m` test
unit 1 picks more detailed levels than GL and unit 0:

| | Rows where the level changes (column 320, from the bottom) |
| --- | --- |
| unit 0 (`m`, as GL) | 0:1 69:2 119:3 155:4 180:5 197:6 210:7 219:8 |
| unit 1 (`m y`, with fix) | 0:0 58:1 149:2 194:3 217:4 229:5 234:6 237:7 |

For this plane, in the middle column ∂u/∂x ≈ 0.4·w texels per pixel and ∂v/∂y ≈ 0.2·w². Unit
1 changes level exactly where log2(0.4·w) crosses x.5 (rows 58, 149, 194, 217). That matches
a v derivative computed as w·∂(v/w)/∂y, without the 1/w gradient term (0.2·w for this plane,
so u decides). Unit 0 uses the full formula. Bits 13/29 of the pitch registers have no
influence: a variant as in the original (cleared only in the register shared by the last
unit-0 slot and the first unit-1 slot) and a variant with the bits set everywhere give the
same rows (`C:\TRIDTEST\MT38P1`, `MT38P2`). Rectangles without perspective show no
difference. Effect: a mipmapped texture on unit 1 on surfaces seen at a grazing angle is
sharper than in GL (possible shimmering). In Quake 3 lightmaps have no mipmaps; only the sky
uses a mipmapped texture on unit 1 (below). A workaround would need a per-triangle LOD bias,
i.e. a 0x2D34 change for every inclined triangle; we do not do that.

**Quake 3 with the fix** (`demo001`, 1024×768, full screen, profile as in section 3; private
ICDs before (A) and after the fix (B) in `C:\TRIDTEST\MT35`, built with `TGL_DIR` =
`C:\TRIDTEST\MT35`). The game collapses the two sky cloud layers (8 levels each) into
multitexturing, and the ICD truncates the chain to 8 + 2 slots (log entry "mipmap chain
truncated … 8 + 8"). Before the fix unit 1 got a LOD bias of +8 and always took the last slot,
i.e. level 1: the second cloud layer was blurred. After the fix it takes level 0 where the
sky is magnified, as GL does.

| Measurement | A (before) | B (after) |
| --- | --- | --- |
| sum of 1345 intervals, `frametimes=1` [s] | 52.59 / 52.58 | 52.56 / 52.52 |
| game fps | 25.6 / 25.6 | 25.6 / 25.6 |
| `grid=1` sample grid: differences between runs of the same ICD | 34 | 51 |
| systematic A↔B differences outside the message area (of 1,378,304 samples) | 9,613 | 9,614 |

A↔B differences are in 729 of 1346 frames, almost all up to 16/255 (largest 99), in the
upper part of the screen. Full captures of frames 54, 501 and 819 (`fullshot`): only the sky
differs (64–96 thousand pixels, largest channel difference 17–41); in B the second cloud
layer shows more detail. The rest of the image is identical, timing unchanged.

**Also found in the original** (to be checked on hardware): the original uses 12 slots (0–11;
addresses up to 0x2D7C, pitch 0x2D94, widths up to 0x2DAC, heights up to 0x2DC4) and splits
them 6 + 6 on overflow, while the ICD assumes 10. The original also sets pitch bits 13/29 in
unit-1 slots and clears them only in the register shared by the last unit-0 slot and the
first unit-1 slot (the earlier description in [08](08-3d-registers.md), "cleared in the
unit-1 slot", came from the case of a single unit-1 slot with an odd number).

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
| Swapped units (lightmap on 0, texture on 1) | changes the image in perspective (section 4) |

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

Mipmapped unit 1 (section 4): `GLBENCH m y` with a private ICD with the fix
(`C:\TRIDTEST\MT38`) and without it (`MT38H`), pitch-bit variants in `MT38P1` and `MT38P2`;
results in `work/results/mt38/u1` (`head-my`, `fix-my`, `fix-m`, `p1-my`, `p2-my`, `fix-z`,
`fix-pkr`, images in `img/` and `work/results/glbz/mt38u1`).

GLBENCH in `C:\TRIDTEST\MT38` together with a private `TRIDGL.DLL` (the library in the
program directory takes precedence over the system one). INI and log are shared
(`C:\TRIDTEST\TRIDGL.INI`), with `agptex=1` or `3` added for the series. Local results in
`work/results/mt38` (`p1`, `p2` system ICD; `C1`, `D1`, `C3`, `D3` with `agptex`;
`img1`, `img3` images; `q3/` game logs). ns/px columns: (frame time − `pusty`)
/ (8 × 640 × 480). After the series the DLL and INI in MT35, the shared INI and the previous
`C:\TRIDTEST\GLBENCH.EXE` were restored. The new GLBENCH stayed in MT38.
