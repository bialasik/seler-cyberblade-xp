# Performance work plan based on the priority list (19 Dec 2026)

Execution plan for [15 — shared priority list](15-performance-priorities.md).
Order follows project goal ([10](10-handover.md)): Quake 3 at 16 bpp (640×480 and 1024×768), reliability like TNT2-class cards, then other programs. Section 1 verifies document 15 and sources (13, 14, 16) against code and data. No new Tecra measurements. On host, only tests in `tools/tecra/tests/` were run (texlayout, alphaclip, clipplane, front, overdraw: all exit code 0).

## 1. Verification of document 15

### Consistent with code (certain)

| Claim from 13/15 | Code location |
|---|---|
| ICD takes free list buffers from HAL mask but does not reserve them in shared block. Two ICD processes can choose same buffers | `gl/hw.c:374–392` (`tgl_list_open`), `hal/newhal.c:331` |
| List generation checked only at submission, after writing to AGP | `gl/hw.c:524` |
| `list_speed` writes 64 KiB to second segment, minimum segment is 4096 DWORDs (16 KiB) | `gl/hw.c:321`, `gl/hw.c:396` |
| `present_list` returns success after error on later rectangle, with part of window missing | `gl/surf.c`, loop in `present_list` (`return i == 0 ? 0 : 1`) |
| `new` mode Lock waits regardless of DONOTWAIT; `new_quiesce` loses `eng_drain` error; `new_yield_icd` returns engine to HAL even after timeout | `hal/newhal.c:639`, `:238`, `:368` |
| Hardware target is RGB565 only | `gl/hwtri.c:234` (`eval_buffers`) |
| `0xFFFFFFFF` means both white and no texture constant color | `gl/hwtri.c:772–776` (`eval_tex`) |
| Mipmap chain truncated to 10 slots without checking level reachability | `gl/hwtri.c:84` (`NSLOT`), `:665` (`build_tex_block`) |
| `glTexSubImage2D` marks whole level; `pb_copy` compares and swaps R/B pixel by pixel | `gl/hwtex.c:789`, `:740` |
| ICD uses global `_tnl_render_tab_elts` | `gl/hwtri.c:1790`, `gl/swctx.c:647` |
| `lazyfinish`: Flush and Finish only submit list to idle chip | `gl/hwtri.c:2160–2190` |

Numbers in tables in 15 agree with sources: 3327 → 1663 µs (N1), 9.7 → 6.7 ms (E1), 7416 = 3604 + 3812 EQUAL triangles, 479 triangles = 83.69% area, 35 of 43 frames, 36.70 → 35.86 ms (frontsort), missing 13.45 ms and 6.91 ms to 35 fps (14 §1, 09).

### Corrections

1. **P0, “format correctness.”** Issue is not white *border*, but texture constant color (`GL_TEXTURE_ENV_COLOR`, register 0x2D08). Border color has separate `bord` flag and is checked correctly. Example bug: unit 0 has white constant, unit 1 another color. Then `h->tfactor` takes unit 1 constant and unit 0 gets wrong value (certain from code, not observed in game).
2. **23 (GPU geometry fetch) is closed until new trace.** Documents [24](24-tnl-measurements-9910.md)–[26](26-tnl-vertex-selection.md) were written after 15. In examined 9910 engine state it reads 7FDx packets as vertex data. Original 6046 HAL with `VertexBufEnable` produced corrupted image (83.6% pixels). Do not use 7FDx in ICD.
3. **15 and 19 (AGP textures) do not apply to Quake 3.** Peak is 6580 KiB textures without evictions, and [10](10-handover.md) lists AGP textures among attempts with no gain. Keep only for programs exceeding 16 MiB.
4. **11 and 16 overlap with attempts already rejected** (“selective state updates” and “early list submission” in 10). Revisit only with new argument. 11 saves CPU (historically about 0.84 ms per frame), so at 1024×768 near chip limit we will not see it. 16 matters only in profile with compatible Finish where chip is idle after SwapBuffers (about 5.5 ms per frame at 640×480, 09).
5. **08 and part of 06 already exist as options.** `frontsort=1` is 08; `alphaclip=1` is 06 variant with new vertices. Need image validation and, for 06, a version without vertex changes. No need to implement from scratch.
6. **Reference measurements have contaminated INI.** Tecra `TRIDGL.INI` has `zalways=1` (10, `goal35` run). This diagnostic option changes disabled Z test to ALWAYS without write (`gl/hwtri.c:844`) and is not described in `docs/07`. Unknown which 09 and 14 results used it.
7. **Default path changed without hardware verification.** According to 09 (“Further local changes after q35-aclip”), new polygon clipping also affects default `sqclip=1`. Host tests pass, but no image or timing check on Tecra. These changes are also not in any commit.
8. Minor: 10 lists three `git stash` entries. There are two, `stash@{0}` DXT1 and `stash@{1}` cacheattrs/kickdraw. Old Flip was moved into code as `flip=1`.

### What documents 16–26 add

16 is already in 15 as task 26. Documents 17–26 (T&L, XP2, XP4, 7FDx) do not change Quake 3 plan. 9910 HALs do not expose hardware T&L. 7FDx tests on Tecra yielded only list echo. At fill-rate limit in 1024×768, T&L would not help anyway (10). One ICD hint from 26: one float32 step in vertex Y at horizontal edge changes an entire pixel row. Important for 06 and 13: compare images bit-for-bit, without tolerance.

## 2. Shared rules for all stages

