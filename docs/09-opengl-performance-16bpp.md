# OpenGL at 16 bpp on the Tecra 8200 — G5 analysis and plan

13 Dec 2026. Reference: Quake 3 Arena Demo 1.11, timedemo `demo001`, 640×480 window, RGB565, Z16, picmip 1, GL_LINEAR_MIPMAP_NEAREST, multitexture, and dynamic lights. [Measurement method and history](07-opengl.md). Code before further attempts includes growing AGP lists and conditional `alphazero`.

## Frame budget

With `dither=0` and `alphazero=1`, we measured 43.9 fps (22.8 ms). First working target is 50 fps and fewer spikes above 33 ms while preserving the image. Whether 60 fps is achievable remains open.

| Target fps | Budget ms | To recover ms |
| ---: | ---: | ---: |
| 45 | 22.2 | 0.6 |
| 50 | 20.0 | 2.8 |
| 55 | 18.2 | 4.6 |
| 60 | 16.7 | 6.1 |

## What the same demo segments show

Diagnostic series with dithering, before alpha optimization. Files in `work/results/g5/diag/`. For each run we use the final 1345 intervals between SwapBuffers. “Slow” compares the same 30 indices where `0.log` was at least 40 ms. Final column covers six consecutive intervals 937–942, zero-based. Times are averages in ms.

| File | Geometry skipped | fps | Slow | 937–942 |
| --- | --- | ---: | ---: | ---: |
| 0 | none | 43.3 | 44.83 | 50.31 |
| 0b | none, repeat | 43.2 | 44.50 | 50.15 |
| 1 | ONE, ONE | 44.5 | 42.40 | 49.19 |
| 2 | destination ONE, source not ONE | 45.9 | 40.91 | 49.80 |
| 4 | blending with destination other than ONE | 52.0 | 23.66 | 19.31 |
| 7 | all blending | 56.8 | 18.98 | 18.35 |
| 8 | two textures, no blending | 51.9 | 40.64 | 50.18 |
| 16 | at most one texture, no blending | 45.1 | 44.59 | 50.65 |

Groups 4 and 8 shorten the demo by similar amounts (5.20 and 5.17 s), but group 4 dominates in the slowest segment. The 30 slow intervals account for only 0.64 s of group 4's 5.20 s difference. Typical frames should also be considered when evaluating the average. Skipping geometry changes the image, including HUD, and affects Z contents and later-pass cost. Do not add these results together. Specific effects visible in this segment were not identified. The target ICD has no skip switch.

## Code review and priorities

1. **Texture and blend profile.** In `gl/hwtri.c`, after backface culling, we have screen positions and unit state. Triangle area from the determinant can identify costly layers. This approximates coverage before Z and alpha tests. Check slow and typical scenes separately, along with triangle count, texture IDs, blend factors, and total area. Measurement should not remove HUD.
2. **Transparency.** Check how much work can be rejected before rasterization. `gl/hwtex.c` can calculate the nonzero-alpha area on upload. Account for level updates, mipmaps, filtering, wrapping, combiners, perspective interpolation, dithering, and Z writes. First examine whole-triangle rejection. Geometry clipping also requires seam and LOD checks. Existing chip alpha test works only without hardware dithering.
3. **VRAM bandwidth.** In GLBENCH p, eight layers with Clear and SwapBuffers cost 13.11 ms for color only, 23.59 ms with Z writes, 19.88 ms for one texture without Z, 30.39 ms for two without Z, and 39.21 ms for two with Z. Rejecting all layers in addz costs 9.60 ms. In `gl/surf.c` and `gl/hwtex.c`, DirectDraw allocates surfaces, each level separately. Measure pitch, gaps, and buffer alignment with the same pixel count. SDRAM bank conflicts remain a hypothesis.
4. **CPU/GPU overlap.** Measure together with item 1. In g1 profile, `kickwait` is 3.196 ms, including `xferwait` 3.132 ms. Waiting in `hwtri_finish` after final flush is outside that measurement. Distinguish GPU idle gaps from GPU working while CPU waits. Preserve glFinish semantics and HAL owner protocol. Process profile averages include game loading.
5. **Index arrays.** Mesa VBO and TNL prepare vertices. `hw_start` installs attributes, and `hw_tri` reserves space and copies data per triangle. Measure index grouping, emission to AGP, and possibly Pentium III SSE while preserving general path for clipping and unusual states. Historical null mode reached 77.7 fps without rasterization. 320×240 helps isolate CPU cost, but target result is measured at 640×480.
6. **State.** `drv_update_state` does not pass `new_state` mask to `hwtri_update`. `eval_tex` repeats validation, and `build_tex_block` rebuilds registers. Combined update is about 1.1 ms across 118 calls per frame. Consider selective update after checking surface loss and context changes.

## Defer

- Change memory or chip clocks: out of scope (decision 13 Dec 2026, rule in CLAUDE.md, Safety section).
- Buffer switching gained 0.3 fps and left CR51 state changed. Deferring SwapBuffers with a thread made results worse.
- Skipping over a million repeated texture-register writes did not speed up the game.
- Earlier nearest filter gave about 1%; dithering alone did not change FPS.
- In g1, entering engine takes 10 µs per frame, texture loading 45 µs, texture peak is 6580 KB with no VRAM evictions. Increasing pool has low priority.
- Original VertexBufEnable caused slowdown and hangs.

## Verification

Measure every change against a control with the same dithering setting. Compare FPS, p99, number of intervals ≥40 ms, same slow-frame indices, and image captures. Separate diagnostic-tool results from regular ICD. Example for alpha measurement from [previous series](07-opengl.md):

```sh
python3 -I tools/tecra/frametimes.py --last 1345 work/results/g5/diag/g0.log work/results/g5/diag/g1.log
```

## Implementation — coverage and synchronization profile

Set `log=1` and `coverage=1` in `[gl]` (default 0). This also enables `frametimes`. Profile covers one drawing stream in the process. After demo, retrieve TRIDGL.LOG. Local files for this stage are in `work/results/g5/cover/`. Example:

```sh
python3 -I tools/tecra/glcoverage.py work/results/g5/cover/cover1.log --last 1345 --range 937 942
```

The `cover` row contains, in order: interval index, kickwait time and final glFinish wait in µs, count of such waits, number of triangles outside table, and four pixel-area sums (without blending: 0–1 and 2 textures; with blending: destination ONE and other). Then two records with largest area among blended triangles. Record fields are GL object name for unit 0, src/dst factor pair in hexadecimal, base-level width and height, 2C04 register in hex, triangle count, area, and area portion where all three vertex colors have zero alpha. Last item excludes texture alpha. Object number depends on load order. With two textures, record groups different objects on unit 1. Other than top two, area contributes only to group sums. Limit is 512 state combinations per interval and 2048 intervals. Analyzer rejects incomplete capture.

### Tecra results, 640×480, dither=0

Control without area collection gave 44.0 fps (`cover0`), profile run 43.8 fps (`cover1`). No table overflow. Data below covers only final 1345 intervals. Each had exactly one final glFinish wait.

| Sample | Mean interval ms | kickwait ms | final glFinish ms | Blended area, destination not ONE, thousand px |
| --- | ---: | ---: | ---: | ---: |
| entire demo | 22.84 | 3.26 | 3.49 | 343 |
| 18 intervals ≥40 ms | 45.02 | 15.80 | 10.33 | 2742 |
| 937–942 | 47.00 | 14.51 | 14.87 | 3566 |

Kickwait and final wait are disjoint. An earlier flush within glFinish may be included in kickwait. CPU waits for actual GPU work. Sum of both times is not a prediction of gain from changing synchronization.

**Dominant texture in slow segment.** Object 1233, 64×64, SRC_ALPHA and ONE_MINUS_SRC_ALPHA covers 19.07 million px across six intervals, average 10.35 screen areas per interval. It appears in the top two in 15 of 18 slow intervals. Across whole demo, the two largest layers also include 1229 (64×64, same factors) and 1028 (16×16, DST_COLOR and ONE). No significant area with zero alpha at all vertices was observed in any of these three groups. Game filenames and effect type are unknown.

An additional measurement build (`padmask.log`) confirmed ARGB4444 format. At level 0 of object 1233, 2215 of 4096 texels have zero alpha, but the rectangle containing nonzero alpha is 60×60 (x 3–62, y 1–60). Even without a filter margin, this would clip at most 12.1% of the full UV rectangle area. For 1229, 2374 of 4096 and area 54×50. In both cases levels 2×2 and 1×1 have no zero alpha. Samples of large 1233 triangles have constant RHW, vertex alpha 140, and often cover the entire UV square with a pair of triangles. Conclusion: whole-triangle rejection based on zero vertex alpha has little potential here. Clipping to level-0 bounds would be risky with mipmaps and filtering. No special cases were added for game texture IDs.

Across the whole demo, summed area averaged 3.79 screen areas, versus 14.35 in intervals 937–942. After subtracting both waits from mean interval time, 16.09 and 17.62 ms remain, respectively. Remaining time includes game, Mesa, driver code, and possibly other waits. Spikes are therefore strongly linked to pixel work. Keep glFinish synchronization.

### VRAM row pitch

Temporary ICD asked DirectDraw for 32 extra pixels of width when allocating selected surfaces. Logical dimensions, drawing area, and copy remained 640×480. Actual pitch was checked in logs. This tests one step only and does not resolve all memory-alignment questions.

| File | Color pitch in B | Z pitch in B | fps |
| --- | ---: | ---: | ---: |
| cover0 | 1280 | 1280 | 44.0 |
| padz | 1280 | 1344 | 43.8 |
| padc | 1344 | 1280 | 43.7 |
| padboth | 1344 | 1344 | 43.6 |

