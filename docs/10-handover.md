# Work handoff (status 13 Dec 2026, commit `e795eaf` and later)

Document for the next agent. Legal and safety rules are in `CLAUDE.md`; this document covers what is not visible in code: workstation state, workflow, results, dead ends, and open topics.

**Update 23 Dec 2026 (32 bpp).** [OpenGL in 32 bpp](42-opengl-32bpp.md): the ICD now draws 32 bpp targets with the chip too, in a window and with Flip, with a Z24S8 or Z16 buffer, stencil and target alpha. Quake 3 `demo001` in 32 bpp with Z24S8: 45.7 fps at 640×480 and 15.5 at 1024×768; 16 bpp is unchanged. The limit is video memory bandwidth, not the driver. Speed options, off by default: `z16=1` (55.0 and 21.3 fps) and `zslice=8` (47.9 and 16.5 fps). Two bugs found and fixed on the way: swrast with Z16 read and wrote DOS memory (stippled and smooth lines, in 16 bpp too), and `sqclip` and `alphaclip` lost pixels with Z24S8, because the top scissor edge changes a triangle's Z in the chip. New tests: `GLBENCH` `h H A D B E G`, `PIPETEST f g z`.

**Update 22 Dec 2026 (pipelines and bus).** [Pipelines, memory bus, texture cache](40-pipelines-and-memory-bus.md): both pipelines run (1.99 pixels per clock at 133 MHz), the memory bus is 64-bit with no second port. The headroom is textures that run across the screen rows: drawing in 64 px strips cuts the time by up to 3.9× in a synthetic test (`TEXCACHE`), but games gain only 0–3.4%, and one GLExcess scene 2.6× (`texstrip` ICD option, [docs/41](41-texture-strips-plan.md); `texstrip=1` is the default since 23 Dec 2026 and is installed on the Tecra; previous ICD saved as `C:\TRIDTEST\TGL1223.BAK` and in `work/tecra/bak-tridgl-1223/`). **To investigate:** on 22 Dec, during the Serious Sam series, the DirectDraw AGP heap stopped handing out texture memory (ICD log shows “braku miejsca w AGP” with a 0 KB peak), also with `texstrip=0` and in every later program. Quake 3 `r_picmip 0` then dropped to 26.6 fps with `texstrip=2` (normally 28.8). Restarting Windows fixed it. One run earlier the heap's linear address had moved by 4 MB (`fpVidMem` d1317000 → d1717000). Cause unknown. Check that log line before measuring. With two textures and the Z test enabled the chip itself writes a Z one step off in isolated pixels; with one texture it never does.

**Update 21 Dec 2026 (multitexturing).** [Second texture unit](38-second-texture-unit.md): in Quake 3 the second unit costs an essentially fixed time per world pixel. A constant lightmap (0.0% of q3dm7 area), a palette, and lightmaps in AGP (`agptex=3`, demo unchanged) are all ruled out. Only world overdraw is left. Fixed ICD bug: a mipmapped texture on unit 1 was sampled as many levels too low as unit 0 has slots. With mipmaps, bits 0–9 of 0x2D34 are a LOD bias, not a slot; checked with `GLBENCH m y`. In perspective unit 1 still picks more detailed levels than GL (probably a chip limitation). In Quake 3 only the sky changes (the second cloud layer is sharper, as in GL), timing unchanged. The original uses 12 slots, the ICD 10 (to be checked). New tests `GLBENCH p` P18–P27 and `m y`, `tools/tecra/q3/lmconst.py`.

**Performance work plan, 19 Dec 2026:** [docs/27](27-performance-plan.md) (W0–W5 stages based on the list in docs/15, with verification and corrections). Note: `git stash` currently has two entries (`{0}` DXT1, `{1}` cacheattrs/kickdraw), not three as listed below.

