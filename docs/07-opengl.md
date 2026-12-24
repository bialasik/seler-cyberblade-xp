# OpenGL: custom ICD for Windows 98

Status as of 13 Dec 2026. Confidence labels follow the other documents: certain / likely / to be checked on hardware.

## Goal

Hardware OpenGL on the Tecra 8200, with the correctness and performance expected from Riva TNT2-class graphics drivers (1999–2001): full OpenGL 1.2 with extensions of that era, no rendering errors in games, no hangs, and no driver bottleneck. Target game: **Quake 3 Arena**.

The Toshiba package has no OpenGL driver (ICD), so OpenGL currently runs only in software (Microsoft implementation, `docs/03`).

## How Windows 98 finds an ICD

- `opengl32.dll` asks the display driver for the ICD name with the `OPENGL_GETINFO` escape (0x1101). Toshiba's `.drv` supports it (function 1000:B450, certain from code): `QUERYESCSUPPORT` confirms 0x1101 and 0x1100, and the reply is version 2, driver version 1, and name `TRID9910` (string at DGROUP:0x001A). The confirmation is disabled in some modes (bits 0–1 of DGROUP:0x663F or bit 0 of DGROUP:0x6580; meaning to be checked, probably 8 bpp).
- The name identifies a library in the registry: `HKLM\Software\Microsoft\Windows\CurrentVersion\OpenGLdrivers`, value `"trid9910"="name.dll"`. The 6077 driver's ICD registered this way (`tridicdf.dll`, copy at `work/tecra/bak6077/OPENGL.REG`).
- The library exports `Drv*` functions (`DrvValidateVersion`, `DrvDescribePixelFormat`, `DrvSetPixelFormat`, `DrvCreateContext`, `DrvSetContext` returning a GL function table, `DrvSwapBuffers`, `DrvGetProcAddress`, and others).

We can therefore connect our own ICD by adding only a registry entry, with no changes to `.drv`. Trident's 6077 ICD talks to `.drv` 6077 through private escapes (it imports only KERNEL32, USER32, GDI32, ADVAPI32, and MSVCRT), so it is incompatible with Toshiba's `.drv` and is not a starting point.

## Chip capabilities (original caps, `docs/03`)

2–3 textures in one pass (`wMaxSimultaneousTextures` = 3), 8-bit stencil, 16- and 32-bit Z, W buffer, textures up to 2048×2048, 16- and 32-bpp formats, paletted P4/P8, L8, A8L8, DXT1–5, bilinear and trilinear filtering and 2× anisotropic filtering, LOD bias, Z bias. The HAL does not expose [hardware T&L](12-tnl.md). Measured (`docs/05`): about 220 Mpix/s without a texture, 123 Mpix/s with a bilinear texture, a 10×10 px triangle in about 1.2 µs, command list at 23 ns per word.

## Architecture

`tridgl.dll`, registered as `trid9910`:

| Layer | Source | Role |
| --- | --- | --- |
| ICD and WGL | ours | `Drv*` functions, pixel formats, contexts, window and fullscreen, SwapBuffers, window clipping, mode changes, lost surfaces |
| OpenGL core | Mesa 7.8.2 (MIT license) | all OpenGL state and semantics, CPU transforms and lighting (SSE assembly), display lists, software rasterization for anything the chip cannot do |
| hardware driver | ours | OpenGL state to chip registers, textures in card and AGP memory, vertices directly into command lists, Clear with the 2D engine, buffer switching |
| list ring and engine arbitration | ours, in HAL | one command-list ring for our ICD and original D3D, coordinated with GDI (`.drv`) |

Why this design: Mesa's core provides spec-level correctness (Linux drivers for Voodoo3, G400, and Rage128 used it), while performance depends on our driver programming the chip directly without the Direct3D runtime. Translating OpenGL to Direct3D (GLDirect) was rejected: some OpenGL features have no D3D7 equivalent, and the D3D runtime adds overhead.

**Mesa 7.8.2** is the last version with a core in pure C (from 7.9 the GLSL compiler is C++) and classic hardware drivers (`tdfx`, `r128`, `mga`, `savage` as examples). `scripts/fetch-mesa.sh` downloads the source to `work/ext/` (MD5 matches the release notes on docs.mesa3d.org); our Mesa changes are kept as patches in `gl/`. GLSL is disabled (Quake 3 and TNT2-class drivers do not need it).

## Quake 3 requirements

- OpenGL 1.1 with `GL_ARB_multitexture` (lightmaps in one pass), `GL_EXT_compiled_vertex_array` (`glLockArraysEXT`), `GL_EXT_texture_env_add`, and optionally S3TC.
- Main drawing path: vertex arrays with `glLockArraysEXT` and `glDrawElements`; this must be the fastest path.
- Brightness through `SetDeviceGammaRamp` (GDI, `.drv`): check whether Toshiba's `.drv` supports it.
- The extension string must not be too long (old engines copy it into a fixed-length buffer).

## Stages

| Stage | Scope | Acceptance criterion |
| --- | --- | --- |
| G0 gate | Mesa built with MinGW for Windows 98 and Pentium III; core cost per vertex measured on the Tecra against the D3D path (runtime and original HAL) for the same scene; Mesa software rasterizer as ICD `trid9910` | core no more expensive than D3D (or a clear path to fast paths); ICD loads in Windows 98 |
| G1 3D engine description | state, texture, and combiner registers: program changes one D3D state at a time; original list capture (`docs/05`) shows values written by the original; document in our own words | encoding known for every state Quake 3 needs |
| G2 list ring | our list ring in HAL, shared by ICD and D3D, coordinated with GDI (stage N2 in `docs/06`) | GDI and D3D stability loop without errors |
| G3 ICD skeleton | our ICD/WGL layer, Mesa software rasterizing to DirectDraw surfaces | Quake 3 runs correctly (slowly), window and fullscreen, mode changes |
| G4 hardware rasterization | triangles, lines, points, Z, stencil, blending, alpha test, fog, textures (formats, mipmaps, DXT), multitexture, Clear, SwapBuffers; remainder in software | captures match software rasterization within precision limits |
| G5 performance | vertices directly into AGP lists, fast paths for `glDrawElements` with locked arrays, textures through AGP, no waiting | Quake 3 at least as fast as the same scene in original D3D |
| G6 robustness | OpenGL 1.x conformance tests (glean), Quake 3 and other games, stability loops, switching to DOS, mode changes, multiple contexts | no rendering errors or hangs |

## Build and installation (G0 status)

- Mesa sources: `scripts/fetch-mesa.sh` downloads `MesaLib-7.8.2.tar.bz2` (checks SHA-256 and MD5 against the release notes) and extracts it to `work/ext/Mesa-7.8.2` (git-ignored).
- `cd gl && make` applies patches from `gl/mesa-patches/` (once each, with `.tridgl-NAME` markers in the Mesa directory; changing an applied patch requires re-extraction), generates `matypes.h` (`gl/gen_matypes.py`: values from a cross-build using `-S`, without running the program), builds the core as `build/libmesacore.a`, and links `build/tridgl.dll`. Finally run `tools/pe9x.py fixup-icd` and `check-icd`.
- Mesa patches: `0001` SSE without exception test (Win98 SE), `0002` texture palette in `glColorTableEXT`, `0003` `Driver.Render.ClipTri` (guard band, W4.1 in docs/27), `0004` timers in `t_draw.c` (`cpuprof` diagnostics, no cost when disabled), `0005` persistent TNL context buffer for arrays converted to float and indices instead of `malloc`/`free` on every draw (W4.2 in docs/27; no image changes), `0006` two fast swrast triangle functions with a Z buffer only for Mesa's own buffers ([docs/42](42-opengl-32bpp.md), section 7).
- Our files: `gl/icd.c` (`Drv*` exports, pixel formats, log), `gl/swctx.c` (Mesa context, software buffers, screen copy through `SetDIBitsToDevice`, null mode), `gl/crt9x.c` (`atexit` and `__mingw_raise_matherr`), `gl/glsl_stub.c` (GLSL disabled).
- CRT: headers and `msvcrt-os` library (`-mcrtdll=msvcrt-os`), meaning system `msvcrt.dll`; mingw-w64 14 defaults to ucrt, which Windows 98 lacks. No `dllcrt2.o` (TLS, unsupported by Windows 98 in libraries loaded with `LoadLibrary`): our `DllMain` is the entry point. `tools/pe9x.py check-imports gl/build/tridgl.dll work/tecra/sysdll` checks each imported function against the Tecra's copies of KERNEL32, USER32, GDI32, and MSVCRT: all are present (certain).
- Patch `0001-sse-bez-testu-wyjatkow.patch`: Mesa disabled SSE because its second test (unmasked SIMD exception) causes an illegal-instruction exception in Windows 98 SE (probably missing CR4.OSXMMEXCPT). The first test (whether the system saves XMM registers) passes, and Mesa never unmasks SSE exceptions, so we skip the second test. Mesa feature mask on the Tecra: 0x0b before and 0x2b after the patch (bit 5 = SSE) (certain).
- Installation on the Tecra: copy `TRIDGL.DLL` to `C:\WINDOWS\SYSTEM`, add `[HKLM\Software\Microsoft\Windows\CurrentVersion\OpenGLdrivers] "trid9910"="tridgl.dll"` (`regedit /s`), and configure `C:\TRIDTEST\TRIDGL.INI`: `[gl] log=1` (log `Drv*` calls to `C:\TRIDTEST\TRIDGL.LOG`), `null=1` (no rasterization, Clear, or screen copy). Removing the entry restores Microsoft's software OpenGL. With the entry present, every OpenGL program on the Tecra gets our ICD.

## Triangle command continuation

Experimental `[gl] cmdreuse=1` continues an identical command in the same list. Default is 0. The `saved_dw` counter in the log on context close counts headers skipped before alignment. `GLBENCH jk` records RGBA and Z sums after warmup for 11 scenes. [Method and results](31-triangle-command-continuation.md).

## Options that change the image or behavior (`TRIDGL.INI`)

By default, the ICD renders according to OpenGL. The options below improve speed at the cost of small image changes or deviations from the specification and are disabled by default. Set them in the `[gl]` section of `C:\TRIDTEST\TRIDGL.INI` (read when the context is created; the value appears in the `start:` log line).