No gain. Buffer-widening code reverted. Variants with larger color surface also changed the start position of Z in card memory.

### Vertex path and Mesa state

In `gl/hwtri.c`, vertex length is exactly 5, 7, or 9 words. For variable lengths, MinGW compiler generated four `rep movsb` sites in hw_tri (three full-triangle copies and a separate copy when reusing an edge). In `put_vertex` we copy a fixed header and two coordinates per active unit. Generated code for this draw function no longer contains `rep movsb`. Marking textures as in use moved from every reservation to state emission. Mark is renewed after state change, context change, or start of another list. AGP list layout, culling, clipping, flat colors, Z offset, and vertex reuse are unchanged.

A separate `state` variant also skipped ICD state update when only arrays or current attributes changed and context still owned a list. At 640×480 this reduced updates from 118 to 115 calls while increasing measured time from 1084 to 1124 µs per frame. At 320×240, control was 1023 µs and state variant 1030 µs. No evidence of gain. Change reverted in swctx.c. A separate TNL pass with SSE and cache of full texture state blocks have not yet been tested.

| Version | 320×240 fps | 640×480 fps | p99 at 640×480, ms | ≥40 ms at 640×480 |
| --- | ---: | ---: | ---: | ---: |
| Control (base0, cover0) | 59.9 | 44.0 | 42.2 | 18 |
| Fixed copies and mark at state emission (cpu3) | — | 44.1 | 41.7 | 17 |
| Also selective update attempt (state0, state3) | 62.4 | 44.0 | 41.9 | 17 |
| Final ICD (fast0, fast3) | 61.7 | 44.1 | 41.9 | 17 |

Final ICD and cpu3 have identical code sections. At 320×240 gain over control was about 3%; at 640×480, 0.1 fps difference is within run variation. 50 fps was not reached. Nine GLBENCH z images (`dither=1`) from both state and fast variants matched `work/results/g5/lazyfin/` reference pixel for pixel. No list wait timeouts in final runs. Image comparison did not include game frames. After Tecra tests, the existing TRIDGL.DLL and TRIDGL.INI were restored.

## G5 — corner measurement and earlier Clear

### Texture corners

Profile `[gl]`, `log=1`, `coverage=2`, `dither=0`, `alphazero=1`. Includes all data from `coverage=1`. When loading a square RGBA texture in ARGB4444 format, profile scans base level in RAM. For each corner it finds the minimum sum of distances to two adjacent edges among texels with nonzero alpha. Subtracts two texels as margin and caps clipping at half the side. Rejects REPEAT cases with nonzero alpha at texture edge.

For `alphazero` test we count only triangles with area at least 4096 px, one texture unit, alpha from texture or modulated, zero bias, no Z offset, equal positive RHW, and UV in range 0–1. For both UV components, sum of absolute screen derivatives must be at most half a texel per pixel. Under these assumptions, area clipped by each diagonal can be estimated from triangle similarity. GPU mip-level choice remains an assumption. Driver does not alter geometry.

```sh
python3 -I tools/tecra/glcoverage.py work/results/g5/corners/area2.log --last 1345 --range 937 942
cc -std=c99 -O2 -Wall -Wextra -Werror tools/tecra/tests/corners.c -o /tmp/corners
/tmp/corners
```

`corners` log row contains interval index, candidate count, number of triangles with positive clipping, candidate area, and corner area in px.

| Sample | Candidates | Candidate area | Corner area | Share |
| --- | ---: | ---: | ---: | ---: |
| 1345 intervals | 1803 | 46 972 771 | 5 189 372 | 11.05% |
| 18 intervals ≥40 ms | 327 | 9 712 008 | 305 313 | 3.14% |
| 937–942 | 141 | 4 359 549 | 104 771 | 2.40% |

In slowest segment this averages 17,462 px per frame. By comparison, blending with destination other than ONE covered 3.57 million px per frame there. Result covers all eligible textures, without attributing all area to object 1233. Gain from this variant seems too small relative to extra vertices and seam risk. Keep it as measurement only. No game capture comparison was done for clipped geometry because no drawing implementation was made.

### Earlier Clear

After filling the whole buffer in the ICD list, `hwtri_clear` checks whether chip is idle. If so, `tgl_list_after_clear` passes list to regular `tgl_list_flush`. GPU can start filling while CPU prepares vertices. If chip is busy or region is constrained, existing list collection remains. HAL Blt path unchanged. Command ordering, owner check, and glFinish behavior are preserved. `earlyclear=0` restores previous behavior.

Results at 640×480×16, window, `dither=0`, `coverage=0`. Local files in `work/results/g5/corners/`. In first pair, enabled variant came first; in second, control came first. Final version defaults to `earlyclear=1`.

| File | earlyclear | fps | p99 ms | ≥40 ms |
| --- | ---: | ---: | ---: | ---: |
| early1 | 1 | 44.7 | 41.5 | 17 |
| early0 | 0 | 44.0 | 41.9 | 17 |
| final0 | 0 | 44.1 | 42.0 | 18 |
| final1 | 1 | 44.6 | 41.6 | 17 |

In final1, early starts occurred 1345 times, with no timeouts. Difference between sums of 1345 intervals in second pair is 0.35 s, about 0.26 ms per frame. Improvement is small and does not remove effect-related drops. GLBENCH z with `dither=1` produced nine images identical to `work/results/g5/lazyfin/` reference. Quake 3 captures were not compared. After measurement the existing library and INI were restored on Tecra.

## AGP list submission threshold

After adding earlier Clear, repeated `listkb` threshold selection. In this measurement list grew while GPU processed previous one. All runs were Quake 3 `demo001` in 640×480×16 window, with `earlyclear=1`, `dither=0`, and `alphazero=1`. Results and profiles in `work/results/g5/dispatch/`.

| Threshold | fps |
| ---: | ---: |
| 1 KB | 45.0 |
| 2 KB | 44.9 |
| 4 KB | 44.6–44.7 |
| 8 KB | 44.2 |

1 KB threshold submits list more often. In this run ICD sent 9023 lists, with no wait timeouts. At 4 KB and after omitting two final 1×1 copies after presentation, result was 44.7 fps. Repeats with these copies gave 44.6–44.7 fps. Both copies were kept. Clear fill kept its additional operations in all runs.

In final version 3D state is sent to list when first triangle is ready for submission. Reservation then accounts for texture block size. If state is already current, only space for vertices and command is needed. In window, texture block count fell from 124,690 to 120,002 compared with 1 KB attempt using earlier emission. Both runs gave 45.0 fps.

| 640×480×16 setting | 4 KB, earlier emission | 1 KB, later emission |
| --- | ---: | ---: |
| Window | 44.6–44.7 fps | 45.0 fps |
| Fullscreen | 47.4 fps | 47.8 fps |

Fullscreen p99 changed from 38.5 to 38.4 ms, and count of intervals ≥40 ms from 12 to 11. Nine dithered GLBENCH images match prior reference pixel for pixel. Image comparison covered GLBENCH scenes. At 47.8 fps fullscreen, about 0.9 ms per frame remains to reach 50 fps. Default threshold is now 1 KB. Restore 4 KB with `listkb=4`. After measurement, existing DLL and INI were restored on Tecra.

## Reverted experiments after 1 KB threshold, texture tracking, dithering off by default

Two experiments measured fullscreen at 640×480 with `dither=0` (logs in `work/results/g5/tnl/`), both reverted. Code is in `git stash` as “G5: cacheattrs and kickdraw experiments”.

| Variant | fps | State calculation, µs/frame |
| --- | ---: | ---: |
| no experiments | 47.8 | 1177 |
| `cacheattrs`: retain Mesa vertex emitter with same input layout | 47.8 | 1129 |
| `kickdraw`: start list after batch of blended triangles covering ¼ screen | 47.9 | 1059 |
| both together | demo did not start (639 frames, game exited after menu, cause to be checked) | — |

- `cacheattrs` saves about 50 µs CPU per frame. At 640×480 chip is limiting: CPU still waits in `glFinish` about 2.4 ms per frame (certain, from profile).
- `kickdraw` repeats what growing lists with 1 KB threshold do: every 1 KB ICD checks whether chip is idle and starts list if so. It can start at most 1 KB of data earlier; 0.1 fps is within run variation (likely).

**Texture tracking bug (certain from code; present since G4).** `list_flush` waits for chip idle before starting a list, and this wait incremented the idle counter. Textures in the just-started list had an old counter value and looked unused, although chip was about to read them. Evicting such a texture could replace it during drawing. It did not happen in `demo001` (0 evictions), but could occur during map change or low card memory. Now texture is assigned a list number (`tgl_list_epoch`, incremented on each start), and is considered free when chip has completed all previously started lists (`tgl_done_epoch`, set after idle). New condition considers texture busy in all cases where old one did, plus this case.

**Dithering off by default (`dither=0`).** Quake 3 does not disable `GL_DITHER`, and `alphazero` works only with hardware dithering off. G5 measurements were already done without it. Enable with `dither=1` in `TRIDGL.INI`.

### Tecra results (13 Dec 2026, logs in `work/results/g5/epoch*` and `ew-*`, `ef*`)

Default configuration without dithering; control uses `listkb=4` and `earlyclear=0` (state before fb3696f and 9ec1f6e).

| 640×480×16 | default | control |
| --- | ---: | ---: |
| window, run 1 | 44.9 fps | 44.0 fps |
| window, run 2 | 45.1 fps | 44.1 fps |
| fullscreen | 47.8 fps | 46.8 fps |