- **Target profile Z (user decision, 19 Dec 2026).** Z (compatible): `flip=1`, `lazyfinish=0`; glFinish waits for chip work to finish. Goal is 35 fps; default enablement and correctness judged in Z. E (`flip=1`, `lazyfinish=1`) measured as helper because it shows chip limit without post-glFinish idle gap.
- **Gate before code.** Each stage starts with cheap measurement that can close it. Do not implement without satisfying gate.
- **Default enable condition.** `glbz.sh` 9/9, `gldl.sh` no differences, compare game frame samples (grid like `q35-grid`, 09) with version without change and find no differences. No regression at 640×480; Quake 3 times checked in both profiles. Image-changing options only in `TRIDGL.INI`, disabled by default (10).
- **Metrics** (criterion from 15): mean, p50, p95, p99, gaps ≥40 ms, group of 68 slow gaps, gaps 937–942, and 151 scenes with 2 Mpix blend (14 §1). CPU separate from chip wait. Do not add gains for same pixels or same wait.
- No dithering, no clock changes; ask before commit and before running on Tecra (10).

## 3. Stages

### W0. Cleanup and baseline

1. After user approval, commit pending work in separate commits: docs 12–27, T&L tools (`geoprobe.c`, `tlprobe.c`, `tnlcaps.c`, `vbtrace.*`, `vbhal.py`, `tnlcompare.py`, `tecra_vbios.py`), ICD changes (`gl/`, tests under `tools/tecra/tests/`).
2. On Tecra check and restore clean INI (`glini.sh` without arguments). Describe `zalways` in `docs/07` as diagnostic option or remove it.
3. Check current ICD on Tecra: `glbz.sh`, `gldl.sh` (lighting, `sqclip`), compare sample grid with ICD from `goal35-exit`.
4. Baseline table: 640×480 full-screen, 640×480 windowed, 1024×768 full-screen, both profiles, two runs each. Record definitions of groups 68, 937–942, and 151 in script (`tools/tecra/q3/impact.py` or `frametimes.py`) so later comparisons measure same thing.

Criterion: two runs per configuration differ by at most 0.2 fps.

### W1. P0: safety before more buffering

These are P0 tasks from 15 and §2, §6 in 13. Alone they may not add fps. W2–W4 add buffering and deferred work, making current gaps more dangerous.

1. **List ownership.** One list writer per device. ICD reserves buffers in shared block (`hal/tridicd.h`) under Win16Mutex and releases on close. Second ICD process is denied and uses existing fallback. When creating D3D context, HAL must not take buffer while being written: request return and wait with timeout until writer finishes. Fix `list_speed` to write no more than segment length.
2. **HAL and timeouts.** Lock with DONOTWAIT on busy surface returns `DDERR_WASSTILLDRAWING`. `eng_drain` error in `new_quiesce` reaches caller. After timeout in `new_yield_icd`, do not silently change owner; stop further writes and recover known state. Same for `impl_blt` after `eng_ready` error.
3. **Presentation.** `present_list` checks whole region and reserves space before emission. On failure, send whole frame through fallback (Blt). In E profile, `glFlush` with no later SwapBuffers also submits list to worker (progress guarantee), and `glFinish` waits for work already given to worker too.
4. **Formats.** Separate flag for ownership of texture constant color (correction 1). Before truncating chain to 10 slots, check whether removed levels are reachable (filter, MinLod/MaxLod, BaseLevel). If so, render through swrast. Check blend factors using DST_ALPHA for target with no alpha (13 §4).

Tests: `glbz.sh`, two GLBENCH instances concurrently, GLBENCH with D3DBENCH, `GDISTRES`, Alt+Tab, mode change. DOS switch test requires user at Tecra (G6 topic in 10). Criterion: all tests without hangs or dead waits, W0 table no regression.

### W2. Quake 3 1024×768: effect slowdowns (15: 06 → 09 → 10)

**Gate W2.0, measurements with no image change.**

- GLBENCH: large textured SRC_ALPHA / ONE_MINUS_SRC_ALPHA triangle, scissor covering 100, 50, 25, and 10% of area, also as 4 strips. Question: does time drop proportionally to clipped area? If not, 06 can only skip whole triangles.
- GLBENCH: same state with Z LEQUAL without write (test passes), with test disabled, and ALWAYS. Existing 3.11 ns/px applies to ONE/ONE (14 §3). If disabling test makes no clear difference, close 09.
- Counters with `log=1`: area after clipping and emission separately for both blend groups, extra list words, state changes (14 §7).

**W2.1. Task 06, stage A: one scissor instead of new vertices.** Rectangle from existing nonzero-alpha bounding box (`gl/alphaclip.h`, eight half-planes), intersected with app scissor. Conditions from 14 §3 (area at least 16,384 px, one texture, `alphazero`, reachable mip levels). New INI option, disabled by default. Strong image criterion: vertices untouched, so sample grid must have **0 differences** from version without option. Current `alphaclip` had 147 differences. With zero differences and gain in heavy scenes 937–942 and 151: enable by default and remove `alphaclip`.

*W2.1 completed 19 Dec 2026 as `alphaclip=2` (section 6). Zero-difference criterion proved unattainable for any use of chip scissor, including app `glScissor`.*

**W2.2. Strips (4–8 per triangle),** only if W2.1 gains and W2.0 shows proportional saving. Threshold: thousands of skipped pixels per extra emission (14 §3).

**W2.3. Task 09,** lower Z bounds for RAM regions. Only after positive Z gate in W2.0. *Done 19 Dec 2026 as `zskip` (section 6): unchanged image, but 0.33 ms gain per frame at 1024×768 at cost of 1.9 ms CPU at 640×480; option disabled by default, W2.3 and W2.4 closed until cheaper tracking.*

**W2.4. Task 10** (upper Z bounds and skip occluded groups) only after 09. Requires strict Z advantage and cheap classification.

### W3. Quake 3 1024×768: average (15: 07 → 08 → 10 → 16)

**Gate W3.0.** On host, using trace `work/order/tri.bin` and `frontsort` logic (`tools/tecra/tests/front.c`): how much Z=1 background area remains after current sorting. Scale from 14 §4: 226k pixels per frame gives about 0.81 ms. If little remains after sorting, close 07.