| Option | Default | Effect |
| --- | --- | --- |
| `alphacut=N` (0–255) | 0 (off) | With SRC_ALPHA/ONE_MINUS_SRC_ALPHA or SRC_ALPHA/ONE blending, without Z writes or an application alpha test, skips fragments with alpha ≤ N/255 and whole triangles when all vertex alpha values are ≤ N (smoke, blood, fading particles). Each skipped pixel would change the image by at most N/255 of the color difference. Quake 3 `demo001` 1024×768×16: 23.4 fps off, 23.7 / 23.9 / 24.4 fps at N = 8 / 16 / 32 (`docs/09`). |
| `alphaclip=1` | 0 (off) | Large triangles with SRC_ALPHA blending and active alphazero are clipped to the octagonal outline of nonzero alpha in an RGBA4444 texture. Keeps the alpha threshold unchanged. Conditions and sample comparison in docs/09. |
| `alphaclip=2` | **2 (default since 19 Dec 2026)** | W2.1 (docs/27). `alphaclip=0` disables it. Same envelope and conditions as `alphaclip=1`, but without new vertices: the clipped polygon's pixel outline (1 px margin) is set as the chip scissor (0x2C80/0x2C84) for this triangle only when it saves at least 4096 px; triangles entirely outside the envelope are skipped. The chip starts interpolation at the scissor edge, so the interior can differ by 1–2 RGB565 levels, as with the application's regular `glScissor` (GLBENCH v, image 243). Quake 3 1024×768: −0.39 ms per frame, p95 63.1 → 60.7 ms, no CPU cost at 640×480. |
| `alphaclip=3` | off (default is 2) | Additional band scissors for large 64×64 RGBA4444 sprites with constant 1/w. GLBENCH u on Tecra: −4.6% frame time, small color differences. [Measurement and limitations](36-blood-splatter.md). |
| `sqclip=2` | 1 (square) | Experimentally also clips black corners of large lights without mipmaps. Applies to square RGB565, ARGB1555, and ARGB4444 textures with sides 8–64. Not tested on the Tecra. |
| `texstrip=1`, `texstrip=2` | **1 (default since 23 Dec 2026)** | `texstrip=0` disables it. A large triangle whose texture runs across the screen rows is sent to the chip several times, in vertical 16–64 px scissor strips, so the texture fits in the cache ([docs/41](41-texture-strips-plan.md)). 1: one texture, triangles from 32,768 px, Z buffer unchanged. 2: two textures as well, from 4096 px; isolated pixels with a Z one step off then become more frequent (a chip defect that also occurs without strips). GLExcess 1024×768 scene 11: 12 → 31 fps; Quake 3 1024×768 `r_picmip 0` with `2`: 27.8 → 28.8 fps. Image: up to about 1% of pixels by one RGB565 level, rarely more. Wireframe, points and Z offset are never split. |
| `frontsort=1` | 0 (off) | Experimental sorting of groups with two textures, Z16 writes and LEQUAL, without blending or alpha test. Groups may be swapped when their X, Y, or Z ranges do not overlap. Up to 128 KiB working memory per command. Quake 3 `demo001` fullscreen 1024×768×16 with `flip=1`, `lazyfinish=1`, `dither=0`: 27.3 → 27.9 fps. Measurement and image-compatibility limitations are in docs/09. |
| `lazyfinish=1` | 0 (off) | `glFlush`, `glFinish`, and the screen copy in SwapBuffers do not wait for the chip; the ICD can be at most one frame ahead, and a worker thread starts the pending list after SwapBuffers when the chip becomes idle. No image changes. Deviation: after `glFinish` the chip may still be drawing, so a program that then reads the screen through GDI or measures chip-only time sees a state from before completion (`glReadPixels` and software rendering still wait). Intended for games that call `glFinish` only before SwapBuffers, such as Quake 3. Quake 3 `demo001` 640×480×16: fullscreen 48.9 → 57.0 fps, window 46.2 → 54.0 fps; 1024×768 23.4 → 23.6 fps (`docs/09`). |
| `zalways=1` | 0 (off) | G5 diagnostics only. If the application disables Z testing while a Z buffer exists, the ICD sets the test to ALWAYS without writes (`gl/hwtri.c`, `eval_regs`). No image changes. Earlier G5 runs had it enabled in the Tecra INI; `demo001` 1024×768×16 with `flip=1` then gave 23.8 fps and gives the same without it (series w0, docs/27). Do not leave it enabled in the Tecra INI. |
| `zskip=1`, `zskip=2` | 0 (off) | W2.3 (docs/27). The ICD tracks lower Z bounds in RAM on 16×16 tiles (`gl/zbound.h`): a Z write lowers the bound to the triangle plane's minimum in the tile, Clear sets it, software drawing and surface loss reset it. A LESS/LEQUAL triangle without Z writes, stencil, or offset, whose largest Z in every tile of its bounds is below the bound, passes the test at every pixel. 1: log counters only (`zs`, passing tile area and full rows). 2: disable Z test for such triangles (0x2C04 bit 20). No image changes (GLBENCH z and a, game sample grid within noise); Quake 3 1024×768 −0.33 ms per frame, but 640×480 +1.9 ms CPU. 3: as 2, and every 16th frame compare bounds with card Z16 contents (slow). |
| `zskip=4`, `zskip=5` | 0 (off) | [Z16 bands](32-z16-bands.md) for large blended triangles without Z writes. 4 checks horizontal bands separately; 5 also compares bounds with Z16 contents every 16 frames. Scissor changes can affect interpolation rounding. |
| `zmargin=N` | 8 | `zskip` margin in Z16 units, plus G/256 depending on triangle gradient (GLBENCH q). For 4 and 5, values outside 8–65535 revert to 8. |
| `grid=1` | 0 (off) | Image diagnostics: at each SwapBuffers, writes 32×32 samples of the back buffer (grid with variable phase) to `C:\TRIDTEST\GRID.BIN`; waits for the chip. Compare with `tools/tecra/q3/gridcmp.py` (pair of runs) and `gridsys.py` (systematic differences against several reference runs, since demo001 is not fully repeatable). |
| `fullshot=N,N,...` | empty | With `grid=1`, on these frame numbers (same numbering as GRID.BIN, starting at 1), writes the full back buffer to `C:\TRIDTEST\Fnnnnn.RAW` (RGB565, or 4 bytes per pixel in 32 bpp, rows from top). Compare with `tools/tecra/q3/rawdiff.py` (pair) and `rawsys.py` (systematic differences against several reference runs), adding `--bpp 32` for 32 bpp. |
| `delayus=N` | 0 | Diagnostics: busy-waits N µs at each SwapBuffers to align run speeds for image comparison (game messages depend on wall-clock time). |
| `cpuprof=1` | 0 (off) | W4.0 diagnostics (docs/27), only with `log=1` (`gl/cpuprof.c`): time spent in `glDrawElements` (including Mesa state validation), `draw_prims`, `RunPipeline`, each TNL pipeline stage and vertex build; counts of `glLockArraysEXT` locks, draws with and without a lock, TNL-transformed vertices and repeats in the same lock with identical position and matrix, base shifts and splits, selected `t_vertex` emission variant; `cpuprof:   tnl …` rows from Mesa patch `0004-tnl-draw-liczniki-czasu` counters (array binding, indices, type conversions, `get_space`, `free_space`, `vbo_rebase_prims` including redraws). No image changes. |
| `guard=1` | **1 (default since 19 Dec 2026)** | W4.1 (docs/27). `guard=0` disables it. Guard band: an indexed triangle that Mesa would clip only against viewport sides goes to the chip unclipped when all vertices lie within `-guardlim`…`guardlim-1` px (default 2048, same as D3D HAL, docs/03), and the viewport contains the scissor rectangle. Requires Mesa patch 0003 (`Driver.Render.ClipTri` before `clip_tri_4` in `clip_elt_triangles`). Quake 3 Z profile: 640×480 27.21 → 26.69 s, 1024×768 54.21 → 53.34 s (p95 60.1 → 58.7 ms). Image: different interpolation for triangles crossing the screen edge (0.1–0.9% of frame pixels, visually indistinguishable). |
| `guardlim=N` | 2048 | Guard-band limit for `guard=1` (diagnostic). |
| `texstage=1` | 1 | Updates a texture rectangle that the chip may still be using through an intermediate buffer in card memory and a 2D copy in the list (no chip wait, see “Quake 2”). `texstage=0`: synchronize as before. The image is certain only together with `sync2d=1`. |
| `sync2d=1` | 1 | Protects 2D operations between triangles of one list: an off-screen triangle before and after a group of copies, and texture registers written again after the texture's contents change. Without it, a triangle after a change can have the wrong or the old texture, and with two texture units the chip sometimes stops (section “Textures changed during a frame: `sync2d`”). Game speed unchanged. |
| `sgis=1` | 0 | Include `GL_SGIS_multitexture` in `GL_EXTENSIONS` (wrappers for ARB functions are always available). Off by default because Quake 2 3.14 is slower with it (see “Quake 2”). |
| `bgdefer=1` | **1 (default since 19 Dec 2026)** | W3.1 (docs/27). `bgdefer=0` disables it. After a full Clear of Z16 to 0xFFFF (through the chip), triangles with constant Z=1 (sky with `glDepthRange(1,1)`), LEQUAL and Z writes, no blending, alpha test, stencil, or offset, are stored in RAM instead of the list, with the same state and vertex strips. They are submitted before the first draw that might depend on the background color: blending without EQUAL, color mask, Clear Z, lines and points, swrast, screen copy, Flip, Finish, texture changes. In between, only opaque triangles with LESS/LEQUAL and Z writes, and EQUAL triangles, are allowed, with vertex Z below 0xFFFF by a margin (`zmargin` + G/256; for degenerate and steep triangles, `zmargin`+1 from GLBENCH d). The background is then drawn only where it was not covered, with the same Z as originally. Quake 3 1024×768 Z profile: 56.04 → 54.22 s (24.0 → 24.8 fps), p95 61.0 → 60.0 ms; 640×480: 27.61 → 27.09 s. Image: sky color near occluder edges differs by 1–2 levels in a few dozen pixels per frame (up to 9/255), because the chip computes the texture differently beside pixels rejected by Z; changing draw order in the program itself causes the same effect (GLBENCH n, images 255/256). |
| `flip=1` | 0 (off) | In fullscreen (window covering the screen, foreground and unobscured, 16 or 32 bpp), SwapBuffers does not copy the image. At the end of the frame list it changes the image start (0x216C) to the buffer just drawn to; the next frame draws to the other buffer only after the chip accepts the change. During Flip, CR51 bit 2 is set (no wait for refresh, as with a copy); on leaving fullscreen, resize, surface loss, or process exit, the desktop is restored. No image changes. Helps only with `lazyfinish=1` when chip-bound: Quake 3 `demo001` 1024×768×16 23.6 → 27.3 fps; 640×480 unchanged (57.0) (`docs/09`). |

Other options enabled by default without image changes include `lodfix=1` (mipmap selection as in OpenGL) and `sqclip=1` (clip dynamic lights to the texture square); details and measurements are in `docs/09`.

## G0 results (13 Dec 2026)

`GLBENCH.EXE` (`tools/tecra/bench/glbench.c`), 640×480 window, 16-bpp desktop, PIII-M 847 MHz. Each frame: color and Z Clear, scene, SwapBuffers; 2000 triangles, timed through `glFinish`.