Early Clear and 1 KB threshold gain about 1 fps (2%). Texture tracking fix does not change result (47.8 fps fullscreen, same as before). Nine GLBENCH z images match `work/results/g4b/vr1` reference pixel for pixel. No list wait timeouts. New `TRIDGL.DLL` remains on Tecra; `TRIDGL.INI` restored.

## Bottleneck: CPU or chip (13 Dec 2026)

Logs in `work/results/g5/nokick*`, `nk-*`, `fin*-*`, `work/results/g5/dxt/`. Fullscreen 640×480×16, `dither=0`.

| Run | fps | ms/frame |
| --- | ---: | ---: |
| regular | 47.8–47.9 | 20.9 |
| `nokick=1`: all CPU work (game, Mesa, ICD), lists not submitted to chip | 59.6 | 16.8 |
| `glFinish` without waiting for chip (attempt `finish=0`, reverted) | 47.9–48.0 | 20.9 |

- CPU with our ICD allows about 60 fps (certain). G0 null mode (game and Mesa only, window) gave 77.7 fps, so ICD hardware path costs about 4 ms CPU per frame.
- Quake 3 calls `glFinish` before each SwapBuffers. Without waiting in `glFinish`, wait moved to screen copy (2.3 ms) and list submission (+2.2 ms), with no fps change. Chip therefore works about 21 ms per frame nearly continuously and sets the pace (certain). GLBENCH z images with `finish=0` unchanged.
- Keep `nokick=1` as diagnostic (blank image).

**DXT1 in card (reverted, code in `git stash`).** ICD encoded 565 mipmapped textures as DXT1 (custom encoder: color bounding box, 35–38 dB on gradients). On this chip DXT1 texturing is twice as slow:

| GLBENCH p, ms/frame (8 layers) | 565 | DXT1 |
| --- | ---: | ---: |
| lin1 | 19.9 | 39.7 |
| tri1 | 28.9 | 49.0 |
| add | 26.9 | 40.9 |
| lin4mip | 14.9 | 14.8 |

With DXT1 texture on unit 0 and two units enabled, chip hung (list fetched, 0x2800 = 0x85488200; hard restart required). Setting for this combination is unknown (original in G1 measured with one unit only).

**Texture cache (from GLBENCH p).** `lin4mip` draws 64×64 level at roughly 1:1, `lin1` draws 256×256 at 1:1. Same texels per pixel costs 1.41 ms per layer at 64×64 and 2.03 ms at 256×256, so large textures pay about 30% for misses (likely). Bilinear filtering is free (`near1` = `lin1`).

**Approximate chip frame budget** (area from `coverage=1`, cover1, mean per frame; cost per pixel from GLBENCH p; no Z rejects, so upper bound):

| Group | thousand px | ns/px | ms |
| --- | ---: | ---: | ---: |
| world, two textures, Z write | 542 | 14.5 | about 7.9 |
| blending with destination other than ONE (smoke, explosions) | 343 | about 10 | about 3.4 |
| blending with destination ONE (including dynamic 16×16 lights, DST_COLOR/ONE) | 201 | 12.6 | about 2.5 |
| one texture, no blending | 79 | about 8 | about 0.6 |
| about 2900 triangles, setup about 0.4 µs | — | — | about 1.2 |

Largest item is world with lightmaps. Second texture costs about 1.3 ms per screen area.

## Texture layout in memory and AGP textures (13 Dec 2026)

**No tiling.** Original Lock and Unlock (0xB00B405E, 0xB00B424E) do not rearrange texels; Unlock handles only motion-compensation surfaces (FOURCC MVCA, TDMC). Application writes texture directly, so chip reads textures linearly (certain, from code).

**Texture location in registers (from original code, encoding certain).** Texture object has flag field: bit 0 = “dual port” area (address from G+0x10D), bit 1 = AGP (level address is AGP address as seen by chip, from DirectDraw surface description). Flags go to 0x2D0C bits 11–12 for unit 0 and 0x2D04 bits 14–15 for unit 1 (functions 0xB00C1350 and 0xB00C1650). “Dual port” area (FB + 16 MB, options `ZDualPort`, `TDualPort`) works only with G+0x5E bit 3, which `.drv` sets from bit 3 of GRB8 (1000:084D). On Tecra this bit is clear (G+0x5E = 0x74E0), so this is a hardware feature absent from this card (likely).

**AGP texture measurement on original D3D** (`D3DBENCH a`, fullscreen 640×480, logs in `work/results/g5/agp/`): HAL reports 20 MB AGP for textures.

| Test | Card memory | AGP |
| --- | ---: | ---: |
| 3 filltex, 8 screen areas 1:1, 256×256 | 20.08 ms | 19.97 ms |
| 12 tex1, small triangles with full 256×256 texture, no mipmaps | 10.01 ms | 8.37 ms |
| 19 mip, same with mipmaps | 3.34 ms | 3.36 ms |

AGP helps only with minification without mipmaps (cache misses). Quake 3 uses mipmaps, so ICD will not use AGP textures (through 20 Dec 2026; from then AGP is a fallback after card memory fills, `agptex`, below). Our ICD texturing throughput matches original D3D (GLBENCH lin1 19.87 ms, D3DBENCH filltex 20.08 ms for 8 layers).

## Code review: optimizations, simplifications, compilation, assembly (13 Dec 2026)

Starting point: at 640×480×16 chip is the limit (about 21 ms work per frame), CPU about 16.8 ms (`nokick`), frame 20.9 ms. Faster CPU code increases fps only when CPU is the limit (320×240, CPU-heavy frames); at 640×480 only chip work matters.

### Optimizations

| Idea | Expected gain | Confidence |
| --- | --- | --- |
| Fullscreen Flip instead of 640×480 copy by 2D engine (about 2.3 ms chip/frame according to `DDTEST` copy cost; changing image origin about 0.1 ms) | about 2.2 ms out of 20.9, around 52–53 fps instead of 47.8; no image changes | likely |
| State calculation (`update`): 118 times/frame at about 9 µs, about 1.1 ms total CPU | CPU only, up to about 6% at 320×240 | measure cost |
| Fast strip and fan path (write directly into list, no per-triangle call) | CPU only, a few percent at 320×240 | likely |
| Z Clear (one full clear per frame, about 0.7 ms chip) | cannot remove without image change (alternating Z range in 16 bits loses precision) | — |

Flip is the only major item without image change. Windowed copy remains. Risks: restore Windows image on Alt+Tab, DOS, game exit, and when window no longer covers entire screen.

### Simplifications without behavior change

- Diagnostics-only code: corner measurement (`coverage=2`, `corners.h`, part of `coverage.c`), `nokick`, list-start stats even without `log=1`.
- Switches resolved by measurement and enabled by default (`lazy`, `lclear`, `lpresent`, `earlyclear`, `vreuse`, `alphazero`): remove or keep as emergency disable switches.
- Three nearly identical chip-wait loops in `gl/hw.c` (`hw_wait`, `tgl_list_idle`, `xfer_wait`) could become one function; tracking two list segments simplifies because we wait for idle before every start anyway.

Simplifications do not improve fps; they reduce code to maintain.

### Compilation

Current flags are `-O2 -march=pentium2 -mtune=pentium3`, floating point on x87. Mesa's hottest parts (transforms, clip test, vertex copy) are SSE assembly or SSE code generated at startup (`t_vertex_sse.c`), so flags do not affect them. To check: `-march=pentium3 -mfpmath=sse` (Win98 SE saves SSE registers; Mesa already uses them), `-O3`, LTO; PGO would require collecting profile on Tecra. Expected few percent CPU, visible only at 320×240; downside: library would not work on processor without SSE.

### Assembly

Not worthwhile. Mesa already has assembly where it would help. ICD triangle loop is a few dozen instructions and a copy of 5–9 words; compiler handles this well. Better route is a fast C path from optimization table.

### Order

1. Fullscreen Flip.
2. Compiler flags: one build, measure at 320×240 and 640×480.
3. Measure `update` components and possibly fast strip path.
4. Simplify after deciding what to remove.

### Tecra check (13 Dec 2026, logs in `work/results/g5/flip*`, `cc-*`, `upd-320*`)

| Attempt | 640×480 fullscreen | 320×240 window |
| --- | ---: | ---: |
| current ICD (`-O2 -march=pentium2`) | 47.8 fps | 60.0 fps |
| Flip instead of copy (`flip=1`) | 47.8 fps | — |
| `-march=pentium3 -mfpmath=sse -mstackrealign` | 47.8 fps | 59.3 fps |
| same with `-O3` | 47.6 fps | 58.8 fps |

**Flip works, but gives no gain** (1379 flips, no timeouts; waiting for change acceptance 3 µs/frame). 640×480 copy was not on critical path: chip performed it at start of next frame while already waiting for first triangles, or 2D engine works in parallel with 3D (likely; this would also explain why 2D Clear costs almost nothing). The `DDTEST` estimate of “2.3 ms chip” was correct for 2D alone but does not translate to frame time. Code is in `git stash` (“Fullscreen Flip”); if restored, Flip must also be disabled on context close (currently at process exit HAL block was already closed and only later game mode change restored screen).

**Compiler flags do not help**; they are slightly worse at 320×240. Hottest CPU code is Mesa assembly and SSE code, unaffected by flags.

**State calculation:** of 1.06 ms/frame, about 0.84 ms is texture checking (`eval_tex`: `hwtex_validate` and register block), buffers 0.06, reasons 0.06, registers 0.04 (cycle measurements in `update`, diagnostic code reverted). Probably cache misses while scanning texture levels on every state change. Caching check result until texture changes could save up to about 0.8 ms CPU/frame, up to 5% at 320×240; no gain expected at 640×480.