**W3.1. Task 07, simple variant:** render Z=1 background directly after full Clear to 1, without Z test or write. Check Clear value on actual surface. EQUAL-deferred variant only if simple one clearly gains. *W3.0 gate result (section 6): simple variant loses to `frontsort`; deferred variant (`bgdefer`) implemented.*

**W3.2. Task 08:** full image validation of `frontsort` (whole frames instead of sample grid in scenes from 09), then decide whether to enable by default. Known gain: 36.70 → 35.86 ms.

**W3.3. Task 16.** In Z profile chip is idle after glFinish about 5.3 ms per frame at 1024×768 (W0, section 6). `earlyclear` already fits in this gap. Gains only from work independent of completed frame, without breaking glFinish semantics. Low priority.

### W4. CPU: 640×480 and many models (15: 05 → 11 → 26 → 12 → 13)

**Gate W4.0.** LockArraysEXT generation counter in `main/varray.c` (Mesa patch): Draw calls per lock and percentage of TNL vertices recomputed. CPU profile at 640×480, E profile (TNL, emission, game). Which `t_vertex.c` emission variant does Quake 3 choose (SSE generator or generic path, 14 §5)?

1. **05** (position cache within Lock generation), if there are many repeats.
2. **26** (private `PrimTabElts` array with own GL_TRIANGLES loop). Small independent change, can be done earlier as warm-up.
3. **11, 12, 13** according to measured gain. 12 and 13 need same rounding: EQUAL passes (Quake 3 lights) must remain bit-identical.

Criterion: gain at 640×480 in both profiles, no regression at 1024×768.

### W5. Other programs

Order as in 15. Dynamic textures, GUI, pbuffer: 01 → 04 → 14 → 15, with Tibia baseline (11). 04 also closes open 32 bpp topic from 10. DirectDraw and D3D: 02 → 03 → 13; 03 (E1) waits for DOS test with user.

### Outside plan

- 17–25 from 15 (P3) wait for conditions in 15. 23 closed (correction 2).
- Remains “outside compatible driver plan” list from 15 (Mesa replacement, full Z prepass, tiles, lower effect resolution, positive alpha threshold, weakening Finish).
- Further T&L attempts only with new trace or documentation (26, “Next steps”).

## 4. Expectations

In Z profile, reaching 35 fps at 1024×768 needs about 13.45 ms. In E profile without experimental options, 8.13 ms (14 §1). Known gain scales: frontsort about 0.8 ms, Z=1 background about 0.81 ms before sorting, 3.1 ms per million certain Z passes (ONE/ONE). 06 mainly affects worst scenes: shortening 68 longest gaps to 28.57 ms would yield at most 2.76 s of needed 9.30 s. These gains partly affect the same pixels.
**There is no basis to forecast 35 fps in Z profile** (same as 14 §7). Real W2–W3 goal is shorter p95/p99 and a few ms average. Z also has chip idle gap after glFinish (about 5.3 ms per frame at 1024×768, section 6). To reach 35 fps, chip work would need to drop by about 37%. At 640×480 CPU and chip are near balance (W4.2): saving CPU in GL part of frame shortens frame by only about 30%; rest is chip wait.

## 5. Decisions for user

1. 35 fps target profile: **Z** (compatible with glFinish), decided 19 Dec 2026. In Z the chip is idle after glFinish about 5.3 ms per frame (section 6). Next-frame work cannot fill that gap, so W3.3 potential is limited.
2. W0.1 document and T&L tool commits were made 19 Dec 2026. ICD changes in `gl/` with descriptions in `docs/07` and `docs/09` await image check on Tecra (W0.3).

## 6. Progress

### W0 (19 Dec 2026)

**Tecra state before run.** `TRIDGL.INI`: `log=1`, `null=0`, `vram=1`, `zalways=1`. HAL unchanged (`mode=new`, groups `blt lock flip status queue`). Tecra had ICD from before local changes in 09 (sha256 `649312ed…`), copy at `C:\TRIDTEST\TRIDGL_W0OLD.DLL` and `work/results/w0/tridgl-tecra.dll`. `zalways` described in 07 as diagnostic option.

**New ICD image check** (sha256 `67303d20…`, current source with new polygon clipping and texture layout). All with `dither=0`.

| Test | Result |
| --- | --- |
| `glbz.sh` (GLBENCH z, pattern `g4b/vr1`) | 9/9 images identical |
| `gldl.sh` (lighting, `sqclip=1`), old and new ICD | 3/3 identical. Skipped triangles 4077 vs 1812, extra 19,026 vs 21,744. Frame time unchanged (12.7 ms) |
| `glfx.sh` x (scissor, mask, lines, fog, stencil, Z24) | 7/7 identical, lines 1180 instead of 1240 ns |
| `glfx.sh` c (GL_COMBINE, border, palettes) | 3/3 identical |

New ICD remains on Tecra. `sqclip=2`, `alphaclip`, and `frontsort` still lack in-game image check.

**Quake 3 `demo001` baseline table**, 16 bpp, `dither=0`, `flip=1`, `frametimes=1`, two runs (`work/results/q3/w0-*` logs). Times from last 1345 gaps.

| Configuration | Profile | fps | p50 ms | p95 ms | p99 ms | ≥40 ms |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| 1024×768 full-screen | Z | 23.8 / 23.8 | 39.5 | 62.9 | 84.8 | 633 |
| 1024×768 full-screen | E | 27.3 / 27.3 | 34.0 | 57.3 | 79.0 | 395 |
| 640×480 full-screen | Z | 48.8 / 48.9 | 19.6 | 29.0 | 36.7 | 11 |
| 640×480 full-screen | E | 56.6 / 56.8 | 17.2 | 23.9 | 32.7 | 0 |
| 640×480 windowed | Z | 46.2 / 46.1 | 20.6 | 30.8 | 39.7 | 14 |
| 640×480 windowed | E | 54.1 / 54.0 | 17.4 | 27.3 | 38.7 | 12 |