| Test | Microsoft GDI Generic | Mesa software | Mesa null, no SSE | Mesa null, SSE |
| --- | --- | --- | --- | --- |
| 1 clear (µs/frame) | 11 544 | 24 255 | 24 | 28 |
| 2 imm | 27 159 | 51 927 | 3 666 | 2 829 |
| 3 arrays | 27 054 | 49 113 | 2 688 | 1 368 |
| 4 elts | 25 192 | 48 423 | 2 113 | 1 076 |
| 6 culled | 14 661 | 26 534 | 2 665 | 1 460 |
| 7 tex | 92 581 | 376 094 | 2 719 | 1 397 |
| 8 q3 | no extensions | 1 000 272 | 987 | 550 |
| 9 q3pass | 450 820 | 960 177 | 2 018 | 1 125 |

- The ICD works in Windows 98: opengl32 finds it through escape 0x1101 (`.drv` replies with version 2, driver 1, name `TRID9910`), lists our 3 formats before Microsoft's 24, creates a context, provides extension functions through `wglGetProcAddress`, and passes all tests without GL errors (certain).
- Core cost (null mode: API, VBO, transform, clipping, building a 36-byte hardware vertex through `_tnl_build_vertices`) with SSE: 0.28 µs per triangle in the q3 scene (`glLockArraysEXT` + `glDrawElements`, 66 vertices per 100 triangles, two textures), 0.54 µs indexed, 0.68 µs without indices, 1.4 µs immediate mode (certain).
- Gate conclusion (likely): the core will not be the bottleneck. The chip needs about 1.2 µs per 10×10 px triangle (`docs/05`), over four times the core cost in the q3 scene. A direct D3D comparison with untransformed vertices (runtime T&L) is not yet available; the D3D path with ready TL vertices costs the HAL 0.19 µs per triangle.
- `q3pass` costs twice as much as `q3`. Mesa 7.8 does not retain transformed vertices across calls within `glLockArraysEXT`. Multitexture can apply the lightmap in the first pass. Repeated positions in later EQUAL passes are discussed in the [trace and lock handling analysis](14-opengl-mesa-and-frame-time.md).
- Mesa software rasterization is about twice as slow as Microsoft's (Clear with RGBA8888-to-565 DIB copy and `SetDIBitsToDevice` takes 24 ms instead of 11.5 ms). This does not matter: in G3 buffers move to card memory.
- Once, after replacing the DLL, opengl32 did not load the ICD and used Microsoft's formats, with no `tridgl` log entry; the next run worked without changes. `GLBENCH` now records the `.drv` reply to escape 0x1101 to determine on a repeat whether `.drv` is responsible (condition in 1000:B450: DGROUP:0x663F & 3 = 0 and G+0x56 bit 0 = 0) (to be checked).

### Quake 3 Arena Demo (1.11) using software rendering

`C:\Q3ADEMO\QUAKE3.EXE +set r_fullscreen 0 +set r_mode 3 +set logfile 2 +set nextdemo quit +timedemo 1 +demo demo001` (result in `DEMOQ3\QCONSOLE.LOG`); capture frames with `+set cl_avidemo 1` instead of `+timedemo 1` (TGA files in `DEMOQ3\SCREENSHOTS`).

- First run: the game did not find `GL_EXT_compiled_vertex_array` or `GL_EXT_texture_env_add`, although Mesa reported them. Quake 3 1.11 copies `GL_EXTENSIONS` to a 1024-character buffer and searches the copy; Mesa's full string is about 3250 characters in alphabetical order (certain, from the game log: string truncated after about 1000 characters). The game then drew one vertex at a time (`glArrayElement`): 57.8 fps in null mode.
- Fix in `gl/swctx.c`: a custom extension list in a fixed order (30 entries, about 800 characters, Quake 3's most important first), drawn only from extensions enabled in Mesa; GLSL fully disabled, so `GL_VERSION` = 1.5; limits like TNT2-class hardware: textures up to 2048×2048 and two texture units (whether to expose the chip's third unit is a G1 decision).
- After the fix, the game uses multitexture, `GL_EXT_compiled_vertex_array`, and `GL_EXT_texture_env_add`, and draws each surface with one `glDrawElements`. `timedemo demo001` in null mode: 1346 frames in 17.3 s, **77.7 fps**. This is the CPU-side upper bound (game and Mesa core, no rendering) in a 640×480 window on the 847 MHz PIII-M (certain).
- Software path: 68 `cl_avidemo` frames in 163 s (about 2 s per frame including TGA write). Captures are correct: mipmapped textures, lightmaps, models, additive rail trail, HUD, and fonts (certain, inspected). Capture reads the buffer through `glReadPixels`, so it checks Mesa drawing; `GLBENCH` checked screen copy.
- Pixel format selected by the game: 1 (16 bpp, Z16, no stencil; demo uses `r_stencilbits 0`).
- G0 complete. Next: G1, describe 3D engine registers needed by Quake 3.

## G1 results (13 Dec 2026)

D3D7 state sweep (`STATESWP.EXE`, 385 experiments) with original list capture and `tools/tecra/g1map.py`. Register description: `docs/08-3d-registers.md`.

- Encoding is known (certain, from captured lists) for everything Quake 3 uses: vertex format and triangle command, render target and Z buffer (address, pitch, format, function, write), alpha test, blend factors, culling, Z bias (decals), textures (13 formats including DXT, sizes 1–2048 including rectangular, mip-level slots, addressing, filters, LOD bias), and two-unit combiners (operation and argument tables; equivalents of GL_REPLACE, GL_MODULATE, GL_DECAL, GL_ADD). Stencil and fog are also understood.
- The chip has two texture units sharing a pool of at least 10 mip-level slots.
- Still to check with images in G4: color vertex for flat shading, points and lines, target alpha and 32-bit target, both 0x2D00 banks, color key, fog-table index, number of slots.
- G1 complete for Quake 3. Next: G2 (shared list ring) and G3 (rendering to DirectDraw surfaces).

## G2: ICD access to the chip

The ICD runs inside the game process, outside DirectDraw callbacks. GDI (Toshiba `.drv`) and the HAL also use the chip, so we need to know what prevents concurrent register writes.

**Measurement (13 Dec 2026).** `W16TEST.EXE` checked Win16 lock functions in kernel32 (exported by ordinal only, `hal/w16lock.h`): `_ConfirmWin16Lock` returns the number of times a thread holds the lock; `_EnterSysLevel`/`_LeaveSysLevel` cost 107 ns as a pair. The HAL proxy checks the lock on entry to each callback (`tecractl.py stats`, W16 column). After `DDTEST` and `D3DBENCH` in windowed and fullscreen modes: 53,021 calls under the lock, 42 without; all unlocked calls were CreateSurfaceEx, which does not touch the chip. DrawPrimitives2, Blt, Flip, Lock, and the other engine callbacks are always under the lock (certain). GDI, as 16-bit code, always runs under it.

**Conclusion: Win16Mutex is the engine lock.** Design:

- The ICD builds command lists in memory without the lock. Every chip access (start a list, write MMIO, read state, wait) takes Win16Mutex. Hold it briefly: GDI and USER are blocked, so chip waits release the lock between reads.
- Under the lock, the ICD does what the HAL does: set G+0x88 = 0xFF during writes (VDD will not switch to DOS), check G+0x56 bits 0 and 10 (Windows in background, DOS owns VGA memory), and avoid the chip in those cases.
- The ICD gets addresses (MMIO, card memory, AGP buffers) and engine state (whether the original has a D3D context, whether its ring is empty) from our HAL through shared memory, as the agent and test programs do now (`tridev.h`: G, MMIO, framebuffer).
- When the original D3D context is active, it owns the engine (`docs/06`); the ICD waits or renders in software. This does not happen in normal use (one game).

**HAL → ICD interface (implemented 13 Dec 2026).** Header `hal/tridicd.h`, HAL side `hal/newhal.c`, ICD side `gl/hw.c`.

- **`TridHalIcd` block:** named paging-file mapping created by our HAL during `DriverInit` (in `DDHELP.EXE`, so it lives for the session), only in `new` mode. Contains G, MMIO, card memory address and size, count of original D3D contexts, `owner` field, and list-buffer information. ICD opens it on its first context. If absent, ICD creates a DirectDraw object (`ddraw.dll` is loaded only then), which invokes `DriverInit`, and tries again.
- **`owner` protocol** (which party may have left unfinished work in the chip), updated under Win16Mutex:
  - At entry to every callback, before original or proxy code, the HAL waits for list transfer to finish (0x2370 bit 8) and the engine to become idle (0x2800 bits 0 and 31) if the ICD owns it, then becomes owner. If no wait is needed, this costs one memory read.
  - On entry (`tgl_hw_enter`), the ICD takes Win16Mutex; refuses if an original D3D context exists or G+0x56 has bit 0 or 10; sets G+0x88. If the HAL owned the chip, it waits for the write queue to drain and the 2D engine to become idle, disables the queue (0x2C04 bit 22; lists work without it, as with the original), and takes ownership. It checks queue state on every entry, not only on takeover, because `.drv` enables the queue itself when the last DirectDraw object disappears (the Quake 3 G3 run ended with it enabled). HAL re-enables it on its next blit, as before.
  - With a DirectDraw object, GDI waits for list completion and idle before every operation (`.drv`, `docs/03`), so ICD lists cannot overtake it. In the other direction, the ICD, like the original, does not wait for GDI's last operation before starting a list (likely supported by the chip: the original does the same).
- **List buffers:** ICD writes into the original's AGP buffers only when its ring is empty (no D3D context), and only buffers it will not touch (all but current and next). HAL calculates the free-buffer mask at `DriverInit` and after the last ContextDestroy, and clears it at ContextCreate (`list_gen` tells ICD to choose again). Original data addresses match `LISTTEST`, so this works only with known version 6.50.6046.

**Tecra result (13 Dec 2026, `GLBENCH`, HAL in `new` mode):**

| Item | Result |
| --- | --- |
| HAL block | G 0x8031158A, MMIO 0xCC952000, card memory 0xCCD92000 (16 MB) |
| original list buffers | 4 × 3 MB (AGP 0xF2000000–0xF2BFFFFF), start 0xA0001; buffers 2 and 3 free for ICD (6 MB) |
| first entry (takeover from HAL) | 3.8–5.5 µs |
| `tgl_hw_enter`/`tgl_hw_leave` pair with engine already owned by ICD | 126 ns |
| counters after two runs | ICD takeovers 2, HAL handoffs 1, timeouts 0 |

Chip state at takeover: 0x2120 = 0x04, 0x2370 = 0, 0x2800 = 0x84AA8AFF (idle), 0x2C04 = 0x029C05C0 (queue disabled). Buffer count differs from `docs/03` (5 × 3 MB or 4 × 2 MB): the Tecra has 4 × 3 MB (certain, read from original data).

## G3: window buffers in card memory (13 Dec 2026)

Files: `gl/surf.c` (DirectDraw and buffers as Mesa renderbuffers), changes in `gl/swctx.c` and `gl/icd.c`. `[gl] vram=1` in `TRIDGL.INI` (default); `vram=0` returns to G0 software buffers.