**Conclusion:** at 640×480 the 3D engine is the limit. CPU waits for chip about 5 ms/frame (`kickwait` 2.6 ms, `finish` 2.4 ms), and removing 2D work (Flip) or faster CPU code does not change result. Without image change, still to check whether chip chooses mip level as OpenGL does: if it takes a sharper level, LOD correction would bring image closer to spec and reduce texture traffic. Other ways to reduce 3D work change image (alpha threshold during blending, LOD bias).

## HAL on OpenGL frame path (13 Dec 2026, logs `work/results/g5/hal-q3*`, `wcspeed*`, `nowcread*`)

**HAL calls during Quake 3** (`tecractl stats` after fullscreen `demo001`): only create/destroy texture surfaces and Lock/Unlock during loading (about 2140 calls, about 17 ms total for whole run). No callback per frame. ICD engine takeover counter rose by 188 during whole run, almost entirely during loading. HAL is not on OpenGL frame path (certain).

**ICD entry into engine:** enter/leave pair now costs about 0.65 µs (0.13 µs in G2), because ICD reads 0x2C04 (write queue, G3) on every entry. At 7 entries per frame this is about 5 µs, negligible.

**AGP list-buffer memory** (mini-VDD allocation through HAL): CPU writes 64 KB in 111 µs (588 MB/s; regular RAM 44 µs), reads 16 KB in 980 µs (about 16 MB/s). Mapping therefore combines writes (certain from measurement), good for building lists, but do not read from list. Triangle loop read from it for flat shading and Z offset; now calculates from source vertices (GLBENCH images identical, Quake 3 unchanged at 47.8 fps because cases are rare). Write-speed measurement is logged when list opens (`log=1`).

**Conclusion:** HAL is not an OpenGL bottleneck. At 640×480 the 3D engine limits performance (sections above).

## Mipmap level selection (13 Dec 2026, `GLBENCH m`, logs `work/results/g5/mip/`, `lodfix*`)

`GLBENCH m` test: 256×256 texture with each level a different solid color; rectangles with known minification (also different in x and y) and a perspective plane; reading color reveals selected level. Compared with OpenGL rule for `*_MIPMAP_NEAREST` (level = round(log2 rho), rho = larger scale) and Mesa software rendering (`tri=0`).

| | 0→1 and 1→2 transition thresholds | rectangles differing from GL | perspective: rows where level changes (from bottom) |
| --- | --- | ---: | --- |
| Mesa software | 1.414 and 2.83 (as GL) | 0 of 25 | 0:1 69:2 119:3 154:4 179:5 197:6 209:7 218:8 |
| chip | about 1.5 and 3.0 | 4 of 25 | 6:1 75:2 123:3 157:4 182:5 199:6 211:7 219:8 |
| chip with LOD bias +3/32 | matches GL | 0 of 25 | 0:1 69:2 119:3 155:4 180:5 197:6 210:7 219:8 |

Chip uses larger scale (non-square rectangles match GL except for same threshold shift), but computes log2 with linear mantissa approximation: lambda is 0–0.086 too low, so in narrow scale ranges it selects sharper level than GL (behavior certain, cause likely). NEAREST and LINEAR filters have same thresholds.

**ICD fix (`lodfix=1`, default):** add +3/32 to application's LOD bias with `*_MIPMAP_NEAREST` (thresholds match GL) and +2/32 with `*_MIPMAP_LINEAR` (smallest mean blend-weight error). Image moves closer to OpenGL rule; `GLBENCH z` images unchanged (test scenes do not hit shifted thresholds).

| Quake 3 `demo001`, 640×480×16 | lodfix=0 | lodfix=1 |
| --- | ---: | ---: |
| fullscreen (two runs) | 47.7 / 47.7 fps | 48.0 / 47.8 fps |
| window | 44.9 fps | 45.1 fps |

Gain is small (about 0.2 fps, near run variation), but fix is justified by OpenGL compliance and remains enabled by default.

## 1024×768 and dynamic lights (13 Dec 2026, logs `work/results/g5/x1024*`, `sq/`)

Quake 3 `demo001` fullscreen at 1024×768×16: 22.7 fps (44 ms/frame), with `nokick=1` (all CPU work, no chip) 58.2 fps. Chip pixel fill is the limit, even more clearly than at 640×480. Coverage profile (`coverage=1`) in slowest frames: largest area is dynamic lights (texture 1028, 16×16, `GL_CLAMP`, DST_COLOR/ONE, no Z write), second is smoke (1233/1229, 64×64, SRC_ALPHA/ONE_MINUS_SRC_ALPHA). Explosions enable both.

Measured area outside texture-coordinate square [0,1]² (diagnostic, removed after measurement): 47.6% of light triangle area lies outside square (47.1% in frames ≥40 ms). Light texture has black border, and with `GL_CLAMP` each fragment outside square has RGB = 0; with DST_COLOR/ONE, ONE/ONE, and SRC_ALPHA/ONE such fragment does not change destination.

**`sqclip=1` (default):** ICD clips these triangles on CPU to texture square (certain from code: s·rhw, t·rhw, x, y, z, and rhw are linear in screen space; clipped polygon emitted as fan with one new vertex per triangle). Conditions: one texture unit, blending with destination ONE and source ONE, DST_COLOR, or SRC_ALPHA, no Z write, no dithering, Gouraud shading, no Z offset, `GL_CLAMP`/`GL_CLAMP_TO_EDGE` on both axes, MODULATE/REPLACE (DECAL for RGB), format other than GL_ALPHA, and all sampled mip levels have RGB = 0 border (checked on texture load in `hwtex.c`).

`GLBENCH l` test: textured floor, then 16×16 lights with Z test `GL_EQUAL` as in Quake 3.

| | sqclip off | sqclip on |
| --- | ---: | ---: |
| frame with 25 lights | 40.5 ms | 12.7 ms |
| pixels differing from image without sqclip (out of 134,714 lit) | — | 20, 36, 80 (three blend modes), each by one color step |

Linear screen-space interpolation for new vertex color produces fewer differences than perspective (32, 91, 181), so chip likely interpolates color linearly in screen space. `GL_EQUAL` Z test on new vertices loses no pixels (no large differences). `GLBENCH z`: 9 images identical to reference. Quake 3 frames not compared.

| Quake 3 `demo001`, fullscreen | sqclip=0 | sqclip=1 |
| --- | ---: | ---: |
| 640×480×16 (two runs) | 48.0 / 47.9 fps | 48.9 / 49.0 fps |
| 1024×768×16 | 22.7 fps | 23.4 fps |

In `demo001`, 55,241 triangles were clipped (31,090 additional fan triangles), 1,782 skipped entirely. Game gain is smaller than test because lights are only part of chip work per frame; remaining explosion work is smoke and particles whose geometry overlaps texture.

## Smoke and blood: alpha threshold (13 Dec 2026, image-changing option, logs `work/results/g5/x1024-ac*`, `x1024-tc*`)

`alphacut=N` (default 0): with SRC_ALPHA/ONE_MINUS_SRC_ALPHA or SRC_ALPHA/ONE blending on `alphazero` path (no Z writes, no app alpha test, no dithering):

- Chip alpha test also rejects fragments with alpha ≤ N/255.
- With one texture unit whose alpha is “color times texture” or color alone (and no texture), CPU skips entire triangle when all three vertex alpha values ≤ N.

Skipped fragment would change destination by at most N/255 of color difference. Smoke and blood in Quake 3 fade through vertex alpha, so second condition catches end of their life.

| Quake 3 `demo001`, 1024×768×16 fullscreen | fps | triangles skipped |
| --- | ---: | ---: |
| `alphacut=0` | 23.4 | — |
| chip alpha test only, N = 8 / 16 / 32 | 23.5 / 23.6 / 23.7 | — |
| alpha test and triangle skipping, N = 8 | 23.7 | 3 117 |
| N = 16 | 23.9 | 5 254 |
| N = 32 | 24.4 | 11 404 |

Chip threshold alone gave small gain. Also skipping whole triangles gave about 4% in this series at N = 32. Image changes at N = 16 and 32 had not yet been inspected.

**Correction, 16 Dec 2026.** In corrected `work/results/g5/diag/fill.txt`, 9.60 ms is `addz` (Z rejection), and 13.11 ms is `kolor` without texture. `addat` and `add` are more relevant for alpha. Subtracting `pusty`, eight layers cost 16.657 and 23.237 ms, a ratio of about 72%. Both use ONE/ONE without Z, but MODULATE also changes to REPLACE. This does not measure cost of rejecting a particle in game. See [analysis of large effects at 1024×768](14-opengl-mesa-and-frame-time.md).

Decision (13 Dec 2026): keep `alphacut` as an option, disabled by default (`alphacut=0`); user description in `docs/07`, “Options that change the image”.

## Gap after SwapBuffers and `lazyfinish` (14 Dec 2026)

`TP_GAP` measurement (end of SwapBuffers to first Clear or triangle of next frame, excluding loading frames): in Quake 3 `demo001` 640×480 fullscreen, average 5.5 ms of 20.4 ms per frame (certain). Game calculates logic and prepares scene then; chip only has screen copy and early Clear, then is idle. Cause: `glFinish` before each SwapBuffers (Quake 3 always calls it) waits for chip completion, and earlier `glFlush` (called by `glFinish` and by Mesa in SwapBuffers) waits for previous list completion. Launch-address profile showed this directly: 2.4 ms/frame in `glFlush`, 1.9 ms in `glFinish`.

`lazyfinish=1` (option, default 0, described in `docs/07`):