**Update 19 Dec 2026.** [VBTRACE](24-tnl-measurements-9910.md) and [7FDx capture from 6046](25-tnl-vertexbufenable-6046.md). Check the first frame too. In small batches the first was corrupt and the second correct after switching to direct data. Do not enable VertexBufEnable in the working configuration. [KY and KM controls](26-tnl-vertex-selection.md) explain XYZ selection in 2A00h. In H and J, DMA state after the frame is already from the segment with Flip. [KS–KN](30-tnl-command-retention-and-rejection.md) confirmed command continuation across lists and preservation of old fields after triangle discard. For RHW analysis also check 2A28h and 2A68h after mask 21h. [Command continuation in ICD](31-triangle-command-continuation.md) works as `cmdreuse=1` in new build. Default 0. Tests from private directory `C:\TRIDTEST\CR31` found a shorter stream without measurable speedup. System DLL was unchanged.

[Z16 bands](32-z16-bands.md) in new ICD, experimental `zskip=4`, default 0. In Q3 1024×768 demo time fell by 1.36%, and by 5.3% in 68 slow frames. At 640×480 average fell from 50.9 to 50.0 FPS. `glFinish` still waits for GPU. `zskip=5` adds an expensive check of Z16 contents.

**Update 16 Dec 2026.** [OpenGL, Mesa, and frame cost](14-opengl-mesa-and-frame-time.md) describes array paths in Mesa, Trident, and TNT, large blended layers, and background after Clear. Includes a new cross-section of existing 1024×768 data. Proposals remain unimplemented. No new tests.

**Update 15 Dec 2026.** [Architecture and performance analysis](13-architecture-and-performance.md) covers DirectDraw, D3D, and OpenGL across applications. Includes 6046, 6077, and TNT comparison, list-allocation protocol, register-map corrections, and further-work proposals. Priority is performance while maintaining compatibility across programs.

## Working with the user