- **DirectDraw in the game process.** One DirectDraw 7 object per process (`DDSCL_NORMAL`, no window), shared by contexts, with a primary surface. Z formats from `IDirect3D7::EnumZBufferFormats` (Tecra: Z16, Z24 with 8 stencil bits, Z32).
- **Buffers.** Color is an offscreen `OFFSCREENPLAIN | 3DDEVICE` surface in local card memory (system memory if space runs out); Z is a `ZBUFFER` surface. Z with stencil uses one Z24S8 surface bound in Mesa as both depth and stencil buffer. Mesa renders to them in software at the address returned by Lock (`DDLOCK_NOSYSLOCK`), with rows inverted because OpenGL counts y from the bottom. With double buffering, the front buffer is in software (only for `glDrawBuffer(GL_FRONT)` and reads).
- **SwapBuffers** Blts the surface to screen with the window clipper (DirectDraw clips to visible window areas), then waits for the Blt to finish because the CPU is about to draw into that same buffer. Lost surfaces (mode change) are restored at MakeCurrent and after SwapBuffers.
- **Pixel formats:** the second 16-bit format now has Z24 and 8 stencil bits (previously Z16 and stencil), because the chip supports stencil only in Z24S8 (`docs/08`).

**Results** (`GLBENCH` in a 640×480 window, 16-bpp color, Z16; µs per frame):

| Test | G0 (system memory) | G3 (card memory) |
| --- | --- | --- |
| clear | 25 119 | 13 350 |
| imm | 52 252 | 113 312 |
| arrays | 49 792 | 111 365 |
| tiny | 30 779 | 20 693 |
| culled | 26 985 | 15 305 |
| tex | 373 744 | 421 994 |
| q3 | 964 511 | 1 185 509 |
| q3pass | 927 647 | 1 645 579 |

Fullscreen gives the same times. With Z24S8, clear takes 251 ms and imm 435 ms per frame: clearing Z alone while preserving stencil reads card memory.

- **Writing card memory is fast; CPU reads are very slow.** Clear and small triangles are faster, and screen copy is a chip Blt instead of `SetDIBitsToDevice`. `glReadPixels` at 640×480 takes about 250 ms, about 0.8 µs per pixel (certain, measured). Software rasterization reads Z for every pixel and color during blending, so it is slower. This does not matter because the chip renders from G4 onward; software-rendered cases must not read card memory pixel by pixel.
- **Correctness:**
  - `GLBENCH` screenshots (window, Z24S8, fullscreen) match G0 pixel for pixel in tests 1–8.
  - q3pass differs by at most 15/255 per channel. The color buffer is now truly 5-6-5, so multipass blending rounds after each pass; G0 kept 8 bits per channel and rounded only on screen. Every 16-bpp card behaves this way (likely).
  - `glReadPixels` returns the same image as the screen in all 9 tests; window and fullscreen images match.
  - Quake 3 (`demo001`, `cl_avidemo` captures): 34 frames with the same content as G0, differences up to 39/255 due to the same rounding. Map loading takes 59 s instead of 31–34 s (cause to be checked, probably reads from card memory).
- **Display sleep (to check in G6).** During a Quake 3 run the Tecra turned off the display and then slept. In the last 20 frames before sleep, Blt to screen returned `DDERR_SURFACEBUSY`, reading the card-memory buffer returned all ones (white captures), and DirectDraw did not report surface loss (certain, ICD log and captures). Unknown whether DirectDraw remaps card memory to a fallback page or the chip does not respond in power-saving mode. Check what MMIO reads then (important for G4: all ones look like “engine idle”) and whether rendering recovers afterward. Can trigger display-off without sleep (`SC_MONITORPOWER`). Agent v5 prevents the Tecra from sleeping or turning off the display (`SetThreadExecutionState`).
- **Addresses for G4.** Lock with `DDLOCK_NOSYSLOCK` returns an alias address (e.g. 0x833EDC00), different from card memory at G+0x20 (0xCCD92000). Compute the surface offset needed by the chip relative to the primary surface alias or from the DirectDraw surface description.

## G4: rendering through the chip (13 Dec 2026)

Files: `gl/hwtri.c` (triangles and chip state), `gl/hwtex.c` (textures in card memory), command lists in `gl/hw.c`, fills and texture surfaces in `gl/surf.c`. `TRIDGL.INI` settings: `tri=1` (default; 0 uses swrast as in G3), `tex=1` (default; 0 sends textured triangles to swrast), `tex32=0` (textures without size in 16 bits; 1 in 32 bits), `dither=1`, `listkb=128` (in G4, changed in G5).

**How it works** (certain, checked against images):

- **Vertices.** Mesa's TNL pipeline produces vertices directly in the chip format (`docs/08`): x, y in target pixels, y from top and pixel centers at integer coordinates (x − 0.5, H − y − 0.5), z in [0, 1], 1/w, ARGB color, then u, v for units 0 and 1. A triangle is one command word and three vertices copied to the list. CPU handles culling and `glPolygonOffset`; flat shading writes the last vertex color into all three vertices.
- **Lists.** The ICD writes lists to free AGP buffers from the original (`TridHalIcd` block), alternating two segments, starting execution every 128 KB, at `glFlush`, SwapBuffers, and before every swrast access to buffers. Each list starts with full state, followed only by changes.
- **State.** Z (16 and 24+8), Z function and write, dithering, blending (factors for 565 target, add equation), alpha test, two texture units with `glTexEnv` modes REPLACE, MODULATE, DECAL, and ADD per base format (GL 1.3 table), filters and mipmaps, wrap, mirror, and clamp. Texture register block follows the original's G1 capture order: one unit, then the other with bit 7 of register 0x2D00.
- **Textures.** Each level is a DirectDraw `DDSCAPS_TEXTURE` surface in card memory, allocated on first draw. Mesa keeps a copy in the chip format's byte layout (565, 1555, 4444, 8888, L8, A8L8; GL_ALPHA and GL_INTENSITY as A8L8), so upload copies rows. When space runs out, least recently used textures are evicted. Before writing a level the chip may still be reading, the ICD waits for the chip. Surface loss (mode change, DOS) requires reloading.
- **Clear** of color and Z16 uses fills through our HAL's Blt.
- **Sent to swrast** (after flushing the list and waiting for the chip): fog, stencil, logic ops, color mask, `GL_BLEND` and `GL_COMBINE`, projected textures, targets other than 565 in card memory, fill modes other than solid, smoothing, stipple, lines and points, and scissors narrower than the viewport. Scissors containing the viewport do nothing because TNL clips to the viewport (Quake 3 uses this for HUD heads).

**`GLBENCH` results** (640×480 window, 16 bpp, Z16, 3 frames per test, µs per frame):

| Test | G3 (swrast in card memory) | G4a (no textures) | G4b, 16-bit textures | G4b, 32-bit textures |
| --- | --- | --- | --- | --- |
| clear | 13 350 | 4 058 | | 3 763 |
| imm | 113 312 | 9 534 | | 10 198 |
| arrays | 111 365 | 8 706 | | 8 837 |
| elts | 117 764 | 8 513 | | 8 331 |
| tiny | 20 693 | 6 487 | | 6 651 |
| culled | 15 305 | 5 618 | | 5 558 |
| tex | 421 994 | (swrast) | 8 660 | 8 468 |
| q3 | 1 185 509 | (swrast) | 13 624 | 17 053 |
| q3pass | 1 645 579 | (swrast) | 18 015 | 20 129 |

**`GLBENCH` image correctness** (compared with G3):

- Tests 1, 4, and 6 are pixel-identical.
- In tests 2, 3, 5, and 7, only pixels whose centers lie exactly on a triangle edge differ: the chip assigns them differently from swrast (test 2: 10,137 pixels, all assigned by the chip). GL allows both rules; shared edges (`elts`) have no gaps (certain).
- q3 and q3pass differ by at most 16/255 (16-bit textures, chip filtering).
- Chip mip-level selection agrees with GL: a +0.5 LOD shift (experiment) did not change `tex`, and in q3 it increased by 50% the pixels differing by more than 16 (certain).

**Quake 3 Arena Demo 1.11** (`timedemo demo001`, 640×480 window, 16 bpp, 16-bit textures):

| Version | fps |
| --- | --- |
| G0 null mode (CPU ceiling: game and core without rendering) | 77.7 |
| G3 (swrast in card memory) | about 0.5 |
| G4b, scissors sent to swrast | 16.9 |
| G4b, scissors containing viewport handled by chip | **32.1** |

Across the demo: 3.9 million triangles (1.8 million culled), 5,471 chip Clears, 121,721 texture register blocks (about 90 per frame), 6.5 MB of textures in card with no evictions, no wait timeouts. `cl_avidemo` captures (6 of 68 frames compared with G0): same content including blood decals (Z offset and blending), HUD text, character heads, explosions (additive blending), weapon environment reflection and lightmaps; differences above 48/255 in 0.03–0.15% of pixels (edges), above 16/255 in 0.6–9.6% (16-bit textures).

**List buffers on repeated `DriverInit` (fixed, certain).** When a process releases the system's last DirectDraw object, the next DirectDraw or OpenGL program invokes `DriverInit` again. Before the fix, the original's list-buffer count fell on each startup (4, 3, then no lists), so every third OpenGL launch after reboot rendered in software.

- **Cause was in our HAL.** Outside D3D we keep bit 18 of G+0x56 set (original MMIO, `docs/06`). With the bit set at `DriverInit`, the original skips AGP allocation (IOCTL 0x8002) and setting the buffer count, but still decrements it (code: count 5 is set only in the list branch; decrement is unconditional). The earlier theory that the AGP aperture was too small was wrong: allocation is always the full 15 MB.
- **Fix** (`new_pre_init` in `hal/newhal.c`, called by the proxy before original `DriverInit`):
  - On repeated `DriverInit`, HAL takes Win16Mutex, waits for ICD lists, clears `TRIDICD_F_LISTS` (ICD will close lists at next start and reopen them), and clears bit 18 so the original sets up the ring as at startup; bit 18 is restored after `DriverInit`.
  - On each IOCTL 0x8002, mini-VDD frees the previous AGP area and reserves a new one. HAL replaces the original's imported `DeviceIoControl`: the first allocation goes to mini-VDD, and later calls receive the saved result. Thus the list area does not move during the Windows session, and ICD cannot write to freed memory (closing the handle in mini-VDD does not free it, certain from code).
- **Checked on the Tecra:** six consecutive `GLBENCH` launches with `D3DBENCH` in between and three Quake 3 launches: always 4 buffers of 3 MB, 2 free for ICD, and the 15 MB AGP allocation reached mini-VDD once. `GLBENCH` q3 was 13.5–13.7 ms in all six runs; Quake 3 was 32.2, 32.2, and 32.1 fps. Fullscreen `D3DBENCH` times matched the original baseline.