- `glFlush` and `glFinish` start submitted list only if chip is idle, without waiting;
- screen copy is added to list without waiting;
- ICD can be at most one frame ahead of chip: if previous frame's copy has not started by next SwapBuffers, ICD waits (counter “one-frame stalls”);
- after SwapBuffers, a thread takes list (priority HIGHEST, `Sleep(1)` between status reads) and starts it once chip is idle. List ownership moves through one variable (`tgl_kq`, compare-and-swap); any entry into list code on game thread takes it back (`tgl_list_take`), so both threads never write same list simultaneously;
- before releasing window buffer and before HAL Blt copy, ICD starts pending list and waits for chip (HAL Blt waits only for lists already started).

Variant without thread (pending list waits until first list of next frame) gave 51.2 fps, but final frame of a program that stops drawing might not reach screen, so it is not used.

| Quake 3 `demo001` | `lazyfinish=0` | `lazyfinish=1` |
| --- | ---: | ---: |
| 640×480×16 fullscreen | 48.9 | 57.0 (two runs of earlier version: 56.6 and 56.5) |
| 640×480×16 window | 46.2 | 54.0 |
| 1024×768×16 fullscreen | 23.4 | 23.6 |

`GLBENCH z` images: 9/9 identical to reference in both settings. At 640×480 fullscreen with `lazyfinish=1`, thread started list in 721 of 1361 frames; in others game thread took it back first; one-frame stalls 365, wait timeouts 0. Remaining wait (about 1.3 ms/frame) is these one-frame stalls: in heavier frames chip is limiting again. At 1024×768 pixel fill is limit, so gain is small.

Rejected at same time: extending list immediately by whole large request (instead of by `listkb`) made no change (48.8 fps), reverted.

## 1024×768: Flip instead of screen copy (14 Dec 2026)

Diagnostic measurement (temporary, removed switch): Quake 3 `demo001` 1024×768×16 fullscreen without screen copy (image remains still; measures work only):

| | with copy | without copy |
| --- | ---: | ---: |
| `lazyfinish=0` | 23.4 | 23.7 |
| `lazyfinish=1` | 23.6 | 27.2 |

Without `lazyfinish`, copy fits in post-SwapBuffers gap where chip waits anyway. With `lazyfinish`, chip runs continuously, and 1024×768×16 copy (1.5 MB read and 1.5 MB write by 2D engine) costs about 5.6 ms per frame (about 280 MB/s each direction, likely). Flip at 640×480 on 13 Dec did nothing because copy then also ran in a gap (without `lazyfinish`).

Flip from `git stash` ported to current code as `flip=1` option (default 0, described in `docs/07`). Change from 13 Dec version: 0x216C write ends frame list (no extension), and wait marker for accepted change (0x2120 bit 2) is set when list actually starts, including from `lazyfinish` thread. Next frame goes into a new list, started only after change is accepted, so it never draws into a buffer still on screen. With `lazyfinish`, closed list also limits lead to one frame.

| Quake 3 `demo001`, 16 bpp | default | `lazyfinish=1` | `flip=1` | `flip=1`, `lazyfinish=1` |
| --- | ---: | ---: | ---: | ---: |
| 1024×768 fullscreen | 23.4 | 23.6 | 23.8 | 27.3 |
| 640×480 fullscreen | 48.9 | 57.0 | — | 57.0 |
| 640×480 window (Flip does not activate) | 46.2 | 54.0 | — | 53.8 |

1379 flips per run, wait timeouts 0; `GLBENCH z` 9/9 identical to reference with `flip=1` and `lazyfinish=1` (windowed, so no Flip) and without options. Waiting for change acceptance: 15 µs/frame at 1024×768, 414 µs at 640×480 (CPU reaches next list sooner there). At 640×480 CPU is the limit, so Flip changes nothing.

## Pixel pipelines and Z-test cost (14 Dec 2026)

Correction based on [GLBENCH p fix description](07-opengl.md) and `tools/tecra/bench/glbench.c` (`f_fill`). Older `work/results/g5/glf_p.txt` had reversed Z order. Result of 319 Mpix/s included seven rejected layers out of eight. Withdraw conclusion about 1.9 GB/s and bus width based on that.

Data below comes from one corrected run `work/results/g5/diag/fill.txt`, 640×480×16 window. Layer cost is (frame time − 3642 µs for `pusty`) / 8. For `addz`, count tested fragments.

| Test | µs per layer | Mpix/s |
| --- | ---: | ---: |
| `kolor`, no texture or Z | 1183 | 260 |
| `z`, no texture, Z test and write, all pass | 2494 | 123 |
| `near1` / `lin1`, one 256×256 texture, 1 texel/pixel | 2031 / 2029 | 151 |
| `lin4mip`, one texture, 64×64 level | 1553 | 198 |
| `lm`, two textures without Z | 3344 | 92 |
| `q3`, two textures with Z test and write | 4446 | 69 |
| `q3add`, one texture, ONE/ONE blending, Z test | 3861 | 80 |
| `addz`, same, all rejected by Z | 744 | 413 |

- At clock up to 166 MHz (assumption from docs/01), `kolor` still indicates more than one pixel per clock. Tecra clock was not measured.
- For two textures, enabling Z increases layer cost by 1.10 ms at 640×480. At full coverage at 1024×768 this corresponds to about 2.82 ms. This scales area only, without accounting for rejection or differences in read locality.
- Z rejection is much cheaper than drawing in `addz` test. For overdraw analysis, separate pixels already rejected from those chip draws and later overwrites with nearer surface.
- OpenGL settings comparison for TNT2 driver 2.08 against Tecra results appears below. Another card's driver code alone cannot establish relative throughput of the two chips.

## 35 fps target at 1024×768 while keeping effects (14 Dec 2026)

Tecra 8200, Quake 3 Arena Demo 1.11, fullscreen, RGB565/Z16, 1346 `demo001` frames, ICD from 01:24:49. Reference preserves `r_picmip 1`, `GL_LINEAR_MIPMAP_NEAREST`, lightmaps, dynamic lights, and particles. ICD settings `dither=0`, `sqclip=1`, `alphazero=1`, `alphacut=0`, `flip=1`, `lazyfinish=1`. Last option changes glFinish semantics, see docs/07. Reducing detail, render resolution, or removing effects does not meet goal.

**Reference result 27.3 fps**, same as earlier `x1024f11`. Final 1345 SwapBuffers intervals took 49.37 s, average 36.71 ms. To reach 28.57 ms, need 8.14 ms (22.2% of time). Across full profile need to recover 10.94 s. Reducing only 68 slowest intervals to budget would save 2.88 s.

### Causes of slowdowns

Times from new series and area from older `x1024-cov`. Area in million px includes overlapping coverage before sqclip and Z/alpha tests (`hw_tri`). Groups are disjoint except final row. For each group, compare same indices across runs.

| Sample | 2 textures, no blending | blend dst=ONE | other blending | reference time, ms | without dynamic lights, ms |
| --- | ---: | ---: | ---: | ---: | ---: |
| Faster half after alignment (671) | 1.32 | 0.18 | 0.29 | 28.48 | 27.79 |
| Middle (604) | 1.46 | 0.76 | 1.13 | 42.04 | 38.41 |
| Slowest 5% (68) | 1.48 | 1.64 | 4.19 | 70.94 | 64.38 |
| Coverage-profile segment 937–942 | 1.44 | 0.47 | 9.11 | 96.11 | 95.88 |

Offset by two intervals is an estimate. With `lazyfinish`, CPU waits for earlier lists. Over offsets 0–4, strongest area/time correlation occurs at +2 in all three columns (0.25 / 0.61 / 0.87). Without offset, final correlation is 0.82 and segment times 95.50 and 94.91 ms. Conclusion does not depend on exact offset. No direct GPU time measurement per layer is available.

In this segment, GL object 1233 alone (64×64, SRC_ALPHA/ONE_MINUS_SRC_ALPHA) accounts for 48.83 million px across six frames, average 10.35 screen areas. This fits large overlapping sprites. Object ID does not tell whether these are blood, smoke, or another effect. Connecting to a specific texture requires e.g. comparing checksums after conversion to ICD format. In regular frames, about 1.3–1.5 million px of world with two textures remain constant.

In `goal35-ref`, Clear shows 19.40 ms, kickwait 19.39 ms, and xferwait 19.32 ms. These are nested list-wait times in process-wide profile including loading. This does not imply clearing Z itself costs 19 ms. Texture peak 6580 KB, evictions and allocation failures 0, texload 45 µs. No reason to enlarge heap or move textures to AGP.

**Addendum (20 Dec 2026): applies only to `r_picmip 1`.** At highest texture detail (`r_picmip 0`), Quake 3 textures do not fit in card memory and ICD evicts and reloads them during game (`demo001`, `log=1`, logs `work/results/q3/pm*`):

| Setting | fps | Texture peak | Levels uploaded | Evictions | texload |
| --- | ---: | ---: | ---: | ---: | ---: |
| 640×480 window, `r_picmip 1` | 48.5 | 6580 KB | 6556 KB | 0 | 121 µs/frame |
| 640×480 window, `r_picmip 0` | 44.3 | 13148 KB | 40279 KB | 509 | 515 µs/frame |
| 1024×768 fullscreen, `r_picmip 1` | 24.8 | 6580 KB | 6556 KB | 0 | 118 µs/frame |
| 1024×768 fullscreen, `r_picmip 0` | 22.5 | 11276 KB | 44242 KB | 623 | 572 µs/frame |

At 1024×768 frame is 5.5 ms longer. Uploads and chip wait before eviction (`sync` 235 µs/frame) account for about 0.7 ms. The remainder is most likely sampling larger textures. Peak is card free-memory limit, not game requirement.