Runs differ by at most 0.2 fps. W0 criterion met. E matches `goal35-exit` (49.36 s), so neither `zalways` nor new clipping changed timing.

**1024×768 scene groups** (`impact.py --lag 2 q35-persp.tridgl goal35-exit.tridgl …`, groups selected by `goal35-exit`; new “≥2 Mpix” group counts 151 scenes from 14 §1).

| Group, average ms | goal35-exit (E) | w0 E | w0 Z | Z − E |
| --- | ---: | ---: | ---: | ---: |
| all (1343) | 36.73 | 36.74 | 42.08 | 5.34 |
| fast (671) | 28.46 | 28.49 | 34.35 | 5.86 |
| middle (604) | 42.05 | 42.04 | 47.28 | 5.24 |
| 68 slow | 70.94 | 70.95 | 72.12 | 1.17 |
| 937–942 | 96.02 | 95.98 | 91.87 | −4.11 |
| ≥2 Mpix (151) | 58.87 | 58.87 | 63.12 | 4.25 |

**Conclusion for Z profile.** glFinish adds almost constant 5.3 ms per frame. This is a gap where game computes next frame while chip is idle (09: `TP_GAP`). In heaviest scenes Z is not slower, and is even faster in 937–942 because E waits for chip there anyway. To reach 35 fps in Z (28.57 ms), need to save 13.5 ms. With about 5.3 ms gap, chip work per frame must fall from about 36.7 to 23 ms, a 37% reduction. By glFinish semantics the gap cannot be filled by next frame's work. Remaining options: reduce chip work (W2, W3) and part of CPU work before first frame list. W3.3 potential in Z is lower than section 5 assumed: early Clear already works, and further work depends on game commands.

### W1 (19 Dec 2026)

**Changes.**

| Item | Work done | Location |
| --- | --- | --- |
| 1, list ownership | One ICD list writer per device: named shared block `TridGlListOwner` with PID, claimed under Win16Mutex in `tgl_list_open`, released in `tgl_list_close`. Dead process does not block. Second process renders without lists and takes ownership after release. HAL `TRIDICD` block unchanged | `gl/hw.c` (`owner_claim`) |
| 1, list revocation | Check list generation unlocked before every extension, submission, and NOP padding. After revocation, writes go to RAM buffer (`list_sink`), never AGP. Previously `reserve` in `hwtri.c` could write beyond segment end because it ignored `tgl_list_room` result. Collected `frontsort` groups are discarded | `gl/hw.c`, `hwtri_front_discard` |
| 1, `list_speed` | Write at most segment length | `gl/hw.c` |
| 2, HAL | Lock and Flip with `DDLOCK_DONOTWAIT` / `DDFLIP_DONOTWAIT` on a busy surface return `DDERR_WASSTILLDRAWING`; Blt without `DDBLT_WAIT` does too after `eng_ready` error (with WAIT, still original). `new_quiesce` returns result. After timeout in `new_yield_icd`, engine remains with ICD | `hal/newhal.c` |
| 3, presentation | `present_list` checks all rectangles and reserves space before first copy: whole window or nothing (then Blt). With `lazyfinish`, app's `glFlush` sends list to worker. Flush from Finish and SwapBuffers does not, as that caused 3.8 submissions/frame and 55.2 instead of 56.7 fps | `gl/surf.c`, `gl/swctx.c`, `gl/hwtri.c` |
| 4, formats | Texture constant color ownership separate from value. Keep mipmap chain truncation to 10 slots (otherwise software render each 1024 mipmapped texture), with log when truncated level is reachable by MaxLod. DST_ALPHA for 565 target was already correct (1 and 0); change needed for alpha targets (04) | `gl/hwtri.c` |

**Tecra check** (W1 HAL and ICD, `dither=0`).

| Test | Result |
| --- | --- |
| `glbz.sh`, `gldl.sh`, `glfx.sh` x and c | 9/9, 3/3, 7/7, 3/3 identical, 0 timeouts |
| Two GLBENCH instances | Both exit 0. Second: “ICD lists owned by another process,” 111 software runs, then took lists after first exited |
| GLBENCH and D3DBENCH windowed together | Both exit 0. “HAL took list buffers (generation 12, was 11)”; ICD rendered in software, returned to lists after D3D |
| GDISTRES with GLBENCH | 9248 GDI iterations, 0 bad pixels |
| DDTEST, FLIPTEST | N1 timings (e.g. Lock 2.1 µs, keyed 2D frame 1518 µs), 0 bad pixels |
| Quake 3 `demo001` | 1024×768: Z 23.8, E 27.3. 640×480 full-screen: Z 48.9, E 56.6. Windowed E 53.9. Same as W0 |

Not checked: DOS switch, Alt+Tab, and mode change during OpenGL (require user at Tecra), `DONOTWAIT` in app (no test uses it). Limitation: write to buffer revoked by HAL is possible until next generation check (at most one list extension). Original reaches these buffers only after filling two others. Full exclusivity would require lists in RAM or rewiring original ring.

### W2.0 and W2.3 (19 Dec 2026)

**W2.0 gate** (GLBENCH a, 640×480 window, 8 RGBA 64×64 texture layers, frame time minus empty frame 3624 µs, two runs agree within a few µs, `work/results/w2/gate*.txt`).

