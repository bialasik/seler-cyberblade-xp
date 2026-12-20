# Triangle command continuation in the CyberBlade XP ICD

19.12.2026 · Tecra 8200 · 1023:9910 rev. 63h · Win98 SE · HAL 6046 new

**Decision after measurements.** Keep `cmdreuse=1` as an experimental option. The geometry stream is shorter. GLBENCH and Quake III at 640×480 and 1024×768 showed no repeatable speedup. Default remains 0.

## Plan and execution

| Stage | Criterion | Result |
| --- | --- | --- |
| 1. Emission in ICD | Only identical commands in a continuous segment. No AGP reads | Implemented in ordinary triangle path |
| 2. Rejection diagnostics | Account for stale RHW after rejection. Check against trials in [30](30-tnl-command-retention-and-rejection.md) | Local analysis of 251 snapshots |
| 3. Correctness | Host list-boundary test and card color/Z comparison | Two pairs of 11 scenes match |
| 4. Cost | Count words and measure time without image readback | No basis for enabling by default |
| 5. Possible promotion | Repeatable application gains, more trials after context and GPU owner change | Deferred |

## How it works

In `[gl]` section of `C:\TRIDTEST\TRIDGL.INI`, setting `cmdreuse=1` enables the option when the new DLL is next loaded. Removing the entry or setting 0 restores full headers. Requires ICD with this change.

[hwtri.c](../gl/hwtri.c) still reserves space for the full header. [tricmd.h](../gl/tricmd.h) stores in RAM the end of the previous write, segment number, and entire command word. If all three match, emission can start at X. If the upper byte of X is 7Fh or FFh, the header remains explicit so the first word does not look like a command. Flat-color location and Z patch offsets are counted from the start of data.

A new vertex buffer and state emission break the run. Reservation may flush the list earlier, so the decision is made after reservation. A new list and owner change force state. Extra packets, such as Clear, change the write position. Sorting, background queue, lines, points, and special clipped-polygon emitters retain their own headers. We do not enable 7FDx or new Direct3D capabilities.

`vreuse` selects the number of new points. `cmdreuse` skips only a repeated command, including when `vreuse` is disabled. On context close the log reports skips for three points (`full`) and one (`single`). `saved_dw` is their sum. Each skip saves 4 B before alignment. A change in list count may also change state writes and NOP count, so this counter does not measure bus traffic.

## Diagnostics

`vbtrace.py --setup` decodes existing snapshots from VBTRACE trials. For rejection signal in 2A28h and 2A68h, it shows whether RHW and 2A88h–2A9Ch were preserved. In other cases it reports RHW and increments from 2A90h, 2A98h, and 2A94h. Interpretation scope is defined by the geometries in document 30. The 251-sample set contained 38 possible rejections. Four blank images with color mask and alpha test were correctly distinguished from these cases.

This is a post-measurement analysis tool. The ICD does not synchronize the GPU for every triangle. Reading increments alone cannot replace Mesa matrices or lighting.

## Tecra validation

Private directory `C:\TRIDTEST\CR31` contains GLBENCH.EXE, TRIDGL.DLL, and separate INI and LOG files. Test build has `TGL_DIR` directed to this directory. The log confirms it loaded. After trials, private INI was restored to `cmdreuse=0`. Installed DLL and its INI were unchanged.

[GLBENCH jk](../tools/tecra/bench/glbench.c) computes separate FNV-1a sums from RGBA8 and Z16 read from 640×480 back buffer after warmup. The nine-scene set also includes series of exchanges 3800h, 4600h, 7000h and GL_FLAT with GL_POLYGON_OFFSET_FILL. Sums are for one frame per scene. Validation does not cover every frame or every image format.

| Settings | Matching RGBA and Z scenes | Skipped full / single | List launches 0 → 1 |
| --- | ---: | ---: | ---: |
| Defaults except cmdreuse | 11/11 | 31 768 / 24 | 136 → 135 |
| lazy=0, listkb=1, vreuse=0 | 11/11 | 56 254 / 0 | 7915 → 7615 |

Additionally, GLBENCH from parent directory on the existing system ICD (BASE31) produced the same sums for all 11 scenes as OFF31 and ON31. In eight private-DLL runs, GPU timeout counter stayed at zero.

**Timing.** Separate `GLBENCH 3`, 90 frames per scene, order 1, 0, 0, 1. Averages of two runs per variant, in µs per frame. q3 and q3pass are synthetic GLBENCH scenes.

| Scene | 0 | 1 | Time change |
| --- | ---: | ---: | ---: |
| imm | 6987.0 | 6935.1 | −0.74% |
| arrays | 6665.4 | 6668.3 | +0.04% |
| elts | 6557.0 | 6554.2 | −0.04% |
| tiny | 4454.1 | 4452.6 | −0.03% |
| tex | 6677.9 | 6675.9 | −0.03% |
| q3 | 12311.4 | 12309.1 | −0.02% |
| q3pass | 16694.0 | 16685.4 | −0.05% |