**AGP textures as fallback (`agptex=1`, default, 20 Dec 2026).** When card memory runs out, `hwtex.c` creates all texture levels as DirectDraw surface in AGP heap (`DDSCAPS_NONLOCALVIDMEM`); evicts other textures only when that also runs out. Chip gets what original HAL uses (from code, certain): level-address registers get physical AGP address (`fpPhysicalVidMem`, from F0C00000 on Tecra), and texture-memory field value 2: unit 0 in 0x2D0C bits 11–12, unit 1 in 0x2D04 bits 14–15 (unit 0 arguments in 0x2D04 end at bit 13). Lock returns AGP heap alias (e.g. 88B5E000 for `fpVidMem` D121E000), as for card memory; alias verified with read/write. List 2D copy (`texstage`) remains only for textures in card.

- GLBENCH `z` with `agptex=2` (diagnostic: AGP first, both textures in AGP): all 9 images match reference (`work/results/glbz/agptex2b`).
- Quake 3 `demo001`, `r_picmip 0` (logs `work/results/q3/pm0a*`, `pm0b*`):

| Setting | no agptex | agptex=1 | Evictions | In AGP (peak) | Levels uploaded |
| --- | ---: | ---: | ---: | ---: | ---: |
| 640×480 window | 44.3 fps | 46.6 fps | 509 → 0 | 6310 KB, 178 textures | 40279 → 19435 KB |
| 1024×768 fullscreen | 22.5 fps | 23.4 fps (two runs) | 623 → 0 | 8182 KB, 196 textures | 44242 → 19435 KB |

- `r_picmip 1` unchanged (AGP unused): 640×480 window 48.3 fps (previously 48.5), 1024×768 24.8 fps (24.8).
- Gain +4–5% exceeds estimate from upload cost (about 0.7 ms/frame) because wait before every eviction also disappears. Sampling AGP with mipmaps is not slower (D3D measurement above). AGP upload with `agpwc=1` (docs/33, D7) is about 540 MB/s; without `agpwc`, about 65 MB/s, but each texture is uploaded only once.

In NV4OGL 2.08, default values for CmdBufSizeWords and CmdBufMinWords (65536 and 2432 words) and both presentation flags (0) were checked. Registry value does not prove how often driver submits lists during game. On Tecra we already reached 27.2 fps without presentation and 27.3 with Flip.

### Diagnostic attempts

Each row is a separate Tecra run. FPS from game console, percentiles from final 1345 intervals. All except first change the image.

| File goal35-… | Change from reference | fps | p50 ms | p95 ms | p99 ms |
| --- | --- | ---: | ---: | ---: | ---: |
| ref | none | 27.3 | 34.1 | 57.0 | 79.4 |
| dl0 | r_dynamiclight 0 | 29.1 | 31.8 | 51.8 | 73.5 |
| p2 | r_picmip 2 | 29.1 | 31.5 | 54.7 | 77.8 |
| vl | r_vertexLight 1 | 31.9 | 29.0 | 48.3 | 70.0 |
| a32 | alphacut=32 | 28.6 | 33.2 | 50.4 | 77.4 |
| a64 | alphacut=64 | 29.3 | 32.5 | 49.0 | 75.7 |
| vp32 | r_vertexLight 1, r_picmip 2, alphacut=32 | 35.5 | 26.4 | 40.9 | 66.3 |

In `vl`, triangles clipped by sqclip fell from 55,241 to zero. Geometry also changed, so gains from `vl` and `dl0` cannot be added. `vp32` rejected due to loss of detail and effects. No captures were compared. After both series, existing INI with `zalways=1` was restored.

Reproduce local log analysis from repository directory (zsh or bash). First log after coverage profile defines groups. Compare only complete runs of same demo in same mode. Tool does not check game console.

```sh
python3 -I tools/tecra/frametimes.py --last 1345 work/results/q3/goal35-{ref,dl0,p2,vl,a32,a64,vp32}.tridgl
python3 -I tools/tecra/q3/impact.py --lag 2 work/results/g5/x1024-cov.tridgl work/results/q3/goal35-{ref,dl0,p2,vl,a32,a64,vp32}.tridgl
python3 -I tools/tecra/glcoverage.py work/results/g5/x1024-cov.tridgl --last 1345 --range 937 942
```

### Proposals without reducing detail

1. **World and Z, priority for average.** Record opaque triangles in RAM after TNL, scissor, Z function/write, Clear, and state boundaries. Replay Z16 test off-Tecra and separately count rejects and successful writes later covered. `q3` gives 14.47 ns/fragment for two textures with Z. Even with free rejection, need to remove about 562k such writes per frame to recover 8.14 ms, about 41% of two-texture area. Verify with `q3` using forced Z rejection. `addz` has different state. If there is headroom, test drawing nearer surfaces first within groups with Z test/write and no blending, alpha test, stencil, or offset. Preserve order where Z16 ties are possible and all dependency boundaries. Do not sort translucent effects.
2. **Particles, priority for spikes.** In `hwtex.c`, calculate a mask of 4×4 blocks with exactly zero alpha at level upload. Account for filter reach, wrapping, and all sampleable levels. For large sprites in `hw_tri`, measure empty bands inside UV too, beyond corners tested in `corners.h`. Counters only at first. Restrict trial to `alphazero` conditions and combiners that preserve zero texture. Previous `!t[0].bias` condition also excludes some textures with lodfix enabled. Account for actual bias in level selection. In local game assets, for `smokepuff3.tga` after 128→64 reduction (maximum alpha in each 2×2) 23% of 4×4 blocks are all zero with one texel margin and wrap. For `blood_spurt.tga` 64→32 result is 0%. This tests source data, not game savings prediction. Large polygons may show only opaque center of texture.
3. **Fixed cost.** In `hwtri_clear`, count fill area separately for color and Z, and number of calls without drawing between them. 5471 hardware Clears for 1379 presents does not mean four full screens. Combine only overwrites of same buffer with no intervening read, draw, or synchronization.

Assess every change at same settings as `ref`, checking p95, p99, average, and `GLBENCH z` images plus game frames with smoke, particles, and lights. Disable captures and geometry profiling for timing.

## Z16 and overdraw on Tecra (14 Dec 2026)

`coverage=3` profile extends `coverage=1` with depth samples in RAM. `goal35-od` result was 27.3 fps with `flip=1;lazyfinish=1;dither=0` and full effects. Base timing conclusions on run without profiler. GLBENCH z with `coverage=3;dither=0` produced 9 images matching vr1 (`work/results/glbz/goal35od0`). Initial test with dithering on differed in seven images. Further tests only with `dither=0`.

```sh
python3 -I tools/tecra/glcoverage.py work/results/q3/goal35-od.tridgl --last 1345 --range 937 942
cc -std=c99 -Wall -Wextra -Werror tools/tecra/tests/overdraw.c -o /tmp/overdraw && /tmp/overdraw
```

| Mean per frame, thousand px | 1345 intervals | 937–942 |
| --- | ---: | ---: |
| Z Clear (rectangle area) | 809.8 | 833.9 |
| Redundant Z Clear without intervening sample use | 0.6 | 5.3 |
| Two textures, no blending, Z write | 1387.6 | 1442.7 |
| Of which rejected by Z | 266.8 | 197.7 |
| Writes overwritten by nearer surface in same group | 325.2 | 450.8 |
| Writes at equal depth in this group | 5.7 | 6.2 |
| Blending with dst other than ONE | 866.3 | 9115.4 |
| Of which rejected by Z | 157.1 | 2105.6 |
| Texture alpha checked after passing Z | 174.9 | 1711.2 |
| Of which four texels have zero alpha | 83.6 | 668.9 |

`gl/overdraw.h` models Z at pixel centers sampled every 16 px on both axes, shifts phase each frame, and multiplies sample count by 256 for analysis. Supports buffers up to 2048×2048. Assumes initial Z=1, handles scissor rectangle, function, Z mask, and Clear. Model limitations: Z16 rounding, shared edges, omitted stencil, depth offsets, and alpha test. Writes with offset or alpha test covered about 1.5k px per frame. For alpha trial it checks only interior of base-level RGBA4444 at constant 1/w. It does not reproduce mip selection. Simulation results alone must not be used to skip geometry.

**Decisions.** Redundant Clear can be deferred. Although there are 4.07 per frame, total area is 1.03 screens. Reordering world swaps writes into Z tests. For 325k overdraws, even free rejection and 14.47 ns/px cost from GLBENCH q3 would mean about 4.7 ms. This is scale for this group, excluding sort cost and assuming every pair can be reversed. More than 3.4 ms still needs other methods. In segment 937–942, measure transparency also with variable 1/w, because alpha sample covers only about 24% of passing area in this group.

### Restore desktop after Flip

Before fix, `goal35-od` process exited but monitor still showed buffer B after 1379 Flips. ENGTEST a read 0x216C = 0x061C0C00 in `work/goal35prof/screen1.txt`. During final `tgl_hw_close`, `map_close` zeroed MMIO pointer before calling `tgl_surf_flip_off` from DLL_PROCESS_DETACH. Therefore image-start reset and CR51 restore could not happen. Now final context disables Flip before releasing DirectDraw and MMIO. Log records restore errors.

Before rerun, GLBENCH fk mode switch with `flip=0` restored 0x06000000 (`screen2.txt`). After fix, `goal35-exit` reached 27.3 fps with 1379 Flips, no timeouts. Log confirms Flip disabled before hardware close. ENGTEST a immediately after exit confirmed 0x06000000 (`screen3.txt`). Previous ICD copy in `work/goal35prof/before.dll`.

## World draw order (14 Dec 2026)