| Measurement | Net [µs] | Share of full | Conclusion |
| --- | ---: | ---: | --- |
| SRC_ALPHA, Z LEQUAL no write (passes) | 18,688 | 100% | 7.60 ns/px |
| same, Z test off / ALWAYS | 12,403 / 12,456 | 66% | Z test is 2.55 ns/px, 34% of pixel time; ALWAYS = no test |
| LEQUAL with write | 30,344 | 162% | |
| ONE/ONE, LEQUAL / off | 22,950 / 14,777 | | Z test 2.92 ns/px (14 §3 estimated 3.11) |
| scissor: horizontal strip 50/25/10% | 9370 / 4530 / 1808 | 50 / 24 / 10% | proportional to area |
| vertical strip 50/25/10% | 10,168 / 4602 / 1634 | 54 / 25 / 9% | horizontal clipping also works |
| centered rectangle 50/25/10% | 10,368 / 5188 / 2056 | 55 / 28 / 11% | |
| vertical strip geometry alone 50/25/10% | 10,396 / 4916 / 1860 | 56 / 26 / 10% | scissor no worse than geometry |
| 4 vertical strips 50/25/10% (4 submissions) | 9714 / 6339 / 2871 | 52 / 34 / 15% | 16–40 px strips: about 100–150 ns per row start |

Certain: scissor cuts rasterization proportionally to area (W2.1 worthwhile); disabling passing Z test saves 1/3 pixel blend time (positive 09 gate).

**W2.3: proof of Z test passage** (`zskip`, `gl/zbound.h`, test `tools/tecra/tests/zbound.c`). Order changed from plan because Z gate offered more than clipping (`alphaclip` gave about 1% demo time). Option described in 07.

| Check | Result |
| --- | --- |
| GLBENCH a, `zskip=2` | `zleq` 16,045 µs = `zoff`; `addleq` 18,413 = `addoff` |
| GLBENCH az (24 captures), `zskip=0` and `2` | 0 differences |
| GLBENCH z, `zskip=2` | 9/9 identical (candidates are second passes on same plane, 0 proofs) |
| `zskip=3` in demo001 (86 Z16 buffer reads) | 0 bounds above actual tile minimum |
| GLBENCH q (hardware Z vs plane, 25.5 million px) | coverage correct, sample at pixel center (regression ≤ 0.01 px). Error up to 2 Z16 units at G < 4096, 6 at <16,384, 23 at <65,536, 70 at <262,144, up to 31,090 above (thin triangles, also outside vertex Z range) |
| game sample grid (`grid=1`, 1024×768, 1.38 million samples/run) | Systematic differences vs five-run reference: `zskip=2` 11, control `zskip=1` (image constructed like 0) 9. First version with constant margin 8 and no gradient also had only differences present in controls. Message area varies with run speed |

First version (constant margin 8) proved 339 million px in demo; version with q-measured margin (8 + G/256, thin writes zero bounds) 137 million px. With tiles it passes 754 million px of 1186 million candidate px, across full tile rows 430 million px.

| demo001, Z profile | Sum of 1345 gaps [s] | p95 / p99 [ms] | fps |
| --- | ---: | ---: | ---: |
| 1024×768, w0 | 56.58 / 56.57 | 63.1 / 84.8 | 23.8 |
| 1024×768, `zskip=2` | 56.11 / 56.15 | 62.2 / 83.9 | 24.0 / 24.0 |
| 640×480 full-screen, w0 | 27.56 | 29.1 / 36.6 | 48.8 |
| 640×480 full-screen, `zskip=2` | 30.24 / 30.05 | 31.3 / 37.5 | 44.5 / 44.8 |

Conclusion: about 0.33 ms chip gain per frame at 1024×768, CPU tracking costs about 1.9 ms/frame at 640×480. Keep `zskip` as option, default 0. Upper bound with triangle subdivision using scissor (area of passing tiles) is about 560k px/frame, or about 1.4 ms at 1024×768, at same CPU cost. Further 09/10 work makes sense only with cheaper tracking (e.g. bounds and min Z only for small triangles, plane only for large ones) and strips. W2.3 and W2.4 closed for now.

Tools: GLBENCH a (gate), q (Z accuracy), `grid=1` with `gridcmp.py` and `gridsys.py`. Measurement note: Quake 3 saves command-line cvars to `q3config.cfg` (`cg_draw2D 0` remained for later runs). Restore with `+set cg_draw2D 1` after tests.

### W2.1 (19 Dec 2026)

`alphaclip=2` (described in 07, `asc_tri` code in `gl/hwtri.c`): nonzero-alpha bounding box as in `alphaclip=1`, but send original triangle to chip with scissor narrowed to clipped polygon bounds (1 px margin). Restore state scissor before every primitive, Clear, and state recalculation.

**Image.** GLBENCH v (new option: 40 64×64 sprites with alpha spots, with and without mipmaps, in perspective). Repeated `alphaclip=0` runs identical (0 differences). `alphaclip=2`: 163, 49, and 94 pixels differ in captures 240–242, max channel difference 15/255; `alphaclip=1`: 441, 139, and 487. Differences lie inside sprites, not at bounding box. Same image 240 with app scissor on 440×360 rectangle (capture 243, without our logic) differs inside rectangle in 60 pixels, also by up to 15/255. Certain: chip interpolates from scissor edge and rounds differently. Thus plan's “0 differences” criterion is impossible; accepted criterion is differences of same class as ordinary scissor. Game (`grid=1`, five reference runs): 17 systematic differences, 11 up to 16/255, max 66/255; controls with no image change have 9–12, max 74–98. `alphaclip=1` caused game differences above 150/255 (09).