- The original project discussions and documentation are in Polish. Confidence labels: certain / likely / to be checked.
- **Ask before every commit**, in a separate final paragraph, listing files. Commit to `main`, **do not push**. Commit message ends with the line `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- Before running anything on the Tecra, say what will appear on its screen and how long it will take (user watches the laptop).
- Run all tests **without dithering** (`dither=0`, ICD default).
- **Do not change memory or chip clocks** (MCLK, engine clock, timings), even experimentally.
- Image-changing options only as `TRIDGL.INI` settings, disabled by default, documented in `docs/07` (“Options that change the image”).
- Goal: robust, TNT2-class OpenGL performance; target game Quake 3, priority is fps at 16 bpp (640×480 and 1024×768).

## Test workstation (details in `docs/05`)

- Tecra at `192.168.1.82` (static IP), agent `TAGENT.EXE` v5 (prevents sleep and screensaver). `python3 -I tools/tecra/tecractl.py ping|info|put|get|run|ls|watch|stats ...`.
- If agent does not respond: `tecractl.py watch -v --seconds 6` shows heartbeat and running program. No heartbeat with ping still responding usually means chip hang: ask user for hard restart (hold power button).
- Current Tecra state:
  - `C:\WINDOWS\SYSTEM\TRID9910.DLL`: our HAL proxy; `C:\TRIDTEST\HAL.INI`: `mode=new`, groups `blt lock flip status queue` enabled (unchanged in recent sessions).
  - `C:\WINDOWS\SYSTEM\TRIDGL.DLL`: ICD of 23 Dec 2026 with 32 bpp support (`docs/42`), `texstrip=1`, `lazyfinish=1` and `flip=1` by default (`docs/29`), 2,095,616 B, SHA-256 `138fd035…`. It also has two older changes in `gl/` (repeated pbuffer rectangles, writing `GRID.BIN`). Previous ICD (`1faaff36…`): `C:\TRIDTEST\TGLPRE32.BAK` and `work/tecra/bak-tridgl-pre32/`.
  - `C:\TRIDTEST\TRIDGL.INI`: `[gl] log=0`. Driver logs stay off in everyday use (SSD); `tecractl.py log on` enables them for debugging, `log off` disables them.
  - Quake 3 Arena Demo 1.11 in `C:\Q3ADEMO` (launch with `--cwd C:\Q3ADEMO`, otherwise `default.cfg` is missing). Old captures to delete are in `DEMOQ3\SCREENSHOTS` and `C:\TRIDTEST\Q3G0`.
  - Test programs in `C:\TRIDTEST` (`GLBENCH.EXE` options `z`, `p`, `m`, `l`, `MMIOSCAN.EXE`, ...).
- Build: `cd gl && make` (ICD), `cd hal && make` (HAL), `cd tools/tecra/bench && make`. Upload ICD: `tecractl.py put gl/build/tridgl.dll 'C:\WINDOWS\SYSTEM\TRIDGL.DLL'` (no reboot; takes effect in next OpenGL program). HAL: `tecractl.py deploy-hal hal/build/trid9910.dll` (reboot Tecra).

## Measurement scripts (`tools/tecra/q3/`)

| Script | Purpose |
| --- | --- |
| `q3run.sh NAME [cvar value ...]` | `timedemo demo001` (default 640×480 window, picmip 1, dynamic lights); e.g. `q3run.sh x1024 r_fullscreen 1 r_mode 6`; results in `work/results/q3/` |
| `glini.sh ["line;line"]` | set Tecra `TRIDGL.INI`; without argument restore `[gl] log=0` (do after each series) |
| `glrun.sh NAME "ini" [cvar value ...]` | INI, then `q3run.sh` and frame profile from ICD log |
| `glbz.sh NAME "ini"` | `GLBENCH z` and compare 9 images with `work/results/g4b/vr1` reference (expect all zeros) |
| `gldl.sh NAME "ini"` | `GLBENCH l` (dynamic lights) with captures 210–212 |
| `bmpdiff.py A B N...` | differing pixels between `glbN.bmp` in two directories |

Pitfall: in zsh a variable containing `"r_mode 6"` is not split into words, so the game gets one argument and ignores it (this caused an erroneous “1024×768” measurement at 640×480). Pass cvar/value pairs as separate arguments. Older results are in `work/results/g5/` (written by earlier script versions).

ICD profiling tools (`TRIDGL.INI`): `log=1` (frame profile on context close), `frametimes=1` + `tools/tecra/frametimes.py`, `coverage=1|2|3` + `tools/tecra/glcoverage.py`, `nokick=1` (all CPU work without chip, blank image).

## Results (Quake 3 `demo001`, 16 bpp, `dither=0`)

| Mode | fps | Notes |
| --- | ---: | --- |
| 640×480 fullscreen | 48.9–49.0 | with `sqclip=1` (without: 47.9–48.0) |
| 640×480 window | about 45 | |
| 1024×768 fullscreen | 23.4 | with `sqclip=1` (without: 22.7); CPU work alone (`nokick`) 58.2 |
| CPU ceiling (G0, null mode) | 77.7 | game + Mesa core without rendering |
| 1024×768 fullscreen, `flip=1` and `lazyfinish=1` | 27.3 | repeated 14 Dec, full effects, deviation from glFinish |
| 1024×768 fullscreen, `frontsort=1`, `flip=1`, `lazyfinish=1` | 27.9 | experimental, full effects, image assessment in docs/09 |
| 1024×768 fullscreen, also `alphaclip=1` with `frontsort=1`, `flip=1`, `lazyfinish=1` | 28.2 | q35-aclip, dither=0, no effect reduction |
| 640×480 fullscreen, `lazyfinish=1` | 57.0 | same with Flip |

**Target: 35 fps while preserving the game's appearance.** With `frontsort=1` and `alphaclip=1`, about 6.91 ms remains out of 35.48 ms per frame. After this run, texture register preparation and polygon clipping were changed, and optional `sqclip=2` was added. These changes were checked only on the host. On the Tecra, the library with exit fix and earlier INI were restored. At 1024×768 the chip limits both world drawing with two textures and Z, and effect overdraw around explosions. At 640×480 with `lazyfinish=1`, CPU matters more. Results, Z measurement correction, and proposals are at the end of [docs/09](09-opengl-performance-16bpp.md). Use `tools/tecra/q3/impact.py` to compare scenes. Check the current Tecra INI before the next series. `goal35` series also had `zalways=1` enabled.

## Tried and rejected (do not repeat without a new idea)

Descriptions in `docs/09`, failed-attempt code in `git stash`:

- `stash@{0}` Older Flip attempt without `lazyfinish` at 640×480. Current Flip combined with `lazyfinish` helps at 1024×768.
- `stash@{1}` DXT1 textures in card: texturing 2× slower; with two units, chip hang (hard restart).
- `stash@{2}` `cacheattrs` and `kickdraw`: no gain; together they closed the game.
- Compiler flags (SSE, `-O3`): no gain. Assembly: hottest CPU code is already Mesa assembly.
- Deferring SwapBuffers, buffer switching, shorter texture blocks, larger pitch, selective state updates, starting lists earlier (question 1 in `docs/06`).
- Clipping transparent sprite corners (`coverage=2`): gain too small.
- Chip alpha threshold: a fragment rejected by alpha test costs about 70% of a drawn one; retained as `alphacut` option (also skips whole triangles), default 0, +4% at N = 32.
- HAL as bottleneck: receives no per-frame calls during game.
- Hardware T&L: no trace in 6046 or 6077 drivers or MMIO read (`docs/03`, `docs/08`); would not help anyway (fill-bound).
- Texture tiling, textures in AGP, second memory port (`ZDualPort`): no gain or absent on this chip.

## Open topics

**Direct3D (25 Dec 2026):** the HAL options `maxq=2` and `opaque=1` (it sleeps when it does not pay off) are on by default, `z16` is off by default; all are enabled on the Tecra, with `maxq=1`: Need for Speed III at 1024×768×16
36.3 → 27.9 ms per frame, frames waiting in the queue 3 → 0. Next: opaque textures (step 3b, [44](44-nfs3-d3d-plan.md) section 4b: counted, gain 1.7–2.1 ms per frame). One-command
measurement: `tools/tecra/nfs3/nfsrun.py`; 3DMark: `mark2000.py` in the same directory. Copies of the previous HALs: `work/tecra/TRID9910-przed-z16.DLL`, `TRID9910-przed-opaque.DLL`, `TRID9910-przed-guard.DLL`, `TRID9910-przed-texup.DLL`, `TRID9910-przed-bramka.DLL`.

**GTA III (25 Dec 2026):** the 5-second stalls are gone with the HAL option `guard` (on by default): the chip stalled on triangles leaving its coordinate range
([45](45-gta3-stalls.md)). Short hitches during texture streaming are removed by `texup=2` (section 4 there; off by default, enabled on the Tecra). Still to be checked in longer play. Measurement: `tools/tecra/gta3/gtarun.py`.

1. **G6 robustness** (`docs/07`): switch to fullscreen DOS during OpenGL and windowed D3D (E1), mode changes, display-off (Blt returns `DDERR_SURFACEBUSY`, card-memory read returns ones), long stability loops, OpenGL conformance suite (glean). DOS test requires user at Tecra.
2. **32 bpp:** done ([docs/42](42-opengl-32bpp.md)). The user still has to decide whether `zslice=8` should be the default (21 instead of 24 Z bits).
3. **1024×768 performance:** `coverage=3` measured about 325k world overdraws per frame and 0.6k pixels of redundant Clear. See end of docs/09. Tecra has ICD with fix to restore desktop after Flip (verified in `goal35-exit`, 0x216C = 0x06000000 after game exit).
4. **HAL `new` mode** (`docs/06`): N2/N3 (own lists and D3D `DrawPrimitives2`) give at most a few percent fullscreen; E1 (`e1=1`, windowed D3D without flushing) awaits DOS-switch test.
5. **Unresolved registers** (`docs/08`, end): among them block 0x2A00–0x2AAC (probably vertex slots), 0x2F40–0x2F50, hidden 0x2F10 (Flip with D3D context).

## Advice for `VertexBufEnable` work (C path, 0x7FD0–0x7FD5 packets)

Status: `docs/12` (GEOPROBE: no 7FDx variant produced an image; chip read some packet words as coordinates), `docs/03` (packet format from HAL code, 11.7 ms instead of 1 ms and 7 s hang with `VertexBufEnable`=1), `docs/05` (measurement). Advice as of 14 Dec 2026:

**First establish whether C path works on this chip at all.**

- GEOPROBE symptom (0x7FD5… words read as X, Y, Z) looks like list decoder does not recognize these packets in current engine state. A setting that original enables only with `VertexBufEnable`=1 may be missing (MMIO register at `DriverInit` or context creation, not in list). Check `work/out/trid9910.dll.c`: where flag is read from `tConfig` and which MMIO writes and context fields depend on it (`docs/03`: field +0x4E8, array +0x41C…+0x420). Cheaper and safer than more blind attempts.
- Original list capture is available: proxy with `[hal] capture=KB` (`tecractl.py hal-new --capture 512`), `CAPDUMP.EXE`, `tools/tecra/capdec.py` (`docs/05`, D1). One `D3DBENCH` run with `VertexBufEnable`=1 will provide a real 7FDx list. Compare word by word with GEOPROBE list: order, both `0xFF80…` words (command and format), indices in separate words, terminator `0x7FD04210`, padding to 16 B.
- Until capture shows a working list, do not infer from a missing image.

**Check whether it is worthwhile (do not integrate into ICD otherwise).**

- Quake 3 through our ICD: at 640×480 with `lazyfinish=1`, CPU is the limit (about 17.5 ms per frame), and the entire ICD hardware path (vertex copy, state, lists) costs about 4 ms CPU. `vreuse` already sends one vertex per triangle in strips and fans. Chip fetch would save only part of copying (5–9 words per vertex), so likely a few percent at 640×480 and nothing at 1024×768 (fill-bound there, `docs/09`).
- Entry condition: in a synthetic list with small triangles (no fill cost), chip fetch must cost no more than CPU copy, about 23 ns per list word (`LISTTEST`). Original was 10 times slower, so this is not obvious. Compare vertex buffer in AGP and card memory: chip may read AGP with costly individual reads for each index.

**Tecra safety and other work.**

- `VertexBufEnable` changes the HAL's AGP memory split for lists. Our ICD borrows 2 of the original's 4 list buffers (`hw: listy:` and `hw:   bufor N` in `C:\TRIDTEST\TRIDGL.LOG`). After every attempt: remove value from `tConfig`, verify it is absent in registry export, reboot Tecra, and check ICD log shows four 3072 KB buffers and two free before anyone measures OpenGL.
- Program that writes registry should restore value on every exit path; keep a `.reg` file with correct state on Tecra in case of hang.
- Only one agent may use the Tecra at a time. Before running anything, ask the user whether another measurement is underway (`pgrep -fl tecractl` shows only this Mac's own processes).
- Chip hang means user must hard-restart. Before a 7FDx attempt: control image, short wait limit (e.g. 200 ms), and stop without further lists if it expires.

**If it works and is worthwhile: integrating into ICD.**

- Only as a `TRIDGL.INI` option, disabled by default, with `GLBENCH z` measurement (9 images identical to reference) and Quake 3 before and after.
- ICD lists: every entry through `tgl_list_room`; code reading or writing `tgl_list` must first call `tgl_list_take()` (the `lazyfinish` thread may own the list, `gl/hw.c`). Vertex buffer must not be overwritten until chip finishes the list reading it: track by list number, as for textures (`used_epoch` in `gl/hwtex.c`, `tgl_done_epoch`).
- Code location: vertex emission in `gl/hwtri.c` (functions with `vw` words per vertex and `vreuse` path).
- Commit our files (`docs/12`, `geoprobe.c`, `tlprobe.c`, `tnlcaps.c`, `vbbench.h`, `agplist.h`, `tools/tnlcompare.py`, changes in `d3dbench.c`, `listtest.c`, Makefile, `docs/01`, `docs/03`, paragraph in `docs/07`) separately, after asking user. Describe packets in our own words, without Trident code (`CLAUDE.md`).

## Where to look

| Topic | Document / file |
| --- | --- |
| rules, repository layout | `CLAUDE.md` |
| 2D registers, lists, original HAL | `docs/03`, `docs/06` |
| 3D registers, formats, combiners, MMIO | `docs/08` |
| ICD: architecture, G0–G5 stages, INI options | `docs/07` |
| 16-bpp performance, all G5 measurements | `docs/09` |
| Riva TNT/TNT2 comparison (estimate from online tests) | `docs/28` |
| workstation and tools | `docs/05`, `tools/tecra/` |
| ICD code | `gl/hwtri.c` (state, triangles, sqclip, alphacut), `gl/hwtex.c` (textures), `gl/hw.c` (lists, owner), `gl/surf.c` (buffers), `gl/icd.c` (INI, exports) |