Measurement build in `work/order` captured post-TNL XYZ positions, Z state, scissor, call and texture IDs, and Clear from 43 `demo001` frames (`q35-trace`, every 32 presents and frame 974, 130,888 records). Host simulation for 1024×768 sampled full screen. Comparison is winning triangle ID after each group, without modeling color, chip rounding, or shared-edge rule.

| Order for two-texture surfaces with Z write | Writes/frame | Different samples/frame | Groups/frame |
| --- | ---: | ---: | ---: |
| Game | 1 129 607 | 0 | 35.6 |
| Nearer first within one call, dependency checks | 1 121 430 | 0 | 35.6 |
| Whole calls with dependency checks | 1 022 483 | 0 | 35.6 |
| Individual triangles with dependency checks | 993 516 | 0 | 115.7 |
| Whole calls without dependency checks | 993 705 | 84 | 35.6 |

Whole calls were selected. `frontsort=1` admits groups of triangles with two textures, RGB565/Z16, full color mask, LEQUAL and Z write. Excludes blending, alpha test, offset, stencil, and edge modes. When moving a group forward in list, stop at first earlier group whose X, Y, and Z intervals can all overlap. Margin of 2 px and 3 Z16 units is experimental. Each group starts with full state and resets vertex slots. Ties and effects preserve order in model. Host relation and permutation test in `tools/tecra/tests/front.c`.

Tecra results at 1024×768, `dither=0;flip=1;lazyfinish=1`, full effects. `frametimes.py --last 1345` excludes game loading.

| Run | fps | s | p50 ms | p95 ms | p99 ms | frames ≥40 ms |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| goal35-exit | 27.3 | 49.36 | 34.1 | 57.2 | 78.9 | 393 |
| q35-sort, prototype copying entire list | 27.9 | 48.31 | 33.0 | 57.2 | 78.0 | 371 |
| q35-front, buffer only sorted groups | 27.9 | 48.23 | 32.8 | 57.1 | 78.2 | 366 |

In `q35-front`, moved 22,979 of 48,913 groups. Timeouts 0. Reservation applies to current AGP list. Up to 128 KiB and 96 groups in RAM. Target change, broken command continuity, lack of space, or list submit ends series. Copy to AGP happens before WC buffers are flushed. Gain is mainly in typical frames. Reaching 35 fps still needs about 7.29 ms/frame.

### Smoothness and image check

GLBENCH z without dithering produced 9/9 matching images in both versions (`q35sort`, `q35front`). Temporary full image checksums in game every 48 frames and in six effect frames caused visible pauses. `q35-hash0/1` with VRAM reads took 60.3 and 59.3 s. Reads and synchronization lengthened typical run by about 11 s. Of 34 checksums from prototype, two matched. A hash alone does not say how many pixels differ. `q35-front` does not read image. Maximum demo interval is 98.9 ms.

Separate temporary ICD with 128 KiB queue read 512 RGB565 pixel pairs per frame after Flip list completed from 32×16 grid with variable phase. Compared last 1346 presents, i.e. 1,378,304 samples per pair. In `q35-grid0` and `q35-grid2`, sort off; in `q35-grid1`, on. Readback lengthened demo by about 0.5 s. Table covers samples, not all pixels. Reads occur only in local diagnostic ICD.

| Pair | Total differences | In upper-left 256×96 | Outside |
| --- | ---: | ---: | ---: |
| 0–2, control repeat | 43 | 7 | 36 |
| 0–1 | 208 | 161 | 47 |
| 2–1 | 211 | 168 | 43 |

In six effect frames (presentation indices 971–976, zero-based), pair 0–1 matched all 6144 samples. Differences near top edge may come from timing of game messages; not verified. Comparison does not prove identical image. `frontsort` remains off by default.

### Models and effect overdraw, 14 Dec 2026

In 43-frame trace, group with one texture, Z write, and no blending (state 106) has 45,252 triangles. Includes models, among other items. ICD does not know character count; one character may use several textures and several characters may share one. For each trace frame f, compared this state with interval f − 34 + 2 in final 1345 q35-aclip intervals. Offset by two corresponds to maximum correlation of time with effect area across full demo.

| f | Group triangles | Distinct group textures | Time [ms] |
| ---: | ---: | ---: | ---: |
| 160 | 2019 | 22 | 32.73 |
| 448 | 1794 | 18 | 30.07 |
| 974 | 1253 | 13 | 96.48 |

Correlation with time is 0.33 for triangle count and 0.09 for texture count. Small sample. In q35-aclip texture memory peak was 6580 KiB, no evictions or allocation failures. In Z16 simulation, every other pixel of 208k px in this group per frame passes at 154.3k. Extending whole-call sorting to this group changes result by only 102 px/frame. Did not extend frontsort. This does not resolve game-side model animation cost.

### Clipping large effects to nonzero alpha

In temporary q35-persp with UV interpolated through 1/w, of 866k px blending with destination other than ONE, Z test rejects about 157k. For 618k checked, four neighboring base-level texels; about 266k had all four alpha values zero. For intervals 937–942, corresponding values were 9115, 2106, 6657, and 2544 thousand px. Estimate from 16-step grid, without mip selection simulation. Regular coverage=3 checks alpha only at equal 1/w. Texture 1233 accounts for 48.83 Mpix area across these six frames. Area also includes fragments later rejected by Z.

Option `alphaclip=1` computes four borders and four diagonals of nonzero-alpha envelope for square RGBA4444 texture on load. Clips triangles from 4096 px on CPU before rasterization. Accounts for perspective and filter margin. With mipmaps, requires UV derivative limited to 0.5 texel per pixel and LOD bias up to 3/32. Works only under alphazero conditions and does not change alpha threshold. New edges and interpolation can change rounding. Variant 2 narrows outline to 16×16 grid cells intersecting triangle's UV range, accounting for wrap at borders.

| Version at dither=0, flip=1, lazyfinish=1 | FPS | 1345 intervals [s] | p95 [ms] | 68 slow [ms] | 937–942 offset +2 [ms] |
| --- | ---: | ---: | ---: | ---: | ---: |
| goal35-exit | 27.3 | 49.36 | 57.2 | 70.94 | 96.02 |
| q35-front, frontsort=1 | 27.9 | 48.23 | 57.1 | 70.42 | 94.79 |
| q35-aclip, plus alphaclip=1 | 28.2 | 47.72 | 56.2 | 68.98 | 94.51 |
| q35-ac2, prototype with local grid | 28.2 | 47.72 | 56.1 | 68.92 | 94.20 |

The 68-interval group was selected once from goal35-exit. In q35-aclip, clipped 15,273 triangles, skipped 592, added 28,829. Removed local-grid prototype because it did not shorten demo. GLBENCH z produced 9 matching images, but alpha clipping was not used there. In separate game check, q35-grid1 and q35-grid3 (frontsort in both, alphaclip only in second) differed in 147 of 1,378,304 RGB565 samples, including 82 outside upper-left 256×96. Maximum single-channel difference exceeded 150/255. This does not guarantee full image compatibility. Option left disabled.

### Further local changes after q35-aclip, no FPS result

- For models and world, hwtex stores encoded dimensions, scale, addresses, and row pitches in texture object. Updated on allocation and DirectDraw restore. On state change this avoids copying level arrays to each unit, calculating logarithms, and division while building 0x2DD4 and 0x2DD8 registers. Current filters, bias, color combiner, and slot selection remain. Local differential test of old and new `build_tex_block` gave identical words for 22,464 combinations of dimensions and level counts for both units.
- `sqclip=2` computes envelope from RGB, not alpha. Only for black borders, CLAMP, no mipmaps, 16-bit textures 8–64, and area ≥4096 px. Smaller triangles retain square clipping. Do not scan RGB when sqclip inactive. Default remains `sqclip=1`.
- Shared clipping algorithm calculates distance from each plane once per vertex. Skips duplicate intersection at a vertex on boundary. Computes intersections from inside independent of edge direction. Change also affects `sqclip=1`; needs hardware image recheck. Local tests in tools/tecra/tests/texlayout.c, alphaclip.c, and clipplane.c.

## Flip in Serious Sam (20 Dec 2026)

Serious Sam: The First Encounter Demo (`tools/tecra/ss/ssrun.sh`, 80-second intro and demo, 640×480) flickered with `flip=1` and `lazyfinish=1` (logo on fade, then scene with character and text). Causes established by measurement (certain):

1. **0x216C write in list** changed screen before chip finished drawing frame. Now CPU updates image start through MMIO after chip idle and before next list (`flip_commit` in `list_idle` and list thread, `gl/hw.c`).
2. **Using Windows screen buffer for Flip** caused flashes of foreign image (GDI draws there). Flip now uses two owned surfaces: B (program color buffer) and A (new).
3. **Game does not clear color**, and intro frames (first ~75) blend over previous frame. Enable Flip only after three consecutive full frames (color Clear or opaque triangles with area ≥ screen); before that copy to displayed buffer. On entry to Flip, copy frame to second buffer.
4. **Empty list at Flip point.** If end-of-frame list had already been started by `glFinish` or list thread, `list_flush` returned immediately and Flip went to next frame's list: its start drew into buffer still being shown. Diagnostics (samples of displayed buffer and inspection of every list's words) found 18 lists with target 0x2C50 = displayed buffer, each about 10 ms before one of 18 displayed-buffer changes. After fix (Flip immediately pending), 0 and 0; no flicker.
5. **List thread waited for Flip in `Sleep(0)` loop** at highest priority; on Windows 98 game stalled until chip completed frame. Changed to `Sleep(1)`.
6. **Screen change without waiting for acceptance.** `flip_commit` busy-waited for 0x2120 bit 2 (acceptance of new image start), in highest-priority list thread: average about 0.4 ms/frame stolen from game (post-SwapBuffers gap 5.97 → 6.50 ms). Now just write 0x216C; `list_idle` waits for acceptance before first list of next frame (`tgl_flip_wait`), usually after it happened. Gap returned to 5.93 ms.