**Also fixed:** state changes in the middle of a list used to reach the chip only at the start of the next list (G4a). Now each state change marks it to be sent before the next triangle.

**Next:** G5 below.

## G5: performance, part 1 (13 Dec 2026)

**Profile.** ICD uses RDTSC to time categories (`tgl_prof` in `gl/hw.c`; written to `TRIDGL.LOG` on context close as µs per frame and calls per frame). Quake 3 `demo001`, 640×480 window, state after G4:

| Category | µs per frame |
| --- | ---: |
| Clear (3 per frame): start list and fill through HAL Blt | 9 519 |
| including HAL Blt (waits for ICD lists, then its own fill) | 5 733 |
| wait for previous list to finish before starting next | 6 107 |
| SwapBuffers: HAL Blt to screen (waits for ICD list) | 2 270 |
| state calculation (`hwtri_update`, 118 per frame) | 1 020 |

Each HAL Blt stalled the CPU until the chip finished, then the chip sat idle until the CPU wrote the next list.

**Changes:**

- **Clear in list** (`lclear=1`, default): 2D engine fill directly in the ICD list, using the same writes as original D3D Clear (captured `D3DBENCH` list, clear test): 0x2150 target, 0x2158 color, 0x215C = ~0, 0x2138, 0x2140, 0x2128 = 0x4004, command 0x2124, then two 1×1 fills as in the original. 16-bit buffers only (565 and Z16); other formats use Blt.
- **Screen copy in list** (`lpresent=1`, default): each window clip rectangle from DirectDraw's clipper is copied by the 2D engine (0x2154 source, 0x213C its position, 0x2128 = 4, ROP 0xCC) from color buffer to screen memory. SwapBuffers does not wait for the chip. With a DirectDraw object, GDI waits for list completion (`docs/03`), so it does not write to the screen during the copy. The list copy encoding is our port of the HAL's MMIO copy (original has no list-copy captures); checked against GDI screenshots.
- **32 KB lists** (`listkb=32`, previously 128 in part 1): chip starts earlier in the frame (128 KB: 33.5 fps, 32 KB: 34.9, 16 KB: 34.1 with only Clear in list).

**Results** (Quake 3 `demo001`, 640×480 window, 16 bpp, dithering enabled):

| Version | fps |
| --- | ---: |
| G4 (Clear and SwapBuffers through HAL Blt, 128 KB lists) | 31.9–32.2 |
| Clear in list | 33.5 |
| Clear in list, 32 KB lists | 34.9 |
| Clear and screen copy in list, 32 KB lists | **37.7–37.8** |
| same at 320×240 | 54.6 (16 KB lists and copy through HAL) |

After the changes SwapBuffers costs 75 µs and Clear 11 µs per frame. `GLBENCH` (`tex` 8.7 → 6.9 ms, `imm` 9.8 → 7.1 ms, `q3` 13.5 → 12.6 ms); GDI screenshots are pixel-identical to G4.

**The chip is now the bottleneck (likely).** About 9.7 ms per frame remains waiting for the previous list to finish; at 320×240 (one quarter the pixels), only about 2 ms, with 18 ms CPU time per frame. At 640×480 the chip therefore needs about 26 ms per Quake 3 frame (textured fill, blending, two units), while the CPU needs about 16 ms. Game settings are default (`GL_LINEAR_MIPMAP_NEAREST`, `picmip 1`); chip filter matches.

**Fullscreen** (`r_fullscreen 1`, 640×480×16 mode): **39.6 fps**. Display mode change invokes `DriverInit` again; lists remain (4 buffers, AGP allocation reused, see `docs/07` G4). Screen copy works the same as in a window (game window covers the screen).

**One new vertex per triangle** (`vreuse=1`, default): when a triangle shares an edge with the previous one in the same list (indices in TNL VB, no clipped vertices, no flat shading or Z offset), send the command with the vertex slot code (`docs/08`) and only the new vertex: 10 words instead of 28 with two units. In Quake 3 this is half the triangles (1.98 million of 3.95 million), 8 lists per frame instead of 11, **38.3 fps** (was 37.8). Small gain because the chip is limited by pixel fill, not fetch. Image: `GLBENCH` pixel-identical; Quake 3 `cl_avidemo` frames differ from `vreuse=0` by 0–61 pixels, same as two `vreuse=0` runs (0–52, random effects).

**Starting the next list before chip idle (question 1 in `docs/06`): not worthwhile (gain is known).** Of 9.8 ms wait per frame, 9.5 ms is waiting for the previous list fetch to finish (0x2370 bit 8), and only 0.3 ms from fetch completion to idle: the chip command queue is shallow and fetch keeps pace with execution. Starting right after fetch could save at most 0.3 ms, with hang risk; ICD continues waiting for idle like the original.

**GDI alongside OpenGL.** `GDISTRES` with Quake 3 as a child: 0 wrong pixels out of 114,768 checked; game runs at 35.0 fps while GDI draws continuously. Early runs reported about 2,000 wrong pixels even in `null` mode (ICD does not touch chip) and with the old path: lower part of `GDISTRES` window was behind taskbar. Moved window upward (y = 480).

## G5: 16-bpp performance, part 2 (13 Dec 2026)

**Growing lists** (this series used `lazy=1`, `listkb=4`). Every 4 KB the ICD checks whether the previous list is still running. If so, the CPU keeps appending to the current list until the next check or the end of the AGP segment. If the chip is idle, ICD submits the list. An explicit flush still forces submission and performs the same idle and ownership checks. Return to part 1 with `lazy=0` and `listkb=32`.

Quake 3 `demo001`, 640×480×16 window, Z16, `picmip 1`, `GL_LINEAR_MIPMAP_NEAREST`, dynamic lights enabled. In one series, fixed 32 KB lists gave 38.2 fps, growing lists checked every 32 KB gave 40.3 fps, every 8 KB 42.6 fps, and every 4 KB **43.2 fps**. Nine GLBENCH captures matched the reference in the first-session comparison.

Reverted attempts or attempts with no gain:

- Deferring submission at SwapBuffers with an extra thread gave 42.7 instead of 43.2 fps; at 320×240, 57.7 and 59.5 fps respectively.
- Fullscreen 640×480, experimental buffer-switching version gave 46.1 fps versus 45.8 with copy. CR51 bit 2 remained set after GLBENCH. Code removed; after restoring copy, rebooted.
- Dithering on and off both gave 43.3 fps in a window.

**Frame profiling.** `[gl]` settings in TRIDGL.INI, `log=1` and `frametimes=1` (default 0). On context close the ICD writes the first 2048 intervals between SwapBuffers to TRIDGL.LOG. After `times` comes a zero-based index and up to 16 times in µs. Profile is shared by the process. In an appended log, use the most recent ICD start. Histogram also includes game loading. In the following run, of 1378 intervals we use the final 1345 between the demo's 1346 frames. Their sum matches the time shown in the game console.

Compare files from the same frame sequence:

```sh
python3 -I tools/tecra/frametimes.py --last 1345 work/results/g5/diag/0.log work/results/g5/diag/4.log
```

**Cost of triangle groups.** A temporary ICD version skipped a selected group in `hw_tri` after backface culling. Transforms and some state work remain. The image changes, including Z contents and the cost of later passes, so results cannot be added together. The final column is the average for the same 68 intervals that were longest in the first control run. Local files in `work/results/g5/diag/`.

| File | Skipped group | fps | p99 (ms) | ≥40 ms | 68 intervals (ms) |
| --- | --- | ---: | ---: | ---: | ---: |
| 0 | none | 43.3 | 44.3 | 30 | 40.21 |
| 1 | ONE, ONE blending | 44.5 | 42.4 | 17 | 38.22 |
| 2 | blending with destination ONE, source other than ONE | 45.9 | 39.7 | 14 | 35.65 |
| 4 | blending with destination other than ONE | 52.0 | 28.5 | 0 | 24.59 |
| 7 | all blending | 56.8 | 22.8 | 0 | 19.42 |
| 8 | no blending, two texture units | 51.9 | 39.0 | 13 | 35.16 |
| 16 | no blending, at most one unit | 45.1 | 44.3 | 25 | 40.02 |
| 0b | none, repeat | 43.2 | 44.3 | 30 | 40.17 |

Around intervals 937–942 (zero-based after removing loading), group 4 accounts for much of the stutter. Skipping it drops times from about 50 to 20 ms and removes part of the HUD. The visible effects at this point were not identified. Triangle skipping was for diagnosis only.

**Attempts without skipping geometry.** Reducing repeats in the texture register block (file 256) eliminated 1,160,857 writes in the run but gave 43.2 fps. Combined with alpha test (288), it gave 43.9 fps versus 44.0 with alpha test alone (32). Write-reduction version reverted.

**Rejecting transparent pixels** (`alphazero=1`, enabled by default only when hardware dithering is off). With ADD equation and SRC_ALPHA plus ONE_MINUS_SRC_ALPHA or ONE factors, a zero-alpha fragment leaves destination color unchanged. The ICD can then enable hardware alpha test GREATER 0 if the application has no alpha test of its own, does not write Z, and the chip is not dithering. Stencil is sent to swrast. The test does not change blend factors.

Important limitation confirmed by captures. GLBENCH pkz, tests 116 and 117, eight RGBA texture layers with a transparent band and alpha gradient. First version without a dithering condition (`a0` and `a1`) gave Quake 3 43.3 and 44.0 fps, but with dithering changed 46,800 of 307,200 pixels in both GLBENCH tests. Without dithering (`d0` and `d1`), BMP pairs are identical. Therefore code checks EN_DITHER while assembling state. This series defaulted to `dither=1`. `gl/icd.c` now defaults to `dither=0`. Setting `alphazero=0` disables the optimization regardless of dithering.

Final ICD, `dither=0`, compare `g0.log` and `g1.log` from the same DLL:

| alphazero | fps | p99 (ms) | max (ms) | ≥40 ms | average of 68 slowest from g0 (ms) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 0 | 43.2 | 44.3 | 51.7 | 30 | 40.18 |
| 1 | 43.9 | 42.6 | 48.2 | 19 | 38.35 |

GLBENCH 116 and 117 captures match byte for byte with `dither=0` (g0/g1) and with `dither=1` (gd versus a0, the control version without optimization). Comparison did not include Quake 3 captures. After the tests the previous ICD, `dither=0` INI, and previous GLBENCH were restored on the Tecra.

**GLBENCH p.** Earlier measurements had reversed depth order in `z` and `zodrz`; `q3` rejected seven of eight layers, and `addz` passed all of them (no Z writes and depth less than Clear value). After the fix, 30 frames per test in a 640×480 window, eight layers with Clear and SwapBuffers, per-frame times from `work/results/g5/diag/fill.txt`:

| Test | Result (ms) |
| --- | ---: |
| z, eight written layers | 23.59 |
| zodrz, only first layer written | 11.34 |
| q3, two textures and eight written layers | 39.21 |
| q3add, Z test without writes, ONE/ONE blending | 34.53 |
| addz, all layers rejected by Z | 9.60 |