| demo001, Z profile | Sum [s] | p95 / p99 [ms] | slowest 5% [ms] | fps |
| --- | ---: | ---: | ---: | ---: |
| 1024×768, w0 | 56.58 / 56.57 | 63.1 / 84.8 | 76.96 / 76.70 | 23.8 |
| 1024×768, `alphaclip=2` | 56.06 / 56.05 | 60.9 / 84.7, 60.6 / 84.2 | 74.75 / 74.67 | 24.0 / 24.0 |
| 640×480 full-screen, w0 | 27.56 / 27.56 | 29.1 / 36.6 | 33.77 / 33.80 | 48.8 / 48.9 |
| 640×480 full-screen, `alphaclip=2` | 27.53 / 27.42 | 28.4 / 37.5 | 33.34 / 33.13 | 48.9 / 49.1 |

12,292 narrowed scissors and 592 skipped triangles in demo, 463 million px of bounding boxes outside scissor (about 340k px/frame). Gain is same scale as `alphaclip=1` vertex change (0.5 s in E profile, 09), without extra vertices and CPU cost. Option changes image at ordinary scissor level; user decided 19 Dec 2026: enabled by default (`alphaclip=2`). After default change, GLBENCH z 9/9, l 3/3, x 7/7, c 3/3 identical to W1 (these scenes have no candidates).

**W2.2 (strips)** is not worthwhile: rectangle already covers as much as `alphaclip=1` polygon, and narrow strips cost 100–150 ns per row start (W2.0). W2 is complete: together with `zskip`, chip gains at most about 0.7 ms/frame at 1024×768, far short of 13.5 ms needed for 35 fps in Z profile.

### W3.0 and W3.1 (19 Dec 2026)

**W3.0 gate** (host model `tools/tecra/q3/skyz1.cpp`, trace `work/order/tri.bin`, 43 frames, 1024×768, approximate rasterization like `visibility.cpp`). Background: triangles with state 115 and all three Z equal to 1 (35 of 43 frames).

| Order | Background tested [px/frame] | Background written | Written, then occluded |
| --- | ---: | ---: | ---: |
| game | 226,171 | 226,171 | 207,844 |
| `frontsort` | 226,171 | 120,969 | 103,542 |
| defer until first blended draw | 226,171 | 25,500 | |
| same, steep or degenerate triangle ends deferral | 226,171 | 190,787 | |

Scale from 14 §3–4 (two textures: 14.47 ns/px with Z, 10.89 without, Z reject 2.42): game background costs about 3.3 ms/frame; `frontsort` about 2.0; simple planned variant (background without Z, before world) about 2.5; deferral about 0.8. So simple variant loses to `frontsort` alone; implemented deferral (the “more interesting” variant from 14 §4), option `bgdefer=1` (described in 07).

**W3.1, `bgdefer`.** Deferred background keeps LEQUAL and Z write: it draws only pixels with Z = 0xFFFF and writes the same Z as original. Between, allow only draws that fully replace color (opaque with Z write) or cannot hit background (EQUAL), with vertex Z sufficiently below 0xFFFF; every explicit list submission, Z Clear, swrast, copy, Flip, and texture change first submits background. Submission needed `tgl_list_room_big` (`gl/hw.c`): with `listkb=1` a new list has only 256 words, while frame background is about 1000.

Degenerate triangles (area <0.5 px, all “steep” in trace) ended deferral in 1282 of 1345 frames. GLBENCH d (new option; about 25k degenerate, thin, and steep triangles, Z 0.5–0.99995, span up to 0.41, `work/results/w3/degen*.txt`): hardware Z is at most 1 unit above max vertex Z, not a single 0xFFFF write. Large GLBENCH q errors (up to 31,090) are deviations from plane, not vertex range. These triangles get `zmargin`+1 margin.

| demo001, Z profile | Sum [s] | p95 / p99 [ms] | ≥40 ms | fps |
| --- | ---: | ---: | ---: | ---: |
| 1024×768, `bgdefer=0` | 56.04 | 61.0 / 84.5 | 613 | 24.0 |
| 1024×768, first version (degenerates end deferral) | 54.99 / 55.02 | 60.4 / 83.0 | 552 | 24.5 |
| 1024×768, `bgdefer=1` | 54.22 / 54.23 | 60.0 / 82.2 | 519 / 524 | 24.8 |
| 640×480, `bgdefer=0` | 27.61 | 28.6 / 36.6 | 11 | 48.7 |
| 640×480, `bgdefer=1` | 27.12 / 27.06 | 28.2 / 36.3 | 10 | 49.6 |

At 1024×768, −1.35 ms/frame (largest gain from W1–W3 so far); at 640×480, −0.39 ms. Log: 59,440 background triangles, 1.38 million words across 1095 submissions; deferral ended 1286 times by state (blend), 57 times by Z near 1.

**Image.** GLBENCH z 9/9, l 3/3, x 7/7, c 3/3 identical. GLBENCH n (new scene: sky, world, EQUAL, sprites; sky in pieces, flat shading, alpha test, separate color Clear): differences in chip noise (12–23 px per image also between control runs), scene frame time 20.30 → 17.10 ms. Game: sample grid (`grid=1`) and full captures of 12 frames (`fullshot`, new `rawdiff.py` and `rawsys.py`). Control runs differ by 8–84 px/frame. `bgdefer=1` adds about 20–40 px/frame in sky and at curtain edges, nearly all by one component step (up to 9/255). Excluded causes: run speed (`delayus=1490` equalizes time; `bgdefer=1` at 61.2 s has same pixels, `bgdefer=0` at 63.1 s does not), vertex order (same strips as normal route, no change), and Z write (GLBENCH n 253/254: sky with and without write identical; Z16 after sky is 0xFFFF at every pixel). Cause is chip behavior: GLBENCH n 255/256 same sky before and after wall with different textures, no ICD involvement, gives 92 px difference (up to 15/255) in sky next to wall. Chip probably calculates texture (LOD or interpolation) differently next to pixels rejected by Z test. Any draw order change (including `frontsort`) has this effect.