Sum of frame times for nine scenes, including clear and culled, was 67.63 ms at 0 and 67.56 ms at 1 (−0.10%). In the two runs with option, 722 269 and 722 296 headers were skipped, about 2.76 MiB per run. All skips in this series were for full triples.

## Quake III Arena Demo 1.11

On the same Tecra, ran `timedemo 1` and `demo demo001` from game copy in `C:\TRIDTEST\CR31`. Both settings use same private DLL (build 19.12 at 20:29:46). Game reports CyberBlade XP (tridgl), 16-bit color and Z16. Fullscreen, `r_mode` 3 and 6, `r_picmip 1`, `GL_LINEAR_MIPMAP_NEAREST`, `r_vertexLight 0`, `r_dynamiclight 1`. Fixed in INI: `flip=1`, `lazyfinish=0`, `dither=0`, `log=1`, and `frametimes=1`. Each trial is a separate process. Order at each resolution is A1, B1, B2, A2, where A means `cmdreuse=0`, B means `cmdreuse=1`.

FPS is reported by game console for 1346 frames. Time sum and percentiles cover last 1345 intervals between SwapBuffers calls. Skipped-header and list-launch counters cover whole process. Last column is average time for same 68 demo positions selected by longest A1 intervals at each resolution.

| Trial | FPS | Total [s] | p95 / p99 [ms] | Skips | Lists | 5% from A1 [ms] |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 640×480 A1 | 51.0 | 26.38 | 27.4 / 36.4 | 0 | 13 707 | 32.22 |
| 640×480 B1 | 50.9 | 26.42 | 27.5 / 35.6 | 741 890 | 13 490 | 32.20 |
| 640×480 B2 | 51.1 | 26.36 | 27.5 / 35.5 | 741 946 | 13 535 | 32.11 |
| 640×480 A2 | 50.9 | 26.48 | 27.4 / 36.0 | 0 | 14 221 | 32.23 |
| 1024×768 A1 | 25.3 | 53.31 | 58.6 / 80.5 | 0 | 6455 | 72.05 |
| 1024×768 B1 | 25.2 | 53.32 | 58.8 / 80.7 | 745 094 | 6454 | 72.00 |
| 1024×768 B2 | 25.2 | 53.36 | 58.7 / 80.7 | 745 131 | 6515 | 72.08 |
| 1024×768 A2 | 25.3 | 53.30 | 58.9 / 80.5 | 0 | 6465 | 72.06 |

At 640×480, average game readout increased from 50.95 to 51.00 FPS. With option enabled, total time rose by 38 ms in first pair and fell by 121 ms in second. p99 fell in both pairs, but p95 increased slightly. For heaviest 5% of A1 frames, average difference is 0.07 ms.

At 1024×768, game showed 25.3 FPS at 0 and 25.2 at 1 in both pairs. Rounding FPS exaggerates the difference. Average interval sum rose from 53.306 to 53.337 s (+0.06%). For 68 heaviest A1 frames, averages were 72.05 and 72.04 ms. Skipping about 2.84 MiB of headers per process did not reduce average list launches (6460 → 6484.5).

Whole-process profile (1378 intervals including startup) shows that at 1024×768 GPU wait in `glFinish` still takes 13.0–13.4 ms per frame versus 1.8–1.9 ms at 640×480. Wait for previous list (`kickwait`) rises from 2.5–2.6 to 10.6–11.0 ms. Continue investigating cost of drawing overlapping layers. This measurement does not separate individual effect costs. No trial hit GPU timeout. Image correctness was checked separately in GLBENCH. Game trials measured time.

## Reproduction on host

```sh
make -C gl
make -C tools/tecra/bench check
cc -std=c99 -O2 tools/tecra/tests/tricmd.c -o /tmp/tricmd && /tmp/tricmd
python3 -I tools/tecra/tests/glcommands.py work/results/cmd31/{OFF31,ON31}.TXT
python3 -I tools/tecra/tests/glcommands.py work/results/cmd31/{BASE31,ON31}.TXT
python3 -I tools/tecra/tests/glcommands.py work/results/cmd31/{S31OFF,S31ON}.TXT
python3 -I tools/tecra/frametimes.py --last 1345 work/results/cmd31/Q640{A1,B1,B2,A2}.LOG
python3 -I tools/tecra/frametimes.py --last 1345 work/results/cmd31/Q1024{A1,B1,B2,A2}.LOG
python3 -I tools/tecra/vbtrace.py --setup work/results/tnl/1219/KN19A.TXT
```

Local data in `work/results/cmd31`. `Q*.qcon` files contain game result, and `Q*.LOG` cumulative ICD log. Use last process from each trial. Aggregate GLBENCH log is `S31OFF.LOG`.
Timing measurements are in B311, A311, A312, B312. Ordinary ICD build after compilation is in `gl/build/tridgl.dll`.