Further G5 measurements, including `coverage=1`, are in the [OpenGL 16-bpp performance analysis](09-opengl-performance-16bpp.md). Chip rendering with a 32 bpp desktop (since 23 Dec 2026): [docs/42](42-opengl-32bpp.md).

## What Trident's 6.50.6077 ICD contributes (13 Dec 2026, `scripts/analyze-6077.sh`, `work/out6077/`)

The newer Trident driver (copy from Tecra, `work/tecra/bak6077/`) has its own `TRIDICDF.DLL` ICD based on sample OpenGL code (the “OG” paths, geometry on CPU with MMX). Description in our own words; no code copied.

**Design.** Buffers are DirectDraw surfaces (as ours, G3), SwapBuffers through Blt. It talks to `.drv` through escape 0x1100 (`ExtEscape`, 0x2C-byte input) and gets addresses from there; Win16Mutex lock through KERNEL32 ordinals 93, 97, 98 (as `hal/w16lock.h`). Draws through either the MMIO vertex port (0x2818–0x2864) or command lists with the same packets as the HAL. No 0x7FD0–0x7FD2 packets were confirmed in the ICD. Earlier byte matches in TRIDICDF.DLL included instruction boundaries and table addresses. HAL C-path experiments are described in [docs/12](12-tnl.md). Its extensions are fewer than ours: `ARB_multitexture`, `EXT_abgr`, `EXT_bgra`, `EXT_compiled_vertex_array`, `EXT_packed_pixels`, `EXT_paletted_texture`, `EXT_vertex_array`, `WIN_swap_hint`.

**Functions our ICD currently renders in software (swrast) that the chip can handle (certain from ICD code; Tecra behavior to be checked):**

| OpenGL feature | Trident ICD implementation | Our current implementation |
| --- | --- | --- |
| scissor and window clip rectangles | 0x2C80 = bottom \| top << 16 \| 0x8000, 0x2C84 = right \| left << 16, 0x2C88 = 0xFFFFFFFF; with multiple window rectangles, draws the batch once per rectangle | scissors smaller than viewport: swrast (`F_SCISSOR`); 0x2C80/0x2C84 set only for whole buffer |
| `glColorMask` | 0x2C94 = pixel bit mask assembled from channel masks for target format | swrast (`F_MASK`) |
| `glPolygonMode` LINE and POINT | primitive field in format word: 0x20 triangles, 0x40 lines, 0 points | swrast |
| lines and points | same primitive codes (likely for `GL_LINES`, `GL_POINTS`) | swrast, waiting for chip before each batch |
| GL fog | 0x2C08–0x2C14 and table 0x2CBC/0x2CC0 (encoding already in `docs/08`) | swrast (`F_FOG`) |
| stencil | 0x2C60–0x2C70 (encoding already in `docs/08`) | swrast (`F_STENCIL`) |
| Z offset | 0x2C1C/0x2C20 with flag in 0x2C00 | CPU, works |
| culling | command bit 16 selects culled orientation, direction from `glFrontFace` | CPU, works (cheaper: omit triangle from list) |
| flat color without texture | 0x2C90 = ARGB color, vertex contains only x, y (2 words) | full 5-word vertex |
| paletted textures | palette through port 0x2CC0 | no extension |

This changes nothing for Quake 3 (fill-bound, and the game rarely uses these features), but each feature avoids falling back to software, which can cost dozens of times more in other programs (G6 robustness). HAL 6077 differs from 6046 only in its list of games with profiles and removed `EnableAGPAdjust` and `ViewPortAdjust` settings; register set is the same.

### Trident ICD features in our ICD (13 Dec 2026, `gl/hwtri.c`, `GLBENCH x`)

Implemented in our own code, with some differences from Trident:

| Feature | Our implementation | Tecra result |
| --- | --- | --- |
| scissor | 0x2C80/0x2C84 clip rectangle from scissors clipped to buffer; empty scissors: nothing sent to chip | image 220 matches swrast (differences only at wide-line edges) |
| `glColorMask` | 0x2C94 in ARGB 8888 chip layout (contrary to assumption in `docs/07`: 565 mask wrote wrong channel) | 221: differences at most 15/255 (gradient rounding) |
| lines, points | quads in list (wide line and GL point), no chip line primitive code; previously swrast with list flush and chip wait | 20,000 lines: 28 ms/frame instead of 314 ms; points 27 ms instead of 270 ms |
| `glPolygonMode` LINE/POINT | TNL edge flags used for edges and vertices as lines and points above; Z offset for lines and points still through swrast | 223 matches swrast apart from boundary pixels |
| GL fog | per-vertex factor from TNL in specular-color alpha (mode 0x10); also per-vertex fog in swrast so both paths produce same image (GL allows this for any hint) | 224 matches swrast (texture-filter differences) |
| specular color | specular-color word, 0x2C04 bit 3 | 224 |
| stencil | 0x2C60–0x2C70 with 24+8 buffer, one-sided; when stencil enabled, disable `alphazero` and `sqclip` (fragments with no color effect can still change stencil) | 225: differences at most 15/255 |
| 24-bit Z, stencil, and masked color Clear | 3D quad (Z ALWAYS, stencil REPLACE with write mask, color via 0x2C94). Since 23 Dec 2026 a whole Z24S8 word is cleared by a 32-bit 2D fill; the quad remains for stencil alone, write masks and scissors ([docs/42](42-opengl-32bpp.md)) | 226 identical to swrast |

Fog and stencil registers are sent to the chip only from their first use in a context, so Quake 3 gets the same lists as before: nine `GLBENCH z` images match reference; `demo001` 640×480 49.0 fps fullscreen (unchanged) and 46.3 fps windowed.

**Lines on pixel boundaries.** A line with integer window coordinates lies exactly on a quad edge; choosing a column or row would depend on rounding noise. ICD shifts the quad by 1/16 pixel along the shorter axis: column to the right (as swrast), row toward the top of the window. Swrast chooses the row based on line direction (diamond rule), so a `GL_LINE_LOOP` rectangle at integer coordinates can have its bottom edge one row higher than in swrast. Even-sized points are drawn per spec (center floor(x + 1/2)); swrast shifts them by one row.

Still handled by swrast: stippled and smoothed lines, attenuated points and sprites, two-sided stencil, logic operations. Chip line primitive codes (0x10 or 0x40) and fog tables (modes 0x1A, 0x1B) are unnecessary. COMBINE, texture border, and palettes: next section.

### GL_COMBINE, texture border, palettes, and swrast counter (14 Dec 2026, `GLBENCH c`)

Three features the ICD reported in `GL_EXTENSIONS` but rendered in software now use the chip. Our own code; register encoding from `docs/08`.

- **`GL_ARB/EXT_texture_env_combine`** (`gl/hwtri.c`, `comb_chan`): REPLACE, MODULATE with scale 1/2/4, ADD, ADD_SIGNED with scale 1/2, SUBTRACT, and INTERPOLATE when the third argument is alpha (chip BLEND*ALPHA operations; swap arguments for `ONE_MINUS_SRC_ALPHA`). Sources TEXTURE, PRIMARY_COLOR, PREVIOUS, CONSTANT; operands with complement and alpha from color. Constant (`GL_TEXTURE_ENV_COLOR`) goes to 0x2D08, which the chip has only once for both units: two units with different constants use swrast. DOT3, color INTERPOLATE, scale with REPLACE/ADD/SUBTRACT, and other-unit sources (crossbar) also remain software-rendered.
- **`GL_CLAMP_TO_BORDER`**: clamp code with border bit (0x2D10 bits 15/14 for unit 0, 0x2D38 for unit 1), color in 0x2D28 in base-format texel representation (e.g. RGB texture border has alpha 1). The color is shared by both units; different border colors use swrast.
- **Paletted textures** (`GL_EXT_paletted_texture`, `GL_EXT_shared_texture_palette`, `gl/hwtex.c`): on upload to card, indices are converted to palette colors, with format chosen from palette (RGB and opaque RGBA 565; alpha only 0 or 1 → 1555; other alpha 4444 or 8888 with `tex32`; L8, A8L8). After object or shared palette changes, texture is reloaded. Mesa 7.8.2 did not pass the texture object to the driver for `glColorTableEXT(GL_TEXTURE_2D, …)` (swrast reads palette directly, hiding this); fixed by `gl/mesa-patches/0002-colortable-paleta-tekstury.patch`. `GL_EXT_paletted_texture` added to extension list (738 characters).
- **Software-rendering counter** (`log=1`): on context close, log contains `hwtri: swrast: powody …, <przyczyna> (jednostka u: a b c): przebiegów, wierzchołków, ms` rows with TNL and swrast pipeline time by reason (e.g. combine mode, addressing, blending). For a new game this immediately shows what slows it down. Counter has no cost without `log=1`.

Results on Tecra (`tools/tecra/q3/glfx.sh NAME "ini" c`, reference `tri=0`):

| Image | Match to swrast |
| --- | --- |
| GLB230: 10 combine tiles (one and two units) and 2 through swrast | all tiles within 565 rounding (≤ 16 levels) |
| GLB231: border, linear and nearest filtering, one and two units | within rounding except one texture-to-border transition pixel with linear filtering (different filter phase, up to 79 levels) |
| GLB232: RGBA palettes with alpha test, RGB, L, A, shared palette, palette change after use | within 565 and 4444 rounding; with nearest filtering, differences at texel boundaries (as in other images with this filter) |

Regression: nine `GLBENCH z` images identical to reference; Quake 3 `demo001` 640×480 48.9 fps fullscreen and 46.2 fps windowed (was 49.0 and 46.3, within run variation); counter showed no swrast drawing in the game.

## Risks

| Risk | Mitigation |
| --- | --- |
| Incomplete 3D engine description | G1 done for Quake 3 states (`docs/08`); check open items with images in G4; Mesa handles unsupported items in software |
| ICD draws outside DirectDraw callbacks, concurrently with GDI | investigated in G2: GDI and engine callbacks use Win16Mutex, ICD takes same lock during chip access; HAL `owner` protocol works (`hal/tridicd.h`) |
| ICD and original list ring | use buffers only with empty ring and outside current and next; at ContextCreate HAL takes them from ICD (mask 0) and first waits for ICD lists |
| Original list buffers on repeated `DriverInit` | fixed: clear bit 18 G+0x56 before `DriverInit`, preserve AGP allocation for session (G4) |
| MinGW-w64 CRT and Windows 98 | check imports against Tecra libraries (`tools/pe9x.py`) |
| SSE on Windows 98 | Mesa checks system SSE support at runtime; code compiled without SSE, SSE assembly only after detection; patch skips unmasked-exception test (G0) |
| Mesa core CPU cost | G0 gate; driver fast paths |

## Quake 2 (19 Dec 2026)