Option changes image at level of draw order; user decided 19 Dec 2026: enabled by default (`bgdefer=1`, `bgdefer=0` disables). Next: W3.2 (`frontsort`, full capture validation) and combination with `bgdefer`.

### W3.2 (19 Dec 2026)

`frontsort` and `bgdefer` work together without code changes: collected background goes in list after reserved `frontsort` groups, and sorted groups (opaque, LEQUAL with Z write) are allowed during deferral. With default `bgdefer=1`, sorting gives no more benefit (demo001, Z profile, alternating runs):

| Configuration | Sum [s] | p95 / p99 [ms] | ≥40 ms |
| --- | ---: | ---: | ---: |
| 1024×768, `bgdefer=1` | 54.24 / 54.16 | 60.0 / 81.9–82.3 | 524 / 517 |
| 1024×768, `bgdefer=1`, `frontsort=1` | 54.33 / 54.39 | 60.0–60.2 / 82.2–82.3 | 530 / 533 |
| 640×480, `bgdefer=1` | 27.06 | 28.1 / 36.5 | 10 |
| 640×480, `bgdefer=1`, `frontsort=1` | 27.79 | 28.8 / 37.2 | 11 |

Sort gain mostly came from background, now deferred by `bgdefer`; CPU cost remains (+0.5 ms/frame at 640×480). Leave `frontsort` disabled; image check unnecessary (logs `work/results/q3/w32-*`, captures `work/results/w3/full-w32-*`). W3.3 (work during post-glFinish gap) is low priority and on hold; proceed to W4.

### W4.0 (19 Dec 2026)

CPU profile `cpuprof=1` (new `gl/cpuprof.c`, described in 07): times for `glDrawElements`, `draw_prims`, TNL stages, vertex build, Mesa clipping, and part of ICD, plus CVA lock and repeated position counters. Averages from frame 100 onward (no loading). Profile overhead about 0.5 ms/frame. demo001 640×480, Z profile, `bgdefer=1`, 20.1 ms/frame:

| Part | ms/frame |
| --- | ---: |
| game before first draw (`frontend` in `prof`) | 5.6 |
| all `glDrawElements` (112 calls) | 7.6–8.3 |
| — Mesa state and vbo validation (including ICD `update` 1.37) | 1.8 |
| — array import and binding (`draw_prims` without pipeline) | 1.6 |
| — transform, clipping test, division | 0.64 |
| — vertex build (`t_vertex`, SSE emission, never generic) | 0.54 |
| — `hw_tri` (4377 calls, including `tgl_list_room` 0.40) | 2.0 |
| — Mesa clipping: `Interp` 0.55 (948 calls), `ClippedPolygon` 0.55 | about 1.4 |
| ICD `update`: `eval_tex` 0.66–0.69 (including `hwtex_validate` 0.28–0.31), others 0.02–0.09 each | 1.37 |
| chip wait: `finish` 1.4, `kickwait` about 2.0 | 3.4 |

Findings:

- **05 closed.** 93 locks/frame, 1.25 draws per lock; within same lock, same position and matrix repeat for 722 of 7274 vertices (9.9%). Entire transform stage is 0.64 ms, so position cache could save at most about 0.06 ms.
- **22 unnecessary.** Vertex emission always uses ready-made functions or SSE generator.
- **Mesa clipping** is largest single item to remove: clipped VB (46/frame) costs 2.65 ms in render stage vs 1.52 ms for 59 unclipped VB; 382 triangles/frame produce 1353 polygon vertices. Chip has guard band (D3D: −2048…+2047, docs/03), so new task W4.1 before 26.
- **26** concerns `hw_tri` and Mesa loop (2.0 ms + part of about 1.4 ms); **11** concerns `update` (1.37 ms, half in `eval_tex`).

### W4.1, guard band (19 Dec 2026)

New task from W4.0 gate (outside list 15, related to 26 and 13). Mesa patch `gl/mesa-patches/0003-cliptri-pas-ochronny.patch` adds `Driver.Render.ClipTri`, called in `clip_elt_triangles` before `clip_tri_4`. ICD (`hw_clip_tri` in `gl/hwtri.c`, option `guard=1`) accepts triangle when clip mask has only viewport side bits, every vertex has w > 0, and window coordinates are in −2048…+2047 (D3D HAL guard band, docs/03). Mesa zeros projected coordinates of vertices outside viewport, so ICD calculates them from `ClipPtr` using same formula as `t_vertex`; copies vertices after `VB->Count`, like Mesa clipping (strips do not reuse them). Mesa clips to viewport, chip to scissor, so guard band works only when viewport covers entire scissor rectangle.

GLBENCH e (new option): wedges 50…2100 px beyond each side, perspective room, second EQUAL pass, smaller viewport. Wedges up to 2040 px render correctly; 2100 px are clipped by Mesa. Image deterministic (repeated runs identical); differs from Mesa clipping in interpolation for triangles crossing edge (capture 260: 8921 px up to 15/255; 261: 15,425 px up to 47/255, no visible difference enlarged), smaller viewport (263) no difference. Compared with software rendering, both variants have same error scale (sum of differences +0.4–1.6% for guard band). Two-pass scene time 17.5–18.6 → 17.6 ms.

| demo001, Z profile | Sum [s] | p95 / p99 [ms] | ≥40 ms |
| --- | ---: | ---: | ---: |
| 640×480, `guard=0` | 27.29 / 27.13 | 28.1–28.3 / 36.8–37.7 | 11 / 10 |
| 640×480, `guard=1` | 26.66 / 26.71 | 27.7–27.8 / 35.6–36.1 | 8 / 9 |
| 1024×768, `guard=0` | 54.23 / 54.19 | 60.1–60.2 / 81.8–82.2 | 518 / 523 |
| 1024×768, `guard=1` | 53.32 / 53.36 | 58.6–58.9 / 80.5–80.8 | 482 / 484 |