| Measurement (fullscreen, default settings) | ICD from a7b9906 | 58b4099 (fixes 1–5) | fixes 1–6 |
| --- | ---: | ---: | ---: |
| Quake 3 `demo001` 640×480 | 60.2 fps | 58.6 fps | 59.8 fps |
| Quake 3 `demo001` 1024×768 | 29.2 fps | 29.7 fps | 29.7 fps |
| Serious Sam `ssrun.sh` 80 s | flickers | 48.1 fps | 48.7 fps, no flicker |

Remaining Quake 3 640×480 difference (~0.7%) is correct ordering: screen changes only after full chip frame. `flipwait` on game thread 463 µs/frame (wait for acceptance before next list). Logs: `work/results/ss/` (`dg3`–`dg5`, `fx1`–`fx3`), `work/results/q3/hd-*`, `fx2-*`, `nw-*`, `work/results/ss/nw1`. Serious Sam `DEMO32.EXE` ad remains after game exit and halves next run speed; `ssrun.sh` closes it before and after measurement (`PSLIST.EXE result DEMO32.EXE`).

### Triple buffering (`flipbufs=3`, default)

Flip buffers: B (program), A, and C; target rotates through all. Next frame draws into buffer removed from display one frame earlier, so its list does not wait for final change acceptance (`tgl_flip_wait` only with two buffers); instead `flip_commit` checks acceptance of previous change before writing next (`flip_acc`, usually immediate). Without vsync, ready frame does not queue, and game remains at most one frame ahead of chip (`lazyfinish`), so input latency does not increase. If memory for third buffer is unavailable, use two.

| Fullscreen | 2 buffers | 3 buffers |
| --- | ---: | ---: |
| Quake 3 `demo001` 640×480 | 59.7 fps | 61.6 fps |
| Quake 3 `demo001` 1024×768 | 29.7 fps | 29.7 fps |
| Serious Sam `ssrun.sh` 80 s | 48.7 fps | 49.6 fps, no flicker |

Logs: `work/results/q3/tb2-*`, `tb3-*`, `work/results/ss/tb3`.

## Serious Sam menu: list backlog in incremental frames (22 Dec 2026)

User report: after leaving the demo with Esc, the menu was extremely slow and the mouse barely moved; the problem had existed for a long time. Measurement: `tools/tecra/ss/ssmenu.sh` (game starts in the menu, `Scripts\SSMenu.ini`: `sam_bAutoPlayDemos = 0`, 60 s, `TRIDGL.INI` entries for the run from the command line, stall count and frame-time distribution from the ICD log).

**Symptom** (certain): of 6072 frames in 55 s, 6026 averaged 1.2 ms and 44 took 0.1–1 s (39 s in total). The ICD logged "list not fetched in 1000 ms" (`xfer_wait`) 24 times; after the timeout the list was dropped. With `lazyfinish=0` or `flip=0` there were no stalls and frames were a steady ~15 ms.

**Cause** (certain, from code and counters): the menu does not clear colour, so with `flip=1` every frame is an incremental frame: a copy of the target onto the displayed buffer instead of a Flip (at exit "Flips 0, copies 6073"). In this path with `lazyfinish=1` the ICD only started the list if the chip happened to be idle (`tgl_list_kick_idle`). The throttle used by the window copy (`present_list`: if no new list was started since the previous frame, wait for the chip, `lf_throttle`) was missing here. The menu costs the CPU about 1 ms and the chip about 15 ms per frame, so the CPU appended dozens of frames to the growing list ("list extensions" 144,264 with 90 list starts), up to the end of the 3 MB segment. The chip then had more than a second of queued work: picture and mouse lagged by a second, `xfer_wait` hit its limit and frames were lost. In gameplay the CPU is slower than the chip, so no backlog builds up.

**Fix** (`gl/surf.c`): a shared throttle, `present_throttle` / `present_kick`, for the window copy and for incremental frames with Flip. The ICD stays at most one frame ahead of the chip.

| Measurement (fullscreen 640×480, default settings) | Before | After |
| --- | --- | --- |
| Menu, `ssmenu.sh` 60 s | 44 frames of 0.1–1 s, 24 timeouts | 0 stalls, 14.9 ms per frame, longest 88 ms |
| Intro and demos, `ssrun.sh` 80 s | 49.6 fps | 50.3 fps |

Logs: `work/results/ss/menu1`, `menu-lf0`, `menu-fl0`, `menu-fix`, `demo-fix`.

Quake 3 is unchanged with the fix (`q3run.sh`, fullscreen, `demo001`): 640×480 61.2 fps (ICD from v0.1.7: 61.6), 1024×768 29.7 fps (29.7).

## Quake 3 too dark in fullscreen: orphaned D3D context (22 Dec 2026)

User report: the fullscreen Quake 3 picture was dark in every run, while two days earlier (same ICD, `PCIRetryOff` already ruled out) brightness was fine. With `+set r_ignorehwgamma 1` brightness was fine.

**How Quake 3 sets brightness** (certain, from the game source): in fullscreen 16 bpp with hardware gamma and `r_overBrightBits 1` the game draws lighting at half intensity (`identityLight` 0.5) and doubles brightness with a `SetDeviceGammaRamp` ramp (entry i → 2i). The console line "GAMMA: hardware w/ 0 overbright bits" is printed before the game computes this value, so it says nothing about the real one. Screenshots are corrected with the same ramp, which is why they had the right brightness. If the chip does not apply the ramp to the picture, the screen is twice too dark.

**How the ramp reaches the picture** (certain from the `.drv` code, effects measured): the `GAMMARAMPCONTROL` export writes the ramp into the DAC table (from the start of vertical retrace, high bytes of the words to 0x3C9). In modes above 8 bpp the table is enabled by SR99 bit 0. Measured: with bit 0 = 0 the picture bypasses the table and a DAC readback gives the low 6 bits of the written values (i & 63), so the table works as a 6-bit one; with bit 0 = 1 the readback gives all 8 bits and the picture goes through the table. The `.drv` sets SR99 bit 0 on every mode set, but clears it straight away when G word +0x5A bit 6 (or word +0x62 bit 2) is set.

**Who sets G+0x5A bit 6** (certain from the original HAL code): ContextCreate, when the write queue is active (G+0x5A bit 8) and command lists are in use (G+0x56 bit 18 = 0), and bits 7 and 29 are clear. ContextDestroy and drawing check the same condition. Only ContextDestroy clears it (together with bit 28, the LithTech game exception), and only when the original's context table is empty. The original's DestroyDDLocal, which Windows calls when cleaning up after a process, frees only that DirectDraw object's surface handle table. It neither destroys contexts nor clears the bit.

**Cause** (certain, measured): a process with a D3D context that ended without ContextDestroy (Tibia killed by `t76run.sh stop`, an interrupted W2DTEST) left G+0x5A bit 6 set until Windows restarted. HAL counters on the Tecra: 8 × ContextCreate, 7 × ContextDestroy. On the desktop with no D3D program running, G+0x5A = 0x00850340. Quake 3 switches to 640×480, the `.drv` clears SR99 bit 0, and the game's ramp (entry 64 → 128, 128 → 255) lands in the DAC but does not change the picture. Two days earlier we had not yet run Tibia with its server.

**Fix** (`hal/newhal.c`, `impl_destroy_ddlocal`): when no live context remains after DestroyDDLocal (our counter drops to zero), the HAL clears G+0x5A bits 6 and 28, as the original's ContextDestroy does with an empty table. We do not destroy the original's contexts: ContextDestroy would reach into surface tables that DirectDraw has already freed. Their memory stays allocated until restart.

| Check on the Tecra (`GAMMATST c`, samples every 250 ms) | G+0x5A | SR99 | Picture |
| --- | --- | --- | --- |
| before the fix, Quake 3 after a killed Tibia | 0x00850340, in game 0x08850140 | 00 | dark |
| after the fix, while W2DTEST runs | 0x08850140 | 01 | – |
| after the fix, W2DTEST killed by the agent | 0x00850300 | 01 | – |
| after the fix, Quake 3 | 0x00850300, in game 0x08850100 | 01 (ramp 64 → 128) | bright (user), 61.3 fps |

**Tool** `GAMMATST.EXE` (`tools/tecra/bench/gammatst.c`): with no arguments it reads the GDI ramp, SR99, the pixel mask and the DAC table on the desktop and tries an identity ramp. In `GAMMATST file c limit_s program [arguments]` mode it starts the program (e.g. Quake 3) and every 250 ms logs each change of SR99, the DAC table and the G flag words (+0x56, +0x5A, +0x5E, +0x62, G address from the `TridHalIcd` block). Reads take the Win16Mutex, so they also work while another program runs fullscreen. Two pitfalls, both checked on the Tecra:
- Reading the DAC table while the picture is being scanned out produced white dots on the dark Quake 3 loading screen when the table was enabled (twice in two runs). They are not visible on the bright desktop. The tool now reads the table from the start of vertical retrace (0x3DA bit 3), and the dots were gone.
- Consecutive reads of 0x3C6 switch the port to the hidden DAC mode register (one sample returned 0x30 instead of the 0xFF mask). A mask write by the `.drv` at that moment would hit the colour mode. Mode `c` does not read the mask, and the single desktop read resets the counter by reading 0x3C8.

Note for measurements: `+set r_ignorehwgamma 1` on the Quake 3 command line is saved to `q3config.cfg` (archived cvar). The game setting is back to 0. Logs: `work/results/q3/gam-*.txt`, `GF-*.txt`.