**Installation.** Quake 2 Demo 3.14 (`q2-314-demo-x86.exe` from Yamagi mirror, MD5 `4d1cd4618e80a38db59304132ea0856c` as in Yamagi documentation; `pak0.pak` `27d77240466ec4f3253256832b54db8a`). Self-extracting ZIP unpacked on Mac (`unzip`, without running installer) to `work/games/q2x/`; only `QUAKE2.EXE`, `REF_GL.DLL`, `REF_SOFT.DLL`, and `BASEQ2` (`PAK0.PAK`, `GAMEX86.DLL`, `PLAYERS`) copied to Tecra `C:\Q2DEMO`. Recorded demo `demos/q2demo1.dm2` is in `pak0.pak`.

**Measurement.** `tools/tecra/q2/q2run.sh NAME [cvar value ...]`: `timedemo` in a 640×480 window through OpenGL renderer. Quake 2 queues commands after `map` for game-client input, unavailable during demo playback, so it remains at the console afterward. `LOGWAIT.EXE` (`tools/tecra/bench/logwait.c`) handles it: reads `QCONSOLE.LOG` (`logfile 2`) and after the result types `quit` into the game window as key messages; kills the process only if the game does not exit (code 4). Quake 2 saves cvars in `config.cfg`, so script always sets `gl_ext_multitexture 1`.

**Points (particles).** Quake 2 draws particles as points using `GL_EXT_point_parameters` (size 40, min 2, max 40, attenuation 0.01 + 0.01 d²) and `GL_POINT_SMOOTH`. ICD sent these points to swrast (`hwpoints` excluded smoothing and attenuation), and `to_sw` supplied constant size instead of vertex size: each particle became a software-rendered 40 px circle (1.2 fps, 65,247 points through swrast). Now size follows swrast `get_size` (vertex size from TNL stage, user and implementation limits); unsmoothed point is a square, smoothed point a circle: inner polygon (radius r − 0.707) with vertex alpha and ring to r + 0.707 with alpha 0 (coverage multiplies alpha as in swrast `smooth_point`), 12–24 sides rotated by half a step, radius between inscribed and circumscribed polygon. For small inner radius, use a fan from center. GLBENCH 227 (`x`): large circles, attenuated squares, and blended edges nearly match swrast; smallest points (1–3 px) have a slightly different shape. Point sprites (`PointSprite`) still use swrast.

**Textures changed during a frame** (docs/15, task 01). With multitexture, Quake 2 updates lightmap (`glTexSubImage2D`, e.g. 16×16 in 128×128) before each lit surface when dynamic lights are enabled. ICD then uploaded the whole level and waited for chip completion first: 20,685 uploads (638 MB) in demo, `texload` 6.9 ms/frame, 14 synchronizations and over 100 list starts per frame.

- `hwtex.c` tracks the union of changed level rectangles (`part`, `rect`) and uploads only that region (while `sqclip`/`alphaclip` metadata is still computed over the full level in RAM): 5.4 MB instead of 638 MB.
- If texture may still be in use (`texstage=1`), texels go to an intermediate card buffer (512×256 at 16 bpp, rows allocated sequentially and freed when list containing the copy completes), and a 2D copy into texture (`tgl_list_copy2d`) is added to the list, so update is ordered with drawing. The 2D command itself carries the pixel format, so this also works with a 32 bpp desktop (checked 23 Dec 2026; the ICD used to limit it to 16 bpp); 8- and 32-bit texels are represented as halves or pairs of 16-bit pixels. GLBENCH 228 (rect changes between draws in a frame, 565, 4444, two units): same image as synchronized path, differences from swrast only from 16-bit rounding. No stale texels show here because every quad reads the whole texture (8 KB) and pushes the earlier contents out of the cache (about 4 KB, [40](40-pipelines-and-memory-bus.md)). With a small rectangle the old contents stay in it: section “Textures changed during a frame: `sync2d`”.

**Extensions from game log.** `GL_SGIS_multitexture` (Quake 2 3.14 does not know ARB): wrappers `glSelectTextureSGIS`, `glSelectTextureCoordSetSGIS`, `glMTexCoord2fSGIS` (also `glMultiTexCoord2fSGIS` and `fv` versions) around ARB functions, unit IDs as used by games (0x835E, 0x835F). ICD checks SGIS names before Mesa because `_glapi_get_proc_address` returns an empty entry rather than NULL for unknown names (first version crashed game). With SGIS, Quake 2 updates lightmap at every surface (410 state recalculations per frame instead of 80, about 5.4 µs each) and is slower than two passes, so name is in `GL_EXTENSIONS` only with `sgis=1`. `WGL_EXT_swap_control` (Quake 2 and Quake 3 ask for `wglSwapIntervalEXT`) remains to be done; `WGL_EXT_gamma_control` and `WGL_3DFX_gamma_control` unnecessary (Quake 3: “GAMMA: hardware” through `SetDeviceGammaRamp`; Quake 2 recalculates textures). `GL_S3_s3tc` (Quake 3, compress on upload) needs a DXT compressor in ICD and changes image: separate decision.

| `q2demo1.dm2`, 640×480 window | fps |
| --- | ---: |
| before (points through swrast) | 1.2 |
| points through chip | 48.9 |
| plus texture regions and list copy, two passes (default) | 51.3 |
| `sgis=1`: points only | 28.1 |
| `sgis=1`: texture regions | 39.1 |
| `sgis=1`: texture regions and list copy | 42.4 (`listkb=4`: 45.9) |

## Half-Life: Uplink (19 Dec 2026)

**Installation.** `hluplink.exe` from archive.org (two independent copies, `hluplink` and `Half-lifeUplink`, same MD5 `498afa6af130a64ff5966774654b0f18`, 50,872,079 B). It is a Wise installer: files are successive deflate streams, each with CRC32 (some followed by one padding byte). Unpacked on Mac with a custom Python script (without running installer), filenames taken from installer script in the same order; all 83 files had valid CRCs, in `work/games/hlx/`. On Tecra in `C:\HLDEMO`, without `unwise.exe`; `pak0.pak` (79 MB) split in two and joined with `copy /b` (agent accepts up to 64 MB). `pak0.pak` has no recorded demos (maps `hldemo1`–`hldemo3` and training `t0a0*`), so record a demo in game for `timedemo` (`record NAME` … `stop`, file `valve\NAME.dem`).

**Selecting OpenGL.** This version has no `-gl` option; engine and mode come from registry `HKCU\Software\Valve\HLDemo\Settings`: `EngineType` 1 = software, 2 = OpenGL (`hw.dll`, `opengl32.dll`), `EngineMode` is mode number (0 = 320×240, 3 = 640×480; `EngineModeW/H` do not decide). `tools/tecra/hl/hlgl.reg` selects fullscreen OpenGL 640×480×16, and `hlrun.sh` installs it before each run. Game asks only for `glColorTableEXT` and `glBindTextureEXT` (no multitexture); ICD has both.

**Desktop shortcuts** (`MKLINK.EXE`, `IShellLink`): Quake 2 (OpenGL, fullscreen 640×480), Quake 3 Arena Demo, Half-Life Uplink, Opposing Force Demo (`-game gearbox -opengl -width 640 -height 480 -full`).

## Half-Life: Opposing Force Demo with `timedemo blast` (19 Dec 2026)

**Source.** No ready-to-use demo for measurements is available online for Uplink. Archive.org package “Opposing Force with BLAST” (`opposing-force-with-blast`, `Opposing Force with BLAST.rar`, 79,532,154 B, MD5 `45de1506627ed0919ea8b28bf0750df3` matching archive.org; one copy, uploaded by private individual) is installed Opposing Force demo plus `gearbox\blast.dem` (3.2 MB, 4843 frames) and `blast2.dem`. Author reports 49 fps on Pentium II 450 with Voodoo2 at 800×600. Archive unpacked with 7-Zip on Tecra without `goodies` folder (installers and other card drivers, including their own `opengl32.dll`); game in `C:\OFDEMO` has no `opengl32.dll`. Launcher was named `ofdemo -dev -console.exe` in package, renamed `OFDEMO.EXE`.

**Launch.** `OFDEMO.EXE` is a menu-window launcher (MFC); engine starts after clicking a button and only then executes command-line options (`+timedemo`). `LOGWAIT.EXE -click Console` clicks the “Console” button (`BM_CLICK` on child window with that text). Engine options: `-game gearbox -opengl -width 640 -height 480 -full -condebug` (this version accepts them on command line, unlike Uplink). Starting demo opens console over half the screen, so `+toggleconsole` follows `+timedemo`. Script: `tools/tecra/of/ofrun.sh NAME [DEMO [commands]]`. `timedemo` displays every recorded frame, so at low fps the action looks slowed down.

**Paletted textures.** Engine supports `GL_EXT_paletted_texture` and `GL_EXT_shared_texture_palette` and sets shared palette to each texture's own palette before every texture (122,308 changes in demo). ICD identified palette by change counter, so every change reloaded full texture: 209,649 level uploads (1.9 GB), `texload` 6.3 ms and `update` 11.7 ms per frame. Now `hwtex.c` keeps a hash of palette contents (FNV-1a over format and size) and reloads texture only when contents differ from those used at upload (log counters: “palette changes …, reloads …”). GLBENCH `c` (230–232) showed no image differences; test changing palette contents still reloads.

| `blast`, 640×480×16 fullscreen | fps | `update` ms/frame | `texload` ms/frame |
| --- | ---: | ---: | ---: |
| before, console over half screen | 20.4 | 11.7 | 6.3 |
| `gl_palette_tex 0` (game without palettes), console | 25.2 | 5.4 | 0.2 |
| palette hash, no console | 34.0 | 3.5 | 0.2 |

## Textures changed during a frame: `sync2d` (24 Dec 2026)

Texture copies in the list (`texstage=1`) and fills (Clear) have the same weak points of the chip in OpenGL as in Glide ([43](43-glide-plan.md), “Chip hangs and their cause”), plus one of the ICD's own. The option `sync2d=1` in `TRIDGL.INI` (“3D Driver” tab, “Safe texture copies”) removes all three. It is on by default.

| | What happens without the option | What `sync2d=1` does |
| --- | --- | --- |
| A | The first triangle after a 2D operation waits for the 2D engine, but register writes behind it do not. A single triangle is therefore drawn with the state of the next ones, and when the number of texture units changes, the chip can stop | an off-screen triangle right after the state of the next triangle; that one gets the wrong state instead |
| B | A 2D operation right behind a triangle can stop the chip while the CPU writes to card memory | another such triangle before the group of operations, in the state of the last one |
| C | A copy into a texture does not clear the chip's texture cache. When the next triangle has the same texture registers, the ICD does not send them, and the chip reads the old contents | after every copy, the block of texture registers goes into the list again, even with unchanged values |

A and B are how the chip behaves; C is a bug in the ICD, still there with the option off. Unless the chip hangs, none of them shows in the log, so with `log=1` the line `hwtri: sync2d=…` counts the places where A and C could have happened.