640×480 saves 0.39 ms/frame, 1024×768 0.65 ms (fewer triangles and vertices in list: fans after clipping instead of one triangle). Guard band handles 98% of triangles Mesa clipped (414,784 vs 8393 outside band in 640×480 run). Full captures of 12 frames at 1024×768 (`full-w41-i1a` vs `full-w32-i0a`): 177–7104 differing pixels/frame (controls: 0–70), on triangles crossing edge (player weapon, side walls) and time-dependent text; no visible differences enlarged. Change size (after removing pixels already different between controls): 0.39% pixels, of these 95% differ by 1–2 RGB565 steps (3–15/255), 3.7% by 16–63, 1.5% by 64 or more (probably mostly time-dependent text). User decided 19 Dec 2026: enabled by default (`guard=1`, `guard=0` disables).

### W4.2 (19 Dec 2026)

**Fast background accept** (`bg_tri`, with `bgdefer=1`): triangle with all vertex Z below `65535 − ZB_MARGIN − ZB_GWRITE/256 − 2` (Z16 units) cannot depend on deferred background, so skip bounds calculation. `hw_tri` bg test 0.43 → about 0.1 ms; Quake 3 640×480 26.68 / 26.62 s, 1024×768 53.39 / 53.34 s (within W4.1 noise). Image: GLBENCH n (sky) 33–42 px in captures 250–252, same as noise between earlier runs (`w3def-n` vs `w41g-n`: 26–38 px, max 191/255); x 0 differences. Keep it.

**`hw_tri` breakdown** (1.9–2.0 ms/frame, 4213 calls): list room reservation 0.96 (including `tgl_list_room` 0.38–0.45, state emission about 0.5), vertex writes to AGP 0.51, background test 0.43 (before fast accept). **Grow lists with larger step** (`listgrow`, experiment): `listgrow=2` 640×480 26.88 / 26.89 s, 1024×768 53.47 s; `listgrow=3` 27.18 / 27.25 s. Worse (chip starts later), reverted.

**Mesa array import** (patch `0004`, counters in `t_draw.c`, 640×480, `cpuprof=1`):

| `_tnl_draw_prims` part | before [µs/frame] | after `0005` [µs/frame] |
| --- | ---: | ---: |
| `bind_inputs` total | 1006 | 587 |
| — ubyte → float color conversion (from `get_space`) | 694 | 286 |
| — `malloc` in `get_space` (117 calls, 3.4 µs each) | 397 | 7 |
| `free_space` (`free`) | 188 | 14 |
| `bind_indices` (GLuint indices without copy) | 18 | 13 |
| `vbo_rebase_prims` (5 calls, including redraw) | 229 | 225 |

`malloc` in Win98 `msvcrt.dll` for blocks of a few to tens of KB goes through `HeapAlloc` and costs about 3.4 µs. Patch `0005-tnl-staly-bufor-get-space` gives TNL context a fixed buffer (16-byte aligned, zeroed in `free_space`; on insufficient capacity, fall back to `malloc` as before, and next `free_space` grows buffer to sum of draw blocks +25%). Nested calls (`rebase`, `split`) finish before returning, so shared buffer is safe. Image unchanged (GLBENCH z 9/9).

| demo001, Z profile | Sum [s] | p95 / p99 [ms] | ≥40 ms |
| --- | ---: | ---: | ---: |
| 640×480, before (`w42-L0`) | 26.68 / 26.62 | 27.6 / 35.8–36.4 | 8 / 8 |
| 640×480, `0005` | 26.45 / 26.38 | 27.5–27.6 / 35.6–36.4 | 9 / 7 |
| 1024×768, before | 53.39 / 53.34 | 58.7–58.9 / 80.5–80.7 | 485 / 484 |
| 1024×768, `0005` | 53.32 / 53.29 | 58.7–59.0 / 80.6–80.9 | 481 / 481 |

640×480 saves 0.17 ms/frame (about +0.4 fps), 1024×768 unchanged (chip limit). Profile showed 0.6 ms less CPU, but `finish` grew 1.20 to 1.53 ms and `kickwait` 1.80 to 2.12 ms: **in GL portion of 640×480 frame, CPU and chip are near balance**, so CPU saving shortens frame by only about 30%. For about 5.6 ms/frame (game before first draw), chip is idle because Quake 3 calls glFinish before every buffer swap; in Z profile driver cannot fill this gap.

**W4 closure.** 26 (Mesa loop and `hw_tri`) and 11 (`update` 1.36 ms, `eval_tex` 0.68 ms including `hwtex_validate` 0.31) would each save about 0.1 ms/frame at this conversion. 11 requires texture state cache (risk of image errors). Same for 12 and 13. Deferred; further 640×480 gains also depend on chip work (as at 1024×768). W4 state in full-screen Quake 3 640×480, Z profile: about 49.4 fps before W4.1 → about 50.9 fps.

### W5.0, Quake 2 and task 01 (19 Dec 2026)

Quake 2 Demo 3.14 (`tools/tecra/q2/q2run.sh`, details in docs/07, “Quake 2”). First run: 1.2 fps because particles (smoothed, faded points) went to swrast as 40 px circles. Hardware points: 48.9 fps. Task 01 (textures changed mid-frame): load only changed rectangle and, when texture may be in use, copy 2D from staging buffer in list instead of waiting for chip (`texstage=1`). Most visible with `GL_SGIS_multitexture` (`sgis=1`): 28.1 → 39.1 → 42.4 fps; in two passes (default, no SGIS) 51.3 fps. With SGIS, bottleneck remains state recalculation at each lightmap change (task 11), so SGIS is not reported by default. Image: GLBENCH 220–226 unchanged; new scenes 227 (points) and 228 (mid-frame rectangle updates) match swrast to 16-bit precision.