### Evidence: `GLTEXCP`

`tools/tecra/bench/gltexcp.c` uses only ordinary OpenGL calls. Tecra, build of 24 Dec 2026, 640×480×16 window; the 32 bpp row is full screen with Z24S8:

| Test | `sync2d=0` | `sync2d=1` |
| --- | ---: | ---: |
| A: one triangle right after K = 1…6 copies, 1200 per K (`img=1 heavy=128`) | 1001, 826, 667, 679, 467, 241 wrong | 0 in 7200 |
| C: the same texture changed before every triangle (`same=2`) | 6304 wrong in 19,200 | 0 in 19,200 |
| C, when the other unit's texture changes too | 0 in 9600 | 0 in 9600 |
| A in 32 bpp, textures in card memory (`full=1 bpp=32 zb=24`, `agptex=0`) | 1012, 826, 739, 617, 497, 533 wrong | 0 in 7200 |
| random changes as in a game, 45 s (`play=45 seed=11`) | 23 hangs in 92 thousand changes | 0 in 137 thousand |

- **The driver from before these changes** behaves like the new one with `sync2d=0`: 11 hangs in 116 thousand changes in the last test.
- **A:** one copy is enough when the chip still has work queued (here a 128×128 rectangle).
- **C is fully repeatable:** the log counted 6304 changes without a register write, and exactly that many triangles were wrong. With triangles 158 px wide, that is 11 out of every 12.
- **Each half on its own:** the triangle behind the operations removes the wrong triangles (A), the one in front of them does not. Either of them removes the hangs in this test; both stay, because B was measured separately with Glide.

### Games

640×480×16, number of frames in parentheses. Places A and C as counted in the log, from runs with the option on.

| Game | A | C | fps without → with the option |
| --- | ---: | ---: | ---: |
| Quake 2, default (633) | 5 | 0 | 52.9 → 53.0 |
| Quake 2 with multitexture, `sgis=1` (633) | 518 | 5137 | 43.6 → 43.4 |
| Opposing Force, `blast2` (1925) | 8 | 183 | 30.8 → 30.6 |
| Quake 3, `demo001` (1346) | 1 | 0 | 57.4 → 57.5 |
| Serious Sam, intro and demos (4544) | 179 | 0 | 47.0 → 48.1 |

- **Quake 2 with `sgis=1` and without the option hung** in one run out of three, with the registers in the same state as in `GLTEXCP` (0x2120 = 4, 0x2370 = 0x100, 0x2800 = 0x9D400A00). With the option it passed 14 times out of 14.
- **The image was wrong too:** dark patches on the floor and ceiling when shooting (C), and a single triangle of a pillar with the texture of a grating (A). With the option the whole demo matches `texstage=0`: at most 2 of 1024 samples per frame differ. Without part C it was up to 82.
- **Opposing Force:** 183 to 326 places C in the whole demo, so old texture contents could appear there in default settings. Whether they were visible is not known: the demo does not play back frame by frame, and runs without the option, with it, and with `texstage=0` differ from each other equally (about 350 of 1600 frames). Repeated runs give 29.7 to 32.0 fps.
- **Full screen:** Quake 3 at 640×480 with the option runs at 62.0 fps in 16 bpp and 45.8 in 32 bpp, against 61.7 and 46.0 before it ([42](42-opengl-32bpp.md)).
- `GLBENCH` (46 images): with the option on or off the result equals the previous version, except for a few dozen pixels in four images, which differ just as much between two runs of one version.

### Where the hangs came from

There should be no hangs at all. They were our own doing: since 19 Dec 2026 (`texstage=1`) the ICD puts texture copies between the triangles of one list; before that it waited for the chip at such a change. The chip does not keep 2D and 3D in order within a list by itself, and `sync2d=1` provides that order.

Whether the wrong order only spoils a triangle or stops the chip depends on the state of the next triangle. Measured on the Tecra with `sync2d=0`, 86,400 triangles each (`GLTEXCP img`, `two=0/1/2`):

| The next triangle has | Wrong triangles | Hangs |
| --- | ---: | ---: |
| the same number of textures | 45,571 | 0 |
| fewer textures | 122 | 0 |
| more textures | 56,996 | 18 |

The held triangle then gets the second unit switched on although its vertices carry no coordinates for it, and the chip waits for them forever. This is why the driver seemed not to hang: a game has to change textures during a frame and switch between one texture and two.

A hang has two pictures in the registers:

| | 0x2120 | 0x2800 | When |
| --- | --- | --- | --- |
| A | 0x04, rarely 0x84 (the next 2D operation already waits behind 3D) | does not change | 3D stands, as above; every OpenGL hang but one |
| B | 0xA4 (2D engine busy, next operation queued) | bits 0, 1 and 17 flicker, the rest stands | the 2D engine stands on an operation right behind a triangle. It happened once in OpenGL, and not at all in 587,000 changes of a separate test without the triangle before the operations |

**With default settings there are no hangs:**

- **Tests that hang the chip without the fix** about twice a second: 0 hangs in 2.6 million texture changes (window and full screen, 16 and 32 bpp, with GDI drawing in the background), and the control scene after them is unchanged.
- **A check of every list.** `make LISTCHECK=1` builds an ICD that reads every list word by word before sending it and counts violations of rules A, B and C (`gl/lcheck.h`, result in the log line `listcheck:`). This also shows wrong order that happened to do no harm. It is for tests only, because it slows games down.

| Test | Lists | 2D operations | Violations A / B / C |
| --- | ---: | ---: | ---: |
| `GLTEXCP play=10`, `sync2d=0` | 7,049 | 36,198 | 1028 / 7687 / 59, 443 of them with the second unit; 19 hangs |
| `GLTEXCP play=10`, `sync2d=1` | 22,314 | 106,524 | 0 / 0 / 0 |
| `GLTEXCP img two=2`, `sync2d=1` | 42,050 | 605,163 | 0 / 0 / 0 |
| Quake 2, default and with `sgis=1` | 81,600 | 64,959 | 0 / 0 / 0 |
| Quake 3, 16 and 32 bpp | 5,034 | 37,080 | 0 / 0 / 0 |
| Opposing Force, `blast2` | 294,170 | 8,478 | 0 / 0 / 0 |
| Serious Sam, intro and demos | 160,069 | 44,088 | 0 / 0 / 0 |
| `GLBENCH`, 46 images | 16,490 | 4,572 | 0 / 0 / 0 |

The border between two lists is safe: the ICD starts the next one only when the chip is completely idle.

### Tests that can hang the chip

A run with `sync2d=0` in which a game changes textures often still goes under the watchdog `GPUWD.EXE` ([05](05-testing-on-the-tecra.md), “Hangs”), with a limit of 8000 ms so that the reset in the ICD acts first.

## Resetting the chip after a hang: `hangreset` (24 Dec 2026)

A stopped chip blocks the whole of Windows: GDI waits for it without a limit and holds Win16Mutex meanwhile. The ICD therefore recognises a hang and resets the engine itself (`gl/hang.c`, `hangreset=1`, on by default). This is a safety net for unknown causes; `sync2d` removes the known ones.

**Who watches.** The thread that waits for a list checks the chip after its own limit. When that thread is stuck in GDI, a separate one does it, every 100 ms. It does not take Win16Mutex and touches no files before the reset.

**A hang or long work.** A long list is not an error, so time alone means nothing. The chip stands when, during 100 ms of continuous reading, it was never idle and `0x2800 & 0xC1FD77FC` and 0x2120 changed fewer than 4 times:

| Chip | Changes in 100 ms |
| --- | ---: |
| drawing triangles | about 53,000 |
| only 2D fills (the lowest measured) | 196 |
| standing, hang A or B | 0 |

- Bits 0, 1 and 17 are left out because they flicker in hang B. The first version looked at all bits and noticed such a hang only after 17 s.
- The reading must be continuous. During fills 0x2800 changes only for a few µs at the end of each operation, so samples every 1 ms miss it, and because of that the second version broke a healthy list.
- While the screen mode changes, the registers read as all ones for about 0.2 s. This is not a hang.
- A list that takes more than 10 s counts as a hang whatever the registers say.

**The reset.** The same order as in Glide ([43](43-glide-plan.md)): registers and list saved to memory, reset, a 2 ms pause, second reset. The list on which the chip stopped is lost, so textures with copies in it are loaded again and the next Z Clear is a real one. After three resets in a row without effect the ICD stops trying.

**The trace.** Every reset adds a line to `C:\TRIDTEST\GLHANG.TXT`, even with the log off: date, program, frame, list, registers and result. The first one in a program also saves the list to `GLHANG.BIN`, which `glide/tests/hangdec.py` reads. If this file appears with default settings, it is a bug to be explained.

**Checked on the Tecra** (hangs caused on purpose with `sync2d=0`):

- **Reset:** 505 out of 505 hangs, each on the first try, 109 of them with the final version. In 16 of them the whole of Windows was stuck in GDI. The scene after the tests is unchanged.
- **Healthy long lists:** 11 kinds of work, including lists of 2–4 s: 0 resets and none lost.
- **A real game:** Quake 2 with `sgis=1;sync2d=0` hung in two runs out of four. Each time the ICD brought the chip back and the demo ran to the end, with nothing left for `GPUWD.EXE` to do. Earlier that day the same hang needed the power button.
- **A program ending during a hang:** the chip was reset and Windows went on.
- **Full-screen DOS** for 8 s while drawing, in a window and in full screen: no reset, and drawing resumes by itself.
- **Games** with default settings: not a single reset, speed unchanged (Quake 2 52.9 fps, 44.0 with `sgis=1`; Quake 3 62.3 full screen, 57.3 in a window and 45.8 in 32 bpp; Opposing Force 30.6; Serious Sam 51.6 against 51.1 in v0.1.14).
- **`GLBENCH`** (46 images): same as v0.1.14, except for a few dozen pixels in four images, which also differ between two runs of one version. Such comparisons need `lazyfinish=0` and `flip=0`; otherwise the screenshot is sometimes taken before the frame reaches the screen.

**Not covered:** a program killed during a hang (Ctrl+Alt+Del) or ended from a thread other than the drawing one. Windows then ends the thread that watches the chip first.

**Fixed along the way.** Both bugs are in v0.1.14 too, and both showed the “invalid page fault in TRIDGL.DLL” dialog:

- **A program ending without closing OpenGL.** Windows calls the ICD once more at that point, after its memory has been released.
- **A DOS program started during a game that changes textures.** Windows then takes the chip away (for about 20 ms even when a DOS window merely opens) and the ICD's lists are lost. The list number did not change, so the records of the staging buffer (`stage_rows` in `gl/hwtex.c`) were never released, and after 64 changes they damaged the memory next to them. The bug dates from 19 Dec 2026 (`texstage=1`). In the test v0.1.14 crashed every time (2 out of 2); the fixed version passed 6 out of 6.
